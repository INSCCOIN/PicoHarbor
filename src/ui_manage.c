/* Management screens: 4 Routes, 5 Fleet, 6 Ports.
 *
 * Routes compares every cargo lane: demand, rate, competition and what a
 * ship of yours would net there, and buys ships straight onto a lane.
 * Fleet is the ship manager: speed, dry dock, refits, routing, lay-up.
 * Ports is the terminal manager: your berths, their dues and earnings,
 * buying berths and investing in cranes, warehouses, dredging and rail.
 * Each opens a small pick-list popup for choices with prices. */
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <stdarg.h>
#include "ui.h"
#include "internal.h"

static const char *const SZ[4] = { "feeder", "mid", "large", "mega" };
static const char SZC[4] = { 'F', 'M', 'L', 'X' };

/* ---------------- the pick-list popup ---------------- */
enum { PU_NONE, PU_BUYSHIP, PU_REFIT, PU_ROUTE, PU_INVEST, PU_SELLBERTH };
#define PU_MAX 10
static struct {
    int kind, sel, n, target;          /* target: asset, vessel or port */
    char title[48];
    char row[PU_MAX][52];
    int val[PU_MAX], ok[PU_MAX];
} pu;

int manage_popup_on(void) { return pu.kind != PU_NONE; }

static void pu_draw(void) {
    if (!pu.kind) return;
    int x = 2 * CW, y = ROWY(6), w = 49 * CW, h = (pu.n + 3) * CH;
    gfx_shadow(x + 3, y + 3, w, h);
    gfx_fill(x, y, w, h, C_PANEL);
    gfx_box(x, y, w, h, C_HI);
    gfx_text(4, 6, pu.title, C_HI, -1);
    for (int i = 0; i < pu.n; i++) {
        if (i == pu.sel) gfx_fill(x + 2, ROWY(7 + i), w - 4, CH, C_SEL);
        gfx_text(4, 7 + i, pu.row[i], pu.ok[i] ? C_FG : C_DARK, -1);
    }
    gfx_text(4, 7 + pu.n, "Up/Dn Ent:choose Esc:cancel", C_DIM, -1);
}

static void pu_open(int kind, int target, const char *title) {
    memset(&pu, 0, sizeof pu);
    pu.kind = kind; pu.target = target;
    snprintf(pu.title, sizeof pu.title, "%s", title);
}

static void pu_add(int val, int ok, const char *fmt, ...) {
    if (pu.n >= PU_MAX) return;
    va_list ap; va_start(ap, fmt);
    vsnprintf(pu.row[pu.n], sizeof pu.row[0], fmt, ap);
    va_end(ap);
    pu.val[pu.n] = val; pu.ok[pu.n] = ok;
    pu.n++;
}

static void result(int ok, const char *fallback) {
    ui_msg(ok ? C_UP : C_DN, "%s", EV.msg[0] ? EV.msg : fallback);
    EV.msg[0] = 0;
    game_sfx(ok ? SFX_FILL : SFX_ERROR);
}

static void pu_choose(void);

static int pu_key(int k) {
    if (!pu.kind) return 0;
    if (k == K_ESC || k == K_BS) { pu.kind = PU_NONE; return 1; }
    if (k == K_UP) { pu.sel = (pu.sel + pu.n - 1) % (pu.n ? pu.n : 1); return 1; }
    if (k == K_DOWN) { pu.sel = (pu.sel + 1) % (pu.n ? pu.n : 1); return 1; }
    if (k == K_ENTER) {
        if (!pu.n || !pu.ok[pu.sel]) { game_sfx(SFX_ERROR); return 1; }
        EV.msg[0] = 0;
        pu_choose();
        return 1;
    }
    return 1;   /* modal */
}

/* ---------------- 4 ROUTES ---------------- */
static int routes[MAX_ASSETS];
static double r_est[MAX_ASSETS];       /* net $/day for a mid ship of yours at eco speed */

static int lane_ships(int ai, int mine) {
    const Asset *a = &G.a[ai];
    int n = 0;
    for (int i = 0; i < G.nvessels; i++) {
        const Vessel *v = &G.v[i];
        if (v->owner < 0 || v->lane != a->lane || v->type != a->com || v->state == VS_BUILD) continue;
        if (mine ? v->owner == 0 : v->owner != 0) n++;
    }
    return n;
}

static double route_key(int ai) {
    switch (U.rsort) {
        case 1: return G.a[ai].util;
        case 2: return G.a[ai].prev_close > 0 ? G.a[ai].price / G.a[ai].prev_close : 1;
        case 3: return lane_ships(ai, 1);
        default: return r_est[ai];
    }
}

static int route_rows(void) {
    int n = 0;
    for (int i = 0; i < G.nassets; i++) {
        const Asset *a = &G.a[i];
        if (a->kind != K_RATE || a->delisted) continue;
        float d;
        double leg = leg_estimate(a->com, 1, a->lane, SP_ECO, 0, 0.9f, &d);
        r_est[i] = leg / (2.0 * (d + 2));      /* a leg plus two days in port */
        routes[n++] = i;
    }
    for (int i = 1; i < n; i++) {
        int v = routes[i], j = i - 1; double kv = route_key(v);
        while (j >= 0 && (U.rsort_rev ? route_key(routes[j]) > kv : route_key(routes[j]) < kv)) { routes[j + 1] = routes[j]; j--; }
        routes[j + 1] = v;
    }
    return n;
}

void scr_routes(void) {
    static const char *const SO[4] = { "profit", "utilisation", "rate move", "your ships" };
    int n = route_rows();
    if (U.rsel >= n) U.rsel = n - 1;
    if (U.rsel < 0) U.rsel = 0;
    if (U.rsel < U.rscroll) U.rscroll = U.rsel;
    if (U.rsel >= U.rscroll + 13) U.rscroll = U.rsel - 12;
    gfx_rows(2, 1, C_BAR);
    gfx_text(0, 2, "Route manager", C_HI, C_BAR);
    gfx_textf(15, 2, C_DIM, C_BAR, "sort %s%s", SO[U.rsort], U.rsort_rev ? " rev" : "");
    gfx_rows(3, 1, C_PANEL);
    gfx_text(0, 3, " Route        Rate   Day  Util You Riv  Mid ship/day", C_DIM, C_PANEL);
    for (int r = 0; r < 13 && U.rscroll + r < n; r++) {
        int ai = routes[U.rscroll + r], row = 4 + r;
        const Asset *a = &G.a[ai];
        if (U.rscroll + r == U.rsel) hl_row(row, C_SEL);
        char p[16], e[16], c[12];
        fmt_price(p, a->price);
        float chg = a->prev_close > 0 ? a->price / a->prev_close - 1 : 0;
        fmt_pct(c, chg);
        fmt_money(e, r_est[ai]);
        int mine = lane_ships(ai, 1);
        gfx_textf(1, row, asset_color(a), -1, "%-11.11s", a->tk);
        gfx_textf(13, row, C_FG, -1, "%7s", p);
        gfx_textf(21, row, pct_color(chg), -1, "%5s", c);
        gfx_textf(27, row, a->util > 0.95f ? C_UP : a->util < 0.75f ? C_DN : C_FG, -1, "%3.0f%%", a->util * 100);
        gfx_textf(32, row, mine ? C_HI : C_DARK, -1, "%3d", mine);
        gfx_textf(36, row, C_DIM, -1, "%3d", lane_ships(ai, 0));
        gfx_textf(41, row, r_est[ai] >= 0 ? C_UP : C_DN, -1, "%11s", e);
    }
    if (n) {
        int ai = routes[U.rsel];
        const Asset *a = &G.a[ai];
        const Lane *l = &G.lane[a->lane];
        int r = 17;
        section(r++, " Selected route");
        gfx_textf(0, r++, C_FG, -1, "%s %s <> %s: %d days%s, %s", COM_NAME[a->com], G.port[l->a].code, G.port[l->b].code,
                  l->days, l->detour > 0.05f ? " +detour" : "", l->choke ? CK_NAME[l->choke] : "open sea");
        char d1[16], s1[16];
        fmt_units(d1, a->supply * a->util);
        fmt_units(s1, a->supply);
        gfx_textf(0, r++, C_DIM, -1, "Cargo %s/day vs fleet %s/day  (%s)", d1, s1, COM_UNIT[a->com]);
        float cg = (G.port[l->a].congestion + G.port[l->b].congestion) / 2;
        gfx_textf(0, r++, C_DIM, -1, "Ports %s %.0f%%  %s %.0f%% congested   30d rate %+.0f%%",
                  G.port[l->a].code, G.port[l->a].congestion * 100, G.port[l->b].code, G.port[l->b].congestion * 100, asset_ret(ai, 30) * 100);
        (void)cg;
        gfx_textf(0, r++, C_DIM, -1, "%s", a->util > 1.0f ? "Short of ships: rates should hold up" : a->util < 0.75f ? "Too many ships: rates under pressure" : "Balanced");
    }
    pu_draw();
}

static void open_buyship(int ai) {
    const Asset *a = &G.a[ai];
    char t[48]; snprintf(t, sizeof t, "Buy a ship for %s", a->tk);
    pu_open(PU_BUYSHIP, ai, t);
    for (int nb = 0; nb < 2; nb++)
        for (int s = 0; s < 4; s++) {
            float price = vessel_price_k(a->com, s, nb), d;
            double leg = leg_estimate(a->com, s, a->lane, SP_ECO, 0, nb ? 1.0f : 0.85f, &d);
            char m[16], e[16]; fmt_money(m, price * 1000.0); fmt_money(e, leg / (2.0 * (d + 2)));
            pu_add(nb * 4 + s, G.op[0].cash >= price * 1000.0, "%-6s %-8s %9s  %9s/day%s", SZ[s], nb ? "newbuild" : "used", m, e, nb ? " 240d" : "");
        }
}

int key_routes(int k) {
    if (pu_key(k)) return 1;
    int n = route_rows();
    if (k == K_UP) { U.rsel = (U.rsel + n - 1) % (n ? n : 1); return 1; }
    if (k == K_DOWN) { U.rsel = (U.rsel + 1) % (n ? n : 1); return 1; }
    if (k == K_PGDN) { U.rsel = U.rsel + 10 < n ? U.rsel + 10 : n - 1; return 1; }
    if (k == K_PGUP) { U.rsel = U.rsel > 10 ? U.rsel - 10 : 0; return 1; }
    if (k == 'o' || k == 'O') { U.rsort = (U.rsort + 1) % 4; return 1; }
    if (k == 'r' || k == 'R') { U.rsort_rev = !U.rsort_rev; return 1; }
    if (!n) return 0;
    int ai = routes[U.rsel];
    if (k == K_ENTER) { U.lcur = G.a[ai].lane; U.amode = AM_LANE; U.screen = SCR_ASSET; return 1; }
    if (k == 'b' || k == 'B') { open_buyship(ai); return 1; }
    if (k == 'g' || k == 'G') { U.cur = ai; U.screen = SCR_CHART; return 1; }
    if (k == 't' || k == 'T') { ticket_open(ai, 1); return 1; }
    return 0;
}

/* ---------------- 5 FLEET ---------------- */
static const int AUTO_STEPS[5] = { 0, 35, 45, 55, 65 };
static const int SP_ORDER[NUM_SP] = { SP_SLOW, SP_ECO, SP_NORMAL, SP_FAST };   /* left to right */

static int sp_pos(int sp) { for (int i = 0; i < NUM_SP; i++) if (SP_ORDER[i] == sp) return i; return 2; }

void scr_fleet(void) {
    int n = player_vessels();
    gfx_rows(2, 1, C_BAR);
    gfx_text(0, 2, "Fleet manager", C_HI, C_BAR);
    if (!n) {
        gfx_text(1, 4, "You own no ships. Buy one from the route", C_FG, -1);
        gfx_text(1, 5, "manager (4, then B on a route) or with", C_FG, -1);
        gfx_text(3, 7, ":buy vessel CNTN AS-EU mid", C_HI, -1);
        pu_draw();
        return;
    }
    double ytd = 0; float cond = 0;
    for (int j = 0; j < n; j++) { ytd += G.v[player_vessel(j)].pnl_ytd; cond += G.v[player_vessel(j)].cond; }
    char m[16]; fmt_money(m, ytd * 1000.0);
    gfx_textf(15, 2, C_DIM, C_BAR, "%d ships, avg cond %.0f%%, year %s", n, cond / n * 100, m);
    if (U.fsel >= n) U.fsel = n - 1;
    if (U.fsel < 0) U.fsel = 0;
    if (U.fsel < U.fscroll) U.fscroll = U.fsel;
    if (U.fsel >= U.fscroll + 10) U.fscroll = U.fsel - 9;
    gfx_rows(3, 1, C_PANEL);
    gfx_text(0, 3, "  # Ship      Cargo Route  Status    Spd  Cond   Year", C_DIM, C_PANEL);
    for (int r = 0; r < 10 && U.fscroll + r < n; r++) {
        int vi = player_vessel(U.fscroll + r), row = 4 + r;
        const Vessel *v = &G.v[vi];
        if (U.fscroll + r == U.fsel) hl_row(row, C_SEL);
        char st[20];
        switch (v->state) {
            case VS_SAIL: snprintf(st, sizeof st, ">%s %dd", G.port[v->port].code, v->eta / 24); break;
            case VS_WAIT: snprintf(st, sizeof st, "queue %s", G.port[v->port].code); break;
            case VS_LOAD: snprintf(st, sizeof st, "load %s", G.port[v->port].code); break;
            case VS_DOCK: snprintf(st, sizeof st, "yard %dd", v->eta / 24); break;
            case VS_BUILD: snprintf(st, sizeof st, "build %dd", v->eta); break;
            default: snprintf(st, sizeof st, "%s", VS_NAME[v->state]);
        }
        fmt_money(m, v->pnl_ytd * 1000.0);
        int cc = v->cond < 0.55f ? C_DN : v->cond < 0.7f ? C_ORANGE : C_UP;
        gfx_textf(0, row, C_FG, -1, "%3d %-8.8s", vi, v->name);
        gfx_textf(13, row, C_DIM, -1, "%s%c", COM_CODE[v->type], SZC[v->size]);
        gfx_textf(19, row, C_FG, -1, "%-6s", G.lane[v->lane].code);
        gfx_textf(26, row, v->state == VS_WAIT ? C_ORANGE : v->state == VS_DOCK ? C_CYAN : C_FG, -1, "%-9.9s", st);
        gfx_textf(36, row, v->speed == SP_FAST ? C_ORANGE : v->speed == SP_NORMAL ? C_FG : C_CYAN, -1, "%-4.4s", SP_NAME[v->speed % NUM_SP]);
        gfx_textf(41, row, cc, -1, "%3.0f%%", v->cond * 100);
        if (v->pending) gfx_text(45, row, "*", C_HI, -1);
        gfx_textf(46, row, pct_color(v->pnl_ytd), -1, "%7s", m);
    }
    /* the selected ship */
    int vi = player_vessel(U.fsel);
    const Vessel *v = &G.v[vi];
    int r = 15;
    section(r++, " Ship");
    gfx_textf(0, r, C_HI, -1, "V%d %s", vi, v->name);
    gfx_textf(16, r++, C_DIM, -1, "%s %s, %u %s, age %d", COM_CODE[v->type], SZ[v->size], (unsigned)v->cap, COM_UNIT[v->type], v->age);
    char rf[48] = ""; int nrf = 0;
    for (int i = 0; i < NUM_RF; i++) if (v->refits & (1 << i)) nrf += snprintf(rf + nrf, sizeof rf - nrf, "%s%s", nrf ? ", " : "", RF_NAME[i]);
    gfx_textf(0, r++, C_DIM, -1, "Refits: %s", nrf ? rf : "none");
    char mk[16]; fmt_money(mk, v->maint_k * 1000.0);
    gfx_textf(0, r++, C_DIM, -1, "Breakdowns %u  late calls %u  yard this year %s", v->breakdowns, v->late, mk);
    char ad[16]; if (v->auto_dock) snprintf(ad, sizeof ad, "below %d%%", v->auto_dock); else snprintf(ad, sizeof ad, "off");
    char dc[16]; fmt_money(dc, drydock_cost_k(v) * 1000.0);
    gfx_textf(0, r++, C_DIM, -1, "Auto dry dock %s  dock now %s %s", ad, dc, v->pending ? "(booked)" : "");
    /* what each speed would net on this lane */
    gfx_text(0, r, "Net a day at each speed:", C_DIM, -1);
    r++;
    for (int i = 0; i < NUM_SP; i++) {
        int sp = SP_ORDER[i]; float d;
        double leg = leg_estimate(v->type, v->size, v->lane, sp, v->refits, v->cond, &d);
        char e[16]; fmt_money(e, leg / (2.0 * (d + 2)));
        gfx_textf((i % 2) * 26, r + i / 2, sp == v->speed ? C_HI : C_DIM, -1, "%c%s %s", sp == v->speed ? '>' : ' ', SP_NAME[sp], e);
    }
    if (v->cond < 0.55f) gfx_text(0, r + 2, "Worn: breakdown risk at sea. Dry dock soon (D).", C_DN, -1);
    pu_draw();
}

static void open_refit(int vi) {
    const Vessel *v = &G.v[vi];
    char t[48]; snprintf(t, sizeof t, "Dry dock V%d %s", vi, v->name);
    pu_open(PU_REFIT, vi, t);
    char m[16]; fmt_money(m, drydock_cost_k(v) * 1000.0);
    pu_add(0, G.op[0].cash >= drydock_cost_k(v) * 1000.0, "Maintenance only      %9s  %2dd cond->100%%", m, drydock_days(0));
    static const char *const WHAT[NUM_RF] = { "fuel -12%", "fuel -15%", "wear -40%", "load -25% time" };
    for (int i = 0; i < NUM_RF; i++) {
        float c = drydock_cost_k(v) + refit_cost_k(v, 1 << i);
        fmt_money(m, c * 1000.0);
        int have = v->refits & (1 << i);
        pu_add(1 << i, !have && G.op[0].cash >= c * 1000.0, "%-13s %-9s%9s  %2dd%s", RF_NAME[i], WHAT[i], m, drydock_days(1 << i), have ? " fitted" : "");
    }
}

static void open_reroute(int vi) {
    const Vessel *v = &G.v[vi];
    char t[48]; snprintf(t, sizeof t, "Route V%d %s (%s)", vi, v->name, COM_CODE[v->type]);
    pu_open(PU_ROUTE, vi, t);
    for (int l = 0; l < G.nlanes; l++) {
        int ai = asset_of(K_RATE, v->type, l, 0);
        if (ai < 0) continue;
        float d; double leg = leg_estimate(v->type, v->size, l, v->speed, v->refits, v->cond, &d);
        char e[16]; fmt_money(e, leg / (2.0 * (d + 2)));
        pu_add(l, l != v->lane, "%-6s util %3.0f%%  %2dd  %9s/day%s", G.lane[l].code, G.a[ai].util * 100, (int)d, e, l == v->lane ? "  (now)" : "");
    }
}

int key_fleet(int k) {
    if (pu_key(k)) return 1;
    int n = player_vessels();
    if (k == K_UP && n) { U.fsel = (U.fsel + n - 1) % n; U.confirm_slot = -1; return 1; }
    if (k == K_DOWN && n) { U.fsel = (U.fsel + 1) % n; U.confirm_slot = -1; return 1; }
    if (!n) return 0;
    int vi = player_vessel(U.fsel);
    Vessel *v = &G.v[vi];
    EV.msg[0] = 0;
    if (k == K_LEFT || k == K_RIGHT) {
        int p = sp_pos(v->speed) + (k == K_LEFT ? -1 : 1);
        if (p < 0 || p >= NUM_SP) return 1;
        result(act_speed(0, vi, SP_ORDER[p]), "Speed not changed");
        return 1;
    }
    if (k == 'd' || k == 'D') { result(act_drydock(0, vi, 0), "No dry dock"); return 1; }
    if (k == 'u' || k == 'U') { open_refit(vi); return 1; }
    if (k == 'r' || k == 'R') { open_reroute(vi); return 1; }
    if (k == 'l' || k == 'L') { result(act_layup(0, vi), "Could not lay up"); return 1; }
    if (k == 'a' || k == 'A') {
        int i = 0; for (int j = 0; j < 5; j++) if (AUTO_STEPS[j] == v->auto_dock) i = j;
        result(act_auto_dock(0, vi, AUTO_STEPS[(i + 1) % 5]), "");
        return 1;
    }
    if (k == K_ENTER) { U.vcur = U.fsel; U.amode = AM_VESSEL; U.screen = SCR_ASSET; return 1; }
    if (k == 'x' || k == 'X') {
        if (U.confirm_slot != 1000 + vi) { U.confirm_slot = 1000 + vi; ui_msg(C_ORANGE, "Press X again to sell V%d %s", vi, v->name); return 1; }
        U.confirm_slot = -1;
        result(act_sell_vessel(0, vi), "Could not sell");
        return 1;
    }
    return 0;
}

/* ---------------- 6 PORTS ---------------- */
static int portlist[MAX_PORTS];

static int my_berths(int p, double *earned, float *calls, float *mult) {
    int n = 0; double e = 0; float c = 0, m = 1;
    for (int i = 0; i < G.nberths; i++) {
        const Berth *b = &G.berth[i];
        if (b->port != p || b->owner != 0) continue;
        n++; e += b->earned; c += b->calls; m = berth_mult(b);
    }
    if (earned) *earned = e;
    if (calls) *calls = c;
    if (mult) *mult = m;
    return n;
}

static int port_rows(void) {
    int n = 0;
    for (int p = 0; p < G.nports; p++) if (my_berths(p, 0, 0, 0)) portlist[n++] = p;
    for (int p = 0; p < G.nports; p++) if (!my_berths(p, 0, 0, 0)) portlist[n++] = p;
    return n;
}

void scr_ports(void) {
    int n = port_rows();
    if (U.psel2 >= n) U.psel2 = n - 1;
    if (U.psel2 < 0) U.psel2 = 0;
    if (U.psel2 < U.pscroll2) U.pscroll2 = U.psel2;
    if (U.psel2 >= U.pscroll2 + 10) U.pscroll2 = U.psel2 - 9;
    int mine = 0; double tot = 0;
    for (int p = 0; p < G.nports; p++) { double e; mine += my_berths(p, &e, 0, 0); tot += e; }
    char m[16]; fmt_money(m, tot * 1000.0);
    gfx_rows(2, 1, C_BAR);
    gfx_text(0, 2, "Port manager", C_HI, C_BAR);
    gfx_textf(14, 2, C_DIM, C_BAR, "%d berth%s, dues this month %s", mine, mine == 1 ? "" : "s", m);
    gfx_rows(3, 1, C_PANEL);
    gfx_text(0, 3, " Port            Brth Crn Cong Que Yours Dues  Month", C_DIM, C_PANEL);
    for (int r = 0; r < 10 && U.pscroll2 + r < n; r++) {
        int p = portlist[U.pscroll2 + r], row = 4 + r;
        const Port *P = &G.port[p];
        if (U.pscroll2 + r == U.psel2) hl_row(row, C_SEL);
        double e; float c, mu; int my = my_berths(p, &e, &c, &mu);
        gfx_textf(0, row, my ? C_HI : C_FG, -1, " %s %-11.11s", P->code, P->name);
        gfx_textf(17, row, C_DIM, -1, "%3d %3d", P->nberths, P->cranes);
        gfx_textf(25, row, cong_color(P->congestion), -1, "%3.0f%%", P->congestion * 100);
        gfx_textf(30, row, C_DIM, -1, "%3.0f", P->queue);
        if (my) {
            fmt_money(m, e * 1000.0);
            gfx_textf(34, row, C_HI, -1, "%3d", my);
            gfx_textf(39, row, mu > 1.05f ? C_ORANGE : mu < 0.95f ? C_CYAN : C_FG, -1, "x%.2f", mu);
            gfx_textf(45, row, C_UP, -1, "%8s", m);
        }
    }
    if (!n) { pu_draw(); return; }
    int p = portlist[U.psel2];
    const Port *P = &G.port[p];
    int r = 15;
    section(r++, " Port");
    gfx_textf(0, r++, C_FG, -1, "%s %s  depth %d %s rep %.0f dues $%.0fk", P->code, P->name, P->depth,
              P->rail ? "rail" : "", P->reputation, P->fee);
    double e; float c, mu; int my = my_berths(p, &e, &c, &mu);
    char bp[16]; fmt_money(bp, berth_price_k(p) * 1000.0);
    int public_free = 0; for (int i = 0; i < G.nberths; i++) if (G.berth[i].port == p && G.berth[i].owner < 0) public_free++;
    if (my) {
        gfx_textf(0, r++, C_DIM, -1, "Your %d berth%s: %.0f calls this month, dues x%.2f", my, my > 1 ? "s" : "", c, mu);
        gfx_text(0, r++, "Higher dues earn more per call but lose calls.", C_DIM, -1);
    } else gfx_textf(0, r++, C_DIM, -1, "You have no berth here.");
    gfx_textf(0, r++, C_DIM, -1, "Public berths for sale %d at %s", public_free, bp);
    if (P->p_store > 0) gfx_textf(0, r++, C_DIM, -1, "Your warehouse %.0fk units, %.0f%% full", P->p_store, P->stored / (P->storage > 1 ? P->storage : 1) * 100);
    for (int i = 0; i < MAX_PROJECTS && r < 23; i++) {
        const Project *pj = &G.pj[i];
        if (pj->active && pj->port == p) gfx_textf(0, r++, pj->owner == 0 ? C_HI : C_DIM, -1, "%s %s: %d days left", pj->owner == 0 ? "Your" : G.op[pj->owner].name, PJ_NAME[pj->kind], pj->done_day - G.day);
    }
    pu_draw();
}

static void open_invest(int p) {
    char t[48]; snprintf(t, sizeof t, "Invest at %s", G.port[p].code);
    pu_open(PU_INVEST, p, t);
    static const char *const WHAT[PJ_VESSEL] = { "+2 cranes, faster", "+100k storage rent", "deeper, big ships", "rail, more cargo", "a new berth" };
    int can = my_berths(p, 0, 0, 0) || G.port[p].authority == 0;
    for (int k = 0; k < PJ_VESSEL; k++) {
        float cost = project_cost_k(k, p);
        char m[16]; fmt_money(m, cost * 1000.0);
        int ok = can && G.op[0].cash >= cost * 1000.0;
        if (k == PJ_DREDGE && G.port[p].depth >= 3) ok = 0;
        if (k == PJ_RAIL && G.port[p].rail) ok = 0;
        pu_add(k, ok, "%-10s %-18s %8s %3dd", PJ_NAME[k], WHAT[k], m, project_days(k));
    }
    if (!can) pu_add(-1, 0, "You need a berth here to invest");
}

int key_ports(int k) {
    if (pu_key(k)) return 1;
    int n = port_rows();
    if (k == K_UP) { U.psel2 = (U.psel2 + n - 1) % (n ? n : 1); U.confirm_slot = -1; return 1; }
    if (k == K_DOWN) { U.psel2 = (U.psel2 + 1) % (n ? n : 1); U.confirm_slot = -1; return 1; }
    if (!n) return 0;
    int p = portlist[U.psel2];
    EV.msg[0] = 0;
    if (k == K_LEFT || k == K_RIGHT) {
        float mu; if (!my_berths(p, 0, 0, &mu)) { ui_msg(C_DIM, "You have no berth at %s", G.port[p].code); return 1; }
        result(act_berth_price(0, p, mu + (k == K_LEFT ? -0.05f : 0.05f)), "");
        return 1;
    }
    if (k == 'b' || k == 'B') { result(act_buy_berth(0, p), "Could not buy a berth"); return 1; }
    if (k == 'i' || k == 'I') { open_invest(p); return 1; }
    if (k == 'x' || k == 'X') {
        int bi = -1; for (int i = 0; i < G.nberths; i++) if (G.berth[i].port == p && G.berth[i].owner == 0) bi = i;
        if (bi < 0) return 1;
        if (U.confirm_slot != 2000 + bi) { U.confirm_slot = 2000 + bi; ui_msg(C_ORANGE, "Press X again to sell BERTH %d at %s", bi, G.port[p].code); return 1; }
        U.confirm_slot = -1;
        result(act_sell_berth(0, bi), "Could not sell");
        return 1;
    }
    if (k == K_ENTER) { U.pcur = p; U.amode = AM_PORT; U.screen = SCR_ASSET; return 1; }
    return 0;
}

/* ---------------- popup choices ---------------- */
static void pu_choose(void) {
    int v = pu.val[pu.sel], t = pu.target, ok = 0;
    switch (pu.kind) {
        case PU_BUYSHIP: ok = act_buy_vessel(0, G.a[t].com, v & 3, G.a[t].lane, v >= 4); break;
        case PU_REFIT: ok = act_drydock(0, t, v); break;
        case PU_ROUTE: ok = act_route(0, t, v); break;
        case PU_INVEST: ok = act_invest(0, v, t); break;
    }
    result(ok, "Not done");
    if (ok) pu.kind = PU_NONE;
}
