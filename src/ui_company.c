/* Screens 1 Company, 8 Rivals, 9 Bank, 0 News (news, log, economy). */
#include <string.h>
#include <stdio.h>
#include <math.h>
#include "ui.h"
#include "internal.h"

static const char *const WAGE_NAME[5] = { "lean", "low", "standard", "good", "premium" };

static double pl_sum(const float *pl) { double t = 0; for (int k = 0; k < NUM_PL; k++) t += pl[k]; return t; }

/* ===================== 1 COMPANY ===================== */
void scr_company(void) {
    const Company *c = &G.co[0];
    char a[16], b[16], d[16];
    section(2, " Your line");
    fmt_money(a, net_worth(0)); fmt_money(b, c->cash); fmt_money(d, c->loan);
    gfx_textf(0, 3, C_FG, -1, "Net worth %s  cash %s  loan %s", a, b, d);
    fmt_money(a, fleet_value(0));
    int n[8] = { 0 };
    for (int i = 0; i < G.nships; i++) if (G.s[i].owner == 0) n[G.s[i].state]++;
    int nsh = my_ships();
    gfx_textf(0, 4, C_FG, -1, "Fleet %d ships (%s)  routes %d  berths %d", nsh, a, my_routes(), berth_count(0));
    gfx_textf(0, 5, C_DIM, -1, "at sea %d  in port %d  idle %d  laid up %d  yard %d", n[VS_SAIL], n[VS_BERTH] + n[VS_WAIT], n[VS_IDLE], n[VS_LAID], n[VS_BUILD] + n[VS_DOCK]);
    gfx_textf(0, 6, C_DIM, -1, "Load %3.0f%%  crew %s, morale %2.0f  reliability %2.0f", fleet_load(0) * 100, WAGE_NAME[c->wage % 5], c->morale, c->reliability);
    if (CFG.f_leaders) gfx_textf(0, 7, C_DIM, -1, "League rank %d of %d   contracts %d", league_rank(0), G.ncos, contract_open(0));
    section(8, " P&L               this month    last month");
    for (int k = 0; k < NUM_PL; k++) {
        fmt_money(a, c->pl_m[k]); fmt_money(b, c->pl_lm[k]);
        gfx_textf(1, 9 + k, C_FG, -1, "%-12s", PL_NAME[k]);
        gfx_textf(18, 9 + k, pct_color(c->pl_m[k]), -1, "%11s", a);
        gfx_textf(32, 9 + k, pct_color(c->pl_lm[k]), -1, "%11s", b);
    }
    fmt_money(a, pl_sum(c->pl_m)); fmt_money(b, pl_sum(c->pl_lm));
    gfx_textf(1, 16, C_HI, -1, "Net");
    gfx_textf(18, 16, pct_color((float)pl_sum(c->pl_m)), -1, "%11s", a);
    gfx_textf(32, 16, pct_color((float)pl_sum(c->pl_lm)), -1, "%11s", b);
    section(17, " Net worth, last 120 days");
    draw_series(0, ROWY(18), SCR_W, ROWY(24) - ROWY(18) - 2, G.nw_hist, HIST, C_HI);
    if (G.game_over) gfx_text(14, 20, " BANKRUPT: game over ", C_BG, C_DN);
    else if (!nsh) gfx_text(2, 20, "No ships yet: 4 Yard buys or orders one", C_ORANGE, -1);
}

int key_company(int k) {
    if (k == 'w' || k == 'W' || k == 'b' || k == 'B') { U.screen = SCR_BANK; return 1; }
    return 0;
}

/* ===================== 8 RIVALS ===================== */
static int rank_list(int *out) {
    int n = 0;
    for (int i = 0; i < G.ncos; i++) if (G.co[i].active) out[n++] = i;
    for (int i = 1; i < n; i++) {
        int v = out[i], j = i - 1; double kv = net_worth(v);
        while (j >= 0 && net_worth(out[j]) < kv) { out[j + 1] = out[j]; j--; }
        out[j + 1] = v;
    }
    return n;
}

void scr_rivals(void) {
    int list[MAX_COS], n = rank_list(list);
    if (U.vsel >= n) U.vsel = n - 1;
    if (U.vdetail) {
        int i = list[U.vsel];
        const Company *c = &G.co[i];
        char a[16], b[16];
        section(2, " Rival line");
        gfx_textf(1, 2, C_HI, C_PANEL, " %s", i ? c->name : "You");
        if (i) gfx_textf(0, 3, C_DIM, -1, "%s: %s", STRAT_NAME[c->strat], STRAT_DESC[c->strat]);
        fmt_money(a, net_worth(i)); fmt_money(b, c->cash);
        gfx_textf(0, 4, C_FG, -1, "Net worth %s  cash %s  ships %d", a, b, ship_count(i));
        fmt_money(a, pl_sum(c->pl_lm));
        gfx_textf(0, 5, C_FG, -1, "Last month %s  reliability %2.0f  berths %d", a, c->reliability, berth_count(i));
        section(6, " Routes                      ships load  net/mo");
        int row = 7;
        for (int r = 0; r < MAX_ROUTES && row < 23; r++) {
            const Route *R = &G.r[r];
            if (!R->active || R->owner != i) continue;
            char l[32]; route_label(r, l, sizeof l);
            fmt_money(a, R->rev_lm - R->cost_lm);
            gfx_textf(1, row, C_FG, -1, "%-27s %3d %3.0f%% %9s", l, route_ships(r), R->load_avg * 100, a);
            row++;
        }
        if (row == 7) gfx_text(1, 7, "no routes", C_DIM, -1);
        return;
    }
    section(2, " #  Line             Type      Ships  Net worth  Ret");
    for (int k = 0; k < n && k < 20; k++) {
        int i = list[k], row = 3 + k;
        const Company *c = &G.co[i];
        if (k == U.vsel) hl_row(row, C_SEL);
        char a[16]; fmt_money(a, net_worth(i));
        double st = c->start > 0 ? c->start : 1;
        float ret = (float)(net_worth(i) / st - 1);
        gfx_textf(0, row, i == 0 ? C_HI : C_FG, -1, "%2d %-16s %-9s %4d %10s", k + 1, i ? c->name : "You", i ? STRAT_NAME[c->strat] : "-", ship_count(i), a);
        char p[12]; fmt_pct(p, ret);
        gfx_textf(46, row, pct_color(ret), -1, "%6s", p);
    }
}

int key_rivals(int k) {
    int list[MAX_COS], n = rank_list(list);
    if (U.vdetail) { if (k == K_ESC || k == K_ENTER || k == K_BS) { U.vdetail = 0; return 1; } return list_key(k, &U.vsel, n); }
    if (k == K_ENTER) { U.vdetail = 1; return 1; }
    return list_key(k, &U.vsel, n);
}

/* ===================== 9 BANK ===================== */
void scr_bank(void) {
    const Company *c = &G.co[0];
    char a[16], b[16], d[16];
    section(2, " Bank");
    fmt_money(a, c->cash); fmt_money(b, c->loan); fmt_money(d, credit_limit(0));
    gfx_textf(0, 3, C_FG, -1, "Cash %s   loan %s   limit %s", a, b, d);
    fmt_money(a, c->loan * loan_rate(0) / 12);
    gfx_textf(0, 4, C_FG, -1, "Rate %.2f%% (base %.2f%%)  interest %s/month", loan_rate(0) * 100, G.ec.rate * 100, a);
    gfx_text(0, 5, "Limit: 60% of ships and berths. Rate rises with", C_DIM, -1);
    gfx_text(0, 6, "the loan. 60 days in the red with negative net", C_DIM, -1);
    gfx_text(0, 7, "worth is bankruptcy.", C_DIM, -1);
    if (c->neg_days) gfx_textf(22, 7, C_DN, -1, "In the red %d days!", c->neg_days);
    section(9, " Crew wages (whole company)");
    for (int w = 0; w < 5; w++) {
        int row = 10 + w;
        if (w == c->wage) hl_row(row, C_SEL);
        static const float WX[5] = { 0.75f, 0.9f, 1.0f, 1.15f, 1.35f };
        gfx_textf(1, row, w == c->wage ? C_HI : C_FG, -1, "%d %-9s x%.2f  morale -> %3d", w, WAGE_NAME[w], WX[w], 40 + 15 * w);
    }
    float crew = 0;
    for (int i = 0; i < G.nships; i++) if (G.s[i].owner == 0 && G.s[i].state != VS_BUILD) crew += crew_cost_day(&G.s[i], 0);
    fmt_money(a, crew * 30);
    gfx_textf(0, 15, C_FG, -1, "Crew bill %s/month  morale now %2.0f", a, c->morale);
    gfx_text(0, 16, "Morale speeds cargo work and cuts breakdowns;", C_DIM, -1);
    gfx_text(0, 17, "under 30 crews may refuse to sail.", C_DIM, -1);
    section(18, " Cash, last 120 days");
    draw_series(0, ROWY(19), SCR_W, ROWY(24) - ROWY(19) - 2, G.cash_hist, HIST, C_CYAN);
}

int key_bank(int k) {
    if (k == 'b' || k == 'B') { int ok = act_borrow(0, 5e6); ui_msg(ok ? C_UP : C_DN, ok ? "Borrowed up to 5M" : "No more credit"); return 1; }
    if (k == 'r' || k == 'R') { int ok = act_repay(0, 5e6); ui_msg(ok ? C_UP : C_DN, ok ? "Repaid up to 5M" : "Nothing to repay"); return 1; }
    if (k == K_LEFT || k == K_RIGHT || k == K_UP || k == K_DOWN) {
        int d = k == K_LEFT || k == K_UP ? -1 : 1;
        act_wage(0, clampi(G.co[0].wage + d, 0, 4));
        return 1;
    }
    return 0;
}

/* ===================== 0 NEWS / LOG / ECONOMY ===================== */
static void list_ring(const News *ring, int head, int n, int max, int news) {
    int rows = 21;
    if (U.nscroll > n - rows) U.nscroll = n - rows > 0 ? n - rows : 0;
    for (int r = 0; r < rows && U.nscroll + r < n; r++) {
        const News *x = &ring[(head - 1 - U.nscroll - r + max * 2) % max];
        char d[20]; fmt_date(d, x->day, -1);
        int col = x->tone > 0 ? C_UP : x->tone < 0 ? C_DN : C_FG;
        gfx_textf(0, 3 + r, C_DIM, -1, "%-9.9s", d);
        gfx_textf(10, 3 + r, news && x->kind == NW_MARKET ? C_LIGHT : col, -1, "%.43s", x->text);
    }
    if (!n) gfx_text(1, 3, "nothing yet", C_DIM, -1);
}

static void economy(void) {
    const Econ *e = &G.ec;
    char b[48];
    gfx_textf(0, 3, C_FG, -1, "Fuel $%.0f/t   trade index %.2f   base rate %.2f%%", e->fuel, e->trade_idx, e->rate * 100);
    for (int s = 0; s < NUM_SEC; s++) {
        gfx_textf(1, 4 + s, C_FG, -1, "%-12s %4.2f", SEC_NAME[s], e->sector[s]);
        draw_bar(19, 4 + s, 12, (e->sector[s] - 0.4f) / 1.4f, e->sector[s] >= 1 ? C_UP : C_DN);
    }
    int row = 4;
    for (int k = 1; k < NUM_CK; k++) if (e->choke[k] > 0) gfx_textf(33, row++, C_DN, -1, "%s %s", CK_NAME[k], e->choke[k] >= 1 ? "closed" : "slow");
    section(10, " Average spot rates ($/unit/1000nm)");
    for (int c = 0; c < NUM_CG; c++) {
        float v = G.hist_n ? G.rate_hist[c][(G.hist_pos + HIST - 1) % HIST] : 0;
        gfx_textf(1, 11 + c, C_FG, -1, "%-11s %7.1f /%s", CG_NAME[c], v, CG_UNIT[c]);
    }
    section(16, " Coming up");
    row = 17;
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < MAX_EVENTS && row < 24; i++) {
            const Event *ev = &G.ev[i];
            if (!event_visible(ev) || (pass == 0) != (ev->active != 0)) continue;
            event_text(ev, b, sizeof b);
            if (ev->active) gfx_textf(0, row++, C_ORANGE, -1, "now   %-28s %d days left", b, ev->start + ev->dur - G.day);
            else gfx_textf(0, row++, C_FG, -1, "in %2d %-28s %3d%%", ev->start - G.day, b, ev->prob);
        }
}

void scr_news(void) {
    static const char *const V[3] = { " News", " Your log", " Economy and calendar" };
    section(2, V[U.nview % 3]);
    switch (U.nview % 3) {
        case 0: list_ring(G.news, G.news_head, G.news_n, MAX_NEWS, 1); break;
        case 1: list_ring(G.log, G.log_head, G.log_n, MAX_LOG, 0); break;
        case 2: economy(); break;
    }
}

int key_news(int k) {
    if (k == 'v' || k == 'V' || k == K_RIGHT) { U.nview = (U.nview + 1) % 3; U.nscroll = 0; return 1; }
    if (k == K_LEFT) { U.nview = (U.nview + 2) % 3; U.nscroll = 0; return 1; }
    if (k == K_DOWN) { U.nscroll++; return 1; }
    if (k == K_UP) { if (U.nscroll) U.nscroll--; return 1; }
    return 0;
}
