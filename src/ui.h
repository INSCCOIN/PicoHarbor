/* The user interface: ten management screens on the number keys, a pick
 * list popup, and the ':' command line. Layout and conventions follow
 * PicoMarket: 53 x 26 text cells, row 0 the header, row 1 the tabs,
 * rows 2-23 the page, row 24 messages, row 25 keys. */
#pragma once
#include "game.h"
#include "gfx.h"
#include "platform.h"
#include "settings.h"

/* the ten tabs on keys 1-0, then screens reached by other keys */
enum { SCR_COMPANY, SCR_ROUTES, SCR_FLEET, SCR_YARD, SCR_DEALS, SCR_PORTS, SCR_MAP, SCR_RIVALS,
       SCR_BANK, SCR_NEWS, NUM_SCR,
       SCR_SAVES = 50, SCR_HELP,
       SCR_MENU = 100, SCR_NEWGAME, SCR_SETTINGS };

typedef struct {
    int screen, back;
    int running, speed;
    uint32_t next_tick;
    int dirty;

    /* lists: selection and scroll per screen */
    int rsel, rscroll;                 /* routes */
    int redit;                         /* route editor: -1 closed, -2 new route, else route index */
    uint8_t ed_stops[MAX_STOPS];
    int ed_n, ed_sel, ed_hull, ed_size;
    int fsel, fscroll, fdetail;        /* fleet */
    int yview, ysel, yhull, ysize, yengine, yrefits, yport;   /* shipyard */
    int dview, dsel, dscroll;          /* contracts */
    int psel, pscroll, pdetail;        /* ports */
    int map_route, map_labels;         /* map */
    int vsel, vdetail;                 /* rivals */
    int nview, nscroll;                /* news / log / economy */
    int hpage, ssel;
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

    int last_day_autosave;
    int set_sel, set_scroll;
    int confirm_slot, confirm_key;     /* saves: slot waiting for a second key */
    int confirm_sell;                  /* fleet: ship waiting for a second S, -1 none */
} UI;

extern UI U;

/* ui.c */
void ui_msg(int col, const char *fmt, ...);
int  ui_save(int slot);
void draw_header(void);
void draw_series(int x, int y, int w, int h, const float *ring, int n, int color);
void draw_bar(int col, int row, int width, float frac, int color);
void hl_row(int row, int bg);
void draw_keys(int col, int row, const char *s);
void ui_title(const char *title, const char *note, int note_col);
void section(int row, const char *title);
int  pct_color(float v);
int  cong_color(float c);
int  cond_color(float c);
void fmt_pct(char *b, float v);
int  in_game_screen(void);
void features_changed(void);
void scroll_to(int sel, int *scroll, int rows);
int  list_key(int k, int *sel, int n);  /* Up/Dn/PgUp/PgDn/Home/End on a list */

/* the player's ships and routes, in list order */
int  my_ship(int k);                   /* k-th ship index, -1 */
int  my_ships(void);
int  my_ship_no(int si);               /* 1-based number shown on screens, 0 = not mine */
int  my_route(int k);
int  my_routes(void);
int  my_route_no(int ri);
void ship_where(const Ship *s, char *b, int len);

/* pick list popup */
typedef void (*PickFn)(int val);
void pick_open(const char *title, PickFn fn);
void pick_add(int val, const char *fmt, ...);
int  pick_on(void);
void pick_draw(void);
int  pick_key(int k);

/* ui_company.c: company, rivals, bank, news */
void scr_company(void);  int key_company(int k);
void scr_rivals(void);   int key_rivals(int k);
void scr_bank(void);     int key_bank(int k);
void scr_news(void);     int key_news(int k);

/* ui_routes.c: routes and the loop editor, map */
void scr_routes(void);   int key_routes(int k);
void scr_map(void);      int key_map(int k);
void route_editor_open(int ri);

/* ui_fleet.c: fleet, shipyard */
void scr_fleet(void);    int key_fleet(int k);
void scr_yard(void);     int key_yard(int k);

/* ui_ports.c: contracts, ports */
void scr_deals(void);    int key_deals(int k);
void scr_ports(void);    int key_ports(int k);

/* ui_more.c: saves, help, menu, new game, settings */
void scr_saves(void);    int key_saves(int k);
void scr_help(void);     int key_help(int k);
void scr_menu(void);     int key_menu(int k);
void scr_newgame(void);  int key_newgame(int k);
void scr_settings(void); int key_settings(int k);

/* ui_cmd.c */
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
