/* Admin commands: typed in the ':' command line with a leading period,
 * e.g. ":.cash 50m". A sandbox toolbox; nothing marks the save.
 *
 *   money   .cash 50m | .cash +10m   .debt 0   .rate 2
 *   ships   .ship cont mega [eco|fast] [SHA]   .fix #3|all   .deliver
 *           .refit #3|all [scrubber|coating|gear|all]   .age #3 0
 *   world   .fuel 300   .event strike RTM [days] | storm EU | canal suez
 *           | tariff EA EU | sanctions ME | peak   .clear
 *           .cargo SHA RTM [x5]   .day 400 (runs the clock to that day)
 *   rivals  .bankrupt NAME|#rank   .rival add [liner|bulk|tanker|reefer|tramp|lowcost]
 *           .rival remove NAME|#rank
 *   ports   .berth RTM 3   .port RTM cranes|depth|rail|fee|rep N
 *   info    .reveal (all coming events)   .god (no running costs)   .help */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <stdarg.h>
#include "ui.h"
#include "internal.h"

#define MAXT 8
static char buf[64], *tk[MAXT];
static int nt;

static void split(const char *s) {
    snprintf(buf, sizeof buf, "%s", s);
    nt = 0;
    for (char *p = buf; *p && nt < MAXT;) {
        while (*p == ' ') *p++ = 0;
        if (!*p) break;
        tk[nt++] = p;
        while (*p && *p != ' ') p++;
    }
    for (int i = 0; i < nt; i++) for (char *p = tk[i]; *p; p++) *p = (char)toupper((unsigned char)*p);
}
static int is(int i, const char *w) { return i < nt && !strcmp(tk[i], w); }
static int pre(int i, const char *w) { return i < nt && tk[i][0] && !strncmp(w, tk[i], strlen(tk[i])); }

/* "50m", "+10m", "-2k", "x5" */
static int num(int i, double *v, int *rel) {
    if (i >= nt) return 0;
    const char *t = tk[i];
    if (rel) *rel = (*t == '+' || *t == '-');
    if (*t == 'X') t++;
    char *e; double x = strtod(t, &e);
    if (e == t) return 0;
    if (*e == 'K') x *= 1e3, e++; else if (*e == 'M') x *= 1e6, e++; else if (*e == 'B') x *= 1e9, e++;
    if (*e) return 0;
    *v = x;
    return 1;
}

static int ship_of(int i) {   /* #3 or the start of a name */
    if (i >= nt) return -1;
    const char *t = tk[i][0] == '#' ? tk[i] + 1 : tk[i];
    if (isdigit((unsigned char)*t)) return my_ship(atoi(t) - 1);
    for (int s = 0; s < G.nships; s++) {
        if (G.s[s].owner != 0) continue;
        char u[12]; int j = 0;
        for (; G.s[s].name[j] && j < 11; j++) u[j] = (char)toupper((unsigned char)G.s[s].name[j]);
        u[j] = 0;
        if (!strncmp(u, t, strlen(t))) return s;
    }
    return -1;
}

/* a rival by league rank (#2) or by the start of its name (words joined) */
static int rival_of(int i) {
    if (i >= nt) return -1;
    if (tk[i][0] == '#') {
        int want = atoi(tk[i] + 1), n = 0;
        for (int r = 1; r <= G.ncos; r++)
            for (int c = 1; c < G.ncos; c++) if (G.co[c].active && league_rank(c) == r && ++n == want) return c;
        return -1;
    }
    char want[40] = "";
    for (int j = i; j < nt; j++) { strncat(want, tk[j], sizeof want - strlen(want) - 2); if (j + 1 < nt) strcat(want, " "); }
    for (int c = 1; c < G.ncos; c++) {
        if (!G.co[c].active) continue;
        char u[20]; int j = 0;
        for (; G.co[c].name[j] && j < 19; j++) u[j] = (char)toupper((unsigned char)G.co[c].name[j]);
        u[j] = 0;
        if (!strncmp(u, want, strlen(want))) return c;
    }
    return -1;
}

/* region codes as shown (US EU AS ME SA AF IN OC), plus NA and EA */
static int region_of(int i) {
    for (int r = 0; r < NUM_REG; r++) if (is(i, REG_CODE[r])) return r;
    if (is(i, "NA")) return RG_NA;
    if (is(i, "EA") || is(i, "ASIA")) return RG_EA;
    return -1;
}

static void say(int ok, const char *fmt, ...) {
    char m[64];
    va_list ap; va_start(ap, fmt); vsnprintf(m, sizeof m, fmt, ap); va_end(ap);
    ui_msg(ok ? C_HI : C_DN, "%s", m);
}

static void fix_ship(Ship *s, int refits) {
    s->cond = 1;
    s->refits |= (uint8_t)refits;
    s->pending &= (uint8_t)~(refits | RF_MAINT);
    if (s->state == VS_DOCK) { s->state = VS_IDLE; s->pending = 0; }
    s->value = ship_value_k(s);
}

static const char *const HELP[] = {
    ".cash 50m|+10m  .debt 0  .rate 2  .god  .reveal",
    ".ship cont mega [eco] [SHA]  .deliver  .fix #3|all",
    ".refit #3|all [scrubber|coating|gear|all]  .age #3 0",
    ".fuel 300  .event strike RTM 10|storm EU|canal suez",
    ".event tariff EA EU|sanctions ME|peak  .clear",
    ".cargo SHA RTM x5  .day 400  .berth RTM 3",
    ".port RTM cranes|depth|rail|fee|rep N",
    ".bankrupt #2|NAME  .rival add [bulk]|remove NAME",
};

void admin_command(const char *line) {
    split(line);
    if (!nt) return;
    double v; int rel;
    if (is(0, "HELP") || is(0, "?")) { static int pg; say(1, "%s", HELP[pg++ % 8]); return; }

    /* ---- money ---- */
    if (is(0, "CASH")) {
        if (!num(1, &v, &rel)) { say(0, ".cash 50m (set) or +10m / -5m"); return; }
        G.co[0].cash = rel ? G.co[0].cash + v : v;
        char m[16]; fmt_money(m, G.co[0].cash); say(1, "Cash %s", m); return;
    }
    if (is(0, "DEBT") || is(0, "LOAN")) {
        if (!num(1, &v, &rel)) v = 0, rel = 0;
        G.co[0].loan = rel ? G.co[0].loan + v : v;
        if (G.co[0].loan < 0) G.co[0].loan = 0;
        G.co[0].neg_days = 0;
        char m[16]; fmt_money(m, G.co[0].loan); say(1, "Loan %s", m); return;
    }
    if (is(0, "RATE")) {
        if (!num(1, &v, NULL)) { say(0, ".rate 2 (base interest %%)"); return; }
        G.ec.rate = clampf((float)v / 100, 0, 0.2f); say(1, "Base rate %.2f%%", G.ec.rate * 100); return;
    }
    if (is(0, "GOD")) { admin_god = !admin_god; say(1, "No running costs: %s", admin_god ? "on" : "off"); return; }
    if (is(0, "REVEAL")) { admin_reveal = !admin_reveal; say(1, "All coming events shown (0 News, V): %s", admin_reveal ? "on" : "off"); return; }

    /* ---- ships ---- */
    if (is(0, "SHIP")) {
        static const char *const HK[NUM_HT] = { "CONT", "BULK", "TANK", "REEF", "MPP", "HEAVY" };
        int h = -1, sz = SZ_MID, en = EN_STANDARD, p = 0;
        for (int i = 1; i < nt; i++) {
            for (int j = 0; j < NUM_HT; j++) if (pre(i, HK[j]) && strlen(tk[i]) >= 3) h = j;
            for (int j = 0; j < NUM_SZ; j++) if (pre(i, SZ_NAME[j][0] == 'f' ? "FEEDER" : j == 1 ? "MID" : j == 2 ? "LARGE" : "MEGA")) sz = j;
            if (is(i, "ECO")) en = EN_ECO; else if (is(i, "FAST")) en = EN_FAST;
            if (find_port(tk[i]) >= 0 && strlen(tk[i]) == 3) p = find_port(tk[i]);
        }
        if (h < 0) { say(0, ".ship cont|bulk|tank|reef|mpp|heavy SIZE [eco|fast] [PORT]"); return; }
        int si = add_ship(0, h, sz, en, p);
        if (si < 0) { say(0, "The world is full of ships (%d)", MAX_SHIPS); return; }
        say(1, "%s (%s %s) ready at %s", G.s[si].name, SZ_NAME[sz], HT_CODE[h], G.port[p].code); return;
    }
    if (is(0, "DELIVER")) {
        int n = 0;
        for (int i = 0; i < G.nships; i++) if (G.s[i].owner == 0 && G.s[i].state == VS_BUILD) {
            G.s[i].state = VS_IDLE; G.s[i].age = 0; G.s[i].cond = 1; G.s[i].eta = 0; G.s[i].value = ship_value_k(&G.s[i]); n++;
        }
        say(1, "%d newbuild%s delivered, nothing more to pay", n, n == 1 ? "" : "s"); return;
    }
    if (is(0, "FIX") || is(0, "REFIT")) {
        int rf = 0;
        if (is(0, "REFIT")) rf = nt < 3 || is(2, "ALL") ? 7 : pre(2, "SCRUBBER") ? RF_SCRUB : pre(2, "COATING") ? RF_COAT : pre(2, "GEAR") ? RF_GEAR : 0;
        if (is(0, "REFIT") && !rf) { say(0, ".refit #3|all scrubber|coating|gear|all"); return; }
        int n = 0;
        if (is(1, "ALL")) { for (int i = 0; i < G.nships; i++) if (G.s[i].owner == 0 && G.s[i].state != VS_BUILD) { fix_ship(&G.s[i], rf); n++; } }
        else { int si = ship_of(1); if (si >= 0) { fix_ship(&G.s[si], rf); n = 1; } }
        say(n > 0, n ? "%d ship%s like new" : "Which ship? #3 or all", n, n == 1 ? "" : "s"); return;
    }
    if (is(0, "AGE")) {
        int si = ship_of(1);
        if (si < 0 || !num(2, &v, NULL)) { say(0, ".age #3 0"); return; }
        G.s[si].age = (uint8_t)clampi((int)v, 0, 60); G.s[si].value = ship_value_k(&G.s[si]);
        say(1, "%s is %d years old", G.s[si].name, G.s[si].age); return;
    }

    /* ---- world ---- */
    if (is(0, "FUEL")) {
        if (!num(1, &v, NULL)) { say(0, ".fuel 300 ($ per tonne)"); return; }
        G.ec.fuel = G.ec.fuel_prev = clampf((float)v, 50, 5000);
        G.ec.fuel_fair = G.ec.fuel;
        say(1, "Fuel $%.0f/t (drifts back over time)", G.ec.fuel); return;
    }
    if (is(0, "EVENT")) {
        int ok = 0; double d = 0; num(nt - 1, &d, NULL);
        if (is(1, "STRIKE") && find_port(nt > 2 ? tk[2] : "") >= 0) ok = admin_event(EV_STRIKE, find_port(tk[2]), d > 0 ? (int)d : 10);
        else if (is(1, "STORM") && region_of(2) >= 0) ok = admin_event(EV_STORM, region_of(2), d > 0 ? (int)d : 5);
        else if (is(1, "CANAL")) {
            int ck = -1;
            for (int k = 1; k < NUM_CK; k++) { char u[12]; int j = 0; for (; CK_NAME[k][j]; j++) u[j] = (char)toupper((unsigned char)CK_NAME[k][j]); u[j] = 0; if (pre(2, u)) ck = k; }
            if (ck > 0) ok = admin_event(EV_CANAL, ck, d > 0 ? (int)d : 20);
        }
        else if (is(1, "TARIFF") && region_of(2) >= 0 && region_of(3) >= 0) ok = admin_event(EV_TARIFF, region_of(2) << 4 | region_of(3), d > 0 ? (int)d : 90);
        else if (pre(1, "SANCTIONS") && region_of(2) >= 0) ok = admin_event(EV_SANCTION, region_of(2), d > 0 ? (int)d : 60);
        else if (is(1, "PEAK")) ok = admin_event(EV_PEAK, 0, d > 0 ? (int)d : 60);
        else if (is(1, "OPEC") || is(1, "FUEL")) ok = admin_event(EV_OPEC, 0, d > 0 ? (int)d : 30);
        else { say(0, ".event strike|storm|canal|tariff|sanctions|peak|opec"); ui_msg(C_DN, "regions US EU AS ME SA AF IN OC; suez panama hormuz malacca"); return; }
        say(ok, ok ? "Event started" : "Could not start it (event list full?)"); return;
    }
    if (is(0, "CLEAR")) { int n = admin_clear_events(); say(1, "%d event%s cleared: canals open, strikes over", n, n == 1 ? "" : "s"); return; }
    if (is(0, "CARGO")) {
        int o = nt > 1 ? find_port(tk[1]) : -1, d = nt > 2 ? find_port(tk[2]) : -1;
        if (o < 0 || d < 0 || o == d) { say(0, ".cargo FROM TO [x5]"); return; }
        if (!num(3, &v, NULL)) v = 5;
        for (int c = 0; c < NUM_CG; c++) G.wait[o][d][c] = G.wait[o][d][c] * (float)v + G.gen[o][d][c] * 10 * (float)v;
        say(1, "Cargo waiting %s>%s x%.0f", G.port[o].code, G.port[d].code, v); return;
    }
    if (is(0, "DAY")) {
        if (!num(1, &v, NULL) || (int)v - 1 <= G.day) { say(0, ".day N runs the clock forward to day N"); return; }
        int target = (int)v - 1;
        cpu_boost();
        while (G.day < target && !G.game_over) { sim_tick(); EV.flags = 0; EV.msg[0] = 0; }
        U.running = 0;
        say(1, "Day %d", G.day + 1); return;
    }

    /* ---- rivals ---- */
    if (is(0, "BANKRUPT")) {
        int c = rival_of(1);
        if (c < 1) { say(0, ".bankrupt #rank or NAME (a rival)"); return; }
        ai_replace(c); say(1, "Done: %s takes its place", G.co[c].name); return;
    }
    if (is(0, "RIVAL")) {
        if (is(1, "ADD")) {
            static const char *const SK[NUM_STRAT] = { "LINER", "BULK", "TANKER", "REEFER", "TRAMP", "LOWCOST" };
            int st = rnd_int(NUM_STRAT);
            for (int j = 0; j < NUM_STRAT; j++) if (pre(2, SK[j])) st = j;
            int slot = -1;
            for (int c = 1; c < G.ncos; c++) if (!G.co[c].active) { slot = c; break; }
            if (slot < 0 && G.ncos < MAX_COS) slot = G.ncos++;
            if (slot < 0) { say(0, "At most %d rivals", MAX_AI); return; }
            ai_init(slot, st);
            news_add(0, NW_RIVAL, "%s enters the trade", G.co[slot].name);
            say(1, "%s (%s) joins", G.co[slot].name, STRAT_NAME[st]); return;
        }
        if (is(1, "REMOVE")) {
            int c = rival_of(2);
            if (c < 1) { say(0, ".rival remove #rank or NAME"); return; }
            char nm[20]; memcpy(nm, G.co[c].name, sizeof nm);
            ai_remove(c); say(1, "%s removed", nm); return;
        }
        say(0, ".rival add [liner|bulk|tanker|reefer|tramp|lowcost] | remove NAME"); return;
    }

    /* ---- ports ---- */
    if (is(0, "BERTH")) {
        int p = nt > 1 ? find_port(tk[1]) : -1;
        if (p < 0) { say(0, ".berth PORT [N] (free berths, the port keeps one)"); return; }
        if (!num(2, &v, NULL)) v = 1;
        int n = 0;
        for (int k = 0; k < (int)v; k++) {
            int pub = 0, pick = -1;
            for (int b = 0; b < G.nberths; b++) if (G.berth[b].port == p && G.berth[b].owner < 0) { pub++; pick = b; }
            if (pub < 2) break;
            G.berth[pick].owner = 0; G.berth[pick].price = 0; n++;
        }
        say(n > 0, "%d berth%s at %s are yours", n, n == 1 ? "" : "s", G.port[p].code); return;
    }
    if (is(0, "PORT")) {
        int p = nt > 1 ? find_port(tk[1]) : -1;
        if (p < 0 || !num(3, &v, NULL)) { say(0, ".port PORT cranes|depth|rail|fee|rep N"); return; }
        Port *P = &G.port[p];
        if (pre(2, "CRANES")) P->cranes = (uint8_t)clampi((int)v, 1, 16);
        else if (pre(2, "DEPTH")) P->depth = (uint8_t)clampi((int)v, 0, 3);
        else if (pre(2, "RAIL")) P->rail = v != 0;
        else if (pre(2, "FEE") || pre(2, "DUES")) P->fee = clampf((float)v, 1, 500);
        else if (pre(2, "REP")) P->reputation = clampf((float)v, 0, 100);
        else { say(0, ".port PORT cranes|depth|rail|fee|rep N"); return; }
        say(1, "%s: cranes %d depth %s rail %s dues $%.0fk rep %.0f", P->code, P->cranes, SZ_NAME[P->depth], P->rail ? "yes" : "no", P->fee, P->reputation); return;
    }
    say(0, "Unknown admin command: .help lists them");
}
