/* Screens 7-0 (Operators, Economy, Saves, Help) and the menus: main menu,
 * new game, settings. */
#include <string.h>
#include <stdio.h>
#include <math.h>
#include "ui.h"
#include "internal.h"
#ifndef PICOHARBOR_VERSION
#define PICOHARBOR_VERSION "dev"
#endif

/* ===================== 7 OPERATORS ===================== */
static int oplist[MAX_OPS];
static double op_ret(int i) { return G.op[i].start > 0 ? equity_of(i) / G.op[i].start - 1 : 0; }
static int ops_rows(void) {
    int n = 0;
    for (int i = 0; i < G.nops; i++) if (G.op[i].active) oplist[n++] = i;
    for (int i = 1; i < n; i++) {
        int v = oplist[i]; int j = i - 1;
        double kv = U.opsort == 0 ? op_ret(v) : U.opsort == 1 ? equity_of(v) : U.opsort == 2 ? vessel_count(v) : G.op[v].ret30;
        for (;;) {
            if (j < 0) break;
            int w = oplist[j];
            double kw = U.opsort == 0 ? op_ret(w) : U.opsort == 1 ? equity_of(w) : U.opsort == 2 ? vessel_count(w) : G.op[w].ret30;
            if (U.opsort_rev ? kw <= kv : kw >= kv) break;
            oplist[j + 1] = w; j--;
        }
        oplist[j + 1] = v;
    }
    return n;
}

void scr_ops(void) {
    static const char *const SO[4] = { "return", "net worth", "ships", "30d" };
    int n = ops_rows();
    if (U.opsel >= n) U.opsel = n - 1;
    if (U.opsel < 0) U.opsel = 0;
    gfx_rows(2, 1, C_BAR);
    gfx_textf(0, 2, C_HI, C_BAR, "Operators league");
    gfx_textf(18, 2, C_DIM, C_BAR, "sort %s%s  you #%d of %d", SO[U.opsort], U.opsort_rev ? " rev" : "", league_rank(0), n);
    if (U.opdetail && n) {
        int i = oplist[U.opsel];
        const Operator *o = &G.op[i];
        char m[16];
        int r = 3;
        gfx_textf(0, r++, i == 0 ? C_HI : C_FG, -1, "%s", o->name);
        if (i) {
            gfx_textf(0, r++, C_HI, -1, "Strategy: %s", STRAT_NAME[o->strat]);
            gfx_textf(1, r++, C_DIM, -1, "%s", STRAT_DESC[o->strat]);
            gfx_textf(0, r++, C_DIM, -1, "Style: %s, risk %s, since day %d", o->skill > 0.65f ? "sharp" : o->skill > 0.4f ? "steady" : "erratic",
                      o->risk > 1 ? "high" : o->risk > 0.7f ? "medium" : "low", o->born_day + 1);
        }
        fmt_money(m, equity_of(i)); gfx_textf(0, r++, C_FG, -1, "Net worth %s  return %+.1f%%", m, op_ret(i) * 100);
        fmt_money(m, o->cash); gfx_textf(0, r++, C_FG, -1, "Cash %s  last 30d %+.1f%%", m, o->ret30 * 100);
        gfx_textf(0, r++, C_FG, -1, "Ships %d  berths %d  reliability %.0f", vessel_count(i), berth_count(i), o->reliability);
        gfx_textf(0, r++, C_DIM, -1, "Max drawdown %.1f%%  voyages %u", o->maxdd * 100, o->voyages);
        if (i) {
            section(r++, " Biggest positions");
            for (int k = 0; k < 6 && r < 23; k++) {
                int best = -1; double bv = 0;
                for (int a = 0; a < G.nassets; a++) {
                    double v = fabs(o->pos[a] * G.a[a].price);
                    int dup = 0;
                    for (int q = 0; q < k; q++) (void)q;
                    if (v > bv) { /* skip ones already shown */
                        int shown = 0;
                        for (int j = 0; j < k; j++) (void)j;
                        if (!shown) { bv = v; best = a; }
                    }
                    (void)dup;
                }
                if (best < 0 || bv < 1) break;
                fmt_money(m, o->pos[best] * G.a[best].price);
                gfx_textf(1, r++, o->pos[best] > 0 ? C_UP : C_DN, -1, "%-14s %s", G.a[best].tk, m);
                break;   /* the single biggest; the fleet tells the rest */
            }
            section(r++, " Fleet by lane");
            for (int l = 0; l < G.nlanes && r < 23; l++) {
                int cnt = 0; for (int v = 0; v < G.nvessels; v++) if (G.v[v].owner == i && G.v[v].lane == l) cnt++;
                if (cnt) gfx_textf(1 + (r % 2 ? 0 : 0), r++, C_FG, -1, "%s: %d ship%s", G.lane[l].code, cnt, cnt > 1 ? "s" : "");
            }
        }

        return;
    }
    gfx_rows(3, 1, C_PANEL);
    gfx_text(0, 3, " #  Operator           Style   Return   30d Ship Brth", C_DIM, C_PANEL);
    int scroll = U.opsel > 18 ? U.opsel - 18 : 0;
    for (int r = 0; r < 19 && scroll + r < n; r++) {
        int i = oplist[scroll + r], row = 4 + r;
        const Operator *o = &G.op[i];
        if (scroll + r == U.opsel) hl_row(row, C_SEL);
        double rt = op_ret(i);
        gfx_textf(0, row, C_DIM, -1, "%2d", league_rank(i));
        gfx_textf(4, row, i == 0 ? C_HI : C_FG, -1, "%-18.18s", o->name);
        gfx_textf(23, row, C_DIM, -1, "%-6s", i ? STRAT_NAME[o->strat] : "You");
        gfx_textf(30, row, pct_color((float)rt), -1, "%+7.1f%%", rt * 100);
        gfx_textf(39, row, pct_color(o->ret30), -1, "%+5.0f%%", o->ret30 * 100);
        gfx_textf(46, row, C_FG, -1, "%3d %3d", vessel_count(i), berth_count(i));
    }
}

int key_ops(int k) {
    int n = ops_rows();
    if (U.opdetail) { if (k == K_ENTER || k == K_ESC || k == K_BS) { U.opdetail = 0; return 1; } }
    if (k == K_UP) { U.opsel = (U.opsel + n - 1) % (n ? n : 1); return 1; }
    if (k == K_DOWN) { U.opsel = (U.opsel + 1) % (n ? n : 1); return 1; }
    if (k == K_ENTER) { U.opdetail = 1; return 1; }
    if (k == 'o' || k == 'O') { U.opsort = (U.opsort + 1) % 4; return 1; }
    if (k == 'r' || k == 'R') { U.opsort_rev = !U.opsort_rev; return 1; }
    return 0;
}

/* ===================== 8 ECONOMY ===================== */
static void econ_sectors(void) {
    section(3, " Sector demand (1.00 = normal)  and 90-day history");
    for (int s = 0; s < NUM_SEC; s++) {
        int r = 4 + s * 2;
        float v = G.ec.sector[s];
        gfx_textf(0, r, C_FG, -1, "%-12s", SEC_NAME[s]);
        gfx_textf(13, r, v >= 1 ? C_UP : C_DN, -1, "%.2f", v);
        draw_bar(18, r, 10, (v - 0.4f) / 1.4f, v >= 1 ? C_UP : C_DN);
        draw_series(29 * CW, ROWY(r), 24 * CW, CH * 2 - 2, G.sec_hist[s], 90, C_CYAN);
    }
    int r = 16;
    section(r++, " Hype cargo sentiment");
    for (int h = 0; h < 3; h++) {
        float v = G.ec.hype[h];
        gfx_textf(0, r, C_MAG, -1, "%-14s %.2f", COM_NAME[NUM_CORE_COM + h], v);
        draw_bar(21, r++, 14, v / 3.0f, C_MAG);
    }
    gfx_textf(0, r + 1, C_DIM, -1, "World trade %.3f  season %+.0f%%  rates %.2f%%", G.ec.trade_idx, G.ec.peak_season * 100, G.ec.rate * 100);
}

static void econ_fuel(void) {
    section(3, " Bunker fuel: spot history");
    draw_series(0, ROWY(4), SCR_W, 8 * CH, G.fuel_hist, HIST, C_ORANGE);
    char b[16]; fmt_price(b, G.ec.fuel);
    gfx_textf(1, 4, C_FG, -1, "Spot %s  fair %.0f", b, G.ec.fuel_fair);
    section(12, " Forward curve (contango with a glut)");
    float pts[6]; int m[6] = { 0, 1, 3, 6, 9, 12 };
    float lo = 1e9f, hi = -1e9f;
    for (int i = 0; i < 6; i++) { pts[i] = fuel_fwd(m[i]); if (pts[i] < lo) lo = pts[i]; if (pts[i] > hi) hi = pts[i]; }
    if (hi - lo < 1) { hi += 5; lo -= 5; }
    int x0 = 6, y0 = ROWY(13), w = SCR_W - 12, h = 5 * CH;
    gfx_fill(x0, y0, w, h, C_PANEL);
    int px = -1, py = 0;
    for (int i = 0; i < 6; i++) {
        int x = x0 + 4 + (w - 8) * m[i] / 12, y = y0 + 3 + (int)((hi - pts[i]) / (hi - lo) * (h - 8));
        if (px >= 0) gfx_line(px, py, x, y, C_ORANGE);
        gfx_fill(x - 1, y - 1, 3, 3, C_HI);
        px = x; py = y;
    }
    int r = 18;
    gfx_text(0, r++, "  Spot     1M     3M     6M     9M    12M", C_DIM, -1);
    gfx_textf(0, r++, C_FG, -1, "%6.0f %6.0f %6.0f %6.0f %6.0f %6.0f", pts[0], pts[1], pts[2], pts[3], pts[4], pts[5]);
    gfx_textf(0, r++, C_DIM, -1, "Inventory %+.2f (%s)  Hormuz %s", G.ec.fuel_inv, G.ec.fuel_inv < -0.2f ? "tight" : G.ec.fuel_inv > 0.2f ? "glut" : "balanced",
              G.ec.choke[CK_HORMUZ] > 0 ? "DISRUPTED" : "open");
    gfx_text(0, r, "Trade FUEL, FUEL 3M/6M/12M, or options on FUEL", C_DIM, -1);
}

/* the freight "yield curve": spot vs term, short-haul vs long-haul */
static void econ_curve(void) {
    section(3, " Freight term structure (futures vs spot)");
    int r = 4;
    for (int i = 0; i < G.nassets && r < 10; i++) {
        const Asset *a = &G.a[i];
        if (a->kind != K_FUT || G.a[a->under].kind != K_RATE) continue;
        const Asset *u = &G.a[a->under];
        float basis = a->price / u->price - 1;
        char p1[16], p2[16]; fmt_price(p1, u->price); fmt_price(p2, a->price);
        gfx_textf(0, r++, C_FG, -1, "%-11s spot %8s  3M %8s", u->tk, p1, p2);
        gfx_textf(2, r++, pct_color(basis), -1, "%s %+.1f%%: market expects rates to %s", basis >= 0 ? "contango" : "backwardation", basis * 100, basis >= 0 ? "rise" : "ease");
    }
    section(r++, " Short-haul vs long-haul (rate / start)");
    double ss = 0, sl = 0; int ns = 0, nl = 0;
    for (int i = 0; i < G.nassets; i++) {
        const Asset *a = &G.a[i];
        if (a->kind != K_RATE) continue;
        double rel = a->price / a->base;
        if (G.lane[a->lane].days <= 15) { ss += rel; ns++; } else { sl += rel; nl++; }
    }
    float s = ns ? (float)(ss / ns) : 1, l = nl ? (float)(sl / nl) : 1;
    gfx_textf(0, r, C_FG, -1, "Short-haul (<=15d) %.2f", s); draw_bar(26, r++, 20, s / 3, C_CYAN);
    gfx_textf(0, r, C_FG, -1, "Long-haul  (>15d)  %.2f", l); draw_bar(26, r++, 20, l / 3, C_HI);
    gfx_textf(0, r++, l > s ? C_UP : C_DN, -1, "Spread %+.0f%%: %s", (l / s - 1) * 100, l > s ? "long routes are tight (detours, canals)" : "short routes are tighter");
    section(r++, " Vessel values and trade");
    char b[16]; int vx = -1; for (int i = 0; i < G.nassets; i++) if (G.a[i].kind == K_VSL) vx = i;
    if (vx >= 0) { fmt_price(b, G.a[vx].price); gfx_textf(0, r++, C_FG, -1, "VSLX %s (%+.1f%% 30d)", b, asset_ret(vx, 30) * 100); }
    fmt_price(b, G.a[G.idx_asset].price);
    gfx_textf(0, r++, C_FG, -1, "HTVI %s (%+.1f%% 30d)  avg congestion %.0f%%", b, asset_ret(G.idx_asset, 30) * 100, G.cong_hist[(G.hist_pos + HIST - 1) % HIST] * 100);
    draw_series(0, ROWY(r), SCR_W, (23 - r) * CH, G.idx_hist, 90, C_LIGHT);
}

static void econ_calendar(void) {
    section(3, " Calendar: the next 90 days (forecasts have odds)");
    int idx[MAX_EVENTS], n = 0;
    for (int i = 0; i < MAX_EVENTS; i++) if (event_visible(&G.ev[i])) idx[n++] = i;
    for (int i = 1; i < n; i++) { int v = idx[i], j = i - 1; while (j >= 0 && G.ev[idx[j]].start > G.ev[v].start) { idx[j + 1] = idx[j]; j--; } idx[j + 1] = v; }
    if (U.cal_scroll > n - 1) U.cal_scroll = n > 0 ? n - 1 : 0;
    int r = 4;
    for (int k = U.cal_scroll; k < n && r < 23; k++) {
        const Event *e = &G.ev[idx[k]];
        char t[40], d[20]; event_text(e, t, sizeof t);
        fmt_date(d, e->start, -1);
        int col = e->active ? C_ORANGE : C_FG;
        gfx_textf(0, r, C_DIM, -1, "%-11.11s", d);
        gfx_textf(12, r, col, -1, "%-22.22s", t);
        if (e->active) gfx_textf(35, r, C_ORANGE, -1, "NOW %dd left", e->start + e->dur - G.day);
        else gfx_textf(35, r, C_DIM, -1, "in %2dd %3d%% %dd", e->start - G.day, e->prob, e->dur);
        r++;
    }
    if (!n) gfx_text(1, 5, "Nothing on the calendar", C_DIM, -1);
    gfx_text(0, 23, "Storms ~10d ahead, strikes 3 weeks; canals: no notice", C_DIM, -1);
}

static void econ_policy(void) {
    section(3, " Chokepoints");
    int r = 4;
    for (int c = 1; c < NUM_CK; c++) {
        float v = G.ec.choke[c];
        gfx_textf(0, r, C_FG, -1, "%-8s", CK_NAME[c]);
        gfx_textf(9, r, v > 0 ? C_DN : C_UP, -1, "%s", v >= 1 ? "CLOSED" : v > 0 ? "restricted" : "open");
        int lanes = 0; for (int l = 0; l < G.nlanes; l++) if (G.lane[l].choke == c) lanes++;
        gfx_textf(22, r++, C_DIM, -1, "%d lane%s use it", lanes, lanes == 1 ? "" : "s");
    }
    section(r++, " Trade policy");
    int any = 0;
    for (int a = 0; a < NUM_REG; a++)
        for (int b = a + 1; b < NUM_REG; b++)
            if (G.ec.tariff[a] & (1 << b)) { gfx_textf(1, r++, C_DN, -1, "Tariffs %s-%s: lane cargo -20%%", REG_CODE[a], REG_CODE[b]); any = 1; }
    for (int a = 0; a < NUM_REG; a++) if (G.ec.sanction[a]) { gfx_textf(1, r++, C_DN, -1, "Sanctions on %s: -35%% cargo", REG_NAME[a]); any = 1; }
    if (!any) gfx_text(1, r++, "No tariffs or sanctions in force", C_DIM, -1);
    section(r++, " Weather and labour now");
    any = 0;
    for (int g = 0; g < NUM_REG && r < 22; g++) if (G.ec.storm[g] > 0.05f) { gfx_textf(1, r++, C_ORANGE, -1, "Storm over %s (%.0f%%)", REG_NAME[g], G.ec.storm[g] * 100); any = 1; }
    for (int p = 0; p < G.nports && r < 22; p++) if (G.port[p].strike_days) { gfx_textf(1, r++, C_DN, -1, "Strike at %s: %d days left", G.port[p].name, G.port[p].strike_days); any = 1; }
    if (!any) gfx_text(1, r++, "Calm seas, no strikes", C_DIM, -1);
    gfx_textf(0, 23, C_DIM, -1, "Policy rate %.2f%%  margin loans pay +2%%", G.ec.rate * 100);
}

void scr_econ(void) {
    static const char *const EV_[5] = { "Sectors", "Fuel curve", "Rate curve", "Calendar", "Policy & weather" };
    gfx_rows(2, 1, C_BAR);
    gfx_textf(0, 2, C_HI, C_BAR, "Economy: %s", EV_[U.eco_view]);
    gfx_textf(36, 2, C_DIM, C_BAR, "V: next (%d/5)", U.eco_view + 1);
    switch (U.eco_view) {
        case 0: econ_sectors(); break;
        case 1: econ_fuel(); break;
        case 2: econ_curve(); break;
        case 3: econ_calendar(); break;
        default: econ_policy(); break;
    }
}

int key_econ(int k) {
    if (k == 'v' || k == 'V' || k == K_RIGHT) { U.eco_view = (U.eco_view + 1) % 5; return 1; }
    if (k == K_LEFT) { U.eco_view = (U.eco_view + 4) % 5; return 1; }
    if (U.eco_view == 3 && k == K_DOWN) { U.cal_scroll++; return 1; }
    if (U.eco_view == 3 && k == K_UP) { if (U.cal_scroll) U.cal_scroll--; return 1; }
    if (U.eco_view == 1 && k == K_ENTER) { ui_goto_asset(asset_of(K_FUEL, 0, 0, 0)); return 1; }
    return 0;
}

/* ===================== 9 SAVES ===================== */
void scr_saves(void) {
    gfx_rows(2, 1, C_BAR);
    char info[64]; plat_fs_info(info, sizeof info);
    gfx_text(0, 2, info, plat_fs_ready() ? C_HI : C_DN, C_BAR);
    gfx_rows(3, 1, C_PANEL);
    gfx_text(0, 3, " Slot      Day   Net worth    Game", C_DIM, C_PANEL);
    for (int s = 0; s < NUM_SAVE_SLOTS; s++) {
        int row = 4 + s * 2;
        if (s == U.ssel) gfx_rows(row, 2, C_SEL);
        int32_t d; double e; uint32_t seed;
        gfx_textf(1, row, s == 0 ? C_DIM : C_FG, -1, "%s", s == 0 ? "Autosave" : "");
        if (s) gfx_textf(1, row, C_FG, -1, "Slot %d", s);
        if (slot_info(s, &d, &e, &seed)) {
            char m[16], t[32] = ""; fmt_money(m, e);
            slot_title(s, t, sizeof t);
            gfx_textf(10, row, C_FG, -1, "%4d  %11s", d + 1, m);
            gfx_textf(30, row, C_DIM, -1, "%.22s", t);
            gfx_textf(10, row + 1, C_DIM, -1, "seed %u  %s", (unsigned)seed, slot_file(s));
        } else gfx_text(10, row, "empty", C_DIM, -1);
    }
    if (U.confirm_slot >= 0) gfx_textf(0, 23, C_ORANGE, -1, "Press %c again to %s slot %d", U.confirm_key, U.confirm_key == 'S' ? "overwrite" : "delete", U.confirm_slot);
}

int key_saves(int k) {
    if (k == K_UP) { U.ssel = (U.ssel + NUM_SAVE_SLOTS - 1) % NUM_SAVE_SLOTS; U.confirm_slot = -1; return 1; }
    if (k == K_DOWN) { U.ssel = (U.ssel + 1) % NUM_SAVE_SLOTS; U.confirm_slot = -1; return 1; }
    int32_t d; double e; uint32_t s;
    int used = slot_info(U.ssel, &d, &e, &s);
    if (k == K_ENTER) {
        if (!used) { ui_msg(C_DIM, "That slot is empty"); return 1; }
        cpu_boost();
        if (load_game(U.ssel)) { start_world(); U.screen = SCR_MARKET; ui_msg(C_UP, "Loaded %s", slot_file(U.ssel)); }
        else ui_msg(C_DN, "Could not read %s", slot_file(U.ssel));
        return 1;
    }
    if (k == 's' || k == 'S') {
        if (!U.have_game) return 1;
        if (U.ssel == 0) { ui_msg(C_DIM, "Slot 0 is the autosave: pick 1-8"); return 1; }
        if (used && CFG.confirm_overwrite && !(U.confirm_slot == U.ssel && U.confirm_key == 'S')) { U.confirm_slot = U.ssel; U.confirm_key = 'S'; return 1; }
        U.confirm_slot = -1;
        int ok = ui_save(U.ssel);
        ui_msg(ok ? C_UP : C_DN, ok ? "Saved to %s" : "Could not save %s", slot_file(U.ssel));
        return 1;
    }
    if (k == 'd' || k == 'D') {
        if (!used) return 1;
        if (!(U.confirm_slot == U.ssel && U.confirm_key == 'D')) { U.confirm_slot = U.ssel; U.confirm_key = 'D'; return 1; }
        U.confirm_slot = -1;
        ui_msg(slot_delete(U.ssel) ? C_UP : C_DN, "Slot %d deleted", U.ssel);
        return 1;
    }
    if (k == 'n' || k == 'N') { U.screen = SCR_NEWGAME; U.ng_sel = 0; return 1; }
    return 0;
}

/* ===================== 0 HELP ===================== */
static const char *const HELP[][21] = {
    { "PicoHarbor: run a port & shipping business",
      "",
      "Cargo contracts, berth slots, fuel, futures and",
      "indexes trade in one shared order book against 12-40",
      "AI operators. Rates follow cargo demand vs the ships",
      "on each lane: demand cycles, fuel, weather, strikes,",
      "canal closures, tariffs and congestion all feed in.",
      "",
      "You can trade (long, short, options, futures) and",
      "operate: buy ships and route them, buy berths and",
      "collect port dues, invest in cranes, warehouses,",
      "dredging and rail (they take months to finish).",
      "",
      "Screens: 1 Market 2 Asset 3 Portfolio 4 Routes",
      "5 Fleet 6 Ports 7 News 8 Orders 9 Operators 0 Economy",
      "Space pause/run, + - speed, . step 1 hour,",
      "F2 step a day, F3 a week, F5 quick save,",
      "F6 goal, F7 heatmap, F8 analytics, F9 saves,",
      "F4 log, F1 help, M main menu.",
      ": or Tab opens the command line. Esc goes back.",
      "Page 1/4" },
    { "Command line (:)  - prices, quantities in units",
      "",
      "buy|bid TK QTY [@ PX] [gtc]   limit if @, else mkt",
      "sell|ask|offer TK QTY [@ PX] [gtc]",
      "short TK QTY     cover TK     close TK",
      "stop TK QTY @ PX           (sells if you are long)",
      "sell TK trail 5   trailing stop, 5% (whole position)",
      "twap buy TK QTY HOURS",
      "bracket buy TK QTY [@ PX] tp X sl Y",
      "cancel ID | cancel all      alert TK > PX",
      "call|put TK STRIKE LOTS [EXP#]   (-LOTS writes)",
      "",
      "buy vessel CNTN AS-EU [feeder|mid|large|mega] [new]",
      "sell vessel 14   route VESSEL 14 AS-US   layup 14",
      "buy berth RTM    sell berth 3    dues RTM 1.2",
      "assign BERTH 3 to VESSEL 14",
      "invest crane|warehouse|dredge|rail|berth RTM",
      "step 3d | step 12h   speed 8   goal   save 2",
      "speed V14 eco  drydock V14  refit V14 scrubber",
      "autodock V14 50   watch TK   goto TK   help", "Page 2/4" },
    { "Markets and money",
      "",
      "Lane rates (CNTN US-EU) are $ per unit shipped.",
      "SLOT PORT: a berth slot-day. FUEL: bunker $/t and",
      "FUEL 3M/6M/12M futures. HTVI: trade index; CNTX",
      "BULKX HYPX sector indexes; VSLX ship values.",
      "",
      "Fills come from the book; congestion widens the",
      "spread (slippage). Fee 0.1% per trade.",
      "Margin: buying power is 2x net worth. Shorts pay a",
      "borrow fee; margin debt pays the policy rate +2%.",
      "If net worth falls below the requirement you get a",
      "margin call: 3 days, then positions are closed.",
      "",
      "Ships earn capacity x load x spot rate per leg,",
      "less fuel, running costs and port dues. Reliable",
      "operators (on-time calls) fill their ships better.",
      "Berths earn dues on every call; queues pay owners.",
      "", "", "Page 3/4" },
    { "Scenarios, saves, settings",
      "",
      "Main menu > Scenarios & challenges: five fixed",
      "scenarios, random challenges from a 6-digit code,",
      "your own (up to 64) with 23-character share codes.",
      "F6 shows the goal and your progress. Results are in",
      "records.txt; admin commands make a run unranked.",
      "",
      "Saves: PicoHarbor/save1-8.phs, autosave.phs.",
      "Settings: PicoHarbor/settings.config (S here).",
      "Custom scenarios: PicoHarbor/Challenges/*.scn|.chal",
      "",
      "Colours: tickers white = rate, magenta = hype cargo,",
      "cyan = berth slot, orange = fuel, grey = index.",
      "o = options listed. L/S = your long/short.",
      "Congestion: green clear, yellow busy, red jammed.",
      "",
      "Header: date, clock, net worth, return, battery,",
      "and the CPU dot (green = boosting).",
      "", "Page 4/4" },
};
#define NHELP (int)(sizeof HELP / sizeof HELP[0])

void scr_help(void) {
    if (U.hpage >= NHELP) U.hpage = 0;
    gfx_rows(2, 1, C_BAR);
    gfx_text(0, 2, HELP[U.hpage][0], C_HI, C_BAR);
    for (int i = 1; i < 21; i++) if (HELP[U.hpage][i]) gfx_text(0, 2 + i, HELP[U.hpage][i], i == 20 ? C_DIM : C_FG, -1);
}

int key_help(int k) {
    if (k == K_RIGHT || k == '>' || k == K_DOWN) { U.hpage = (U.hpage + 1) % NHELP; return 1; }
    if (k == K_LEFT || k == '<' || k == K_UP) { U.hpage = (U.hpage + NHELP - 1) % NHELP; return 1; }
    if (k == 's' || k == 'S') { U.back = U.screen; U.screen = SCR_SETTINGS; return 1; }
    return 0;
}

/* ===================== MAIN MENU ===================== */
static const char *const MENU[] = { "Continue", "New game", "Load game", "Scenarios & challenges", "Settings", "Help" };
#define NMENU 6

static void draw_logo(void) {
    /* a harbour crane over the water */
    int cx = SCR_W / 2;
    for (int i = 0; i < 9; i++) gfx_fill(0, 88 + i * 3, SCR_W, 1, (i & 1) ? C_DARK : C_PANEL);
    gfx_fill(cx - 70, 30, 4, 58, C_HI);
    gfx_fill(cx - 90, 30, 120, 3, C_HI);
    gfx_line(cx - 68, 32, cx - 40, 60, C_HI);
    gfx_fill(cx + 10, 33, 1, 30, C_DIM);
    gfx_fill(cx + 4, 63, 14, 8, C_ORANGE);
    gfx_fill(cx - 20, 72, 90, 14, C_DN);
    gfx_fill(cx - 14, 66, 20, 6, C_CYAN); gfx_fill(cx + 8, 66, 20, 6, C_UP); gfx_fill(cx + 30, 66, 20, 6, C_MAG);
    for (int i = 0; i < 10; i++) gfx_char_scaled(cx - 60 + i * 12, 6, "PicoHarbor"[i], 2, C_FG);
}

void scr_menu(void) {
    draw_logo();
    gfx_text(10, 9, "ports, shipping lanes and freight markets", C_DIM, -1);
    int32_t d; double e; uint32_t s;
    int have_auto = slot_info(0, &d, &e, &s);
    for (int i = 0; i < NMENU; i++) {
        int row = 11 + i * 2;
        int dis = i == 0 && !U.have_game && !have_auto;
        if (i == U.menu_sel) { gfx_round(12 * CW, ROWY(row) - 1, 29 * CW, CH + 1, C_SEL); gfx_fill(12 * CW, ROWY(row), 2, CH - 1, C_HI); }
        gfx_text(14, row, MENU[i], dis ? C_DARK : i == U.menu_sel ? C_HI : C_FG, -1);
        if (i == 0 && !U.have_game && have_auto) { char m[16]; fmt_money(m, e); gfx_textf(30, row, C_DIM, -1, "day %d", d + 1); }
    }
    char info[64]; plat_fs_info(info, sizeof info);
    gfx_text(1, 24, info, C_DIM, -1);
    draw_keys(0, 25, "Up/Dn Ent:choose");
    gfx_textf(44, 25, C_DARK, -1, "v%s", PICOHARBOR_VERSION);
}

int key_menu(int k) {
    if (k == K_UP) { U.menu_sel = (U.menu_sel + NMENU - 1) % NMENU; return 1; }
    if (k == K_DOWN) { U.menu_sel = (U.menu_sel + 1) % NMENU; return 1; }
    if (k == K_ESC && U.have_game) { U.screen = SCR_MARKET; return 1; }
    if (k != K_ENTER) return 0;
    switch (U.menu_sel) {
        case 0:
            if (U.have_game) { U.screen = SCR_MARKET; return 1; }
            cpu_boost();
            if (load_game(0)) { start_world(); ui_msg(C_UP, "Autosave loaded"); }
            else ui_msg(C_DN, "No game to continue");
            return 1;
        case 1: U.screen = SCR_NEWGAME; U.ng_sel = 0; return 1;
        case 2: if (!U.have_game) { /* the saves list works from the menu too */ }
            U.screen = SCR_SAVES; if (!U.have_game) { U.have_game = 0; }
            return 1;
        case 3: scen_open(); return 1;
        case 4: U.back = SCR_MENU; U.screen = SCR_SETTINGS; return 1;
        case 5: U.screen = SCR_HELP; return 1;
    }
    return 0;
}

/* ===================== NEW GAME ===================== */
#define NNG 7
void scr_newgame(void) {
    ui_title("New game", "a fresh world from a seed", C_DIM);
    static const char *const L[NNG] = { "Seed", "Starting cash", "Ports (8-24)", "AI operators (12-40)", "Berths you own", "Ships you own", "Start" };
    for (int i = 0; i < NNG; i++) {
        int row = 3 + i * 2;
        if (i == U.ng_sel) gfx_rows(row, 1, C_SEL);
        gfx_text(2, row, L[i], i == NNG - 1 ? C_HI : C_FG, -1);
        char v[24] = "";
        switch (i) {
            case 0: snprintf(v, sizeof v, "%u", (unsigned)U.ng.seed); break;
            case 1: fmt_money(v, U.ng.cash); break;
            case 2: snprintf(v, sizeof v, "%d", U.ng.nports); break;
            case 3: snprintf(v, sizeof v, "%d", U.ng.nops); break;
            case 4: snprintf(v, sizeof v, "%d", U.ng.harbor); break;
            case 5: snprintf(v, sizeof v, "%d", U.ng.fleet); break;
        }
        gfx_text(30, row, v, C_HI, -1);
    }
    gfx_text(1, 19, "Same seed + same sizes = the same world.", C_DIM, -1);
    gfx_text(1, 20, "Defaults come from Settings > World.", C_DIM, -1);
    draw_keys(0, 25, "Up/Dn </>:change 0-9:seed R:random Ent Esc");
}

int key_newgame(int k) {
    if (k == K_ESC) { U.screen = SCR_MENU; return 1; }
    if (k == K_UP) { U.ng_sel = (U.ng_sel + NNG - 1) % NNG; return 1; }
    if (k == K_DOWN) { U.ng_sel = (U.ng_sel + 1) % NNG; return 1; }
    int d = k == K_LEFT ? -1 : k == K_RIGHT ? 1 : 0;
    if (U.ng_sel == 0) {
        if (k >= '0' && k <= '9') { U.ng.seed = U.ng.seed * 10 + (uint32_t)(k - '0'); if (U.ng.seed > 999999999u) U.ng.seed %= 1000000000u; return 1; }
        if (k == K_BS) { U.ng.seed /= 10; return 1; }
        if (k == 'r' || k == 'R') { U.ng.seed = 1 + hash32(plat_ms()) % 999999; return 1; }
    }
    if (d) {
        switch (U.ng_sel) {
            case 0: U.ng.seed += (uint32_t)d; break;
            case 1: U.ng_cash_i = (U.ng_cash_i + d + NUM_START_CASH - 1) % (NUM_START_CASH - 1); U.ng.cash = START_CASH[U.ng_cash_i]; break;
            case 2: U.ng.nports = clampi(U.ng.nports + d, MIN_PORTS, MAX_PORTS); break;
            case 3: U.ng.nops = clampi(U.ng.nops + d, MIN_AI, MAX_AI); break;
            case 4: U.ng.harbor = clampi(U.ng.harbor + d, 0, 6); break;
            case 5: U.ng.fleet = clampi(U.ng.fleet + d, 0, 6); break;
        }
        return 1;
    }
    if (k == K_ENTER) {
        if (U.ng_sel != NNG - 1) { U.ng_sel = NNG - 1; return 1; }
        cpu_boost();
        world_new(&U.ng);
        memset(&G.scn, 0, sizeof G.scn);
        start_world();
        ui_msg(C_UP, "New world, seed %u. Space starts the clock.", (unsigned)G.seed);
        return 1;
    }
    return 0;
}

/* ===================== SETTINGS ===================== */
static const char *const SECT[5] = { "Look", "Sound", "System & clock", "Features", "World defaults" };

void scr_settings(void) {
    const SetItem *it; int n = settings_items(&it);
    ui_title("Settings", "saved to settings.config", C_DIM);
    if (U.set_sel >= n) U.set_sel = n - 1;
    /* rows: section headers interleaved */
    int rows = 0, sel_row = 0;
    static int line_item[96];
    int last = -1;
    for (int i = 0; i < n && rows < 96; i++) {
        if (it[i].section != last) { last = it[i].section; line_item[rows++] = -1 - last; }
        if (i == U.set_sel) sel_row = rows;
        line_item[rows++] = i;
    }
    if (sel_row < U.set_scroll + 1) U.set_scroll = sel_row > 0 ? sel_row - 1 : 0;
    if (sel_row >= U.set_scroll + 21) U.set_scroll = sel_row - 20;
    for (int r = 0; r < 22 && U.set_scroll + r < rows; r++) {
        int li = line_item[U.set_scroll + r], row = 2 + r;
        if (li < 0) { section(row, SECT[-1 - li]); continue; }
        const SetItem *s = &it[li];
        if (li == U.set_sel) hl_row(row, C_SEL);
        gfx_text(1, row, s->label, C_FG, -1);
        char v[32];
        int x = *s->v;
        if (s->v == &CFG.theme) snprintf(v, sizeof v, "%s", theme_name(x));
        else if (s->v == &CFG.accent) snprintf(v, sizeof v, "%s", accent_name(x));
        else if (s->v == &CFG.updown) snprintf(v, sizeof v, "%s", updown_name(x));
        else if (s->v == &CFG.currency) snprintf(v, sizeof v, "%s", currency_name(x));
        else if (s->v == &CFG.custom_cash) fmt_money(v, x);
        else if (s->names) snprintf(v, sizeof v, "%s", s->names[x]);
        else snprintf(v, sizeof v, "%d", x);
        gfx_text(27, row, v, C_HI, -1);
    }
    draw_keys(0, 25, "Up/Dn </>:change Esc:save & back");
}

int key_settings(int k) {
    const SetItem *it; int n = settings_items(&it);
    if (k == K_UP) { U.set_sel = (U.set_sel + n - 1) % n; return 1; }
    if (k == K_DOWN) { U.set_sel = (U.set_sel + 1) % n; return 1; }
    if (k == K_PGDN) { U.set_sel = U.set_sel + 10 < n ? U.set_sel + 10 : n - 1; return 1; }
    if (k == K_PGUP) { U.set_sel = U.set_sel > 10 ? U.set_sel - 10 : 0; return 1; }
    if (k == K_LEFT || k == K_RIGHT || k == K_ENTER) {
        const SetItem *s = &it[U.set_sel];
        int d = k == K_LEFT ? -1 : 1;
        if (s->v == &CFG.custom_cash) {
            long long v = *s->v; v = d > 0 ? v * 2 : v / 2;
            *s->v = (int)(v < s->lo ? s->lo : v > s->hi ? s->hi : v);
        } else {
            int v = *s->v + d;
            if (v > s->hi) v = s->lo;
            if (v < s->lo) v = s->hi;
            *s->v = v;
        }
        settings_apply();
        features_changed();
        if (s->v == &CFG.speed) U.speed = CFG.speed;
        if (s->v == &CFG.volume || s->v == &CFG.sound) game_sfx(SFX_FILL);
        return 1;
    }
    if (k == K_ESC || k == K_BS) {
        int ok = settings_save();
        U.ng.nports = CFG.ports; U.ng.nops = CFG.operators; U.ng.harbor = CFG.harbor; U.ng.fleet = CFG.fleet;
        U.ng_cash_i = CFG.start_cash == CASH_CUSTOM ? 3 : CFG.start_cash; U.ng.cash = start_cash_value(CFG.start_cash);
        U.screen = U.back == SCR_MENU || !U.have_game ? SCR_MENU : SCR_HELP;
        ui_msg(ok ? C_UP : C_DIM, ok ? "Settings saved" : "Settings kept for this session (no SD card)");
        return 1;
    }
    return 0;
}
