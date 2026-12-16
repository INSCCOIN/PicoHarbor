/* PicoCalc platform layer (Raspberry Pi Pico 2 / Pico 2 W, RP2350).
 *   LCD:      320x320 ST7365P/ILI9488-compatible on SPI1, 18-bit colour
 *   Keyboard: STM32 "south bridge" on I2C1, address 0x1F, FIFO register 0x09
 *   Saves:    text files in /PicoHarbor on the SD card (SPI0, FatFs)
 *   Sound:    PWM on GP26/GP27
 * Pin assignments follow ClockworkPi's published PicoCalc schematic/examples. */
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/spi.h"
#include "hardware/i2c.h"
#include "hardware/sync.h"
#include "hardware/pwm.h"
#include "ff.h"
#include "sd_spi.h"
#include "hardware/clocks.h"
#include "hardware/vreg.h"
#include "hardware/structs/qmi.h"
#include "hardware/watchdog.h"
#include "hardware/structs/watchdog.h"
#include "../../src/ui.h"

/* ---------------- LCD ----------------
 * Same driver as CalcIDE (platform/picocalc/lcd.c), which works on this panel:
 *  1. chip-select stays LOW across a whole transaction (command + params,
 *     window registers + the pixels that follow);
 *  2. pixels go out with blocking SPI, RGB565, at a quarter of clk_peri. */
#define LCD_SPI   spi1
#define LCD_SCK   10
#define LCD_MOSI  11
#define LCD_MISO  12
#define LCD_CS    13
#define LCD_DC    14
#define LCD_RST   15

static inline void cs_lo(void) { gpio_put(LCD_CS, 0); }
static inline void cs_hi(void) { gpio_put(LCD_CS, 1); }
static void wr_cmd(uint8_t c) { gpio_put(LCD_DC, 0); spi_write_blocking(LCD_SPI, &c, 1); }
static void wr_dat(const uint8_t *d, size_t n) { if (!n) return; gpio_put(LCD_DC, 1); spi_write_blocking(LCD_SPI, d, n); }
static void reg(uint8_t c, const uint8_t *d, size_t n) { wr_cmd(c); wr_dat(d, n); }
#define REG(c, ...) do { static const uint8_t _d[] = { __VA_ARGS__ }; reg((c), _d, sizeof _d); } while (0)

/* the panel is driven at a quarter of the stock 150 MHz whatever the CPU runs at */
static uint32_t lcd_hz(void) {
    uint32_t hz = clock_get_hz(clk_peri) / 4u;
    return hz > 37500000u ? 37500000u : hz;
}

static void lcd_window(int x, int y, int w, int h) {
    uint8_t b[4];
    int x1 = x + w - 1, y1 = y + h - 1;
    cs_lo();
    b[0] = x >> 8; b[1] = x; b[2] = x1 >> 8; b[3] = x1; reg(0x2A, b, 4);
    b[0] = y >> 8; b[1] = y; b[2] = y1 >> 8; b[3] = y1; reg(0x2B, b, 4);
    wr_cmd(0x2C);
}

static void lcd_blit(const uint16_t *px, int count) {
    gpio_put(LCD_DC, 1);
    spi_set_format(LCD_SPI, 16, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
    spi_write16_blocking(LCD_SPI, px, (size_t)count);
    spi_set_format(LCD_SPI, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
    cs_hi();
}

static void lcd_init(void) {
    spi_init(LCD_SPI, lcd_hz());
    spi_set_format(LCD_SPI, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
    gpio_set_function(LCD_SCK, GPIO_FUNC_SPI);
    gpio_set_function(LCD_MOSI, GPIO_FUNC_SPI);
    gpio_set_function(LCD_MISO, GPIO_FUNC_SPI);
    gpio_init(LCD_CS);  gpio_set_dir(LCD_CS, GPIO_OUT);
    gpio_init(LCD_DC);  gpio_set_dir(LCD_DC, GPIO_OUT);
    gpio_init(LCD_RST); gpio_set_dir(LCD_RST, GPIO_OUT);
    cs_hi();
    gpio_put(LCD_DC, 0);
    gpio_put(LCD_RST, 1); sleep_ms(10);
    gpio_put(LCD_RST, 0); sleep_ms(10);
    gpio_put(LCD_RST, 1); sleep_ms(150);

    cs_lo();
    REG(0xE0, 0x00,0x03,0x09,0x08,0x16,0x0A,0x3F,0x78,0x4C,0x09,0x0A,0x08,0x16,0x1A,0x0F);
    REG(0xE1, 0x00,0x16,0x19,0x03,0x0F,0x05,0x32,0x45,0x46,0x04,0x0E,0x0D,0x35,0x37,0x0F);
    REG(0xC0, 0x17, 0x15);
    REG(0xC1, 0x41);
    REG(0xC5, 0x00, 0x12, 0x80);
    REG(0x36, 0x48);                   /* MADCTL */
    REG(0x3A, 0x55);                   /* RGB565 */
    REG(0xB0, 0x00);
    REG(0xB1, 0xA0);
    wr_cmd(0x21);                      /* inversion on */
    REG(0xB4, 0x02);
    REG(0xB6, 0x02, 0x02, 0x3B);
    REG(0xB7, 0xC6);
    REG(0xE9, 0x00);
    REG(0xF7, 0xA9, 0x51, 0x2C, 0x82);
    wr_cmd(0x11);                      /* sleep out */
    cs_hi();
    sleep_ms(120);
    cs_lo();
    wr_cmd(0x29);                      /* display on */
    cs_hi();
    sleep_ms(20);
}

static uint8_t pal_rgb[16][3];
static uint16_t pal565[16];
static uint16_t line_buf[SCR_W];

void plat_lcd_row(int y, const uint8_t *row4) {
    uint16_t *p = line_buf;
    for (int i = 0; i < SCR_W / 2; i++) { *p++ = pal565[row4[i] >> 4]; *p++ = pal565[row4[i] & 15]; }
    lcd_window(0, y, SCR_W, 1);
    lcd_blit(line_buf, SCR_W);
}

void plat_lcd_done(void) { gpio_put(LCD_CS, 1); }

/* ---------------- keyboard & battery (I2C south bridge) ---------------- */
#define KBD_I2C   i2c1
#define KBD_SDA   6
#define KBD_SCL   7
#define KBD_ADDR  0x1F
#define KBD_HZ    10000
#define REG_FIFO  0x09
#define REG_BAT   0x0B

static int bat_pct = -1;
static int kq[32], kq_h, kq_t;
static uint8_t pending_reg;        /* register asked for, 0 = idle */
static uint32_t pending_at, next_poll, next_bat;
static int ctrl_held;

static void kbd_init(void) {
    i2c_init(KBD_I2C, KBD_HZ);
    gpio_set_function(KBD_SDA, GPIO_FUNC_I2C);
    gpio_set_function(KBD_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(KBD_SDA);
    gpio_pull_up(KBD_SCL);
}

/* split each transaction in two so the game never stalls waiting */
static uint8_t held_key;
static uint32_t held_next;

static void kbd_service(void) {
    uint32_t now = plat_ms();
    if (!pending_reg) {
        if ((int32_t)(now - next_poll) < 0) return;
        uint8_t reg = REG_FIFO;
        if ((int32_t)(now - next_bat) >= 0) { reg = REG_BAT; next_bat = now + 30000; }
        if (i2c_write_timeout_us(KBD_I2C, KBD_ADDR, &reg, 1, false, 20000) != 1) { next_poll = now + 100; return; }
        pending_reg = reg; pending_at = now;
        return;
    }
    if (now - pending_at < 6) return;
    uint8_t b[2] = { 0, 0 };
    int r = i2c_read_timeout_us(KBD_I2C, KBD_ADDR, b, 2, false, 20000);
    uint8_t reg = pending_reg;
    pending_reg = 0;
    next_poll = now + 4;
    if (r != 2) { next_poll = now + 100; return; }
    if (reg == REG_BAT) { bat_pct = b[1] & 0x7F; return; }
    uint8_t state = b[0], key = b[1];
    if (!state && !key) { next_poll = now + 15; return; }   /* FIFO empty */
    if (key == 0xA5) { ctrl_held = state != 3; return; }    /* Ctrl */
    int arrow = key >= 0xB4 && key <= 0xB7;
    if (arrow && state == 3 && key == held_key) held_key = 0;   /* released */
    if (state == 2) return;                    /* we make our own repeats below */
    if (state == 1) {                          /* pressed */
        if (arrow) { held_key = key; held_next = now + 350; } else held_key = 0;
        int k = key;
        if (k == 0x0D) k = K_ENTER;
        if (ctrl_held && k >= 'a' && k <= 'z') k = k - 'a' + 1;
        int nt = (kq_t + 1) & 31;
        if (nt != kq_h) { kq[kq_t] = k; kq_t = nt; }
    }
}

int plat_key(void) {
    kbd_service();
    /* arrow keys repeat while held, at the speed chosen in the settings */
    if (held_key && KEY_REPEAT_MS > 0 && (int32_t)(plat_ms() - held_next) >= 0) {
        held_next = plat_ms() + KEY_REPEAT_MS;
        int nt = (kq_t + 1) & 31;
        if (kq_h == kq_t) {   /* only when the game has caught up */ kq[kq_t] = held_key; kq_t = nt; }
    }
    if (kq_h == kq_t) return -1;
    int k = kq[kq_h]; kq_h = (kq_h + 1) & 31;
    return k;
}

int plat_battery(void) { return bat_pct; }
uint32_t plat_ms(void) { return to_ms_since_boot(get_absolute_time()); }
void plat_idle(void) { sleep_ms(4); }

/* ---------------- SD card (FatFs), files in /PicoHarbor ---------------- */
static FATFS fs;
static int fs_mounted;
static uint32_t fs_retry_at;
static char fs_desc[64];
static FIL files[2];
static uint8_t file_used[2];

void plat_fs_rescan(void) {
    if (fs_mounted) f_unmount("");
    fs_mounted = 0;
    sd_deinit();
    fs_retry_at = 0;
}

int plat_fs_ready(void) {
    if (fs_mounted) return 1;
    uint32_t now = plat_ms();
    if (fs_retry_at && (int32_t)(now - fs_retry_at) < 0) return 0;   /* don't stall every frame */
    fs_retry_at = now + 3000;
    if (f_mount(&fs, "", 1) != FR_OK) { sd_deinit(); return 0; }
    FRESULT r = f_mkdir("PicoHarbor");
    if (r != FR_OK && r != FR_EXIST) { f_unmount(""); sd_deinit(); return 0; }
    f_mkdir("PicoHarbor/Challenges");                 /* custom scenarios and challenges */
    fs_mounted = 1;
    DWORD freec; FATFS *pfs;
    float tot = sd_sectors() / 2097152.0f;           /* GB */
    if (f_getfree("", &freec, &pfs) == FR_OK) {
        float fr = (float)freec * pfs->csize / 2097152.0f;
        snprintf(fs_desc, sizeof fs_desc, "SD card ready: %.1f GB, %.1f GB free", tot, fr);
    } else snprintf(fs_desc, sizeof fs_desc, "SD card ready: %.1f GB", tot);
    return 1;
}

int plat_fs_info(char *buf, int len) {
    if (!plat_fs_ready()) { snprintf(buf, len, "No SD card found"); return 0; }
    snprintf(buf, len, "%s", fs_desc);
    return 1;
}

void *plat_fopen(const char *name, int write) {
    if (!plat_fs_ready()) return NULL;
    int i = !file_used[0] ? 0 : !file_used[1] ? 1 : -1;
    if (i < 0) return NULL;
    char path[96]; snprintf(path, sizeof path, "PicoHarbor/%s", name);
    FRESULT r = f_open(&files[i], path, write == 2 ? (FA_WRITE | FA_OPEN_APPEND) : write ? (FA_WRITE | FA_CREATE_ALWAYS) : FA_READ);
    if (r != FR_OK) {
        if (r == FR_NOT_READY || r == FR_DISK_ERR) plat_fs_rescan();
        return NULL;
    }
    file_used[i] = 1;
    return &files[i];
}

int plat_fwrite(void *f, const void *data, int len) {
    UINT bw = 0;
    if (f_write((FIL *)f, data, (UINT)len, &bw) != FR_OK) return -1;
    return (int)bw;
}

int plat_fread(void *f, void *data, int len) {
    UINT br = 0;
    if (f_read((FIL *)f, data, (UINT)len, &br) != FR_OK) return -1;
    return (int)br;
}

int plat_fclose(void *f) {
    FRESULT r = f_close((FIL *)f);
    for (int i = 0; i < 2; i++) if ((FIL *)f == &files[i]) file_used[i] = 0;
    if (r != FR_OK) plat_fs_rescan();
    return r == FR_OK;
}

int plat_fremove(const char *name) {
    if (!plat_fs_ready()) return 0;
    char path[96]; snprintf(path, sizeof path, "PicoHarbor/%s", name);
    return f_unlink(path) == FR_OK;
}

int plat_dir(const char *sub, int (*cb)(const char *name, void *ctx), void *ctx) {
    if (!plat_fs_ready()) return 0;
    char path[64]; snprintf(path, sizeof path, "PicoHarbor/%s", sub);
    DIR d; FILINFO fi;
    if (f_opendir(&d, path) != FR_OK) return 0;
    int n = 0;
    while (f_readdir(&d, &fi) == FR_OK && fi.fname[0]) {
        if (fi.fattrib & (AM_DIR | AM_HID | AM_SYS)) continue;
        n++;
        if (cb && !cb(fi.fname, ctx)) break;
    }
    f_closedir(&d);
    return n;
}

/* ---------------- sound: PWM on GP26 (left) and GP27 (right) ---------------- */
#define SND_L 26
#define SND_R 27
static struct { uint16_t hz, ms; uint8_t vol; } notes[8];
static volatile int note_h, note_t, note_busy;
static int snd_ready;

static void tone_off(void) {
    pwm_set_enabled(pwm_gpio_to_slice_num(SND_L), false);
    pwm_set_enabled(pwm_gpio_to_slice_num(SND_R), false);
}

static void tone_on(int hz, int vol) {
    if (!snd_ready) {
        gpio_set_function(SND_L, GPIO_FUNC_PWM);
        gpio_set_function(SND_R, GPIO_FUNC_PWM);
        snd_ready = 1;
    }
    uint32_t clk = clock_get_hz(clk_sys);
    uint32_t div_q4 = (uint32_t)(((uint64_t)clk * 16) / ((uint64_t)hz * 65536u)) + 1;
    if (div_q4 < 16) div_q4 = 16;
    if (div_q4 > 255 * 16 + 15) div_q4 = 255 * 16 + 15;
    uint32_t top = (uint32_t)(((uint64_t)clk * 16) / ((uint64_t)hz * div_q4));
    if (top < 2) top = 2;
    if (top > 65535) top = 65535;
    uint32_t level = top / 2 * (uint32_t)vol / 10u;
    if (level < 1) level = 1;
    uint sl = pwm_gpio_to_slice_num(SND_L), sr = pwm_gpio_to_slice_num(SND_R);
    pwm_set_clkdiv_int_frac(sl, (uint8_t)(div_q4 >> 4), div_q4 & 15);
    pwm_set_clkdiv_int_frac(sr, (uint8_t)(div_q4 >> 4), div_q4 & 15);
    pwm_set_wrap(sl, (uint16_t)top);
    pwm_set_wrap(sr, (uint16_t)top);
    pwm_set_gpio_level(SND_L, (uint16_t)level);
    pwm_set_gpio_level(SND_R, (uint16_t)level);
    pwm_set_enabled(sl, true);
    pwm_set_enabled(sr, true);
}

static int64_t next_note(alarm_id_t id, void *u) {
    (void)id; (void)u;
    if (note_h == note_t) { tone_off(); note_busy = 0; return 0; }
    int i = note_h;
    note_h = (note_h + 1) & 7;
    if (notes[i].hz) tone_on(notes[i].hz, notes[i].vol); else tone_off();
    return (int64_t)notes[i].ms * 1000;      /* fire again when this note ends */
}

void plat_tone(int hz, int ms, int vol) {
    uint32_t irq = save_and_disable_interrupts();
    int nt = (note_t + 1) & 7;
    if (nt != note_h) {
        notes[note_t].hz = (uint16_t)(hz < 0 ? 0 : hz > 20000 ? 20000 : hz);
        notes[note_t].ms = (uint16_t)(ms < 1 ? 1 : ms);
        notes[note_t].vol = (uint8_t)(vol < 1 ? 1 : vol > 10 ? 10 : vol);
        note_t = nt;
    }
    int start = !note_busy;
    if (start) note_busy = 1;
    restore_interrupts(irq);
    if (start) add_alarm_in_us(10, next_note, NULL, true);
}

void plat_palette_changed(void) {
    for (int i = 0; i < 16; i++) {
        pal_rgb[i][0] = PALETTE[i] >> 16; pal_rgb[i][1] = PALETTE[i] >> 8; pal_rgb[i][2] = PALETTE[i];
        pal565[i] = (uint16_t)(((pal_rgb[i][0] & 0xF8) << 8) | ((pal_rgb[i][1] & 0xFC) << 3) | (pal_rgb[i][2] >> 3));
    }
}

/* ---------------- main ---------------- */
/* ---------------- keyboard backlight heartbeat (Pico 2 W has no GPIO LED) ---------------- */
static void kbd_light(uint8_t v) {
    uint8_t m[2] = { 0x0A | 0x80, v };
    i2c_write_timeout_us(KBD_I2C, KBD_ADDR, m, 2, false, 20000);
    busy_wait_us_32(2000);
    uint8_t r[2];
    i2c_read_timeout_us(KBD_I2C, KBD_ADDR, r, 2, false, 20000);
}

/* ---------------- step-by-step check (also run before the game) ---------------- */
static int drow = 1;
static volatile const char *boot_stage = "start";
#define BUILD_TAG "v" PICOHARBOR_VERSION
static const char *as_file, *as_func, *as_expr; static int as_line;
extern char end, __StackLimit;
static int heap_used(void) { extern void *_sbrk(int); return (int)((char *)_sbrk(0) - &end); }
static int heap_size(void) { return (int)(&__StackLimit - &end); }
static void step(const char *t) {
    boot_stage = t;
    gfx_text(1, drow++, t, C_FG, C_BG);
    gfx_flush(0);
}
static void wait_busy(int ms) { busy_wait_us_32((uint32_t)ms * 1000u); }

static void hw_check(int full) {
    lcd_init();
    gfx_clear(C_DN); gfx_flush(1);
    wait_busy(300);
    gfx_clear(C_UP); gfx_flush(1);
    wait_busy(300);
    gfx_clear(C_BG); gfx_flush(1);
    step(full ? "PicoHarbor hardware check (" BUILD_TAG ")" : "PicoHarbor starting (" BUILD_TAG ")");
    step("1 screen redraw OK");
    step("2 busy-wait...");
    wait_busy(300);
    step("3 sleep_ms...");
    sleep_ms(300);
    step("4 keyboard I2C init...");
    kbd_init();
    kbd_light(255);
    step("5 reading keyboard...");
    for (int i = 0; i < 100; i++) { plat_key(); busy_wait_us_32(1000); }
    step("6 printf with decimals...");
    gfx_textf(3, drow++, C_FG, C_BG, "%.2f %.4f", 3.14159, 0.5f);
    step("6b heap...");
    {   /* number formatting borrows from the heap: make sure it can */
        void *p = malloc(4096);
        gfx_textf(3, drow++, p ? C_FG : C_DN, C_BG, "%d of %d bytes used, 4 KB test %s", heap_used(), heap_size(), p ? "OK" : "FAILED");
        free(p);
    }
    step("7 flash read...");
    int32_t d; double e; uint32_t sd;
    gfx_textf(3, drow++, C_FG, C_BG, "autosave %s", slot_info(0, &d, &e, &sd) ? "found" : "empty");
    if (full) {
        step("8 building a test world...");
        NewGameOpts o = { 1, 50e6, 24, 40, 2, 3 };
        world_new(&o);
        step("9 simulating 7 hours...");
        for (int i = 0; i < 7; i++) sim_tick();
    }
    step("checks OK");
}

/* If anything crashes, paint a report instead of leaving a dead screen. */
void __attribute__((used)) fault_report(uint32_t *sp, uint32_t kind) {
    gfx_clear(C_DNBG);
    gfx_textf(1, 1, C_FG, -1, "PicoHarbor CRASHED (%s)  %s", as_expr ? "assert" : "hard fault", BUILD_TAG);
    gfx_textf(1, 3, C_HI, -1, "stage: %s", (const char *)boot_stage);
    if (sp) {
        gfx_textf(1, 4, C_FG, -1, "pc %08lx  lr %08lx", (unsigned long)sp[6], (unsigned long)sp[5]);
        gfx_textf(1, 5, C_FG, -1, "sp %08lx", (unsigned long)(uintptr_t)sp);
    }
    if (as_expr) {
        const char *f = as_file ? strrchr(as_file, '/') : NULL;
        gfx_textf(1, 4, C_FG, -1, "%.50s", as_expr);
        gfx_textf(1, 5, C_FG, -1, "%.30s:%d", f ? f + 1 : as_file ? as_file : "?", as_line);
        gfx_textf(1, 6, C_FG, -1, "in %.45s", as_func ? as_func : "?");
    }
    gfx_textf(1, 8, C_FG, -1, "heap: %d of %d bytes used", heap_used(), heap_size());
    gfx_text(1, 10, "Please send a photo of this screen.", C_DIM, -1);
    gpio_put(LCD_CS, 1);
    gfx_flush(1);
    for (;;) tight_loop_contents();
}

/* a failed assert (newlib's number code asserts when the heap runs out):
 * report what failed instead of a bare hard fault */
void __assert_func(const char *file, int line, const char *func, const char *expr) {
    as_file = file; as_line = line; as_func = func; as_expr = expr ? expr : "?";
    fault_report(NULL, 1);
    for (;;) tight_loop_contents();
}

void __attribute__((naked)) isr_hardfault(void) {
    __asm volatile(
        "movs r1, #0\n"
        "mov r0, lr\n"
        "movs r2, #4\n"
        "tst r0, r2\n"
        "beq 1f\n"
        "mrs r0, psp\n"
        "b fault_report\n"
        "1: mrs r0, msp\n"
        "b fault_report\n");
}

/* ---------------- CPU speed ----------------
 * Faster clocks need more core voltage, and the flash chip (XIP) needs a bigger
 * divider so it stays at or under 100 MHz. Order matters: going up, raise the
 * voltage and the flash divider first; going down, lower them afterwards.
 * clk_peri follows clk_sys, so the SPI and I2C rates are set again after. */
static int cpu_now = 150;

static enum vreg_voltage volts_for(int mhz) {
    return mhz <= 150 ? VREG_VOLTAGE_1_10 : mhz <= 200 ? VREG_VOLTAGE_1_15 : mhz <= 250 ? VREG_VOLTAGE_1_20
         : mhz <= 276 ? VREG_VOLTAGE_1_25 : VREG_VOLTAGE_1_30;
}

static void __no_inline_not_in_flash_func(flash_div)(int div) {
    uint32_t t = qmi_hw->m[0].timing;
    qmi_hw->m[0].timing = (t & ~QMI_M0_TIMING_CLKDIV_BITS) | ((uint32_t)div << QMI_M0_TIMING_CLKDIV_LSB);
    (void)*(volatile uint32_t *)XIP_NOCACHE_NOALLOC_BASE;      /* a dummy access so the new divider is in effect */
    __asm volatile("dsb; isb" ::: "memory");
}

int plat_cpu_mhz(void) { return cpu_now; }

int plat_set_cpu_mhz(int mhz) {
    if (mhz < 100) mhz = 100;
    if (mhz > 300) mhz = 300;
    if (mhz == cpu_now) return cpu_now;
    uint vco, p1, p2;
    if (!check_sys_clock_khz((uint32_t)mhz * 1000, &vco, &p1, &p2)) return cpu_now;
    int div = (mhz + 99) / 100; if (div < 2) div = 2;
    if (mhz > cpu_now) {
        vreg_set_voltage(volts_for(mhz));
        busy_wait_us_32(1000);
        flash_div(div);
    }
    uint32_t irq = save_and_disable_interrupts();
    set_sys_clock_pll(vco, p1, p2);
    restore_interrupts(irq);
    if (mhz < cpu_now) {
        flash_div(div);
        vreg_set_voltage(volts_for(mhz));
    }
    cpu_now = mhz;
    spi_set_baudrate(LCD_SPI, lcd_hz());
    sd_reclock();
    i2c_set_baudrate(KBD_I2C, KBD_HZ);
    return cpu_now;
}

int main(void) {
    plat_palette_changed();
#ifdef PICOHARBOR_DIAG
    hw_check(1);
    { char info[64]; plat_fs_info(info, sizeof info); step(info); }
    plat_tone(880, 120, 5); plat_tone(1320, 120, 5);
    step("Beep played. Press keys:");
    int n = 0;
    for (;;) {
        int k = plat_key();
        if (k >= 0) {
            gfx_rows(22, 3, C_BG);
            gfx_textf(1, 22, C_UP, -1, "key 0x%02X %c   count %d", k, k >= 32 && k < 127 ? k : ' ', ++n);
            gfx_textf(1, 23, C_DIM, -1, "battery %d%%", plat_battery());
            gfx_flush(0);
        }
        busy_wait_us_32(2000);
    }
#else
    hw_check(0);
    step("SD card...");
    { char info[64]; plat_fs_info(info, sizeof info); step(info); }
    step("ui init...");
    ui_init();
    boot_stage = "running";
    gfx_invalidate();
    for (;;) ui_frame();
#endif
}
