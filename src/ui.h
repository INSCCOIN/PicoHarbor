/* The user interface: ten main screens on the number keys, full-screen
 * views opened from them, the order ticket and the ':' command line.
 * Layout and conventions follow PicoMarket: 53 x 26 text cells, row 0 the
 * header, row 1 the tabs, rows 2-23 the page, row 24 messages, row 25 keys. */
#pragma once
#include "game.h"
#include "gfx.h"
#include "platform.h"
#include "settings.h"

/* the ten tabs on keys 1-0, then screens reached by other keys */
enum { SCR_MARKET, SCR_ASSET, SCR_PORT, SCR_ROUTES, SCR_FLEET, SCR_PORTS, SCR_NEWS, SCR_ORDERS,
       SCR_OPS, SCR_ECON, NUM_SCR,
       SCR_LOG = 50, SCR_SAVES, SCR_HELP,
       SCR_MENU = 100, SCR_NEWGAME, SCR_SETTINGS, SCR_CHART, SCR_CHAIN, SCR_HEAT, SCR_ANALYTICS,
       SCR_SCEN, SCR_GOAL, SCR_EDIT };

/* market filters and sorts */
enum { F_ALL, F_RATES, F_SLOTS, F_FUEL, F_INDEX, F_WATCH, NUM_F };
enum { SORT_LIST, SORT_CHG, SORT_MOM, SORT_VOL, SORT_PRICE, SORT_CONG, NUM_SORT };
/* asset screen: what it shows */
enum { AM_INSTR, AM_VESSEL, AM_PORT, AM_LANE, NUM_AM };

typedef struct {
    int screen, back;
    int running, speed;
    uint32_t next_tick;
    int dirty;

    /* market */
    int filter, sort, sort_rev, msel, mscroll, mview;
    /* asset */
    int cur, amode, vcur, pcur, lcur, range, candles;
    /* portfolio, lists */
    int pview, psel, pscroll;
    int nscroll, nfilter, lscroll, ltape, osel, opsel, opsort, opsort_rev, opdetail;
    int eco_view, cal_scroll, hpage, ssel;
    int heat_mode, heat_sel;
    /* management screens */
    int rsel, rscroll, rsort, rsort_rev, fsel, fscroll, psel2, pscroll2;
    /* menus */
    int menu_sel, ng_sel;
    NewGameOpts ng;
    int ng_cash_i;
    int have_game;

    /* message line */
    char msg[64];
    int msg_col;
    uint32_t msg_until;

    /* command line */
    int cmd_on;
    char cmd[64];
    int cmd_len;
    char cmd_hist[4][64];
    int cmd_hn, cmd_hsel;

    /* order ticket */
    int t_on, t_field, t_edit;
    Order t;
    char t_buf[16];
    int t_amend;

    int last_day_autosave;

    /* settings */
    int set_sel, set_scroll;
    /* saves: slot waiting for a second key to confirm */
    int confirm_slot, confirm_key;
    /* full chart */
    int ch_range, ch_cursor, ch_ma;
    /* options chain */
    int op_exp, op_row, op_put, op_qty;
    /* scenarios */
    int scn_sel, scn_scroll, scn_typing;
    char scn_code[32];
    int ed_sel, ed_typing;
    int ed_custom;           /* editing an existing file */
} UI;

extern UI U;

/* ui.c */
void ui_msg(int col, const char *fmt, ...);
int  ui_save(int slot);
void ui_goto_asset(int ai);
void draw_header(void);
void draw_chart(int x, int y, int w, int h, int ai, int days, int candles, int vol);
void draw_series(int x, int y, int w, int h, const float *ring, int n, int color);
void draw_bar(int col, int row, int width, float frac, int color);
void hl_row(int row, int bg);
void draw_keys(int col, int row, const char *s);
void ui_title(const char *title, const char *note, int note_col);
void section(int row, const char *title);
int  pct_color(float v);
void fmt_pct(char *b, float v);
int  visible_assets(int *out);
int  asset_color(const Asset *a);
void step_asset(int dir);
int  in_game_screen(void);
void features_changed(void);
int  bars_available(int ai);
void bar_at(int ai, int k, int n, float *o, float *h, float *l, float *c);
int  cong_color(float c);

/* ui_screens.c: market, asset, portfolio, news, log, orders */
void scr_market(void);   int key_market(int k);
void scr_asset(void);    int key_asset(int k);
void scr_port(void);     int key_port(int k);
void scr_news(void);     int key_news(int k);
void scr_log(void);      int key_log(int k);
void scr_orders(void);   int key_orders(int k);
int  player_vessel(int k);       /* k-th vessel of the player, -1 */
int  player_vessels(void);

/* ui_more.c: operators, economy, saves, help, menu, new game, settings */
void scr_ops(void);      int key_ops(int k);
void scr_econ(void);     int key_econ(int k);
void scr_saves(void);    int key_saves(int k);
void scr_help(void);     int key_help(int k);
void scr_menu(void);     int key_menu(int k);
void scr_newgame(void);  int key_newgame(int k);
void scr_settings(void); int key_settings(int k);
int  slot_title(int slot, char *b, int len);

/* ui_manage.c: route, fleet and port management */
void scr_routes(void);   int key_routes(int k);
void scr_fleet(void);    int key_fleet(int k);
void scr_ports(void);    int key_ports(int k);
int  manage_popup_on(void);

/* ui_extra.c: full chart, options chain, heatmap, analytics */
void scr_chart(void);    int key_chart(int k);
void scr_chain(void);    int key_chain(int k);
void scr_heat(void);     int key_heat(int k);
void scr_analytics(void); int key_analytics(int k);

/* ui_scen.c */
void scr_scen(void);     int key_scen(int k);
void scr_goal(void);     int key_goal(int k);
void scr_edit(void);     int key_edit(int k);
void scen_open(void);

/* ui_trade.c */
void ticket_open(int ai, int side);
void ticket_amend(Order *o);
void ticket_draw(void);
int  ticket_key(int k);
void cmd_draw(void);
int  cmd_key(int k);
void run_command(const char *line);

#define NSPEED 16
extern const char *const SPEED_TXT[NSPEED];
uint32_t speed_ms(void);
void step_hours(int hours);
void cpu_boost(void);
void start_world(void);          /* a world was just built or loaded */

void ui_init(void);
void ui_frame(void);
