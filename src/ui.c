/* UI core: frame loop, real-time clock, header, footer, shared drawing,
 * the player's ship and route numbering.
 * Adapted from PicoMarket (src/ui.c): the same speed ladder, header bar,
 * keycap hint line, CPU governor and sound cues. */
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include <math.h>
#include "ui.h"
#include "internal.h"

UI U;

/* x1 = one game hour every 2 real seconds; MAX runs as fast as the CPU can */
const char *const SPEED_TXT[NSPEED] = { "x0.25", "x0.5", "x1", "x1.5", "x2", "x3", "x4", "x6", "x8",
                                        "x12", "x16", "x20", "x30", "x50", "x100", "MAX" };
static const uint16_t SPEED_X100[NSPEED] = { 25, 50, 100, 150, 200, 300, 400, 600, 800,
                                             1200, 1600, 2000, 3000, 5000, 10000, 0 };

uint32_t speed_ms(void) { return SPEED_X100[U.speed] ? 200000u / SPEED_X100[U.speed] : 0; }

static void handle_events(void);

/* run game hours while paused, stopping early on an event that asks to pause */
void step_hours(int hours) {
    if (hours > HOURS_PER_DAY) cpu_boost();
    for (int i = 0; i < hours; i++) {
        sim_tick();
        int stop = (EV.flags & EV_PAUSE) && CFG.autopause;
        handle_events();
        if (stop) {
            char m[sizeof U.msg]; strcpy(m, U.msg);
            if (i + 1 < hours) ui_msg(C_ORANGE, "%.40s (stopped after %dh)", m, i + 1);
            break;
        }
    }
    U.running = 0;
}

void ui_msg(int col, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    vsnprintf(U.msg, sizeof U.msg, fmt, ap);
    va_end(ap);
    U.msg_col = col;
    U.msg_until = plat_ms() + 6000;
    U.dirty = 1;
}

int pct_color(float v) { return v > 0.00005f ? C_UP : (v < -0.00005f ? C_DN : C_DIM); }
int cong_color(float c) { return c < 0.35f ? C_UP : c < 0.75f ? C_HI : c < 1.1f ? C_ORANGE : C_DN; }

void fmt_pct(char *b, float v) {
    float p = v * 100;
    if (fabsf(p) >= 1000) sprintf(b, "%+.0f%%", p);
    else if (fabsf(p) >= 100) sprintf(b, "%+.0f%%", p);
    else sprintf(b, "%+.1f%%", p);
}

void hl_row(int row, int bg) { gfx_rows(row, 1, bg); }

void section(int row, const char *title) {
    gfx_rows(row, 1, C_PANEL);
    gfx_text(0, row, title, C_HI, C_PANEL);
}

void scroll_to(int sel, int *scroll, int rows) {
    if (sel < *scroll) *scroll = sel;
    if (sel >= *scroll + rows) *scroll = sel - rows + 1;
    if (*scroll < 0) *scroll = 0;
}

int list_key(int k, int *sel, int n) {
    if (n <= 0) return 0;
    int s = *sel;
    if (k == K_UP) s = (s + n - 1) % n;
    else if (k == K_DOWN) s = (s + 1) % n;
    else if (k == K_PGUP) s = s > 10 ? s - 10 : 0;
    else if (k == K_PGDN) s = s + 10 < n ? s + 10 : n - 1;
    else if (k == K_HOME) s = 0;
    else if (k == K_END) s = n - 1;
    else return 0;
    *sel = s;
    return 1;
}

int cond_color(float c) { return c >= 0.75f ? C_UP : c >= 0.6f ? C_HI : c >= 0.5f ? C_ORANGE : C_DN; }

/* ---------- the player's ships and routes ---------- */
int my_ships(void) { int n = 0; for (int i = 0; i < G.nships; i++) if (G.s[i].owner == 0) n++; return n; }
int my_ship(int k) { for (int i = 0; i < G.nships; i++) if (G.s[i].owner == 0 && k-- == 0) return i; return -1; }
int my_ship_no(int si) {
    if (si < 0 || si >= G.nships || G.s[si].owner != 0) return 0;
    int n = 0; for (int i = 0; i <= si; i++) if (G.s[i].owner == 0) n++;
    return n;
}
int my_routes(void) { int n = 0; for (int i = 0; i < MAX_ROUTES; i++) if (G.r[i].active && G.r[i].owner == 0) n++; return n; }
int my_route(int k) { for (int i = 0; i < MAX_ROUTES; i++) if (G.r[i].active && G.r[i].owner == 0 && k-- == 0) return i; return -1; }
int my_route_no(int ri) {
    if (ri < 0 || ri >= MAX_ROUTES || !G.r[ri].active || G.r[ri].owner != 0) return 0;
    int n = 0; for (int i = 0; i <= ri; i++) if (G.r[i].active && G.r[i].owner == 0) n++;
    return n;
}

/* where a ship is, in a few characters: "RTM", ">SIN 34h", "dock 6d" */
void ship_where(const Ship *s, char *b, int len) {
    const char *pc = G.port[s->port].code;
    switch (s->state) {
        case VS_SAIL: snprintf(b, len, ">%s %dh", pc, s->eta); break;
        case VS_BUILD: snprintf(b, len, "yard %dd", s->eta / 24 + 1); break;
        case VS_DOCK: snprintf(b, len, "dock %dd", s->eta / 24 + 1); break;
        case VS_WAIT: snprintf(b, len, "%s q%dh", pc, s->wait_h); break;
        default: snprintf(b, len, "%s", pc); break;
    }
}

/* a line chart of one of the daily rings (net worth, fuel, ...) */
void draw_series(int x, int y, int w, int h, const float *ring, int n, int color) {
    gfx_fill(x, y, w, h, C_PANEL);
    if (CFG.boxed) gfx_box(x, y, w, h, C_DARK);
    if (n > G.hist_n) n = G.hist_n;
    if (n < 2) return;
    float lo = 1e30f, hi = -1e30f;
    for (int k = 0; k < n; k++) {
        float v = ring[(G.hist_pos - n + k + HIST * 4) % HIST];
        if (v < lo) lo = v;
        if (v > hi) hi = v;
    }
    if (hi <= lo) { hi = lo + 1; lo -= 1; }
    int px = -1, py = 0;
    for (int k = 0; k < n; k++) {
        float v = ring[(G.hist_pos - n + k + HIST * 4) % HIST];
        int cx = x + 1 + (int)((long)k * (w - 3) / (n - 1));
        int cy = y + 1 + (int)((hi - v) / (hi - lo) * (h - 3));
        if (px >= 0) gfx_line(px, py, cx, cy, color);
        px = cx; py = cy;
    }
}

/* a horizontal bar in text cells, frac 0..1 */
void draw_bar(int col, int row, int width, float frac, int color) {
    int y = ROWY(row);
    frac = clampf(frac, 0, 1);
    gfx_fill(col * CW, y + 3, width * CW, CH - 6, C_DARK);
    gfx_fill(col * CW, y + 3, (int)(width * CW * frac), CH - 6, color);
}

/* ---------- header / footer ---------- */
void draw_header(void) {
    gfx_fill(0, 0, SCR_W, ROWY(0) + CH, C_BAR);
    enum { NI = 6 };
    char txt[NI][28]; int col[NI]; int n = 0, used = 0;
    double eq = net_worth(0), st = G.co[0].start > 0 ? G.co[0].start : 1;
    if (CFG.hdr_date) { fmt_date(txt[n], G.day, G.hour); col[n++] = C_FG; }
    if (CFG.hdr_speed) { if (U.running) strcpy(txt[n], SPEED_TXT[U.speed]); else strcpy(txt[n], "PAUSE"); col[n++] = U.running ? C_UP : C_ORANGE; }
    if (CFG.hdr_cash) { char m[24]; fmt_money(m, G.co[0].cash); snprintf(txt[n], 28, "C:%s", m); col[n++] = C_LIGHT; }
    if (CFG.hdr_equity) { fmt_money(txt[n], eq); col[n++] = C_FG; }
    if (CFG.hdr_daypl) { double d = 0; for (int k = 0; k < NUM_PL; k++) d += G.co[0].pl_m[k]; fmt_money(txt[n], d); col[n++] = pct_color((float)d); }
    if (CFG.hdr_return) { fmt_pct(txt[n], (float)(eq / st - 1)); col[n++] = pct_color((float)(eq / st - 1)); }
    int bat = plat_battery();
    int right = bat >= 0 ? 47 : 51;
    for (int i = 0; i < n; i++) used += (int)strlen(txt[i]) + 1;
    int c = 0, y0 = ROWY(0);
    const char *logo = used + 12 <= right ? "PicoHarbor" : used + 4 <= right ? "PH" : NULL;
    if (logo) {
        int lw = (int)strlen(logo);
        gfx_round(0, y0, lw * CW + 3, CH - 1, C_HI);
        gfx_text_px(2, y0, logo, C_BG, -1);
        c = lw + 1;
    }
    /* status flag: counting down to bankruptcy */
    if (G.co[0].neg_days && c + 3 <= right) { gfx_round(c * CW, y0 + 1, 2 * CW + 3, CH - 3, C_DN); gfx_text_px(c * CW + 2, y0, "BK", C_BG, -1); c += 3; }
    int gap = n > 1 ? (right - c - used + n) / n : 1;
    if (gap < 1) gap = 1;
    if (gap > 3) gap = 3;
    int speed_i = CFG.hdr_date ? 1 : 0;
    for (int i = 0; i < n; i++) {
        int w = (int)strlen(txt[i]);
        if (c + w > right) break;
        if (CFG.hdr_speed && i == speed_i) {
            gfx_round(c * CW, y0 + 1, w * CW + 3, CH - 3, U.running ? C_UPBG : C_ORANGE);
            gfx_text_px(c * CW + 2, y0, txt[i], U.running ? C_UP : C_BG, -1);
        } else gfx_text(c, 0, txt[i], col[i], C_BAR);
        if (i + 1 < n && gap >= 2) gfx_fill((c + w) * CW + gap * CW / 2 + 1, y0 + 2, 1, CH - 5, C_DARK);
        c += w + gap;
    }
    if (bat >= 0) gfx_textf(48, 0, bat < 20 ? C_DN : C_DIM, C_BAR, "%3d%%", bat > 100 ? 100 : bat);
    {   /* CPU dot: green = dynamic boost active, red = 200 MHz or less, yellow = faster */
        int mhz = plat_cpu_mhz();
        int red = CFG.updown == 1 ? C_UP : C_DN, green = CFG.updown == 1 ? C_DN : C_UP;
        int dc = CFG.cpu_dynamic && mhz > 150 ? green : mhz <= 200 ? red : C_HI;
        int cx = 52 * CW + CW / 2, cy = ROWY(0) + CH / 2;
        static const int8_t half[7] = { 1, 2, 3, 3, 3, 2, 1 };
        for (int dy = -3; dy <= 3; dy++) gfx_fill(cx - half[dy + 3], cy + dy, half[dy + 3] * 2 + 1, 1, dc);
    }
    static const char *tabs[NUM_SCR] = { "Co", "Route", "Fleet", "Yard", "Deals", "Ports", "Map", "Rival", "Bank", "News" };
    gfx_rows(1, 1, C_PANEL);
    c = 0;
    for (int i = 0; i < NUM_SCR; i++) {
        if (i == SCR_RIVALS && !CFG.f_leaders) continue;
        int on = U.screen == i;
        int len = (int)strlen(tabs[i]) + 1, x = c * CW, y = ROWY(1);
        char d[2] = { (char)('0' + (i + 1) % 10), 0 };
        if (on) {
            gfx_round(x, y, len * CW + 3, CH - 1, C_HI);
            gfx_text_px(x + 1, y, d, C_BG, -1);
            gfx_text_px(x + 1 + CW, y, tabs[i], C_BG, -1);
        } else {
            gfx_text_px(x + 1, y, d, C_HI, -1);
            gfx_text_px(x + 1 + CW, y, tabs[i], C_DIM, -1);
        }
        c += len;
    }
    if (CFG.boxed) {
        gfx_fill(0, ROWY(1) + (CFG.tabs_bottom ? 0 : CH - 1), SCR_W, 1, C_DARK);
        gfx_fill(0, ROWY(24) - 1, SCR_W, 1, C_DARK);
    }
}

void ui_title(const char *title, const char *note, int note_col) {
    gfx_fill(0, 0, SCR_W, ROWY(0) + CH, C_BAR);
    gfx_fill(0, ROWY(0) + CH - 1, SCR_W, 1, C_HI);
    int w = (int)strlen(title);
    gfx_round(0, ROWY(0) - 1, w * CW + 5, CH - 1, C_HI);
    gfx_text_px(3, ROWY(0) - 1, title, C_BG, -1);
    if (note && note[0]) gfx_text_px((w + 2) * CW, ROWY(0) - 1, note, note_col, -1);
}

/* key hints drawn as keycaps: "Ent:open" is a key and its action */
static int is_key_word(const char *w, int n) {
    static const char *NAMES[] = { "Up/Dn", "Arrows", "Esc", "Spc", "Ent", "Enter", "PgUp/PgDn", "Tab", "Del" };
    for (unsigned k = 0; k < sizeof NAMES / sizeof *NAMES; k++)
        if ((int)strlen(NAMES[k]) == n && !strncmp(NAMES[k], w, n)) return 1;
    if (n == 1 && w[0] == '/') return 0;
    for (int i = 0; i < n; i++) if (w[i] >= 'a' && w[i] <= 'z') return 0;
    return 1;
}
void draw_keys(int col, int row, const char *s) {
    int y = ROWY(row);
    while (*s && col < COLS) {
        if (*s == ' ') { s++; col++; continue; }
        int n = 0; while (s[n] && s[n] != ' ') n++;
        int k = 0; while (k < n && s[k] != ':') k++;
        int key = k < n ? k : (is_key_word(s, n) ? n : 0);
        if (key) gfx_round(col * CW, y + 1, key * CW + 1, CH - 2, C_DARK);
        for (int i = 0; i < n && col + i < COLS; i++) {
            if (i == k && k < n) continue;
            gfx_char_px((col + i) * CW + 1, y, s[i], i < key ? C_FG : C_DIM, -1);
        }
        col += n;
        s += n;
    }
}

static void draw_footer(void) {
    gfx_rows(24, 2, C_BG);
    int y = ROWY(24);
    if (U.msg[0] && (plat_ms() < U.msg_until || !U.running)) {
        gfx_fill(0, y, SCR_W, CH, U.msg_col == C_ORANGE || U.msg_col == C_DN ? C_DNBG : U.msg_col == C_UP ? C_UPBG : C_PANEL);
        gfx_fill(0, y + 1, 3, CH - 2, U.msg_col);
        gfx_text_px(5, y, U.msg, U.msg_col == C_DIM ? C_FG : U.msg_col, -1);
    } else if (G.news_n) {
        const News *n = &G.news[(G.news_head - 1 + MAX_NEWS) % MAX_NEWS];
        int tc = n->tone > 0 ? C_UP : n->tone < 0 ? C_DN : C_DIM;
        gfx_fill(1, y + 4, 3, 4, tc);
        gfx_text_px(6, y, n->text, n->tone ? tc : C_LIGHT, -1);
    }
    if (U.cmd_on) { cmd_draw(); return; }
    static const char *hints[NUM_SCR] = {
        "W:wage B:bank 2:routes 3:fleet",
        "N:new Ent:edit A:assign D:delete",
        "</>:speed D:dock U:refit R:route L:lay S:sell",
        "V:view Up/Dn </>:change Ent:order/buy",
        "V:board/mine Ent:take Up/Dn",
        "B:buy berth X:sell </>:dues I:invest Ent",
        "</>:route L:labels",
        "Up/Dn Ent:detail",
        "B:borrow R:repay </>:wage",
        "V:news/log/economy Up/Dn",
    };
    const char *h = U.screen < NUM_SCR ? hints[U.screen]
                  : U.screen == SCR_SAVES ? "Up/Dn Ent:load S:save D:delete N:new"
                  : U.screen == SCR_HELP ? "</>:page S:settings Esc" : "";
    if (U.screen == SCR_ROUTES && U.redit != -1) h = "A:add Del:drop </>:move H/Z:ship Ent:save Esc";
    if (U.screen == SCR_FLEET && U.fdetail) h = "</>:speed D:dock U:refit R:route Esc";
    draw_keys(0, 25, h);
    draw_keys(46, 25, "Spc : +-");
}

/* ---------- start, frame ---------- */
void start_world(void) {
    U.have_game = 1;
    U.screen = SCR_COMPANY;
    U.rsel = U.fsel = U.psel = U.dsel = U.vsel = 0;
    U.rscroll = U.fscroll = U.pscroll = U.dscroll = U.nscroll = 0;
    U.redit = -1; U.fdetail = U.pdetail = U.vdetail = 0;
    admin_god = admin_reveal = 0;   /* admin toggles last for one game */
    U.map_route = -1; U.confirm_sell = -1;
    U.running = 0;
    U.last_day_autosave = G.day;
    U.cmd_on = 0;
    U.next_tick = plat_ms();
    gfx_invalidate();
}

void ui_init(void) {
    memset(&U, 0, sizeof U);
    settings_load();
    settings_apply();
    U.screen = SCR_MENU;
    U.speed = CFG.speed;
    U.redit = -1; U.confirm_sell = -1; U.map_route = -1; U.map_labels = 1;
    U.ysize = SZ_MID;
    U.confirm_slot = -1;
    U.ng_cash_i = CFG.start_cash;
    U.ng.cash = start_cash_value(CFG.start_cash);
    U.ng.nports = CFG.ports; U.ng.nais = CFG.operators; U.ng.harbor = CFG.harbor; U.ng.fleet = CFG.fleet;
    U.ng.seed = 1 + plat_ms() % 99999;
    U.dirty = 1;
    U.last_day_autosave = -1;
    int32_t d; double e; uint32_t s;
    U.menu_sel = slot_info(0, &d, &e, &s) ? 0 : 1;
}

static void draw(void) {
    gfx_clear(C_BG);
    gfx_tabs_bottom = 0;
    switch (U.screen) {
        case SCR_MENU: scr_menu(); gfx_flush(0); return;
        case SCR_NEWGAME: scr_newgame(); gfx_flush(0); return;
        case SCR_SETTINGS: scr_settings(); gfx_flush(0); return;
    }
    gfx_tabs_bottom = CFG.tabs_bottom;
    draw_header();
    switch (U.screen) {
        case SCR_COMPANY: scr_company(); break;
        case SCR_ROUTES: scr_routes(); break;
        case SCR_FLEET: scr_fleet(); break;
        case SCR_YARD: scr_yard(); break;
        case SCR_DEALS: scr_deals(); break;
        case SCR_PORTS: scr_ports(); break;
        case SCR_MAP: scr_map(); break;
        case SCR_RIVALS: scr_rivals(); break;
        case SCR_BANK: scr_bank(); break;
        case SCR_NEWS: scr_news(); break;
        case SCR_SAVES: scr_saves(); break;
        case SCR_HELP: scr_help(); break;
    }
    draw_footer();
    if (pick_on()) pick_draw();
    gfx_flush(0);
}

/* ---------- CPU speed ----------
 * Fixed: always the selected speed. Dynamic: 150 MHz (or less) when idle,
 * the selected speed while the clock runs at x8 or faster and for a few
 * seconds after saves, loads and new worlds. */
static uint32_t boost_until;
void cpu_boost(void) {
    boost_until = plat_ms() + 4000;
    if (CFG.cpu_dynamic) plat_set_cpu_mhz(CPU_MHZ[CFG.cpu_speed]);
}

static void cpu_govern(void) {
    int sel = CPU_MHZ[CFG.cpu_speed], want = sel;
    if (CFG.cpu_dynamic) {
        uint32_t now = plat_ms();
        if (in_game_screen() && U.running && speed_ms() <= 250) boost_until = now + 2000;
        int base = sel < 150 ? sel : 150;
        want = (int32_t)(boost_until - now) > 0 ? sel : base;
    }
    if (want != plat_cpu_mhz()) plat_set_cpu_mhz(want);
}

int ui_save(int slot) {
    if (!plat_fs_ready()) { ui_msg(C_DN, "No SD card: insert one to save"); return 0; }
    cpu_boost();
    ui_msg(C_HI, "Saving %s to the SD card...", slot_file(slot));
    draw();
    int ok = save_game(slot);
    U.msg[0] = 0;
    if (!ok) plat_fs_rescan();
    return ok;
}

/* ---------- sound (same cues as PicoMarket) ---------- */
void game_sfx(int kind) {
    static uint32_t last, last_quiet;
    static int last_kind = -1;
    if (!CFG.sound) return;
    static const int *const ON[] = { &CFG.s_trade, &CFG.s_trade, &CFG.s_trade,
        &CFG.s_fill, &CFG.s_alert, &CFG.s_news, &CFG.s_news, &CFG.s_bankrupt, &CFG.s_week, &CFG.s_month, &CFG.s_year };
    if (kind < 0 || kind > SFX_YEAR || !*ON[kind]) return;
    uint32_t now = plat_ms();
    if (kind == last_kind && now - last < 150) return;
    if (kind >= SFX_BELL && kind != SFX_BANKRUPT) {
        if (now - last_quiet < 1000) return;
        last_quiet = now;
    }
    last = now; last_kind = kind;
    int v = CFG.volume, q = v > 3 ? v / 3 : 1;
    switch (kind) {
        case SFX_BUY:      plat_tone(880, 45, v);  plat_tone(1320, 70, v); break;
        case SFX_SELL:     plat_tone(1320, 45, v); plat_tone(880, 70, v); break;
        case SFX_ERROR:    plat_tone(220, 140, v); break;
        case SFX_FILL:     plat_tone(1760, 30, v); plat_tone(0, 30, v); plat_tone(1760, 30, v); break;
        case SFX_ALERT:    plat_tone(1200, 90, v); plat_tone(0, 40, v); plat_tone(1600, 90, v); plat_tone(0, 40, v); plat_tone(1200, 90, v); break;
        case SFX_NEWS:     plat_tone(1050, 40, q); plat_tone(1400, 40, q); break;
        case SFX_BANKRUPT: plat_tone(440, 160, v); plat_tone(330, 160, v); plat_tone(220, 320, v); break;
        case SFX_BELL:     plat_tone(1568, 60, q); plat_tone(1175, 90, q); break;
        case SFX_WEEK:     plat_tone(2093, 18, q); break;
        case SFX_MONTH:    plat_tone(1568, 18, q); plat_tone(0, 40, q); plat_tone(2093, 18, q); break;
        case SFX_YEAR:     plat_tone(1047, 30, q); plat_tone(1319, 30, q); plat_tone(1568, 30, q); plat_tone(2093, 60, q); break;
    }
}

void features_changed(void) {
    if (!CFG.f_leaders && U.screen == SCR_RIVALS) U.screen = SCR_COMPANY;
}

int in_game_screen(void) {
    return U.have_game && (U.screen < NUM_SCR || U.screen == SCR_SAVES || U.screen == SCR_HELP);
}

static int global_key(int k) {
    if (k == ' ') { U.running = !U.running; U.next_tick = plat_ms() + speed_ms(); return 1; }
    if (k == '+' || k == '=') { if (U.speed < NSPEED - 1) U.speed++; U.running = 1; return 1; }
    if (k == '-' || k == '_') { if (U.speed > 0) U.speed--; return 1; }
    if (k == '.' && !U.running) { step_hours(1); return 1; }
    if (k == K_F2) { U.running = 0; step_hours(HOURS_PER_DAY); return 1; }
    if (k == K_F3) { U.running = 0; step_hours(HOURS_PER_DAY * 7); return 1; }
    if (k == ':' || k == '/' || k == K_TAB) { U.cmd_on = 1; U.cmd_len = 0; U.cmd[0] = 0; U.cmd_hsel = -1; return 1; }
    if (k == K_F5) {
        int ok = ui_save(CFG.quick_slot);
        ui_msg(ok ? C_UP : C_DN, ok ? "Quick-saved to %s" : "Save to %s failed", slot_file(CFG.quick_slot));
        return 1;
    }
    if (k == K_F1) { U.screen = SCR_HELP; return 1; }
    if (k == K_F9) { U.screen = SCR_SAVES; return 1; }
    if (k == K_F4) { U.screen = SCR_NEWS; U.nview = 1; return 1; }
    if (k >= '0' && k <= '9') {
        int sc = k == '0' ? SCR_NEWS : k - '1';
        if (sc == SCR_RIVALS && !CFG.f_leaders) { ui_msg(C_DIM, "The rivals league is off in Settings"); return 1; }
        U.screen = sc; return 1;
    }
    if (k == K_ESC) { U.screen = SCR_COMPANY; return 1; }
    if (k == 'm' || k == 'M') {
        U.running = 0;
        if (CFG.save_on_menu && plat_fs_ready()) ui_save(0);
        U.screen = SCR_MENU;
        return 1;
    }
    return 0;
}

static void handle_events(void) {
    if (EV.msg[0]) {
        ui_msg((EV.flags & EV_PAUSE) ? C_ORANGE : C_HI, "%s", EV.msg);
        EV.msg[0] = 0;
    }
    if (EV.flags & EV_PAUSE) {
        if (CFG.autopause) U.running = 0;
        EV.flags = 0;
    }
}

void ui_frame(void) {
    int k, got = 0;
    while ((k = plat_key()) >= 0) {
        got = 1;
        U.dirty = 1;
        if (U.screen == SCR_MENU) { key_menu(k); continue; }
        if (U.screen == SCR_NEWGAME) { key_newgame(k); continue; }
        if (U.screen == SCR_SETTINGS) { key_settings(k); continue; }
        if (pick_on()) { pick_key(k); handle_events(); continue; }
        if (U.cmd_on) { cmd_key(k); handle_events(); continue; }
        int used = 0;
        switch (U.screen) {
            case SCR_COMPANY: used = key_company(k); break;
            case SCR_ROUTES: used = key_routes(k); break;
            case SCR_FLEET: used = key_fleet(k); break;
            case SCR_YARD: used = key_yard(k); break;
            case SCR_DEALS: used = key_deals(k); break;
            case SCR_PORTS: used = key_ports(k); break;
            case SCR_MAP: used = key_map(k); break;
            case SCR_RIVALS: used = key_rivals(k); break;
            case SCR_BANK: used = key_bank(k); break;
            case SCR_NEWS: used = key_news(k); break;
            case SCR_SAVES: used = key_saves(k); break;
            case SCR_HELP: used = key_help(k); break;
        }
        if (!used) global_key(k);
        handle_events();
    }
    cpu_govern();
    uint32_t now = plat_ms();
    int in_game = in_game_screen();
    if (in_game && U.running && !pick_on()) {
        uint32_t iv = speed_ms();
        if ((int32_t)(now - U.next_tick) >= 0) {
            /* MAX runs hours until ~40 ms are used; fast speeds catch up on hours they owe */
            int n = iv ? 1 + (int)((now - U.next_tick) / iv) : 48;
            if (iv && n > 6) n = 6;
            uint32_t t0 = plat_ms();
            for (int i = 0; i < n && U.running; i++) {
                int day = G.day;
                sim_tick();
                handle_events();
                int every = AUTOSAVE_DAYS[CFG.autosave];
                if (every && G.day != day && G.day % every == 0 && G.day != U.last_day_autosave) {
                    U.last_day_autosave = G.day;
                    if (plat_fs_ready()) ui_msg(C_DIM, ui_save(0) ? "Autosaved to the SD card" : "Autosave failed");
                }
                if (!iv && plat_ms() - t0 > 40) break;
            }
            U.next_tick = (iv && (int32_t)(now - U.next_tick) < (int32_t)iv) ? U.next_tick + iv : now + iv;
            U.dirty = 1;
        }
    }
    if (in_game && G.game_over && U.running) { U.running = 0; U.dirty = 1; }
    if (U.msg[0] && now > U.msg_until && U.running) { U.msg[0] = 0; U.dirty = 1; }
    if (U.dirty) { U.dirty = 0; draw(); }
    else if (!got) plat_idle();
}
