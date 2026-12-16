/* Player settings, kept in PicoHarbor/settings.config on the SD card.
 * Adapted from PicoMarket's settings.h: same themes, fonts, CPU, sound and
 * accessibility options; the trading features are PicoHarbor's. */
#pragma once

enum { TH_DARK, TH_AMBER, TH_GREEN, TH_LIGHT, TH_CONTRAST, TH_OCEAN, TH_SYNTH, TH_PAPER,
       TH_MONO, TH_SOLAR, TH_TERMINAL, TH_FOREST, NUM_THEMES };
enum { NUM_ACCENTS = 9, NUM_START_CASH = 7, CASH_CUSTOM = 6, CUSTOM_CASH_MIN = 100000, CUSTOM_CASH_MAX = 2000000000 };
enum { UD_GREEN_RED, UD_RED_GREEN, UD_BLUE_ORANGE, NUM_UPDOWN };
enum { NUM_CURRENCIES = 8 };
enum { NUM_AUTOSAVE = 5 };

typedef struct {
    int autosave;        /* index into AUTOSAVE_DAYS (0 = off) */
    int save_on_menu;    /* autosave when leaving to the main menu */
    int confirm_overwrite;
    int quick_slot;      /* F5 target, 1..8 */
    int currency;
    int theme;
    int accent;
    int updown;
    int bold;
    int tabs_bottom;
    int boxed;
    int font;            /* 0 Spleen, 1 Tamzen, 2 Gohu, 3 Crisp */
    int chart_pal;       /* 0 standard, 1 hollow up candles, 2 colour-blind */
    int date_fmt;        /* 0 month, 1 day number */
    int hdr_date, hdr_speed, hdr_cash, hdr_equity, hdr_daypl, hdr_return;
    int sound, volume;   /* volume 1..10 */
    int s_trade, s_alert, s_news, s_fill, s_bankrupt, s_week, s_month, s_year;
    int speed;           /* starting clock speed */
    int autopause;       /* pause on margin calls, alerts, big events, goals */
    int autopause_fill;  /* also pause when a resting order fills */
    int key_repeat;      /* 0 off, 1 slow, 2 normal, 3 fast */
    int cpu_speed;       /* index into CPU_MHZ */
    int cpu_dynamic;     /* run at 150 MHz, boost when busy */
    /* features */
    int f_options, f_short, f_news, f_leaders;
    int reinvest;        /* idle cash: 0 off, 1 buy the HTVI index, 2 pay down margin from it */
    /* world defaults for new games */
    int start_cash, custom_cash, ports, operators, harbor, fleet;
} Settings;

extern const double START_CASH[NUM_START_CASH];
void   chart_colours(int on);    /* swap in the colour-blind chart colours (chart screen only) */
enum { NUM_CPU = 6 };
extern const int CPU_MHZ[NUM_CPU];
double start_cash_value(int i);
extern int KEY_REPEAT_MS;        /* read by the platform: 0 = arrows do not repeat */

extern Settings CFG;
extern const int AUTOSAVE_DAYS[NUM_AUTOSAVE];

void settings_defaults(void);
int  settings_load(void);
int  settings_save(void);
#define UI_SCRATCH 6144
extern double ui_scratch[];
void settings_apply(void);

const char *theme_name(int t);
const char *updown_name(int u);
const char *currency_name(int c);
const char *currency_symbol(int c);
const char *accent_name(int a);

/* the settings screen walks the same table the file uses */
typedef struct { const char *label; int *v; int lo, hi; const char *const *names; int section; } SetItem;
int  settings_items(const SetItem **out);
