/* What the game needs from the hardware (PicoCalc or desktop harness). */
#pragma once
#include <stdint.h>

/* key codes follow the PicoCalc keyboard firmware */
#define K_BS     0x08
#define K_TAB    0x09
#define K_ENTER  0x0A
#define K_ESC    0xB1
#define K_LEFT   0xB4
#define K_UP     0xB5
#define K_DOWN   0xB6
#define K_RIGHT  0xB7
#define K_DEL    0xD4
#define K_HOME   0xD2
#define K_END    0xD5
#define K_PGUP   0xD6
#define K_PGDN   0xD7
#define K_F1     0x81
#define K_F2     0x82
#define K_F3     0x83
#define K_F4     0x84
#define K_F5     0x85
#define K_F6     0x86
#define K_F7     0x87
#define K_F8     0x88
#define K_F9     0x89
#define K_F10    0x90

uint32_t plat_ms(void);
int      plat_key(void);                      /* -1 when no key waiting */
void     plat_lcd_row(int y, const uint8_t *row4);  /* 320 px, 4 bpp, high nibble first */
void     plat_lcd_done(void);
int      plat_battery(void);                  /* percent, -1 unknown */
void     plat_idle(void);                     /* nap a little when nothing to do */

/* SD card. Every name is a plain file name inside the PicoHarbor folder at
 * the root of the card ("save1.txt", "settings.config"). */
int      plat_fs_ready(void);                 /* mounts on demand; 1 = card usable */
void     plat_fs_rescan(void);                /* forget the mount, try again next call */
int      plat_fs_info(char *buf, int len);    /* one-line description of the card */
void    *plat_fopen(const char *name, int write);   /* NULL on failure */
int      plat_fwrite(void *f, const void *data, int len);   /* bytes written */
int      plat_fread(void *f, void *data, int len);          /* bytes read, 0 at end */
int      plat_fclose(void *f);                /* 1 = ok (data reached the card) */
int      plat_fremove(const char *name);
/* list the files in a folder inside PicoHarbor ("Challenges"): cb returns 0 to stop; returns files seen */
int      plat_dir(const char *sub, int (*cb)(const char *name, void *ctx), void *ctx);

/* sound: queue a note (0 Hz = rest); returns at once */
void     plat_tone(int hz, int ms, int volume);

/* CPU clock. Returns the speed now running (unchanged if mhz can't be set). */
int      plat_set_cpu_mhz(int mhz);
int      plat_cpu_mhz(void);

extern uint32_t PALETTE[16];                  /* 0xRRGGBB, set by the theme */
void     plat_palette_changed(void);
