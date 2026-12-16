/* Screens 5 Deals (the contract board and your contracts) and 6 Ports
 * (berths, dues, investment and the cargo waiting at each port). */
#include <string.h>
#include <stdio.h>
#include <math.h>
#include "ui.h"
#include "internal.h"

/* ===================== 5 DEALS ===================== */
static int deal_list(int *out) {
    int n = 0;
    for (int i = 0; i < MAX_CONTRACTS; i++) {
        const Contract *c = &G.ct[i];
        if (!c->active) continue;
        if (U.dview ? c->owner == 0 : c->owner < 0) out[n++] = i;
    }
    return n;
}

/* does one of your routes call at both ends? */
static int covered(int from, int to) {
    for (int r = 0; r < MAX_ROUTES; r++) {
        const Route *R = &G.r[r];
        if (!R->active || R->owner != 0) continue;
        int a = 0, b = 0;
        for (int k = 0; k < R->nstops; k++) { if (R->stop[k] == from) a = 1; if (R->stop[k] == to) b = 1; }
        if (a && b && route_ships(r)) return r;
    }
    return -1;
}

void scr_deals(void) {
    int list[MAX_CONTRACTS], n = deal_list(list);
    if (U.dsel >= n) U.dsel = n ? n - 1 : 0;
    section(2, U.dview ? " Your contracts" : " Contract board");
    gfx_text(30, 2, U.dview ? "V: the board" : "V: your contracts", C_DIM, C_PANEL);
    gfx_text(0, 3, U.dview ? "  Cargo Route    Units    Rate  Done    Ends" : "  Cargo Route    Units    Rate  Penalty Term", C_DIM, -1);
    scroll_to(U.dsel, &U.dscroll, 12);
    for (int r = 0; r < 12 && U.dscroll + r < n; r++) {
        const Contract *c = &G.ct[list[U.dscroll + r]];
        int row = 4 + r;
        if (U.dscroll + r == U.dsel) hl_row(row, C_SEL);
        char u[12]; fmt_units(u, c->units);
        gfx_textf(0, row, C_FG, -1, "%c %-4s %s>%s %6s%s %6.0f", c->kind == CT_VOLUME ? 'V' : 'S', CG_CODE[c->cargo], G.port[c->from].code, G.port[c->to].code, u, c->kind == CT_VOLUME ? "/w" : "  ", c->rate);
        if (U.dview) {
            float done = c->kind == CT_VOLUME ? c->delivered : c->delivered / (c->units > 0 ? c->units : 1);
            if (c->kind == CT_VOLUME) { fmt_units(u, done); gfx_textf(32, row, C_FG, -1, "%6s", u); }
            else gfx_textf(32, row, done >= 1 ? C_UP : C_FG, -1, "%5.0f%%", done * 100);
            gfx_textf(41, row, c->end - G.day < 8 ? C_ORANGE : C_DIM, -1, "%4dd", c->end - G.day);
        } else {
            gfx_textf(31, row, C_FG, -1, "%6.0f", c->penalty);
            gfx_textf(39, row, C_DIM, -1, "%4dd", c->end);
        }
        if (covered(c->from, c->to) >= 0) gfx_text(52, row, "*", C_UP, -1);
    }
    if (!n) gfx_text(1, 4, U.dview ? "None: take one from the board (V)" : "The board is empty: offers come every few days", C_DIM, -1);
    section(16, " Selected");
    if (n) {
        const Contract *c = &G.ct[list[U.dsel]];
        char a[16], b[16];
        double val = c->kind == CT_VOLUME ? c->units * c->rate * (U.dview ? (c->end - G.day) : c->end) / 7.0 : c->units * c->rate;
        fmt_money(a, val);
        gfx_textf(0, 17, C_FG, -1, "%s %s from %s to %s", c->kind == CT_VOLUME ? "Volume:" : "Shipment:", CG_NAME[c->cargo], G.port[c->from].name, G.port[c->to].name);
        if (c->kind == CT_VOLUME) gfx_textf(0, 18, C_FG, -1, "%.0f %s every week at $%.0f, worth %s", c->units, CG_UNIT[c->cargo], c->rate, a);
        else gfx_textf(0, 18, C_FG, -1, "%.0f %s in all at $%.0f, worth %s", c->units, CG_UNIT[c->cargo], c->rate, a);
        fmt_money(b, spot_rate(c->from, c->to, c->cargo));
        gfx_textf(0, 19, C_DIM, -1, "Spot today %s/%s  penalty $%.0f per unit short", b, CG_UNIT[c->cargo], c->penalty);
        if (U.dview && c->kind == CT_VOLUME) gfx_textf(0, 20, c->backlog - c->due > c->units ? C_ORANGE : C_DIM, -1, "Waiting to load %.0f, aboard %.0f (over 2 weeks = penalty)", fmaxf(0, c->backlog - c->due), c->due);
        else if (!U.dview) gfx_textf(0, 20, C_DIM, -1, "Offer open %d more days; you hold %d of 8", c->start - G.day, contract_open(0));
        int r = covered(c->from, c->to);
        gfx_textf(0, 21, r >= 0 ? C_UP : C_ORANGE, -1, r >= 0 ? "Your route R%d calls at both ends" : "No route of yours calls at both ends yet", my_route_no(r));
        int fits = 0;
        for (int i = 0; i < G.nships; i++) if (G.s[i].owner == 0 && ship_cap(G.s[i].hull, G.s[i].size, c->cargo) > 0) fits = 1;
        if (!fits) gfx_textf(0, 22, C_ORANGE, -1, "None of your ships carries %s", CG_NAME[c->cargo]);
    }
}

int key_deals(int k) {
    int list[MAX_CONTRACTS], n = deal_list(list);
    if (k == 'v' || k == 'V') { U.dview = !U.dview; U.dsel = U.dscroll = 0; return 1; }
    if (k == K_ENTER && !U.dview && n) {
        if (contract_accept(0, list[U.dsel])) { game_sfx(SFX_BUY); ui_msg(C_UP, "Contract taken: see V, your contracts"); }
        else ui_msg(C_DN, "You hold the most contracts you can (8)");
        return 1;
    }
    return list_key(k, &U.dsel, n);
}

/* ===================== 6 PORTS ===================== */
static int own_berths(int p) { int n = 0; for (int b = 0; b < G.nberths; b++) if (G.berth[b].port == p && G.berth[b].owner == 0) n++; return n; }

static void invest_pick(int kind) {
    if (act_invest(0, kind, U.psel)) { game_sfx(SFX_BUY); ui_msg(C_UP, "%s started at %s", PJ_NAME[kind], G.port[U.psel].code); }
    else ui_msg(C_DN, kind == PJ_BERTH ? "Not enough cash" : "Needs a berth of yours there, cash, and no such project running");
}

static void port_detail(int p) {
    const Port *P = &G.port[p];
    char a[16];
    section(2, " Port");
    gfx_textf(6, 2, C_HI, C_PANEL, "%s %s, %s%s", P->code, P->name, REG_NAME[P->region], P->hub ? " (hub)" : "");
    gfx_textf(0, 3, C_FG, -1, "Berths %d (yours %d)  cranes %d  depth %s  rail %s", P->nberths, own_berths(p), P->cranes, SZ_NAME[P->depth], P->rail ? "yes" : "no");
    gfx_textf(0, 4, cong_color(P->congestion), -1, "Congestion %.2f  queue %.0f  calls/day %.1f", P->congestion, P->queue, P->calls_avg);
    if (P->strike_days) gfx_textf(43, 4, C_DN, -1, "STRIKE %dd", P->strike_days);
    else if (P->storm_days) gfx_textf(43, 4, C_ORANGE, -1, "storm %dd", P->storm_days);
    section(5, " Ships out / takes in");
    for (int c = 0; c < NUM_CG; c++) {
        gfx_textf(0, 6 + c, C_FG, -1, "%-4s", CG_CODE[c]);
        draw_bar(5, 6 + c, 9, P->exp[c] / 1.4f, C_UP);
        draw_bar(15, 6 + c, 9, P->imp[c] / 1.4f, C_CYAN);
    }
    gfx_text(26, 5, " Best cargo waiting here", C_HI, C_PANEL);
    /* top waiting lots by value */
    int shown = 0;
    float last = 1e30f;
    while (shown < 8) {
        int bd = -1, bc = 0; float bv = 0;
        for (int d = 0; d < G.nports; d++) for (int c = 0; c < NUM_CG; c++) {
            float v = G.wait[p][d][c] * spot_rate(p, d, c);
            if (v > bv && v < last) { bv = v; bd = d; bc = c; }
        }
        if (bd < 0) break;
        last = bv;
        char u[12]; fmt_units(u, G.wait[p][bd][bc]);
        fmt_money(a, bv);
        gfx_textf(26, 6 + shown, C_FG, -1, ">%s %s %5s %8s", G.port[bd].code, CG_CODE[bc], u, a);
        shown++;
    }
    section(14, " Your berths here");
    int row = 15;
    for (int b = 0; b < G.nberths && row < 19; b++) {
        const Berth *B = &G.berth[b];
        if (B->port != p || B->owner != 0) continue;
        fmt_money(a, B->earned * 1000.0);
        gfx_textf(1, row++, C_FG, -1, "Berth %-3d dues x%.2f  calls %2.0f  %s this month", b, berth_mult(B), B->calls, a);
    }
    if (row == 15) { fmt_money(a, berth_price_k(p) * 1000.0); gfx_textf(1, row++, C_DIM, -1, "none. A berth here costs %s (B buys)", a); }
    section(19, " Projects");
    row = 20;
    for (int i = 0; i < MAX_PROJECTS && row < 24; i++) {
        const Project *pj = &G.pj[i];
        if (!pj->active || pj->port != p) continue;
        gfx_textf(1, row++, pj->owner == 0 ? C_HI : C_DIM, -1, "%-10s %s  done in %d days", PJ_NAME[pj->kind], pj->owner == 0 ? "yours" : G.co[pj->owner].name, pj->done_day - G.day);
    }
    if (row == 20) gfx_text(1, 20, "none (I invests: cranes, warehouse, dredging...)", C_DIM, -1);
}

void scr_ports(void) {
    if (U.psel >= G.nports) U.psel = 0;
    if (U.pdetail) { port_detail(U.psel); return; }
    section(2, " Port            Brth  Cong Que  Dues Dep  Waiting");
    scroll_to(U.psel, &U.pscroll, 20);
    for (int r = 0; r < 20 && U.pscroll + r < G.nports; r++) {
        int p = U.pscroll + r, row = 3 + r;
        const Port *P = &G.port[p];
        if (p == U.psel) hl_row(row, C_SEL);
        int own = own_berths(p);
        double val = 0;
        for (int d = 0; d < G.nports; d++) for (int c = 0; c < NUM_CG; c++) val += G.wait[p][d][c] * spot_rate(p, d, c);
        char a[16], f[16]; fmt_money(a, val); fmt_money(f, P->fee * 1000.0);
        gfx_textf(0, row, own ? C_UP : C_FG, -1, "%s %-12.12s %d/%-2d", P->code, P->name, own, P->nberths);
        gfx_textf(22, row, cong_color(P->congestion), -1, "%4.2f %3.0f", P->congestion, P->queue);
        gfx_textf(31, row, C_DIM, -1, "%5s %-3.3s %8s", f, SZ_NAME[P->depth], a);
        if (P->strike_days) gfx_text(16, row, "S", C_DN, -1);
    }
}

int key_ports(int k) {
    int p = U.psel;
    if (k == K_ENTER) { U.pdetail = !U.pdetail; return 1; }
    if (U.pdetail && (k == K_ESC || k == K_BS)) { U.pdetail = 0; return 1; }
    if (k == 'b' || k == 'B') {
        char a[16]; fmt_money(a, berth_price_k(p) * 1000.0);
        if (act_buy_berth(0, p)) { game_sfx(SFX_BUY); ui_msg(C_UP, "Bought a berth at %s for %s", G.port[p].code, a); }
        else ui_msg(C_DN, "Costs %s; the port keeps one public berth", a);
        return 1;
    }
    if (k == 'x' || k == 'X') {
        for (int b = 0; b < G.nberths; b++) if (G.berth[b].port == p && G.berth[b].owner == 0) {
            act_sell_berth(0, b); game_sfx(SFX_SELL); ui_msg(C_UP, "Sold a berth at %s", G.port[p].code); return 1;
        }
        ui_msg(C_DN, "You own no berth at %s", G.port[p].code);
        return 1;
    }
    if (U.pdetail && (k == K_LEFT || k == K_RIGHT)) {
        float m = 1;
        for (int b = 0; b < G.nberths; b++) if (G.berth[b].port == p && G.berth[b].owner == 0) m = berth_mult(&G.berth[b]);
        m += k == K_RIGHT ? 0.1f : -0.1f;
        if (act_berth_price(0, p, m)) ui_msg(C_DIM, "Your dues at %s: x%.1f (rivals pick the cheapest berth)", G.port[p].code, clampf(m, 0.5f, 3));
        else ui_msg(C_DN, "You own no berth at %s", G.port[p].code);
        return 1;
    }
    if (k == 'i' || k == 'I') {
        pick_open("Invest at this port", invest_pick);
        static const char *const WHAT[NUM_PJ] = { "+2 cranes: faster cargo work", "+5 reputation: more cargo", "deeper: bigger ships call",
            "rail link: +8 reputation", "a new berth, yours" };
        for (int j = 0; j < NUM_PJ; j++) {
            char a[16]; fmt_money(a, project_cost_k(j, p) * 1000.0);
            pick_add(j, "%-9s %8s %3dd %s", PJ_NAME[j], a, project_days(j), WHAT[j]);
        }
        return 1;
    }
    return list_key(k, &U.psel, G.nports);
}
