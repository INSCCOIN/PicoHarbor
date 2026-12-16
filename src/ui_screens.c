/* Screens 1-6: Market, Asset, Portfolio, News, Log/Tape, Orders. */
#include <string.h>
#include <stdio.h>
#include <math.h>
#include "ui.h"
#include "internal.h"

#define LIST0 4          /* first list row */
#define LISTN 20         /* rows in a list */

static void clamp_sel(int *sel, int *scroll, int n, int rows) {
    if (*sel >= n) *sel = n - 1;
    if (*sel < 0) *sel = 0;
    if (*sel < *scroll) *scroll = *sel;
    if (*sel >= *scroll + rows) *scroll = *sel - rows + 1;
    if (*scroll < 0) *scroll = 0;
}

static int list_key(int k, int *sel, int n) {
    if (k == K_UP) { (*sel)--; if (*sel < 0) *sel = n - 1; return 1; }
    if (k == K_DOWN) { (*sel)++; if (*sel >= n) *sel = 0; return 1; }
    if (k == K_PGUP) { *sel -= LISTN; if (*sel < 0) *sel = 0; return 1; }
    if (k == K_PGDN) { *sel += LISTN; if (*sel >= n) *sel = n - 1; return 1; }
    if (k == K_HOME) { *sel = 0; return 1; }
    if (k == K_END) { *sel = n - 1; return 1; }
    return 0;
}

int player_vessels(void) { int n = 0; for (int i = 0; i < G.nvessels; i++) if (G.v[i].owner == 0) n++; return n; }
int player_vessel(int k) {
    for (int i = 0; i < G.nvessels; i++) if (G.v[i].owner == 0 && k-- == 0) return i;
    return -1;
}

static void toggle_watch(int ai) {
    for (int k = 0; k < G.nwatch; k++) if (G.watch[k] == ai) {
        memmove(&G.watch[k], &G.watch[k + 1], (size_t)(G.nwatch - k - 1));
        G.nwatch--;
        ui_msg(C_DIM, "%s removed from the watchlist", G.a[ai].tk);
        return;
    }
    if (G.nwatch >= MAX_WATCH) { ui_msg(C_DN, "The watchlist is full"); return; }
    G.watch[G.nwatch++] = (uint8_t)ai;
    ui_msg(C_UP, "%s added to the watchlist", G.a[ai].tk);
}

/* ===================== 1 MARKET ===================== */
static const char *const FILTER_NAME[NUM_F] = { "All", "Rates", "Slots", "Fuel+fut", "Index", "Watch" };
static const char *const SORT_NAME[NUM_SORT] = { "list", "day %", "20d %", "volume", "price", "util/cong" };
static int mlist[MAX_ASSETS];

static void market_instruments(void) {
    int n = visible_assets(mlist);
    clamp_sel(&U.msel, &U.mscroll, n, LISTN);
    gfx_rows(2, 1, C_BAR);
    gfx_textf(0, 2, C_HI, C_BAR, "%s", FILTER_NAME[U.filter]);
    gfx_textf(10, 2, C_DIM, C_BAR, "sort: %s %s", SORT_NAME[U.sort], U.sort_rev ? "(rev)" : "");
    gfx_textf(40, 2, C_DIM, C_BAR, "%d listed", n);
    gfx_rows(3, 1, C_PANEL);
    gfx_text(0, 3, " Instrument        Last   Day%   20d%   Vol  Util", C_DIM, C_PANEL);
    extern float asset_congestion(int);
    for (int r = 0; r < LISTN && U.mscroll + r < n; r++) {
        int i = mlist[U.mscroll + r], row = LIST0 + r;
        const Asset *a = &G.a[i];
        if (U.mscroll + r == U.msel) hl_row(row, C_SEL);
        if (G.ppos[i]) gfx_text(0, row, G.ppos[i] > 0 ? "L" : "S", G.ppos[i] > 0 ? C_UP : C_DN, -1);
        gfx_text(1, row, a->tk, asset_color(a), -1);
        char p[16], c1[12], c2[12], v[12];
        fmt_price(p, a->price);
        float d = a->price / a->prev_close - 1, m = asset_ret(i, 20);
        fmt_pct(c1, d); fmt_pct(c2, m);
        fmt_units(v, a->vol_today);
        gfx_textf(14, row, C_FG, -1, "%9s", p);
        gfx_textf(24, row, pct_color(d), -1, "%7s", c1);
        gfx_textf(31, row, pct_color(m), -1, "%7s", c2);
        gfx_textf(38, row, C_DIM, -1, "%6s", v);
        if (a->kind == K_RATE) gfx_textf(45, row, a->util > 1 ? C_DN : a->util < 0.7f ? C_CYAN : C_FG, -1, "%4.0f%%", a->util * 100);
        else if (a->kind == K_SLOT) { float c = G.port[a->port].congestion; gfx_textf(45, row, cong_color(c), -1, "c%3.0f", c * 100); }
        if (a->key) gfx_text(51, row, "o", C_MAG, -1);
        if (G.reveal) gfx_text(52, row, a->fair > a->price ? "+" : "-", C_MAG, -1);
    }
    if (!n) gfx_text(2, LIST0 + 1, U.filter == F_WATCH ? "Watchlist empty: W adds the selected instrument" : "Nothing listed here", C_DIM, -1);
}

static void market_lanes(void) {
    gfx_rows(2, 1, C_BAR);
    gfx_text(0, 2, "Lanes: utilisation, congestion, disruption", C_HI, C_BAR);
    gfx_rows(3, 1, C_PANEL);
    gfx_text(0, 3, " Lane  From To  Days Ck      Detour Cong Rates", C_DIM, C_PANEL);
    clamp_sel(&U.msel, &U.mscroll, G.nlanes, LISTN);
    for (int l = 0; l < G.nlanes; l++) {
        const Lane *L = &G.lane[l];
        int row = LIST0 + l;
        if (l == U.msel) hl_row(row, C_SEL);
        float cg = (G.port[L->a].congestion + G.port[L->b].congestion) / 2;
        gfx_text(1, row, L->code, C_HI, -1);
        gfx_textf(7, row, C_FG, -1, "%s %s", G.port[L->a].code, G.port[L->b].code);
        gfx_textf(16, row, C_FG, -1, "%3.0f", L->days * (1 + L->detour));
        gfx_text(21, row, CK_NAME[L->choke], L->choke && G.ec.choke[L->choke] > 0 ? C_DN : C_DIM, -1);
        gfx_textf(29, row, L->detour > 0.05f ? C_DN : C_DIM, -1, "%+4.0f%%", L->detour * 100);
        gfx_textf(35, row, cong_color(cg), -1, "%3.0f", cg * 100);
        int col = 40;
        for (int i = 0; i < G.nassets && col < 52; i++) {
            const Asset *a = &G.a[i];
            if (a->kind != K_RATE || a->lane != l) continue;
            float d = a->price / a->prev_close - 1;
            gfx_text(col, row, COM_CODE[a->com], pct_color(d), -1);
            col += (int)strlen(COM_CODE[a->com]) + 1;
        }
    }
}

static void market_ports(void) {
    gfx_rows(2, 1, C_BAR);
    gfx_text(0, 2, "Ports: berths, queues, congestion", C_HI, C_BAR);
    gfx_rows(3, 1, C_PANEL);
    gfx_text(0, 3, " Port Name         Rg Brth Crn Queue Cong Occ Rep", C_DIM, C_PANEL);
    clamp_sel(&U.msel, &U.mscroll, G.nports, LISTN);
    for (int r = 0; r < LISTN && U.mscroll + r < G.nports; r++) {
        int p = U.mscroll + r, row = LIST0 + r;
        const Port *P = &G.port[p];
        if (p == U.msel) hl_row(row, C_SEL);
        int mine = 0; for (int b = 0; b < G.nberths; b++) if (G.berth[b].port == p && G.berth[b].owner == 0) mine++;
        gfx_text(1, row, P->code, mine ? C_HI : P->hub ? C_FG : C_LIGHT, -1);
        gfx_textf(5, row, C_FG, -1, "%-12.12s", P->name);
        gfx_text(18, row, REG_CODE[P->region], C_DIM, -1);
        gfx_textf(21, row, C_FG, -1, "%3d", P->nberths);
        gfx_textf(25, row, C_DIM, -1, "%3d", P->cranes);
        gfx_textf(29, row, P->queue > 1 ? C_ORANGE : C_DIM, -1, "%5.1f", P->queue);
        gfx_textf(35, row, cong_color(P->congestion), -1, "%3.0f", P->congestion * 100);
        gfx_textf(39, row, C_DIM, -1, "%3.0f", P->occ * 100);
        gfx_textf(43, row, C_FG, -1, "%3.0f", P->reputation);
        if (P->strike_days) gfx_text(47, row, "STRK", C_DN, -1);
        else if (P->storm_days) gfx_text(47, row, "STRM", C_ORANGE, -1);
        else if (mine) gfx_textf(47, row, C_HI, -1, "you%d", mine);
    }
}

void scr_market(void) {
    if (U.mview == 1) market_lanes();
    else if (U.mview == 2) market_ports();
    else market_instruments();
}

int key_market(int k) {
    int n = U.mview == 1 ? G.nlanes : U.mview == 2 ? G.nports : visible_assets(mlist);
    if (list_key(k, &U.msel, n)) return 1;
    if (k == 'v' || k == 'V') { U.mview = (U.mview + 1) % 3; U.msel = U.mscroll = 0; return 1; }
    if (k == 'q' || k == 'Q') { U.screen = SCR_HEAT; return 1; }
    if (U.mview == 1 && k == K_ENTER && n) { U.lcur = U.msel; U.amode = AM_LANE; U.screen = SCR_ASSET; return 1; }
    if (U.mview == 2 && k == K_ENTER && n) { U.pcur = U.msel; U.amode = AM_PORT; U.screen = SCR_ASSET; return 1; }
    if (U.mview) return 0;
    if (k == 't' || k == 'T') { U.filter = (U.filter + 1) % NUM_F; U.msel = U.mscroll = 0; return 1; }
    if (k == 'o' || k == 'O') { U.sort = (U.sort + 1) % NUM_SORT; return 1; }
    if (k == 'r' || k == 'R') { U.sort_rev = !U.sort_rev; return 1; }
    if (!n) return 0;
    int ai = mlist[U.msel < n ? U.msel : 0];
    if (k == K_ENTER) { ui_goto_asset(ai); return 1; }
    if (k == 'w' || k == 'W') { toggle_watch(ai); return 1; }
    if (k == 'b' || k == 'B') { ticket_open(ai, 1); return 1; }
    if (k == 's' || k == 'S') { ticket_open(ai, -1); return 1; }
    if (k == 'g' || k == 'G') { U.cur = ai; U.screen = SCR_CHART; return 1; }
    return 0;
}

/* ===================== 2 ASSET ===================== */
static const int RANGES[4] = { 30, 60, 90, HIST - 1 };

static void draw_book(int col, int row, int ai) {
    const Book *b = &G.book[ai];
    gfx_text(col, row, "  Bid size  Price", C_DIM, -1);
    for (int i = 4; i >= 0; i--) {
        int r = row + 1 + (4 - i);
        if (i < b->na) {
            char p[16], q[12]; fmt_price(p, b->ask[i].px); fmt_units(q, b->ask[i].qty);
            gfx_textf(col, r, b->ask[i].owner == 0 ? C_HI : C_DN, -1, "%c%7s %8s", b->ask[i].owner == 0 ? '*' : ' ', q, p);
        }
    }
    for (int i = 0; i < 5; i++) {
        int r = row + 6 + i;
        if (i < b->nb) {
            char p[16], q[12]; fmt_price(p, b->bid[i].px); fmt_units(q, b->bid[i].qty);
            gfx_textf(col, r, b->bid[i].owner == 0 ? C_HI : C_UP, -1, "%c%7s %8s", b->bid[i].owner == 0 ? '*' : ' ', q, p);
        }
    }
}

static void asset_position(int row, int ai) {
    const Asset *a = &G.a[ai];
    double pos = G.ppos[ai];
    if (!pos) { gfx_text(0, row, "No position. B buy / S sell, or : for a command", C_DIM, -1); return; }
    char q[16], av[16], pl[16];
    fmt_units(q, pos); fmt_price(av, (float)G.pavg[ai]);
    double p = (a->price - G.pavg[ai]) * pos;
    fmt_money(pl, p);
    gfx_textf(0, row, pos > 0 ? C_UP : C_DN, -1, "%s %s @ %s", pos > 0 ? "Long" : "Short", q, av);
    gfx_textf(28, row, pct_color((float)p), -1, "P&L %s", pl);
}

static void asset_instr(void) {
    const Asset *a = &G.a[U.cur];
    int ai = U.cur;
    char p[16], c[12];
    fmt_price(p, a->price); fmt_pct(c, a->price / a->prev_close - 1);
    gfx_rows(2, 1, C_BAR);
    gfx_text(0, 2, a->tk, asset_color(a), C_BAR);
    gfx_textf(16, 2, C_FG, C_BAR, "%s", p);
    gfx_textf(26, 2, pct_color(a->price / a->prev_close - 1), C_BAR, "%s", c);
    gfx_textf(34, 2, C_DIM, C_BAR, "%s%s", KIND_NAME[a->kind], a->key ? " +opt" : "");
    char lo[16], hi[16]; fmt_price(lo, a->lo); fmt_price(hi, a->hi);
    gfx_textf(0, 3, C_DIM, -1, "Day %s-%s  vol %.0f%%/yr  %dd chart%s", lo, hi, a->sigma * sqrtf(DAYS_PER_YEAR) * 100, RANGES[U.range], U.candles ? "" : " (line)");
    draw_chart(0, ROWY(4), 33 * CW, 11 * CH, ai, RANGES[U.range], U.candles, 1);
    draw_book(34, 4, ai);
    int r = 15;
    extern float asset_congestion(int);
    section(r++, " Fundamentals");
    switch (a->kind) {
        case K_RATE: {
            const Lane *l = &G.lane[a->lane];
            gfx_textf(0, r++, C_FG, -1, "%s on %s %s>%s %dd %s", COM_NAME[a->com], l->code, G.port[l->a].code, G.port[l->b].code, l->days, l->choke ? CK_NAME[l->choke] : "");
            gfx_textf(0, r, C_DIM, -1, "Util");
            draw_bar(5, r, 12, a->util / 1.3f, a->util > 1 ? C_DN : C_UP);
            gfx_textf(18, r++, C_FG, -1, "%3.0f%%  demand %s x%.2f  fuel %.0f", a->util * 100, SEC_NAME[COM_SECTOR[a->com]], com_demand(a->com), G.ec.fuel);
            gfx_textf(0, r++, C_DIM, -1, "Cong %3.0f%%  detour %+.0f%%  ships %.0f%s/d", asset_congestion(ai) * 100, l->detour * 100, a->supply, COM_UNIT[a->com]);
            break;
        }
        case K_SLOT: {
            const Port *P = &G.port[a->port];
            gfx_textf(0, r++, C_FG, -1, "%s (%s) %d berths, %d cranes", P->name, REG_NAME[P->region], P->nberths, P->cranes);
            gfx_textf(0, r, C_DIM, -1, "Cong");
            draw_bar(5, r, 12, P->congestion / 1.5f, cong_color(P->congestion));
            gfx_textf(18, r++, C_FG, -1, "%3.0f%% queue %.1f occ %.0f%%", P->congestion * 100, P->queue, P->occ * 100);
            gfx_textf(0, r++, C_DIM, -1, "Rep %.0f  dues %s%.0fk/call %s", P->reputation, "$", P->fee, P->strike_days ? "STRIKE" : P->storm_days ? "STORM" : "");
            break;
        }
        case K_FUEL: case K_FUT: {
            gfx_textf(0, r++, C_FG, -1, "Bunker %.0f  fair %.0f  inventory %+.2f", G.ec.fuel, G.ec.fuel_fair, G.ec.fuel_inv);
            gfx_textf(0, r++, C_DIM, -1, "Curve 3M %.0f 6M %.0f 12M %.0f  Hormuz %s", fuel_fwd(3), fuel_fwd(6), fuel_fwd(12), G.ec.choke[CK_HORMUZ] > 0 ? "DISRUPTED" : "open");
            if (a->kind == K_FUT) { char u[16]; fmt_price(u, G.a[a->under].price); gfx_textf(0, r++, C_DIM, -1, "Underlying %s %s, %d-month constant maturity", G.a[a->under].tk, u, a->tenor); }
            break;
        }
        default:
            gfx_textf(0, r++, C_FG, -1, "World trade index %.3f  fuel %.0f", G.ec.trade_idx, G.ec.fuel);
            gfx_textf(0, r++, C_DIM, -1, "Weighted geometric mean of its lane rates");
            break;
    }
    /* what moved the fair value since yesterday's close */
    char line[64]; int n = 0;
    n += snprintf(line + n, sizeof line - n, "Today: ");
    for (int k = 0; k < NUM_DR && n < 52; k++) {
        float d = a->drv[k] - a->drv_prev[k];
        if (fabsf(d) < 0.005f) continue;
        n += snprintf(line + n, sizeof line - n, "%s %+.0f%% ", DR_NAME[k], d * 100);
    }
    if (n == 7) snprintf(line + n, sizeof line - n, "fundamentals steady");
    gfx_text(0, r++, line, C_LIGHT, -1);
    while (r < 22) r++;
    asset_position(22, ai);
    if (G.reveal) { char f[16]; fmt_price(f, a->fair); gfx_textf(36, 23, C_MAG, -1, "fair %s", f); }
}

static void asset_vessel(void) {
    int n = player_vessels();
    gfx_rows(2, 1, C_BAR);
    if (!n) {
        gfx_text(0, 2, "Vessels", C_HI, C_BAR);
        gfx_text(1, 4, "You own no ships yet.", C_FG, -1);
        gfx_text(1, 6, "Buy one second-hand (sails at once) or new", C_DIM, -1);
        gfx_text(1, 7, "(delivered in 240 days) from the command line:", C_DIM, -1);
        gfx_text(3, 9, ":buy vessel CNTN AS-EU", C_HI, -1);
        gfx_text(3, 10, ":buy vessel DRYB AS-OC large new", C_HI, -1);
        gfx_text(1, 12, "Sizes: feeder mid large mega. Then route, lay up,", C_DIM, -1);
        gfx_text(1, 13, "or assign it a berth you own:", C_DIM, -1);
        gfx_text(3, 14, ":assign BERTH 3 to VESSEL 14", C_HI, -1);
        return;
    }
    if (U.vcur >= n) U.vcur = n - 1;
    int vi = player_vessel(U.vcur);
    const Vessel *v = &G.v[vi];
    const Lane *l = &G.lane[v->lane];
    static const char *const SZ[4] = { "feeder", "mid", "large", "mega" };
    gfx_textf(0, 2, C_HI, C_BAR, "VESSEL %d %s", vi, v->name);
    gfx_textf(26, 2, C_DIM, C_BAR, "%d of %d  %s %s", U.vcur + 1, n, COM_CODE[v->type], SZ[v->size]);
    int ai = asset_of(K_RATE, v->type, v->lane, 0);
    if (ai >= 0) draw_chart(0, ROWY(3), 33 * CW, 9 * CH, ai, RANGES[U.range], U.candles, 0);
    int c = 34, r = 3;
    char m[16];
    gfx_textf(c, r++, C_FG, -1, "%s %s", VS_NAME[v->state], v->lay ? "(lay)" : "");
    gfx_textf(c, r++, C_DIM, -1, "Lane %s", l->code);
    gfx_textf(c, r++, C_DIM, -1, "%s %s", v->state == VS_SAIL ? "To" : "At", G.port[v->port].code);
    if (v->state == VS_SAIL || v->state == VS_LOAD || v->state == VS_BUILD)
        gfx_textf(c, r++, C_DIM, -1, "ETA %dd %dh", v->state == VS_BUILD ? v->eta : v->eta / 24, v->state == VS_BUILD ? 0 : v->eta % 24);
    if (v->state == VS_WAIT) gfx_textf(c, r++, C_ORANGE, -1, "Queued %dh", v->wait_h);
    gfx_textf(c, r++, C_DIM, -1, "Cap %u %s", (unsigned)v->cap, COM_UNIT[v->type]);
    gfx_textf(c, r++, C_DIM, -1, "Load %.0f%%", v->load * 100);
    if (v->berth >= 0) gfx_textf(c, r++, C_DIM, -1, "At BERTH %d", v->berth);
    if (v->pref_berth >= 0) gfx_textf(c, r++, C_HI, -1, "Assigned B%d", v->pref_berth);
    r = 12;
    section(r++, " Economics");
    float rate = vessel_rate(v);
    extern const float COM_BASE[];
    float days = l->days * (1 + l->detour);
    double rev = (double)v->cap * (ai >= 0 ? fminf(G.a[ai].util, 1.0f) : 0.8f) * rate;
    double fuel = (double)v->cap * COM_BASE[v->type] / 20.0 * 0.2 / 600.0 * G.ec.fuel * days;
    double opex = (double)v->cap * COM_BASE[v->type] / 20.0 * 0.42 * (days + 2);
    char a1[16], a2[16], a3[16], a4[16];
    fmt_money(a1, rev); fmt_money(a2, fuel); fmt_money(a3, opex); fmt_money(a4, rev - fuel - opex);
    gfx_textf(0, r++, C_FG, -1, "Next leg at spot: revenue %s", a1);
    gfx_textf(0, r++, C_DIM, -1, "  fuel %s  running %s  =", a2, a3);
    gfx_textf(2, r++, pct_color((float)(rev - fuel - opex)), -1, "net %s per leg (%.0f days)", a4, days);
    fmt_money(m, v->pnl_leg * 1000.0); gfx_textf(0, r++, pct_color(v->pnl_leg), -1, "Last leg %s", m);
    fmt_money(m, v->pnl_ytd * 1000.0); gfx_textf(24, r - 1, pct_color(v->pnl_ytd), -1, "This year %s", m);
    fmt_money(m, v->value * 1000.0);
    gfx_textf(0, r++, C_FG, -1, "Value %s  age %dy  condition %.0f%%", m, v->age, v->cond * 100);
    gfx_textf(0, r++, C_DIM, -1, "Voyages %u, late %u. Reliability %.0f", v->voyages, v->late, G.op[0].reliability);
    draw_keys(0, 22, "</>:ship :route :layup :sell :assign");
}

static void asset_port(void) {
    if (U.pcur >= G.nports) U.pcur = 0;
    int p = U.pcur;
    const Port *P = &G.port[p];
    gfx_rows(2, 1, C_BAR);
    gfx_textf(0, 2, C_HI, C_BAR, "%s %s", P->code, P->name);
    gfx_textf(22, 2, C_DIM, C_BAR, "%s %s%s", REG_NAME[P->region], P->hub ? "hub" : "", P->authority == 0 ? " (your port)" : "");
    int si = asset_of(K_SLOT, 0, 0, p);
    if (si >= 0) draw_chart(0, ROWY(3), 30 * CW, 8 * CH, si, RANGES[U.range], U.candles, 0);
    int c = 31, r = 3;
    gfx_textf(c, r++, cong_color(P->congestion), -1, "Congestion %3.0f%%", P->congestion * 100);
    gfx_textf(c, r++, C_DIM, -1, "Queue %.1f  occ %.0f%%", P->queue, P->occ * 100);
    gfx_textf(c, r++, C_DIM, -1, "Cranes %d  depth %d%s", P->cranes, P->depth, P->rail ? " rail" : "");
    gfx_textf(c, r++, C_DIM, -1, "Store %.0f/%.0fk", P->stored, P->storage);
    if (P->p_store > 0) gfx_textf(c, r++, C_HI, -1, "Yours %.0fk units", P->p_store);
    gfx_textf(c, r++, C_DIM, -1, "Rep %.0f dues $%.0fk", P->reputation, P->fee);
    char bp[16]; fmt_money(bp, berth_price_k(p) * 1000.0);
    gfx_textf(c, r++, C_DIM, -1, "Berth %s", bp);
    if (P->strike_days) gfx_textf(c, r++, C_DN, -1, "STRIKE %dd", P->strike_days);
    if (P->storm_days) gfx_textf(c, r++, C_ORANGE, -1, "STORM %dd", P->storm_days);
    r = 11;
    section(r++, " Berth Owner              Docked        Calls Earned");
    for (int b = 0; b < G.nberths && r < 22; b++) {
        const Berth *B = &G.berth[b];
        if (B->port != p) continue;
        const char *own = B->owner == 0 ? "You" : B->owner > 0 ? G.op[B->owner].name : "Public";
        gfx_textf(0, r, B->owner == 0 ? C_HI : C_FG, -1, " %3d  %-18.18s", b, own);
        if (B->vessel >= 0) gfx_textf(25, r, G.v[B->vessel].owner == 0 ? C_HI : C_DIM, -1, "%-12.12s", G.v[B->vessel].name);
        else gfx_text(25, r, "-", C_DIM, -1);
        gfx_textf(38, r, C_DIM, -1, "%5.0f %5.0fk", B->calls, B->earned);
        if (B->reserved >= 0) gfx_text(52, r, "R", C_HI, -1);
        r++;
    }
    for (int i = 0; i < MAX_PROJECTS && r < 22; i++) {
        const Project *pj = &G.pj[i];
        if (!pj->active || pj->port != p) continue;
        gfx_textf(0, r++, pj->owner == 0 ? C_HI : C_DIM, -1, " %s by %s: %d days left", PJ_NAME[pj->kind], pj->owner == 0 ? "you" : G.op[pj->owner].name, pj->done_day - G.day);
    }
    draw_keys(0, 22, "</>:port :buy berth :invest crane");
    gfx_textf(34, 22, C_DIM, -1, "%d of %d", p + 1, G.nports);
}

static void asset_lane(void) {
    if (U.lcur >= G.nlanes) U.lcur = 0;
    const Lane *l = &G.lane[U.lcur];
    gfx_rows(2, 1, C_BAR);
    gfx_textf(0, 2, C_HI, C_BAR, "LANE %s", l->code);
    gfx_textf(12, 2, C_FG, C_BAR, "%s %s > %s %s", G.port[l->a].code, G.port[l->a].name, G.port[l->b].code, G.port[l->b].name);
    int first = -1;
    for (int i = 0; i < G.nassets; i++) if (G.a[i].kind == K_RATE && G.a[i].lane == U.lcur) { first = i; break; }
    if (first >= 0) draw_chart(0, ROWY(3), SCR_W, 8 * CH, first, RANGES[U.range], U.candles, 0);
    int r = 11;
    gfx_textf(0, r++, C_FG, -1, "%d days one way  +%.0f%% detour  via %s", l->days, l->detour * 100, l->choke ? CK_NAME[l->choke] : "open sea");
    float pol = lane_policy(U.lcur);
    if (pol < 1) gfx_textf(0, r++, C_DN, -1, "Tariffs/sanctions cut cargo by %.0f%%", (1 - pol) * 100);
    section(r++, " Rate          Last    Day%  Util  Ships  Yours");
    for (int i = 0; i < G.nassets && r < 22; i++) {
        const Asset *a = &G.a[i];
        if (a->kind != K_RATE || a->lane != U.lcur) continue;
        int ships = 0, mine = 0;
        for (int v = 0; v < G.nvessels; v++) if (G.v[v].owner >= 0 && G.v[v].lane == U.lcur && G.v[v].type == a->com) { ships++; if (G.v[v].owner == 0) mine++; }
        char p[16], c[12]; fmt_price(p, a->price); fmt_pct(c, a->price / a->prev_close - 1);
        gfx_textf(1, r, asset_color(a), -1, "%-12s", a->tk);
        gfx_textf(13, r, C_FG, -1, "%8s %7s %4.0f%% %5d %5d", p, c, a->util * 100, ships, mine);
        r++;
    }
    draw_keys(0, 22, "</>:lane Ent:first rate");
}

void scr_asset(void) {
    switch (U.amode) {
        case AM_VESSEL: asset_vessel(); break;
        case AM_PORT: asset_port(); break;
        case AM_LANE: asset_lane(); break;
        default: asset_instr(); break;
    }
    static const char *const AMN[NUM_AM] = { "Instrument", "Vessel", "Port", "Lane" };
    gfx_textf(42, 23, C_DIM, -1, "V:%s", AMN[U.amode]);
}

int key_asset(int k) {
    if (k == 'v' || k == 'V') { U.amode = (U.amode + 1) % NUM_AM; return 1; }
    if (k == '[') { U.range = (U.range + 3) % 4; return 1; }
    if (k == ']') { U.range = (U.range + 1) % 4; return 1; }
    if (k == 'c' || k == 'C') { U.candles = !U.candles; return 1; }
    int dir = k == K_LEFT || k == '<' || k == ',' ? -1 : k == K_RIGHT || k == '>' ? 1 : 0;
    switch (U.amode) {
        case AM_VESSEL: { int n = player_vessels(); if (dir && n) { U.vcur = (U.vcur + dir + n) % n; return 1; } return 0; }
        case AM_PORT: if (dir) { U.pcur = (U.pcur + dir + G.nports) % G.nports; return 1; }
            if (k == K_ENTER) { int si = asset_of(K_SLOT, 0, 0, U.pcur); if (si >= 0) ui_goto_asset(si); return 1; }
            return 0;
        case AM_LANE: if (dir) { U.lcur = (U.lcur + dir + G.nlanes) % G.nlanes; return 1; }
            if (k == K_ENTER) { for (int i = 0; i < G.nassets; i++) if (G.a[i].kind == K_RATE && G.a[i].lane == U.lcur) { ui_goto_asset(i); break; } return 1; }
            return 0;
    }
    if (dir) { step_asset(dir); return 1; }
    if (k == K_UP || k == K_DOWN) { step_asset(k == K_UP ? -1 : 1); return 1; }
    if (k == 'b' || k == 'B') { ticket_open(U.cur, 1); return 1; }
    if (k == 's' || k == 'S') { ticket_open(U.cur, -1); return 1; }
    if (k == 'g' || k == 'G') { U.screen = SCR_CHART; return 1; }
    if (k == 'w' || k == 'W') { toggle_watch(U.cur); return 1; }
    if (k == 'o' || k == 'O') {
        if (!G.a[U.cur].key) { ui_msg(C_DIM, "No options on %s (o marks those that have them)", G.a[U.cur].tk); return 1; }
        if (!CFG.f_options) { ui_msg(C_DIM, "Options are off in Settings"); return 1; }
        U.screen = SCR_CHAIN; return 1;
    }
    if (k == 'a' || k == 'A') {
        U.cmd_on = 1; U.cmd_hsel = -1;
        U.cmd_len = snprintf(U.cmd, sizeof U.cmd, "alert %s > ", G.a[U.cur].tk);
        return 1;
    }
    return 0;
}

/* ===================== 3 PORTFOLIO ===================== */
static int plist[MAX_ASSETS + MAX_OPTS];
static int port_rows(void) {
    int n = 0;
    switch (U.pview) {
        case 0: for (int i = 0; i < G.nassets; i++) if (G.ppos[i]) plist[n++] = i; break;
        case 1: for (int i = 0; i < G.nvessels; i++) if (G.v[i].owner == 0) plist[n++] = i; break;
        case 2: for (int i = 0; i < G.nberths; i++) if (G.berth[i].owner == 0) plist[n++] = i; break;
        case 3: for (int i = 0; i < MAX_OPTS; i++) if (G.opt[i].active) plist[n++] = i; break;
    }
    return n;
}

void scr_port(void) {
    double eq = equity_of(0), cash = G.op[0].cash, lv = player_long_value(), sv = player_short_value();
    double fv = fleet_value(0), mr = margin_required(), bp = buying_power();
    char a[16], b[16];
    gfx_rows(2, 1, C_BAR);
    fmt_money(a, eq);
    gfx_textf(0, 2, C_HI, C_BAR, "Net worth %s", a);
    fmt_pct(b, (float)(eq / G.start_cash - 1));
    gfx_textf(22, 2, pct_color((float)(eq / G.start_cash - 1)), C_BAR, "%s", b);
    gfx_textf(31, 2, C_DIM, C_BAR, "rank %d/%d", league_rank(0), G.nops);
    fmt_money(a, cash); fmt_money(b, bp);
    gfx_textf(0, 3, C_FG, -1, "Cash %-12s Buying power %s", a, b);
    fmt_money(a, lv); fmt_money(b, sv);
    gfx_textf(0, 4, C_FG, -1, "Long %-12s Short %s", a, b);
    fmt_money(a, fv); fmt_money(b, mr);
    gfx_textf(0, 5, C_FG, -1, "Ships+berths %-9s Margin req %s", a, b);
    if (G.margin_call) gfx_textf(42, 5, C_DN, -1, "CALL %dd", G.margin_call);
    fmt_money(a, G.realized); fmt_money(b, G.op_income);
    gfx_textf(0, 6, C_DIM, -1, "Realized %-10s Operating %s  util %.0f%%", a, b, player_utilization() * 100);
    static const char *const PV[4] = { " Positions", " Fleet", " Berths & projects", " Options" };
    gfx_rows(7, 1, C_PANEL);
    gfx_text(0, 7, PV[U.pview], C_HI, C_PANEL);
    gfx_text(22, 7, "P:view A:analytics", C_DIM, C_PANEL);
    int n = port_rows();
    clamp_sel(&U.psel, &U.pscroll, n, 15);
    int r0 = 8;
    if (!n) {
        static const char *const EMPTY[4] = { "No positions. Buy or sell from the Market (1).", "No ships. Try :buy vessel CNTN <lane>",
                                              "No berths. Try :buy berth <port code>", "No options. O on an asset with options." };
        gfx_text(1, r0 + 1, EMPTY[U.pview], C_DIM, -1);
    }
    for (int r = 0; r < 15 && U.pscroll + r < n; r++) {
        int i = plist[U.pscroll + r], row = r0 + r;
        if (U.pscroll + r == U.psel) hl_row(row, C_SEL);
        char q[16], p1[16], p2[16], m[16];
        switch (U.pview) {
            case 0: {
                const Asset *A = &G.a[i];
                double pos = G.ppos[i], pl = (A->price - G.pavg[i]) * pos;
                fmt_units(q, pos); fmt_price(p1, (float)G.pavg[i]); fmt_price(p2, A->price); fmt_money(m, pl);
                gfx_textf(0, row, asset_color(A), -1, " %-13s", A->tk);
                gfx_textf(14, row, pos > 0 ? C_UP : C_DN, -1, "%8s", q);
                gfx_textf(23, row, C_DIM, -1, "%8s %8s", p1, p2);
                gfx_textf(41, row, pct_color((float)pl), -1, "%11s", m);
                break;
            }
            case 1: {
                const Vessel *v = &G.v[i];
                fmt_money(m, v->pnl_ytd * 1000.0);
                gfx_textf(0, row, C_FG, -1, " V%-3d %-11.11s %-4s %-5s", i, v->name, COM_CODE[v->type], G.lane[v->lane].code);
                gfx_textf(29, row, v->state == VS_WAIT ? C_ORANGE : v->state == VS_LAID ? C_DIM : C_FG, -1, "%-8s", VS_NAME[v->state]);
                gfx_textf(38, row, pct_color(v->pnl_ytd), -1, "%10s", m);
                break;
            }
            case 2: {
                const Berth *B = &G.berth[i];
                gfx_textf(0, row, C_FG, -1, " BERTH %-3d %s %-12.12s", i, G.port[B->port].code, G.port[B->port].name);
                gfx_textf(29, row, C_DIM, -1, "%3.0f calls %5.0fk", B->calls, B->earned);
                if (B->reserved >= 0) gfx_textf(48, row, C_HI, -1, "V%d", B->reserved);
                break;
            }
            case 3: {
                const OptPos *o = &G.opt[i];
                float mk = opt_mark(o);
                fmt_price(p1, o->strike); fmt_price(p2, mk); fmt_money(m, (double)(mk - o->cost) * o->qty * OPT_LOT);
                gfx_textf(0, row, C_FG, -1, " %-11.11s %s %-7s", G.a[o->ai].tk, o->put ? "P" : "C", p1);
                gfx_textf(23, row, o->qty > 0 ? C_UP : C_DN, -1, "%+5.0f", o->qty);
                gfx_textf(29, row, C_DIM, -1, "%3dd %7s", o->expiry - G.day, p2);
                gfx_textf(41, row, pct_color((mk - o->cost) * o->qty), -1, "%11s", m);
                break;
            }
        }
    }
    if (U.pview == 2) {   /* projects under way */
        int r = r0 + (n < 10 ? n + 1 : 11);
        for (int i = 0; i < MAX_PROJECTS && r < 23; i++) {
            const Project *pj = &G.pj[i];
            if (!pj->active || pj->owner != 0) continue;
            gfx_textf(1, r++, C_HI, -1, "%s at %s: ready in %d days", PJ_NAME[pj->kind], G.port[pj->port].code, pj->done_day - G.day);
        }
        float tw = 0; for (int p = 0; p < G.nports; p++) tw += G.port[p].p_store;
        if (tw > 0 && r < 23) gfx_textf(1, r, C_DIM, -1, "Warehouses: %.0fk units of space", tw);
    }
    draw_keys(0, 23, U.pview == 0 ? "Ent:open X:close B/S" : U.pview == 1 ? "Ent:open X:sell L:layup" : U.pview == 2 ? "Ent:port X:sell" : "X:close");
}

int key_port(int k) {
    int n = port_rows();
    if (list_key(k, &U.psel, n)) { U.confirm_key = 0; return 1; }
    if (k == 'p' || k == 'P') { U.pview = (U.pview + 1) % 4; U.psel = U.pscroll = 0; return 1; }
    if (k == 'a' || k == 'A') { U.screen = SCR_ANALYTICS; return 1; }
    if (!n) return 0;
    int i = plist[U.psel < n ? U.psel : 0];
    if (k == K_ENTER) {
        if (U.pview == 0) ui_goto_asset(i);
        else if (U.pview == 1) { for (int j = 0; j < player_vessels(); j++) if (player_vessel(j) == i) U.vcur = j; U.amode = AM_VESSEL; U.screen = SCR_ASSET; }
        else if (U.pview == 2) { U.pcur = G.berth[i].port; U.amode = AM_PORT; U.screen = SCR_ASSET; }
        return 1;
    }
    if (k == 'x' || k == 'X') {
        /* physical sales ask for X twice */
        if (U.pview == 1 || U.pview == 2) {
            if (U.confirm_key != 'X' + 1000 * i) { U.confirm_key = 'X' + 1000 * i; ui_msg(C_ORANGE, "Press X again to sell %s %d", U.pview == 1 ? "VESSEL" : "BERTH", i); return 1; }
            U.confirm_key = 0;
            int ok = U.pview == 1 ? act_sell_vessel(0, i) : act_sell_berth(0, i);
            ui_msg(ok ? C_UP : C_DN, "%s", EV.msg); EV.msg[0] = 0;
            return 1;
        }
        if (U.pview == 0) {
            Order o; memset(&o, 0, sizeof o);
            o.ai = (uint8_t)i; o.side = G.ppos[i] > 0 ? -1 : 1; o.qty = (float)fabs(G.ppos[i]); o.type = OT_MKT;
            order_place(&o);
            ui_msg(C_HI, "%s", EV.msg); EV.msg[0] = 0;
            return 1;
        }
        if (U.pview == 3) { const OptPos *o = &G.opt[i]; opt_trade(o->ai, o->put, o->expiry, o->strike, -o->qty); ui_msg(C_HI, "%s", EV.msg); EV.msg[0] = 0; return 1; }
    }
    if (U.pview == 1 && (k == 'l' || k == 'L')) { act_layup(0, i); ui_msg(C_HI, "%s", EV.msg); EV.msg[0] = 0; return 1; }
    if (U.pview == 0 && (k == 'b' || k == 'B')) { ticket_open(i, 1); return 1; }
    if (U.pview == 0 && (k == 's' || k == 'S')) { ticket_open(i, -1); return 1; }
    return 0;
}

/* ===================== 4 NEWS ===================== */
static const char *const NF[4] = { "All news", "Markets", "Events & policy", "Operators & ports" };
static int news_match(const News *n) {
    switch (U.nfilter) {
        case 1: return n->kind == NW_MARKET;
        case 2: return n->kind == NW_EVENT || n->kind == NW_POLICY;
        case 3: return n->kind == NW_OPER || n->kind == NW_PORT;
    }
    return 1;
}
static int nlist[MAX_NEWS];
static int news_rows(void) {
    int n = 0;
    for (int i = 0; i < G.news_n; i++) {
        int idx = (G.news_head - 1 - i + MAX_NEWS * 2) % MAX_NEWS;
        if (news_match(&G.news[idx])) nlist[n++] = idx;
    }
    return n;
}

void scr_news(void) {
    gfx_rows(2, 1, C_BAR);
    gfx_textf(0, 2, C_HI, C_BAR, "%s", NF[U.nfilter]);
    gfx_text(26, 2, "newest first", C_DIM, C_BAR);
    int n = news_rows();
    if (U.nscroll > n - 1) U.nscroll = n > 0 ? n - 1 : 0;
    int r = 3;
    for (int i = U.nscroll; i < n && r < 24; i++) {
        const News *w = &G.news[nlist[i]];
        int tc = w->tone > 0 ? C_UP : w->tone < 0 ? C_DN : C_DIM;
        char d[20]; fmt_date(d, w->day, w->hour);
        gfx_textf(0, r, C_DIM, -1, "%s", d);
        gfx_fill(0, ROWY(r) + 4, 2, 4, tc);
        r++;
        gfx_textf(1, r++, w->tone ? tc : C_FG, -1, "%.52s", w->text);
    }
    if (!n) gfx_text(1, 4, "No news yet", C_DIM, -1);
}

int key_news(int k) {
    int n = news_rows();
    if (k == 'l' || k == 'L') { U.screen = SCR_LOG; return 1; }
    if (k == K_UP) { if (U.nscroll > 0) U.nscroll--; return 1; }
    if (k == K_DOWN) { if (U.nscroll < n - 1) U.nscroll++; return 1; }
    if (k == K_PGDN) { U.nscroll += 10; if (U.nscroll > n - 1) U.nscroll = n > 0 ? n - 1 : 0; return 1; }
    if (k == K_PGUP) { U.nscroll -= 10; if (U.nscroll < 0) U.nscroll = 0; return 1; }
    if (k == 'f' || k == 'F') { U.nfilter = (U.nfilter + 1) % 4; U.nscroll = 0; return 1; }
    if (k == K_ENTER && n && G.news[nlist[U.nscroll]].asset < G.nassets) { ui_goto_asset(G.news[nlist[U.nscroll]].asset); return 1; }
    return 0;
}

/* ===================== 5 LOG / TAPE ===================== */
void scr_log(void) {
    gfx_rows(2, 1, C_BAR);
    gfx_text(0, 2, U.ltape ? "Tape: trades with operators or you" : "Log: your fills, voyages, projects", C_HI, C_BAR);
    int r = 3;
    if (!U.ltape) {
        if (U.lscroll > G.log_n - 1) U.lscroll = G.log_n > 0 ? G.log_n - 1 : 0;
        for (int i = U.lscroll; i < G.log_n && r < 24; i++) {
            const LogLine *l = &G.log[(G.log_head - 1 - i + MAX_LOG * 2) % MAX_LOG];
            char d[20]; fmt_date(d, l->day, l->hour);
            gfx_textf(0, r, C_DIM, -1, "%-8.8s", d + (CFG.date_fmt ? 0 : 3));
            gfx_textf(9, r++, l->tone > 0 ? C_UP : l->tone < 0 ? C_DN : C_FG, -1, "%.44s", l->text);
            if (strlen(l->text) > 44 && r < 24) gfx_textf(11, r++, C_DIM, -1, "%.42s", l->text + 44);
        }
        if (!G.log_n) gfx_text(1, 4, "Nothing yet", C_DIM, -1);
    } else {
        gfx_rows(r, 1, C_PANEL);
        gfx_text(0, r++, " Time   Instrument        Price     Qty  Buyer/Seller", C_DIM, C_PANEL);
        if (U.lscroll > G.tape_n - 1) U.lscroll = G.tape_n > 0 ? G.tape_n - 1 : 0;
        for (int i = U.lscroll; i < G.tape_n && r < 24; i++) {
            const Tape *t = &G.tape[(G.tape_head - 1 - i + MAX_TAPE * 2) % MAX_TAPE];
            char p[16], q[12]; fmt_price(p, t->px); fmt_units(q, t->qty);
            int me = t->buyer == 0 || t->seller == 0;
            const char *who = t->buyer > 0 ? G.op[t->buyer].name : t->seller > 0 ? G.op[t->seller].name : "";
            gfx_textf(0, r, C_DIM, -1, " %3d %02d", t->day % 1000, t->hour);
            gfx_textf(8, r, me ? C_HI : C_FG, -1, "%-14.14s %9s %7s", G.a[t->ai].tk, p, q);
            gfx_textf(41, r, t->buyer >= 0 ? C_UP : C_DN, -1, "%c", t->buyer >= 0 ? 'B' : 'S');
            gfx_textf(43, r++, C_DIM, -1, "%-10.10s", me ? "you" : who);
        }
    }
}

int key_log(int k) {
    int n = U.ltape ? G.tape_n : G.log_n;
    if (k == K_UP) { if (U.lscroll > 0) U.lscroll--; return 1; }
    if (k == K_DOWN) { if (U.lscroll < n - 1) U.lscroll++; return 1; }
    if (k == 't' || k == 'T') { U.ltape = !U.ltape; U.lscroll = 0; return 1; }
    if (k == K_ESC || k == 'l' || k == 'L') { U.screen = SCR_NEWS; return 1; }
    return 0;
}

/* ===================== 6 ORDERS ===================== */
static int olist[MAX_ORDERS];
static int order_rows(void) {
    int n = 0;
    for (int i = 0; i < MAX_ORDERS; i++) if (G.ord[i].active) olist[n++] = i;
    return n;
}

void scr_orders(void) {
    int n = order_rows();
    gfx_rows(2, 1, C_BAR);
    gfx_textf(0, 2, C_HI, C_BAR, "Working orders: %d", n);
    gfx_rows(3, 1, C_PANEL);
    gfx_text(0, 3, "  #  Type  Side Instrument      Qty   Price/stop TIF", C_DIM, C_PANEL);
    if (U.osel >= n) U.osel = n - 1;
    if (U.osel < 0) U.osel = 0;
    for (int r = 0; r < n && r < 18; r++) {
        const Order *o = &G.ord[olist[r]];
        int row = LIST0 + r;
        if (r == U.osel) hl_row(row, C_SEL);
        char q[16], p[16], x[24] = "";
        fmt_units(q, o->qty - o->filled);
        switch (o->type) {
            case OT_LMT: case OT_TP: fmt_price(p, o->px); snprintf(x, sizeof x, "@%s", p); break;
            case OT_STP: case OT_SL: fmt_price(p, o->stop); snprintf(x, sizeof x, "stop %s", p); break;
            case OT_TRAIL: fmt_price(p, o->side < 0 ? o->peak * (1 - o->trail) : o->peak * (1 + o->trail)); snprintf(x, sizeof x, "%.1f%% %s", o->trail * 100, p); break;
            case OT_TWAP: snprintf(x, sizeof x, "%d/%d left", o->slices_left, o->slices); break;
            case OT_BRK: fmt_price(p, o->px); snprintf(x, sizeof x, "@%s", o->px > 0 ? p : "mkt"); break;
        }
        gfx_textf(0, row, C_DIM, -1, "%3d", o->id);
        gfx_textf(4, row, C_FG, -1, "%-5s", OT_NAME[o->type]);
        gfx_textf(10, row, o->side > 0 ? C_UP : C_DN, -1, "%-4s", o->side > 0 ? "BUY" : "SELL");
        gfx_textf(15, row, asset_color(&G.a[o->ai]), -1, "%-13.13s", G.a[o->ai].tk);
        gfx_textf(29, row, C_FG, -1, "%7s %-12.12s", q, x);
        gfx_textf(50, row, C_DIM, -1, "%s", o->tif == TIF_GTC ? "GTC" : "DAY");
        if (o->link) gfx_text(49, row, "*", C_HI, -1);
    }
    if (!n) {
        gfx_text(1, LIST0 + 1, "No working orders. Examples for the command line:", C_DIM, -1);
        static const char *const EX[] = { ":bid CNTN AS-EU 500 @ 1800 gtc", ":sell FUEL trail 5", ":stop HTVI 100 @ 900",
                                          ":twap buy FUEL 3M 2000 12", ":bracket buy HTVI 50 tp 1100 sl 900" };
        for (int i = 0; i < 5; i++) gfx_text(3, LIST0 + 3 + i, EX[i], C_HI, -1);
    }
    draw_keys(0, 23, "* = bracket leg (one cancels other)");
}

int key_orders(int k) {
    int n = order_rows();
    if (list_key(k, &U.osel, n)) return 1;
    if (k == 'z' || k == 'Z') { for (int i = 0; i < n; i++) order_cancel(G.ord[olist[i]].id); ui_msg(C_HI, "Cancelled %d orders", n); return 1; }
    if (!n) return 0;
    Order *o = &G.ord[olist[U.osel < n ? U.osel : 0]];
    if (k == 'x' || k == 'X' || k == K_DEL) { int id = o->id; order_cancel(id); ui_msg(C_HI, "Order #%d cancelled", id); return 1; }
    if (k == 'e' || k == 'E' || k == K_ENTER) { ticket_amend(o); return 1; }
    return 0;
}
