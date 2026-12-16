/* The pick list popup and the ':' command line.
 *
 * Commands (case does not matter; ships by their fleet number #N or name,
 * routes as R2, ports by code):
 *   route new SHA SIN RTM      route R2 SHA SIN RTM JEA     route del R2
 *   assign #3 R2 | assign #3 none
 *   speed #3 slow|eco|normal|fast     dock #3     refit #3 scrubber|coating|gear
 *   layup #3     sell #3      autodock #3 50
 *   order cont|bulk|tank|reef|mpp|heavy feeder|mid|large|mega [eco|fast] [SHA]
 *   take C4 (contract on the board, as numbered on 5 Deals)
 *   berth buy RTM | berth sell RTM | dues RTM 1.2
 *   invest crane|warehouse|dredge|rail|berth RTM
 *   borrow 10m | repay 5m | wage 0-4
 *   step 3d | step 12h | clock 8 | save 2 | load 2 | help
 * A leading period runs an admin command (ui_admin.c): .cash 50m */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <ctype.h>
#include "ui.h"
#include "internal.h"

/* ===================== pick list ===================== */
#define PICK_MAX 26
static struct {
    int on, n, sel, scroll;
    char title[48];
    char row[PICK_MAX][50];
    int val[PICK_MAX];
    PickFn fn;
} pk;

void pick_open(const char *title, PickFn fn) {
    memset(&pk, 0, sizeof pk);
    pk.on = 1; pk.fn = fn;
    snprintf(pk.title, sizeof pk.title, "%s", title);
}
void pick_add(int val, const char *fmt, ...) {
    if (pk.n >= PICK_MAX) return;
    va_list ap; va_start(ap, fmt);
    vsnprintf(pk.row[pk.n], sizeof pk.row[0], fmt, ap);
    va_end(ap);
    pk.val[pk.n++] = val;
}
int pick_on(void) { return pk.on; }

void pick_draw(void) {
    int rows = pk.n < 14 ? pk.n : 14;
    int x = 1 * CW - 2, y = ROWY(4) - 2, w = 51 * CW + 4, h = (rows + 2) * CH + 4;
    gfx_shadow(x + 3, y + 3, w, h);
    gfx_fill(x, y, w, h, C_PANEL);
    gfx_box(x, y, w, h, C_HI);
    gfx_text(2, 4, pk.title, C_HI, -1);
    scroll_to(pk.sel, &pk.scroll, rows);
    for (int i = 0; i < rows && pk.scroll + i < pk.n; i++) {
        int j = pk.scroll + i;
        if (j == pk.sel) gfx_fill(x + 2, ROWY(5 + i), w - 4, CH, C_SEL);
        gfx_text(2, 5 + i, pk.row[j], j == pk.sel ? C_HI : C_FG, -1);
    }
    if (!pk.n) gfx_text(2, 5, "(nothing to choose)", C_DIM, -1);
    gfx_textf(2, 5 + (rows ? rows : 1), C_DIM, -1, "Up/Dn Ent:choose Esc:cancel   %d/%d", pk.n ? pk.sel + 1 : 0, pk.n);
}

int pick_key(int k) {
    if (k == K_ESC || k == K_BS) { pk.on = 0; return 1; }
    if (k == K_ENTER) {
        pk.on = 0;
        if (pk.n && pk.fn) pk.fn(pk.val[pk.sel]);
        return 1;
    }
    list_key(k, &pk.sel, pk.n);
    return 1;
}

/* ===================== command line ===================== */
void cmd_draw(void) {
    gfx_rows(23, 3, C_BAR);
    gfx_textf(0, 23, C_DIM, C_BAR, "Command  (help for a list, Esc closes)");
    gfx_textf(0, 24, C_HI, C_BAR, ":%s_", U.cmd);
    gfx_text(0, 25, "Up/Dn: history", C_DIM, C_BAR);
}

int cmd_key(int k) {
    if (k == K_ESC) { U.cmd_on = 0; return 1; }
    if (k == K_ENTER) {
        U.cmd_on = 0;
        if (U.cmd_len) {
            memmove(U.cmd_hist[1], U.cmd_hist[0], sizeof U.cmd_hist[0] * 3);
            strcpy(U.cmd_hist[0], U.cmd);
            if (U.cmd_hn < 4) U.cmd_hn++;
            run_command(U.cmd);
        }
        return 1;
    }
    if (k == K_BS) { if (U.cmd_len) U.cmd[--U.cmd_len] = 0; else U.cmd_on = 0; return 1; }
    if (k == K_UP || k == K_DOWN) {
        if (!U.cmd_hn) return 1;
        U.cmd_hsel += k == K_UP ? 1 : -1;
        if (U.cmd_hsel >= U.cmd_hn) U.cmd_hsel = U.cmd_hn - 1;
        if (U.cmd_hsel < 0) { U.cmd_hsel = -1; U.cmd[0] = 0; U.cmd_len = 0; return 1; }
        strcpy(U.cmd, U.cmd_hist[U.cmd_hsel]);
        U.cmd_len = (int)strlen(U.cmd);
        return 1;
    }
    if (k >= 32 && k < 127 && U.cmd_len < 62) { U.cmd[U.cmd_len++] = (char)k; U.cmd[U.cmd_len] = 0; }
    return 1;
}

/* ---- parsing ---- */
#define MAXTOK 12
static char tokbuf[64];
static char *tok[MAXTOK];
static int ntok;

static void tokenize(const char *s) {
    snprintf(tokbuf, sizeof tokbuf, "%s", s);
    ntok = 0;
    for (char *p = tokbuf; *p && ntok < MAXTOK;) {
        while (*p == ' ') *p++ = 0;
        if (!*p) break;
        tok[ntok++] = p;
        while (*p && *p != ' ') p++;
    }
    for (int i = 0; i < ntok; i++) for (char *p = tok[i]; *p; p++) *p = (char)toupper((unsigned char)*p);
}

static int is(int i, const char *w) { return i < ntok && !strcmp(tok[i], w); }
static int starts(int i, const char *w) { return i < ntok && !strncmp(tok[i], w, strlen(tok[i])) && tok[i][0]; }

/* "1800", "1.8K", "2m" */
static int num(int i, double *out) {
    if (i >= ntok) return 0;
    char *e; double v = strtod(tok[i], &e);
    if (e == tok[i]) return 0;
    if (*e == 'K') v *= 1e3, e++;
    else if (*e == 'M') v *= 1e6, e++;
    else if (*e == 'B') v *= 1e9, e++;
    if (*e) return 0;
    *out = v;
    return 1;
}

/* #3, 3 or a name (or its start) */
static int ship_arg(int i) {
    if (i >= ntok) return -1;
    const char *t = tok[i][0] == '#' ? tok[i] + 1 : tok[i];
    if (isdigit((unsigned char)t[0])) return my_ship(atoi(t) - 1);
    for (int s = 0; s < G.nships; s++) {
        if (G.s[s].owner != 0) continue;
        char up[12]; int j = 0;
        for (; G.s[s].name[j] && j < 11; j++) up[j] = (char)toupper((unsigned char)G.s[s].name[j]);
        up[j] = 0;
        char *sp = strchr(up, ' ');
        if (!strncmp(up, t, strlen(t)) || (sp && !strncmp(sp + 1, t, strlen(t)))) return s;
    }
    return -1;
}
static int route_arg(int i) {
    if (i >= ntok) return -1;
    const char *t = tok[i][0] == 'R' ? tok[i] + 1 : tok[i];
    return isdigit((unsigned char)t[0]) ? my_route(atoi(t) - 1) : -1;
}
static int port_arg(int i) { return i < ntok ? find_port(tok[i]) : -1; }

static void ok_or(int ok, const char *good, const char *bad) { ui_msg(ok ? C_UP : C_DN, "%s", ok ? good : bad); }

static int stops_from(int i, uint8_t *st) {
    int n = 0;
    for (; i < ntok && n < MAX_STOPS; i++) {
        int p = port_arg(i);
        if (p < 0) { ui_msg(C_DN, "Unknown port %s", tok[i]); return -1; }
        st[n++] = (uint8_t)p;
    }
    return n;
}

static const char *const HELPTXT[] = {
    "route new SHA SIN RTM | route R2 ... | route del R2",
    "assign #3 R2 | speed #3 eco | dock #3 | layup #3",
    "refit #3 scrubber | sell #3 | autodock #3 50",
    "order cont mid eco SHA | take C4 | wage 3",
    "berth buy RTM | dues RTM 1.2 | invest crane RTM",
    "borrow 10m | repay 5m | step 3d | clock 8 | save 2",
    "admin: start with a period, .help lists them",
};

void run_command(const char *line) {
    while (*line == ' ') line++;
    if (*line == '.') { admin_command(line + 1); return; }   /* admin: ".cash 50m" */
    tokenize(line);
    if (!ntok) return;
    double v;
    EV.msg[0] = 0;
    if (is(0, "HELP") || is(0, "?")) {
        static int page;
        ui_msg(C_HI, "%s", HELPTXT[page++ % 7]);
        return;
    }
    if (is(0, "ROUTE")) {
        uint8_t st[MAX_STOPS]; int n;
        if (is(1, "NEW")) {
            if ((n = stops_from(2, st)) < 0) return;
            int ri = route_new(0, st, n);
            if (ri >= 0) ui_msg(C_UP, "Route R%d created", my_route_no(ri)); else ui_msg(C_DN, "A loop needs 2-6 ports, no port twice in a row");
            return;
        }
        if (is(1, "DEL") || is(1, "DELETE")) { ok_or(route_delete(0, route_arg(2)), "Route deleted", "No such route"); return; }
        int ri = route_arg(1);
        if (ri < 0) { ui_msg(C_DN, "route new PORTS | route R2 PORTS | route del R2"); return; }
        if ((n = stops_from(2, st)) < 0) return;
        ok_or(route_set(0, ri, st, n), "Route changed", "A loop needs 2-6 ports, no port twice in a row");
        return;
    }
    if (is(0, "ASSIGN")) {
        int si = ship_arg(1);
        int ri = is(2, "NONE") || is(2, "-") ? -1 : route_arg(2);
        if (si < 0 || (ri < 0 && !is(2, "NONE") && !is(2, "-"))) { ui_msg(C_DN, "assign #SHIP R# (or none)"); return; }
        ok_or(act_assign(0, si, ri), "Assigned", "Could not assign");
        return;
    }
    if (is(0, "SPEED")) {
        int si = ship_arg(1), sp = -1;
        for (int i = 0; i < NUM_SP; i++) { char u[8]; int j = 0; for (; SP_NAME[i][j]; j++) u[j] = (char)toupper((unsigned char)SP_NAME[i][j]); u[j] = 0; if (is(2, u)) sp = i; }
        ok_or(si >= 0 && sp >= 0 && act_speed(0, si, sp), "Speed set", "speed #SHIP slow|eco|normal|fast");
        return;
    }
    if (is(0, "DOCK") || is(0, "DRYDOCK")) { ok_or(act_drydock(0, ship_arg(1), 0), "Dry dock booked", "dock #SHIP (not at sea mid-leg in the yard)"); return; }
    if (is(0, "REFIT")) {
        int rf = starts(2, "SCRUBBER") ? RF_SCRUB : starts(2, "COATING") ? RF_COAT : starts(2, "GEAR") ? RF_GEAR : 0;
        ok_or(rf && act_drydock(0, ship_arg(1), rf), "Refit booked for the next dry dock", "refit #SHIP scrubber|coating|gear");
        return;
    }
    if (is(0, "LAYUP")) { ok_or(act_layup(0, ship_arg(1)), "Done", "Only a ship idle or waiting in port"); return; }
    if (is(0, "SELL")) { ok_or(act_sell_ship(0, ship_arg(1)), "Sold", "sell #SHIP (in port)"); return; }
    if (is(0, "AUTODOCK")) { ok_or(num(2, &v) && act_auto_dock(0, ship_arg(1), (int)v), "Auto dry dock set", "autodock #SHIP 50"); return; }
    if (is(0, "ORDER")) {
        int h = -1, sz = SZ_MID, en = EN_STANDARD, p = 0;
        static const char *const HK[NUM_HT] = { "CONT", "BULK", "TANK", "REEF", "MPP", "HEAVY" };
        for (int i = 1; i < ntok; i++) {
            for (int j = 0; j < NUM_HT; j++) if (starts(i, HK[j])) h = j;
            if (is(i, "FEEDER")) sz = SZ_FEEDER; else if (is(i, "MID")) sz = SZ_MID; else if (is(i, "LARGE")) sz = SZ_LARGE; else if (is(i, "MEGA")) sz = SZ_MEGA;
            else if (is(i, "ECO")) en = EN_ECO; else if (is(i, "FAST")) en = EN_FAST;
            else if (port_arg(i) >= 0) p = port_arg(i);
        }
        if (h < 0) { ui_msg(C_DN, "order cont|bulk|tank|reef|mpp|heavy SIZE [eco|fast] [PORT]"); return; }
        ok_or(act_order_ship(0, h, sz, en, 0, p), "Ordered: see 3 Fleet", "Need the 30% deposit in cash");
        return;
    }
    if (is(0, "TAKE")) {
        const char *t = ntok > 1 ? (tok[1][0] == 'C' ? tok[1] + 1 : tok[1]) : "";
        int want = atoi(t), n = 0;
        for (int i = 0; i < MAX_CONTRACTS; i++) if (G.ct[i].active && G.ct[i].owner < 0 && ++n == want) { ok_or(contract_accept(0, i), "Contract taken", "You hold 8 contracts already"); return; }
        ui_msg(C_DN, "take C# (the row on the 5 Deals board)");
        return;
    }
    if (is(0, "BERTH")) {
        int p = port_arg(2);
        if (p < 0) { ui_msg(C_DN, "berth buy|sell PORT"); return; }
        if (is(1, "BUY")) { ok_or(act_buy_berth(0, p), "Berth bought", "Not enough cash, or no public berth left"); return; }
        for (int b = 0; b < G.nberths; b++) if (G.berth[b].port == p && G.berth[b].owner == 0) { act_sell_berth(0, b); ui_msg(C_UP, "Berth sold"); return; }
        ui_msg(C_DN, "You own no berth there");
        return;
    }
    if (is(0, "DUES")) { ok_or(num(2, &v) && act_berth_price(0, port_arg(1), (float)v), "Dues set", "dues PORT 0.5-3"); return; }
    if (is(0, "INVEST")) {
        int kind = -1;
        static const char *const PK[NUM_PJ] = { "CRANE", "WAREHOUSE", "DREDGE", "RAIL", "BERTH" };
        for (int j = 0; j < NUM_PJ; j++) if (starts(1, PK[j])) kind = j;
        ok_or(kind >= 0 && act_invest(0, kind, port_arg(2)), "Project started", "invest crane|warehouse|dredge|rail|berth PORT (a berth of yours there)");
        return;
    }
    if (is(0, "BORROW")) { ok_or(num(1, &v) && act_borrow(0, v), "Borrowed", "borrow 10m (up to your credit limit)"); return; }
    if (is(0, "REPAY")) { ok_or(num(1, &v) && act_repay(0, v), "Repaid", "repay 5m"); return; }
    if (is(0, "WAGE")) { ok_or(num(1, &v) && act_wage(0, (int)v), "Wage policy set", "wage 0-4"); return; }
    if (is(0, "STEP")) {
        int h = 24;
        if (ntok > 1) {
            int n = atoi(tok[1]);
            char u = tok[1][strlen(tok[1]) - 1];
            h = u == 'H' ? n : n * 24;
        }
        step_hours(clampi(h, 1, 24 * 360));
        return;
    }
    if (is(0, "CLOCK")) { if (num(1, &v)) U.speed = clampi((int)v, 0, NSPEED - 1); ui_msg(C_DIM, "Clock %s", SPEED_TXT[U.speed]); return; }
    if (is(0, "SAVE")) { int s = ntok > 1 ? atoi(tok[1]) : CFG.quick_slot; ok_or(s >= 0 && s < NUM_SAVE_SLOTS && ui_save(s), "Saved", "Save failed"); return; }
    if (is(0, "LOAD")) {
        int s = ntok > 1 ? atoi(tok[1]) : CFG.quick_slot;
        if (s >= 0 && s < NUM_SAVE_SLOTS && load_game(s)) { start_world(); ui_msg(C_UP, "Loaded"); } else ui_msg(C_DN, "Could not load");
        return;
    }
    ui_msg(C_DN, "Unknown command: help lists them");
}
