/* Screens 3 Fleet (list and ship detail) and 4 Shipyard (newbuild
 * designer and second-hand market). */
#include <string.h>
#include <stdio.h>
#include <math.h>
#include "ui.h"
#include "internal.h"

static const char *const SP_SHORT[NUM_SP] = { "norm", "slow", "eco", "fast" };

/* ===================== 3 FLEET ===================== */
static int cur_ship(void) { return my_ship(U.fsel); }

static void route_pick(int ri) {
    int si = cur_ship();
    if (si >= 0 && act_assign(0, si, ri)) ui_msg(C_UP, ri >= 0 ? "%s now on R%d" : "%s taken off its route", G.s[si].name, my_route_no(ri));
}
static void refit_pick(int rf) {
    int si = cur_ship();
    if (si < 0) return;
    if (act_drydock(0, si, rf)) ui_msg(C_UP, "%s: %s booked for the next dry dock", G.s[si].name, RF_NAME[rf == RF_SCRUB ? 0 : rf == RF_COAT ? 1 : 2]);
    else ui_msg(C_DN, "Cannot book that now");
}

static void detail(int si) {
    const Ship *s = &G.s[si];
    char a[16], b[16], w[20];
    section(2, " Ship");
    gfx_textf(6, 2, C_HI, C_PANEL, "#%d %s", my_ship_no(si), s->name);
    gfx_textf(0, 3, C_FG, -1, "%s %s, %s engine, %d years", SZ_NAME[s->size], HT_NAME[s->hull], EN_NAME[s->engine], s->age);
    ship_where(s, w, sizeof w);
    char rl[32] = "no route"; if (s->route >= 0) { route_label(s->route, rl, sizeof rl); }
    gfx_textf(0, 4, C_FG, -1, "%s: %s  %s", VS_NAME[s->state], w, rl);
    gfx_textf(0, 5, C_FG, -1, "Speed %s %.1fkn  fuel %.0ft/day at sea", SP_NAME[s->speed], ship_knots(s->hull, s->engine, s->speed), ship_fuel_day(s, 1));
    gfx_textf(0, 6, cond_color(s->cond), -1, "Condition %3.0f%%", s->cond * 100);
    gfx_textf(17, 6, C_DIM, -1, "auto dock %s%d%%  breakdowns %d", s->auto_dock ? "<" : "off ", s->auto_dock, s->breakdowns);
    fmt_money(a, s->value * 1000.0); fmt_money(b, s->pnl_ytd * 1000.0);
    int c7 = gfx_textf(0, 7, C_FG, -1, "Value %s   P&L this year ", a);
    gfx_textf(c7, 7, pct_color(s->pnl_ytd), -1, "%s", b);
    fmt_money(a, drydock_cost_k(s) * 1000.0);
    gfx_textf(0, 8, C_DIM, -1, "Dry dock %s, %d days. Calls %d", a, drydock_days(s->pending & 7), s->voyages);
    int row = 9;
    gfx_text(0, row, "Refits:", C_FG, -1);
    int c = 8;
    for (int i = 0; i < NUM_RF; i++) {
        int on = s->refits & (1 << i), pend = s->pending & (1 << i);
        if (on || pend) c += gfx_textf(c, row, on ? C_UP : C_ORANGE, -1, "%s%s ", RF_NAME[i], pend ? "(booked)" : "") ;
    }
    if (c == 8) gfx_text(c, row, "none", C_DIM, -1);
    if (s->pending & RF_MAINT) gfx_text(40, row, "dock booked", C_ORANGE, -1);
    section(10, " Capacity and cargo aboard");
    row = 11;
    for (int g = 0; g < NUM_CG; g++) {
        float cap = ship_cap(s->hull, s->size, g);
        if (cap <= 0) continue;
        char u[12]; fmt_units(u, cap);
        gfx_textf(0, row++, C_DIM, -1, "%-11s up to %s %s", CG_NAME[g], u, CG_UNIT[g]);
    }
    for (int l = 0; l < s->nlots && row < 24; l++) {
        const Lot *L = &s->lot[l];
        char u[12]; fmt_units(u, L->units); fmt_money(a, L->revenue);
        gfx_textf(0, row++, C_FG, -1, "> %s %s %s %s  pays %s%s", G.port[L->dest].code, CG_CODE[L->cargo], u, CG_UNIT[L->cargo], a, L->contract >= 0 ? " (contract)" : "");
    }
    gfx_textf(36, 11, C_DIM, -1, "load %3.0f%%", s->load * 100);
}

void scr_fleet(void) {
    int n = my_ships();
    if (U.fsel >= n) U.fsel = n ? n - 1 : 0;
    if (!n) {
        section(2, " Fleet");
        gfx_text(1, 4, "You have no ships. 4 Yard: order a newbuild or", C_FG, -1);
        gfx_text(1, 5, "buy one second-hand.", C_FG, -1);
        U.fdetail = 0;
        return;
    }
    if (U.fdetail) { detail(cur_ship()); return; }
    section(2, " # Ship        Type      Where      Rt   Cnd Ld Spd");
    scroll_to(U.fsel, &U.fscroll, 15);
    for (int r = 0; r < 15 && U.fscroll + r < n; r++) {
        int si = my_ship(U.fscroll + r), row = 3 + r;
        const Ship *s = &G.s[si];
        if (U.fscroll + r == U.fsel) hl_row(row, C_SEL);
        char w[16]; ship_where(s, w, sizeof w);
        char rt[6] = "-"; if (s->route >= 0) snprintf(rt, sizeof rt, "R%d", my_route_no(s->route));
        gfx_textf(0, row, C_FG, -1, "%2d %-11s %-4s %-4.4s %-10.10s %-4s", U.fscroll + r + 1, s->name, HT_CODE[s->hull], SZ_NAME[s->size], w, rt);
        gfx_textf(41, row, cond_color(s->cond), -1, "%3.0f", s->cond * 100);
        gfx_textf(45, row, C_DIM, -1, "%2.0f %-4s", fminf(s->load * 100, 99), SP_SHORT[s->speed]);
        if (s->state == VS_IDLE && s->route < 0) gfx_text(36, row, "idle", C_ORANGE, -1);
    }
    /* the selected ship in short */
    int si = cur_ship();
    const Ship *s = &G.s[si];
    section(19, " Selected");
    char a[16]; fmt_money(a, s->pnl_ytd * 1000.0);
    gfx_textf(10, 19, C_HI, C_PANEL, "%s  P&L this year %s", s->name, a);
    gfx_textf(0, 20, C_DIM, -1, "%s %s %s, %s, %d yrs", SZ_NAME[s->size], HT_NAME[s->hull], EN_NAME[s->engine], VS_NAME[s->state], s->age);
    if (U.confirm_sell == si) { fmt_money(a, s->value * 920.0); gfx_textf(0, 22, C_ORANGE, -1, "Press S again to sell for %s", a); }
    else gfx_text(0, 22, "Ent: details, cargo aboard, refits", C_DIM, -1);
}

int key_fleet(int k) {
    int n = my_ships();
    if (!n) return 0;
    int si = cur_ship();
    Ship *s = &G.s[si];
    if (U.fdetail && (k == K_ESC || k == K_BS)) { U.fdetail = 0; return 1; }
    if (k == K_ENTER) { U.fdetail = !U.fdetail; return 1; }
    if (k == K_LEFT || k == K_RIGHT) {
        static const int ORDER[NUM_SP] = { SP_SLOW, SP_ECO, SP_NORMAL, SP_FAST };
        int pos = 0; for (int i = 0; i < NUM_SP; i++) if (ORDER[i] == s->speed) pos = i;
        pos = clampi(pos + (k == K_RIGHT ? 1 : -1), 0, NUM_SP - 1);
        act_speed(0, si, ORDER[pos]);
        return 1;
    }
    if (k == 'd' || k == 'D') {
        if (act_drydock(0, si, 0)) ui_msg(C_UP, s->state == VS_DOCK ? "%s into dry dock" : "%s: dry dock after this call", s->name);
        else ui_msg(C_DN, "Cannot dry dock that ship now");
        return 1;
    }
    if (k == 'u' || k == 'U') {
        pick_open("Refit at the next dry dock", refit_pick);
        for (int i = 0; i < NUM_RF; i++) {
            if (s->refits & (1 << i)) continue;
            static const char *const WHAT[NUM_RF] = { "cheaper fuel -18%", "-5% fuel -20% wear", "-30% port time" };
            char a[16]; fmt_money(a, refit_cost_k(s, 1 << i) * 1000.0);
            pick_add(1 << i, "%-12s %8s %s", RF_NAME[i], a, WHAT[i]);
        }
        return 1;
    }
    if (k == 'r' || k == 'R') {
        pick_open("Put this ship on which route?", route_pick);
        pick_add(-1, "(none: finish this call and wait)");
        for (int i = 0; i < my_routes(); i++) {
            int ri = my_route(i); char l[40]; route_label(ri, l, sizeof l);
            pick_add(ri, "R%-2d %-28s %d ships", i + 1, l, route_ships(ri));
        }
        return 1;
    }
    if (k == 'l' || k == 'L') {
        int was = s->state == VS_LAID;
        if (act_layup(0, si)) ui_msg(C_DIM, was ? "%s back in service" : "%s laid up: 20%% crew, no fuel", s->name);
        else ui_msg(C_DN, "Only a ship idle or waiting in port can be laid up");
        return 1;
    }
    if (k == 'a' || k == 'A') {
        static const int STEPS[] = { 0, 40, 50, 60, 70 };
        int pos = 0; for (int i = 0; i < 5; i++) if (STEPS[i] == s->auto_dock) pos = i;
        act_auto_dock(0, si, STEPS[(pos + 1) % 5]);
        ui_msg(C_DIM, s->auto_dock ? "Auto dry dock below %d%%" : "Auto dry dock off", s->auto_dock);
        return 1;
    }
    if (k == 's' || k == 'S') {
        if (U.confirm_sell != si) { U.confirm_sell = si; return 1; }
        U.confirm_sell = -1;
        char nm[12]; memcpy(nm, s->name, sizeof nm);
        if (act_sell_ship(0, si)) ui_msg(C_UP, "Sold %s", nm); else ui_msg(C_DN, "Sell it in port, not at sea, in dock or in the yard");
        return 1;
    }
    U.confirm_sell = -1;
    return list_key(k, &U.fsel, n);
}

/* ===================== 4 SHIPYARD ===================== */
#define NYF 7
static void yard_new(void) {
    static const char *const L[NYF] = { "Hull", "Size", "Engine", "Scrubber", "Hull coating", "Cargo gear", "Deliver at" };
    section(2, " Newbuild order");
    for (int i = 0; i < NYF; i++) {
        int row = 3 + i;
        if (i == U.ysel) hl_row(row, C_SEL);
        gfx_text(1, row, L[i], C_FG, -1);
        char v[32] = "";
        switch (i) {
            case 0: snprintf(v, sizeof v, "%s", HT_NAME[U.yhull]); break;
            case 1: snprintf(v, sizeof v, "%s", SZ_NAME[U.ysize]); break;
            case 2: snprintf(v, sizeof v, "%s", EN_NAME[U.yengine]); break;
            case 3: case 4: case 5: snprintf(v, sizeof v, "%s", U.yrefits & (1 << (i - 3)) ? "yes" : "no"); break;
            case 6: snprintf(v, sizeof v, "%s %s", G.port[U.yport].code, G.port[U.yport].name); break;
        }
        gfx_text(16, row, v, C_HI, -1);
    }
    double price = newbuild_price_k(U.yhull, U.ysize, U.yengine, U.yrefits) * 1000.0;
    char a[16], b[16];
    fmt_money(a, price); fmt_money(b, price * 0.3);
    section(11, " The design");
    gfx_textf(0, 12, C_FG, -1, "Price %s, %s deposit now, rest on delivery", a, b);
    gfx_textf(0, 13, C_FG, -1, "Delivery in %d days", newbuild_days(U.ysize));
    Ship t; memset(&t, 0, sizeof t);
    t.hull = (uint8_t)U.yhull; t.size = (uint8_t)U.ysize; t.engine = (uint8_t)U.yengine; t.cond = 1; t.refits = (uint8_t)U.yrefits;
    gfx_textf(0, 14, C_FG, -1, "%.1f knots, %.0f t fuel/day at sea, crew %s/day", ship_knots(U.yhull, U.yengine, SP_NORMAL), ship_fuel_day(&t, 1), (fmt_money(a, crew_cost_day(&t, 0)), a));
    int row = 15;
    for (int g = 0; g < NUM_CG; g++) {
        float cap = ship_cap(U.yhull, U.ysize, g);
        if (cap <= 0) continue;
        char u[12]; fmt_units(u, cap);
        gfx_textf(1, row++, C_DIM, -1, "%-12s %7s %s", CG_NAME[g], u, CG_UNIT[g]);
    }
    if (U.ysize > G.port[U.yport].depth) gfx_textf(0, row++, C_ORANGE, -1, "%s is too shallow for it (lightering)", G.port[U.yport].code);
    fmt_money(a, G.co[0].cash);
    gfx_textf(0, 22, C_DIM, -1, "Cash %s. Ent orders it.", a);
}

static void yard_used(void) {
    section(2, " Second-hand    Type     Age Cond Port   Price");
    int n = 0;
    for (int i = 0; i < MAX_FORSALE; i++) {
        const ForSale *f = &G.sale[i];
        if (!f->active) continue;
        int row = 3 + n;
        if (n == U.ysel) hl_row(row, C_SEL);
        char a[16]; fmt_money(a, f->price * 1000.0);
        gfx_textf(1, row, C_FG, -1, "%-11s %-4s %-6s %3d", f->name, HT_CODE[f->hull], SZ_NAME[f->size], f->age);
        gfx_textf(30, row, cond_color(f->cond), -1, "%3.0f%%", f->cond * 100);
        gfx_textf(35, row, C_FG, -1, "%-4s %10s", G.port[f->port].code, a);
        n++;
    }
    if (!n) gfx_text(1, 3, "Nothing for sale this week", C_DIM, -1);
    gfx_text(0, 13, "The list changes every week. Ships come with", C_DIM, -1);
    gfx_text(0, 14, "their wear: check condition, a dry dock soon may", C_DIM, -1);
    gfx_text(0, 15, "be needed. Delivered at once where they lie.", C_DIM, -1);
    char a[16]; fmt_money(a, G.co[0].cash);
    gfx_textf(0, 22, C_DIM, -1, "Cash %s. Ent buys it.", a);
}

void scr_yard(void) { if (U.yview) yard_used(); else yard_new(); }

static void yport_pick(int p) { U.yport = p; }

int key_yard(int k) {
    if (k == 'v' || k == 'V') { U.yview = !U.yview; U.ysel = 0; return 1; }
    if (U.yview) {
        int idx[MAX_FORSALE], n = 0;
        for (int i = 0; i < MAX_FORSALE; i++) if (G.sale[i].active) idx[n++] = i;
        if (k == K_ENTER && n) {
            if (U.ysel >= n) U.ysel = n - 1;
            if (sale_buy(0, idx[U.ysel])) { game_sfx(SFX_BUY); ui_msg(C_UP, "Bought: see 3 Fleet"); }
            else ui_msg(C_DN, "Not enough cash");
            return 1;
        }
        return list_key(k, &U.ysel, n);
    }
    if (k == K_LEFT || k == K_RIGHT) {
        int d = k == K_RIGHT ? 1 : -1;
        switch (U.ysel) {
            case 0: U.yhull = (U.yhull + d + NUM_HT) % NUM_HT; break;
            case 1: U.ysize = (U.ysize + d + NUM_SZ) % NUM_SZ; break;
            case 2: U.yengine = (U.yengine + d + NUM_EN) % NUM_EN; break;
            case 3: case 4: case 5: U.yrefits ^= 1 << (U.ysel - 3); break;
            case 6: U.yport = (U.yport + d + G.nports) % G.nports; break;
        }
        return 1;
    }
    if (k == K_ENTER) {
        if (U.ysel == 6) {
            pick_open("Deliver at which port?", yport_pick);
            for (int p = 0; p < G.nports; p++) pick_add(p, "%s %-13s depth %d", G.port[p].code, G.port[p].name, G.port[p].depth);
            return 1;
        }
        if (act_order_ship(0, U.yhull, U.ysize, U.yengine, U.yrefits, U.yport)) { game_sfx(SFX_BUY); ui_msg(C_UP, "Ordered: it shows in 3 Fleet as 'yard'"); }
        else ui_msg(C_DN, "Need the 30%% deposit in cash (9 Bank can lend)");
        return 1;
    }
    return list_key(k, &U.ysel, NYF);
}
