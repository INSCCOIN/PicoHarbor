/* Settings: defaults, the settings.config file, and applying a theme.
 * Adapted from PicoMarket (src/settings.c): the theme table, accents,
 * colour-blind pair, currencies and the key=value file format are reused. */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "settings.h"
#include "game.h"
#include "gfx.h"
#include "platform.h"

#define CONFIG_FILE "settings.config"

Settings CFG;
const int AUTOSAVE_DAYS[NUM_AUTOSAVE] = { 0, 5, 10, 20, 50 };
const char *CUR = "$";

/* ---------- themes: 16 colours in the order of the C_* names ----------
 * Each theme brings its own up/down pair (and their tile backgrounds), tuned to
 * sit well on its background; "Red up / green down" swaps them, and the
 * colour-blind pair (blue/orange) is shared. */
/*                        BG        FG        DIM       DARK      UP        DN        UPBG      DNBG
                          HI        CYAN      BAR       MAG       ORANGE    SEL       LIGHT     PANEL */
static const uint32_t THEMES[NUM_THEMES][16] = {
    /* midnight: deep navy, gold accent */
    { 0x0A0E14, 0xE6EAF0, 0x8892A0, 0x2E3744, 0x34D399, 0xF87171, 0x0F3B2C, 0x47181C,
      0xFBBF24, 0x38BDF8, 0x111C30, 0xC084FC, 0xFB923C, 0x1E3A5F, 0xB8C2CF, 0x131A24 },
    /* amber terminal */
    { 0x0C0700, 0xFFB000, 0xA86F00, 0x3D2800, 0xB5E35D, 0xFF4D2E, 0x2A3300, 0x441400,
      0xFFE6A8, 0xFFC857, 0x261800, 0xFF9B54, 0xFF7A00, 0x4A3000, 0xFFD37F, 0x170E00 },
    /* phosphor: green CRT */
    { 0x020B05, 0x6CFF8E, 0x2F9E52, 0x0F3A1C, 0xB6FF6C, 0xFF6A4D, 0x163D10, 0x3F160E,
      0xE2FFD9, 0x5CFFD2, 0x06260F, 0xA8FF60, 0xE8FF50, 0x124A24, 0xA9FFBE, 0x061409 },
    /* daylight */
    { 0xF5F7FA, 0x111827, 0x5B6472, 0xC9D0DA, 0x0F8A4B, 0xD32F2F, 0xCDEFD9, 0xF8D3D3,
      0x9A5B00, 0x0B6EA8, 0xD9E4F2, 0x8B2FC0, 0xC2410C, 0xC7DBF5, 0x334155, 0xE6EBF2 },
    /* high contrast */
    { 0x000000, 0xFFFFFF, 0xC8C8C8, 0x5A5A5A, 0x00FF66, 0xFF3333, 0x004D1F, 0x5C0000,
      0xFFFF00, 0x00FFFF, 0x0000B0, 0xFF40FF, 0xFF9000, 0x0050D0, 0xFFFFFF, 0x1A1A1A },
    /* ocean */
    { 0x041621, 0xDDF3F7, 0x7FA6B2, 0x1C3D4B, 0x3EE6B0, 0xFF7A7A, 0x0B3F3A, 0x452025,
      0x7FF0E6, 0x4FC3F7, 0x0B2C42, 0xA5B4FF, 0xFFB26B, 0x135070, 0xB5DCE6, 0x0A202E },
    /* synthwave */
    { 0x12041E, 0xF7E8FF, 0xA98BC4, 0x3D1F5A, 0x2DF5C4, 0xFF3D7F, 0x0E3D45, 0x4D0F33,
      0xFF71CE, 0x01CDFE, 0x2A0A45, 0xB967FF, 0xFFB86B, 0x52207F, 0xE3C8FF, 0x1D0930 },
    /* paper (light) */
    { 0xF3EAD3, 0x2B2118, 0x7A6A55, 0xD6C7A3, 0x2E7D32, 0xB3261E, 0xD5E3C0, 0xEBC7B8,
      0x8A3B12, 0x1D5D7A, 0xE2D2AC, 0x7B2D6B, 0xB35A00, 0xE5CF96, 0x3D3022, 0xEADFC2 },
    /* graphite (mono) */
    { 0x111111, 0xE6E6E6, 0x8F8F8F, 0x3A3A3A, 0x8FD19E, 0xE38B8B, 0x23352A, 0x3D2626,
      0xFFFFFF, 0xBDBDBD, 0x262626, 0xA6A6A6, 0xD4D4D4, 0x474747, 0xC8C8C8, 0x1B1B1B },
    /* solarized */
    { 0x002B36, 0xEEE8D5, 0x839496, 0x2A4A54, 0x9DB800, 0xE8453F, 0x173D2A, 0x46222A,
      0xB58900, 0x2AA198, 0x073642, 0xD33682, 0xCB4B16, 0x0E4E5E, 0xC8C2AE, 0x04323E },
    /* retro blue */
    { 0x0000AA, 0xFFFFFF, 0xAAAAFF, 0x3434C8, 0x55FF55, 0xFF5555, 0x006040, 0x701040,
      0xFFFF55, 0x55FFFF, 0x000070, 0xFF55FF, 0xFFAA00, 0x0050D0, 0xE0E0FF, 0x00008A },
    /* forest */
    { 0x0C1A11, 0xE5F0E0, 0x8DA891, 0x274230, 0x7BD88F, 0xF07A6A, 0x1A4027, 0x45211C,
      0xE9C46A, 0x8FD6B4, 0x143021, 0xC4A1E0, 0xF4A261, 0x2A5A38, 0xC6DCC6, 0x12241A },
};
static const char *THEME_NAMES[NUM_THEMES] = { "Midnight", "Amber terminal", "Phosphor", "Daylight", "High contrast",
    "Ocean", "Synthwave", "Paper", "Graphite", "Solarized", "Retro blue", "Forest" };
static const char *THEME_KEYS[NUM_THEMES] = { "dark", "amber", "green", "light", "contrast",
    "ocean", "synthwave", "paper", "mono", "solar", "terminal", "forest" };
static int theme_light(int t) { return t == TH_LIGHT || t == TH_PAPER; }

/* accent = the highlight colour (titles, tickers, selected tab) */
static const uint32_t ACCENT_DARK[NUM_ACCENTS]  = { 0, 0xFFD166, 0x5BC8F5, 0xD07CFF, 0xFF9F43, 0x3DDC84, 0xFF6F91, 0xFFFFFF, 0xFF5C5C };
static const uint32_t ACCENT_LIGHT[NUM_ACCENTS] = { 0, 0x8A6A00, 0x0A6FA8, 0x8A2BB8, 0xB85000, 0x0A7A36, 0xB0244F, 0x000000, 0xB01818 };
static const char *ACCENT_NAMES[NUM_ACCENTS] = { "From theme", "Gold", "Sky", "Violet", "Orange", "Green", "Pink", "White/black", "Red" };
static const char *ACCENT_KEYS[NUM_ACCENTS] = { "theme", "gold", "sky", "violet", "orange", "green", "pink", "mono", "red" };
const char *accent_name(int a) { return ACCENT_NAMES[a]; }

const double START_CASH[NUM_START_CASH] = { 5e6, 10e6, 25e6, 50e6, 100e6, 250e6, 0 };

const int CPU_MHZ[NUM_CPU] = { 125, 150, 200, 250, 276, 300 };

double start_cash_value(int i) {
    if (i == CASH_CUSTOM) return CFG.custom_cash;
    return START_CASH[i < 0 || i >= NUM_START_CASH ? 3 : i];
}

int KEY_REPEAT_MS = 90;
static const int REPEAT_MS[4] = { 0, 160, 90, 45 };

/* the colour-blind pair: up, down, up background, down background */
static const uint32_t BLUE_ORANGE[2][4] = {
    { 0x4DA6FF, 0xFF9F1C, 0x102A4A, 0x4A2A08 },   /* dark themes */
    { 0x1F6FD0, 0xC25E00, 0xCFE2F8, 0xF8DEC4 },   /* light themes */
};
static void set_updown(int mode) {
    const uint32_t *t = THEMES[CFG.theme];
    uint32_t u[4] = { t[C_UP], t[C_DN], t[C_UPBG], t[C_DNBG] };
    if (mode == 2) memcpy(u, BLUE_ORANGE[theme_light(CFG.theme)], sizeof u);
    if (mode == 1) { uint32_t x = u[0]; u[0] = u[1]; u[1] = x; x = u[2]; u[2] = u[3]; u[3] = x; }
    PALETTE[C_UP] = u[0]; PALETTE[C_DN] = u[1]; PALETTE[C_UPBG] = u[2]; PALETTE[C_DNBG] = u[3];
}
static const char *UPDOWN_NAMES[NUM_UPDOWN] = { "Green up / red down", "Red up / green down", "Blue up / orange down" };
static const char *UPDOWN_KEYS[NUM_UPDOWN] = { "green-red", "red-green", "blue-orange" };

/* ---------- currencies (symbol only; amounts are not converted) ---------- */
static const char *CUR_SYM[NUM_CURRENCIES]  = { "$", "\x80", "\x81", "\x82", "\x83", "\x84", "\x85", "P$" };
static const char *CUR_NAME[NUM_CURRENCIES] = { "Dollar $", "Euro \x80", "Pound \x81", "Yen \x82",
                                                "Rupee \x83", "Bitcoin \x84", "Won \x85", "PicoDollar P$" };
static const char *CUR_KEY[NUM_CURRENCIES]  = { "usd", "eur", "gbp", "jpy", "inr", "btc", "krw", "pico" };

const char *theme_name(int t) { return THEME_NAMES[t]; }
const char *updown_name(int u) { return UPDOWN_NAMES[u]; }
const char *currency_name(int c) { return CUR_NAME[c]; }
const char *currency_symbol(int c) { return CUR_SYM[c]; }

void settings_defaults(void) {
    memset(&CFG, 0, sizeof CFG);
    CFG.autosave = 2;            /* every 10 days */
    CFG.save_on_menu = 1;
    CFG.confirm_overwrite = 1;
    CFG.quick_slot = 1;
    CFG.sound = 1; CFG.volume = 5;
    CFG.s_trade = CFG.s_alert = CFG.s_fill = CFG.s_bankrupt = 1;
    CFG.speed = 4;               /* x2 */
    CFG.autopause = 1;
    CFG.key_repeat = 2;
    CFG.cpu_speed = 1;           /* 150 MHz */
    CFG.hdr_date = CFG.hdr_speed = CFG.hdr_equity = CFG.hdr_return = 1;
    CFG.f_options = CFG.f_short = CFG.f_news = CFG.f_leaders = 1;
    CFG.start_cash = 3; CFG.custom_cash = 50000000;
    CFG.ports = 14; CFG.operators = 20;
}

static int clampv(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void settings_apply(void) {
    CFG.autosave = clampv(CFG.autosave, 0, NUM_AUTOSAVE - 1);
    CFG.quick_slot = clampv(CFG.quick_slot, 1, 8);
    CFG.currency = clampv(CFG.currency, 0, NUM_CURRENCIES - 1);
    CFG.theme = clampv(CFG.theme, 0, NUM_THEMES - 1);
    CFG.accent = clampv(CFG.accent, 0, NUM_ACCENTS - 1);
    CFG.updown = clampv(CFG.updown, 0, NUM_UPDOWN - 1);
    CFG.font = clampv(CFG.font, 0, 3);
    CFG.chart_pal = clampv(CFG.chart_pal, 0, 2);
    CFG.date_fmt = clampv(CFG.date_fmt, 0, 1);
    CFG.volume = clampv(CFG.volume, 1, 10);
    CFG.speed = clampv(CFG.speed, 0, 15);
    CFG.key_repeat = clampv(CFG.key_repeat, 0, 3);
    CFG.cpu_speed = clampv(CFG.cpu_speed, 0, NUM_CPU - 1);
    CFG.reinvest = clampv(CFG.reinvest, 0, 2);
    CFG.start_cash = clampv(CFG.start_cash, 0, NUM_START_CASH - 1);
    CFG.custom_cash = clampv(CFG.custom_cash, CUSTOM_CASH_MIN, CUSTOM_CASH_MAX);
    CFG.ports = clampv(CFG.ports, 8, 24);
    CFG.operators = clampv(CFG.operators, 12, 40);
    CFG.harbor = clampv(CFG.harbor, 0, 6);
    CFG.fleet = clampv(CFG.fleet, 0, 6);
    KEY_REPEAT_MS = REPEAT_MS[CFG.key_repeat];
    memcpy(PALETTE, THEMES[CFG.theme], sizeof PALETTE);
    int light = theme_light(CFG.theme);
    if (CFG.accent) PALETTE[C_HI] = (light ? ACCENT_LIGHT : ACCENT_DARK)[CFG.accent];
    set_updown(CFG.updown);
    CUR = CUR_SYM[CFG.currency];
    gfx_bold = CFG.bold;
    gfx_set_font(CFG.font);
    plat_palette_changed();
    gfx_invalidate();
}

void chart_colours(int on) {
    set_updown(on ? 2 : CFG.updown);
    plat_palette_changed();
    gfx_invalidate();
}

/* ---------- the table: settings screen and settings.config ---------- */
static const char *const ONOFF[] = { "off", "on" };
static const char *const TABPOS[] = { "top", "bottom" };
static const char *const PANELS[] = { "plain", "boxed" };
static const char *const DATEK[] = { "month", "day" };
static const char *const REPK[] = { "off", "slow", "normal", "fast" };
static const char *const CASHK[] = { "5m", "10m", "25m", "50m", "100m", "250m", "custom" };
static const char *const CPUK[] = { "125", "150", "200", "250", "276", "300" };
static const char *const FONTK[] = { "spleen", "tamzen", "gohu", "crisp" };
static const char *const CHARTK[] = { "standard", "hollow", "colourblind" };
static const char *const REINK[] = { "off", "index", "deleverage" };
static const char *const AUTOK[] = { "off", "5", "10", "20", "50" };
static const char *const SPEEDK[] = { "x0.25", "x0.5", "x1", "x1.5", "x2", "x3", "x4", "x6", "x8", "x12", "x16", "x20", "x30", "x50", "x100", "max" };

typedef struct { const char *key, *note, *label; int *v; const char *const *names; int n, lo, hi, section; } Key;
#define E(k, lab, note, f, names, sec) { k, note, lab, &CFG.f, names, (int)(sizeof names / sizeof names[0]), 0, (int)(sizeof names / sizeof names[0]) - 1, sec }
#define B(k, lab, note, f, sec) { k, note, lab, &CFG.f, ONOFF, 2, 0, 1, sec }
#define N(k, lab, note, f, lo, hi, sec) { k, note, lab, &CFG.f, NULL, 0, lo, hi, sec }
static const Key KEYS[] = {
    E("theme", "Theme", "theme: dark amber green light contrast ocean synthwave paper mono solar terminal forest", theme, THEME_KEYS, 0),
    E("accent", "Accent colour", "accent: theme gold sky violet orange green pink mono red", accent, ACCENT_KEYS, 0),
    E("font", "Font", "font: spleen tamzen gohu crisp", font, FONTK, 0),
    B("bold_text", "Bold text", 0, bold, 0),
    E("chart_colours", "Chart colours", "chart_colours: standard, hollow (hollow up candles) or colourblind (blue/orange)", chart_pal, CHARTK, 0),
    E("updown", "Up / down colours", "updown: green-red red-green blue-orange", updown, UPDOWN_KEYS, 0),
    E("tab_bar", "Tab bar", "tab_bar: top or bottom", tabs_bottom, TABPOS, 0),
    E("panels", "Panels", "panels: plain or boxed", boxed, PANELS, 0),
    E("currency", "Currency symbol", "currency: usd eur gbp jpy inr btc krw pico (symbol only)", currency, CUR_KEY, 0),
    E("date", "Date", "date: month (Y1 Mar03) or day (D45)", date_fmt, DATEK, 0),
    B("header_date", "Header: date", "header bar items", hdr_date, 0),
    B("header_speed", "Header: speed", 0, hdr_speed, 0),
    B("header_cash", "Header: cash", 0, hdr_cash, 0),
    B("header_equity", "Header: net worth", 0, hdr_equity, 0),
    B("header_day_pl", "Header: day P&L", 0, hdr_daypl, 0),
    B("header_return", "Header: return", 0, hdr_return, 0),
    B("sound", "Sound", "sound: master switch", sound, 1),
    N("volume", "Volume", "volume: 1-10", volume, 1, 10, 1),
    B("sound_trades", "Sound: trades", 0, s_trade, 1),
    B("sound_fills", "Sound: order fills", 0, s_fill, 1),
    B("sound_alerts", "Sound: alerts", 0, s_alert, 1),
    B("sound_news", "Sound: news", 0, s_news, 1),
    B("sound_bankrupt", "Sound: bankruptcies", 0, s_bankrupt, 1),
    B("tick_week", "Tick: week", "quiet ticks at the end of each week, month and year", s_week, 1),
    B("tick_month", "Tick: month", 0, s_month, 1),
    B("tick_year", "Tick: year", 0, s_year, 1),
    E("cpu_mhz", "CPU speed MHz", "cpu_mhz: 125 150 200 250 276 300 (150 is stock)", cpu_speed, CPUK, 2),
    B("cpu_dynamic", "CPU dynamic boost", "cpu_dynamic: 150 MHz when idle, cpu_mhz when the clock runs fast or saving", cpu_dynamic, 2),
    E("key_repeat", "Key repeat", "key_repeat: off slow normal fast (held arrow keys)", key_repeat, REPK, 2),
    E("start_speed", "Start speed", "start_speed: x0.25 .. max", speed, SPEEDK, 2),
    B("auto_pause", "Auto-pause on events", "auto_pause: stop the clock on margin calls, alerts, big events and goals", autopause, 2),
    B("pause_on_fill", "Pause on order fills", 0, autopause_fill, 2),
    E("autosave", "Autosave every N days", "autosave: off 5 10 20 50 (days)", autosave, AUTOK, 2),
    B("save_on_menu", "Save on menu", 0, save_on_menu, 2),
    B("confirm_overwrite", "Confirm overwrite", 0, confirm_overwrite, 2),
    N("quick_slot", "F5 quick-save slot", "quick_slot: 1-8", quick_slot, 1, 8, 2),
    B("options", "Options", "features (apply to the game in progress too)", f_options, 3),
    B("short_and_margin", "Shorting & margin", 0, f_short, 3),
    B("market_news", "Market news", 0, f_news, 3),
    B("league", "Operators league tab", 0, f_leaders, 3),
    E("reinvest", "Reinvest idle cash", "reinvest: off, index (idle cash buys HTVI), deleverage (HTVI pays down margin debt)", reinvest, REINK, 3),
    E("start_cash", "Start cash", "world defaults for new games", start_cash, CASHK, 4),
    N("custom_cash", "Custom cash", "custom_cash: used when start_cash=custom", custom_cash, CUSTOM_CASH_MIN, CUSTOM_CASH_MAX, 4),
    N("ports", "Ports", "ports: 8-24", ports, 8, 24, 4),
    N("operators", "AI operators", "operators: 12-40", operators, 12, 40, 4),
    N("harbor", "Starting berths", "harbor: berths you own at the start, 0-6", harbor, 0, 6, 4),
    N("fleet", "Starting ships", "fleet: ships you own at the start, 0-6", fleet, 0, 6, 4),
};
#define NKEYS (int)(sizeof KEYS / sizeof KEYS[0])

int settings_items(const SetItem **out) {
    static SetItem items[NKEYS];
    for (int i = 0; i < NKEYS; i++) {
        items[i].label = KEYS[i].label; items[i].v = KEYS[i].v; items[i].lo = KEYS[i].lo; items[i].hi = KEYS[i].hi;
        items[i].names = KEYS[i].names; items[i].section = KEYS[i].section;
    }
    *out = items;
    return NKEYS;
}

double ui_scratch[UI_SCRATCH / sizeof(double)];
#define cfg_buf ((char *)ui_scratch)

int settings_save(void) {
    if (!plat_fs_ready()) return 0;
    void *f = plat_fopen(CONFIG_FILE, 1);
    if (!f) return 0;
    char *b = cfg_buf;
    int n = snprintf(b, UI_SCRATCH, "# PicoHarbor settings. Edit here or in the game (main menu > Settings).\n");
    for (int i = 0; i < NKEYS && n < (int)UI_SCRATCH - 200; i++) {
        const Key *k = &KEYS[i];
        if (k->note) n += snprintf(b + n, UI_SCRATCH - n, "# %s\n", k->note);
        int v = *k->v;
        if (k->names) n += snprintf(b + n, UI_SCRATCH - n, "%s=%s\n", k->key, k->names[v < 0 || v >= k->n ? 0 : v]);
        else n += snprintf(b + n, UI_SCRATCH - n, "%s=%d\n", k->key, v);
    }
    if (n >= (int)UI_SCRATCH) n = (int)UI_SCRATCH - 1;
    int ok = plat_fwrite(f, b, n) == n;
    return plat_fclose(f) && ok;
}

static int yes(const char *v) { return !strcmp(v, "on") || !strcmp(v, "yes") || !strcmp(v, "1") || !strcmp(v, "true"); }

int settings_load(void) {
    settings_defaults();
    if (!plat_fs_ready()) return 0;
    void *f = plat_fopen(CONFIG_FILE, 0);
    if (!f) return 0;
    char *buf = cfg_buf;
    int n = plat_fread(f, buf, UI_SCRATCH - 1);
    plat_fclose(f);
    if (n < 0) n = 0;
    buf[n] = 0;
    for (char *l = strtok(buf, "\r\n"); l; l = strtok(NULL, "\r\n")) {
        while (*l == ' ' || *l == '\t') l++;
        if (*l == '#' || !*l) continue;
        char *eq = strchr(l, '=');
        if (!eq) continue;
        *eq = 0;
        char *k = l, *v = eq + 1;
        for (char *e = eq - 1; e >= k && (*e == ' ' || *e == '\t'); e--) *e = 0;
        while (*v == ' ' || *v == '\t') v++;
        for (char *e = v + strlen(v) - 1; e >= v && (*e == ' ' || *e == '\t'); e--) *e = 0;
        for (char *c = v; *c; c++) if (*c >= 'A' && *c <= 'Z') *c += 32;
        for (int i = 0; i < NKEYS; i++) {
            const Key *kk = &KEYS[i];
            if (strcmp(k, kk->key)) continue;
            if (kk->names == ONOFF) *kk->v = yes(v);
            else if (kk->names) { for (int j = 0; j < kk->n; j++) if (!strcmp(v, kk->names[j])) *kk->v = j; }
            else *kk->v = atoi(v);
            break;
        }
    }
    return 1;
}
