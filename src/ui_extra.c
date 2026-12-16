/* Full-screen views: the big chart, the options chain, the heatmap and
 * portfolio analytics with a what-if. */
#include <string.h>
#include <stdio.h>
#include <math.h>
#include "ui.h"
#include "internal.h"

static const int RANGES[5] = { 10, 30, 60, 90, HIST - 1 };
static const char *const RANGE_TXT[5] = { "10d", "30d", "60d", "90d", "all" };

/* ===================== FULL CHART ===================== */
void scr_chart(void) {
    const Asset *a = &G.a[U.cur];
    if (U.ch_range < 0 || U.ch_range > 4) U.ch_range = 2;
    int days = RANGES[U.ch_range];
    char p[16]; fmt_price(p, a->price);
    gfx_rows(2, 1, C_BAR);
    gfx_textf(0, 2, asset_color(a), C_BAR, "%s", a->tk);
    gfx_textf(15, 2, C_FG, C_BAR, "%s", p);
    float chg = a->prev_close > 0 ? a->price / a->prev_close - 1 : 0;
    char c[12]; fmt_pct(c, chg);
    gfx_textf(25, 2, pct_color(chg), C_BAR, "%s", c);
    gfx_textf(34, 2, C_DIM, C_BAR, "%s %s%s", RANGE_TXT[U.ch_range], U.candles ? "candle" : "line", U.ch_ma ? " MA" : "");
    int x = 0, y = ROWY(3), w = SCR_W, h = ROWY(21) - y;
    draw_chart(x, y, w, h, U.cur, days, U.candles, 1);
    int n = days + 1, avail = bars_available(U.cur) + 1;
    if (n > avail) n = avail;
    /* 10-day moving average over the price area */
    if (U.ch_ma && n > 10) {
        float lo = 1e30f, hi = -1e30f;
        for (int k = 0; k < n; k++) { float o, hh, ll, cc; bar_at(U.cur, k, n, &o, &hh, &ll, &cc); if (ll < lo) lo = ll; if (hh > hi) hi = hh; }
        if (G.reveal) { if (a->fair < lo) lo = a->fair; if (a->fair > hi) hi = a->fair; }
        if (hi <= lo) { hi = lo * 1.01f + 1e-6f; lo *= 0.99f; }
        float pad = (hi - lo) * 0.06f; hi += pad; lo -= pad;
        int ph = h - h / 5, ih = ph - 2, px = -1, py = 0;
        for (int k = 9; k < n; k++) {
            float s = 0;
            for (int j = k - 9; j <= k; j++) { float o, hh, ll, cc; bar_at(U.cur, j, n, &o, &hh, &ll, &cc); s += cc; }
            s /= 10;
            int xx = x + 1 + (int)((long)k * (w - 3) / n + (w - 3) / n / 2);
            int yy = y + 1 + (int)((hi - s) / (hi - lo) * (ih - 1));
            if (px >= 0) gfx_line(px, py, xx, yy, C_CYAN);
            px = xx; py = yy;
        }
    }
    /* cursor readout */
    if (U.ch_cursor > n - 1) U.ch_cursor = n - 1;
    if (U.ch_cursor < 0) U.ch_cursor = 0;
    int k = n - 1 - U.ch_cursor;
    float o, hh, ll, cc;
    if (n >= 1) {
        bar_at(U.cur, k, n, &o, &hh, &ll, &cc);
        int cx = x + 1 + (int)((long)k * (w - 3) / (n > 0 ? n : 1) + (w - 3) / (n > 0 ? n : 1) / 2);
        for (int yy = y; yy < y + h; yy += 3) gfx_pixel(cx, yy, C_HI);
        char d[20]; fmt_date(d, G.day - U.ch_cursor, -1);
        char so[12], sh[12], sl[12], sc[12];
        fmt_price(so, o); fmt_price(sh, hh); fmt_price(sl, ll); fmt_price(sc, cc);
        gfx_textf(0, 21, C_DIM, -1, "%s", d);
        gfx_textf(0, 22, C_FG, -1, "O %s H %s L %s C %s", so, sh, sl, sc);
        float v = U.ch_cursor == 0 ? a->vol_today : bar_vol(U.cur, (G.hist_pos - U.ch_cursor + HIST * 4) % HIST);
        char vb[16]; fmt_units(vb, v);
        gfx_textf(14, 21, C_DIM, -1, "vol %s  sigma %.1f%%/d", vb, a->sigma * 100);
    }

}

int key_chart(int k) {
    if (k == K_LEFT) { U.ch_cursor++; return 1; }
    if (k == K_RIGHT) { if (U.ch_cursor) U.ch_cursor--; return 1; }
    if (k == 'r' || k == 'R') { U.ch_range = (U.ch_range + 1) % 5; U.ch_cursor = 0; return 1; }
    if (k == 'c' || k == 'C') { U.candles = !U.candles; return 1; }
    if (k == 'm' || k == 'M') { U.ch_ma = !U.ch_ma; return 1; }
    if (k == K_UP) { step_asset(-1); return 1; }
    if (k == K_DOWN) { step_asset(1); return 1; }
    if (k == 'b' || k == 'B') { ticket_open(U.cur, 1); return 1; }
    if (k == 's' || k == 'S') { ticket_open(U.cur, -1); return 1; }
    if (k == K_ESC || k == K_BS || k == 'g' || k == 'G') { U.screen = SCR_ASSET; return 1; }
    return 0;
}

/* ===================== OPTIONS CHAIN ===================== */
#define NSTRIKE 9
static float held_lots(int ai, int put, int exp, float strike) {
    float q = 0;
    for (int i = 0; i < MAX_OPTS; i++) {
        const OptPos *o = &G.opt[i];
        if (o->active && o->ai == ai && o->put == put && o->expiry == exp && fabsf(o->strike - strike) < strike * 1e-4f) q += o->qty;
    }
    return q;
}

void scr_chain(void) {
    const Asset *a = &G.a[U.cur];
    if (!a->key) { ui_msg(C_DIM, "No options listed on %s", a->tk); U.screen = SCR_ASSET; return; }
    if (U.op_exp < 0) U.op_exp = 0;
    if (U.op_exp > 2) U.op_exp = 2;
    if (U.op_row < 0) U.op_row = 0;
    if (U.op_row >= NSTRIKE) U.op_row = NSTRIKE - 1;
    if (U.op_qty < 1) U.op_qty = 1;
    int exp = opt_expiry(U.op_exp);
    float T = (exp - G.day + (24 - G.hour) / 24.0f) / (float)DAYS_PER_YEAR;
    if (T < 1e-4f) T = 1e-4f;
    float S = a->price, sig = opt_sigma(U.cur);
    char p[16], d[20]; fmt_price(p, S); fmt_date(d, exp, -1);
    gfx_rows(2, 1, C_BAR);
    gfx_textf(0, 2, asset_color(a), C_BAR, "%s options", a->tk);
    gfx_textf(22, 2, C_FG, C_BAR, "spot %s", p);
    gfx_textf(39, 2, C_DIM, C_BAR, "vol %.0f%%", sig * 100);
    gfx_textf(0, 3, C_DIM, -1, "Expiry %d/3: %s (%dd)  lot = %.0f units", U.op_exp + 1, d, exp - G.day, OPT_LOT);
    gfx_rows(4, 1, C_PANEL);
    gfx_text(0, 4, "  Calls   Delta Held   Strike   Puts    Delta Held", C_DIM, C_PANEL);
    for (int r = 0; r < NSTRIKE; r++) {
        int row = 5 + r * 2;
        float K = opt_strike(U.cur, r);
        float cp = bs_price(S, K, T, sig, G.ec.rate, 0) * OPT_LOT, pp = bs_price(S, K, T, sig, G.ec.rate, 1) * OPT_LOT;
        float cd = bs_delta(S, K, T, sig, G.ec.rate, 0), pd = bs_delta(S, K, T, sig, G.ec.rate, 1);
        int itm_c = S > K, itm_p = S < K;
        if (r == U.op_row) {
            gfx_fill(U.op_put ? 26 * CW : 0, ROWY(row), 26 * CW, CH, C_SEL);
        }
        char cs[16], ps[16], ks[16];
        fmt_price(cs, cp); fmt_price(ps, pp); fmt_price(ks, K);
        float hc = held_lots(U.cur, 0, exp, K), hp = held_lots(U.cur, 1, exp, K);
        gfx_textf(1, row, itm_c ? C_HI : C_FG, -1, "%8s %5.2f", cs, cd);
        if (hc) gfx_textf(16, row, hc > 0 ? C_UP : C_DN, -1, "%+4.0f", hc);
        gfx_textf(21, row, fabsf(K - S) < S * 0.025f ? C_HI : C_DIM, -1, "%8s", ks);
        gfx_textf(30, row, itm_p ? C_HI : C_FG, -1, "%8s %5.2f", ps, pd);
        if (hp) gfx_textf(46, row, hp > 0 ? C_UP : C_DN, -1, "%+4.0f", hp);
    }
    float K = opt_strike(U.cur, U.op_row);
    float prem = bs_price(S, K, T, sig, G.ec.rate, U.op_put) * OPT_LOT * U.op_qty;
    char pr[16]; fmt_money(pr, prem);
    gfx_textf(0, 23, C_HI, -1, "%d lot%s %s %s: %s", U.op_qty, U.op_qty > 1 ? "s" : "", U.op_put ? "put" : "call", "", pr);

}

int key_chain(int k) {
    if (k == K_UP) { U.op_row--; if (U.op_row < 0) U.op_row = 0; return 1; }
    if (k == K_DOWN) { U.op_row++; if (U.op_row >= NSTRIKE) U.op_row = NSTRIKE - 1; return 1; }
    if (k == K_LEFT || k == K_RIGHT) { U.op_put = !U.op_put; return 1; }
    if (k == 'e' || k == 'E' || k == 'x' || k == 'X') { U.op_exp = (U.op_exp + 1) % 3; return 1; }
    if (k == '+' || k == '=') { if (U.op_qty < 50) U.op_qty++; return 1; }
    if (k == '-' || k == '_') { if (U.op_qty > 1) U.op_qty--; return 1; }
    if (k == 'b' || k == 'B' || k == 'w' || k == 'W') {
        float lots = (k == 'b' || k == 'B') ? (float)U.op_qty : -(float)U.op_qty;
        if (G.scn.kind && (G.scn.def.restrict_ & R_NOOPT)) { ui_msg(C_DN, "%s", scn_forbids(R_NOOPT)); game_sfx(SFX_ERROR); return 1; }
        if (opt_trade(U.cur, U.op_put, opt_expiry(U.op_exp), opt_strike(U.cur, U.op_row), lots)) {
            ui_msg(C_UP, "%s %d %s %s", lots > 0 ? "Bought" : "Wrote", U.op_qty, G.a[U.cur].tk, U.op_put ? "put" : "call");
            game_sfx(lots > 0 ? SFX_OPT_BUY : SFX_OPT_SELL);
        } else { ui_msg(C_DN, "%s", EV.msg[0] ? EV.msg : "Option trade refused"); game_sfx(SFX_ERROR); }
        return 1;
    }
    if (k == K_ESC || k == K_BS) { U.screen = SCR_ASSET; return 1; }
    return 0;
}

/* ===================== HEATMAP ===================== */
/* modes: day change of instruments, port congestion, lane utilisation */
static const char *const HM[3] = { "Day change", "Port congestion", "Lane utilisation" };

static int heat_bg(float v, int mode) {
    if (mode == 0) return v > 0.03f ? C_UPBG : v < -0.03f ? C_DNBG : C_PANEL;
    return v < 0.35f ? C_UPBG : v < 0.75f ? C_PANEL : C_DNBG;
}

void scr_heat(void) {
    if (U.heat_mode < 0 || U.heat_mode > 2) U.heat_mode = 0;
    gfx_rows(2, 1, C_BAR);
    gfx_textf(0, 2, C_HI, C_BAR, "Heatmap: %s", HM[U.heat_mode]);
    gfx_text(38, 2, "V: next view", C_DIM, C_BAR);
    int items[MAX_ASSETS], n = 0;
    if (U.heat_mode == 0) { for (int i = 0; i < G.nassets; i++) if (!G.a[i].delisted) items[n++] = i; }
    else if (U.heat_mode == 1) { for (int p = 0; p < G.nports; p++) items[n++] = p; }
    else { for (int l = 0; l < G.nlanes; l++) items[n++] = l; }
    if (U.heat_sel >= n) U.heat_sel = n - 1;
    if (U.heat_sel < 0) U.heat_sel = 0;
    int cols = 4, cw = SCR_W / cols, ch = 2 * CH;
    int rows_fit = (ROWY(23) - ROWY(3)) / ch;
    int first = (U.heat_sel / cols >= rows_fit) ? (U.heat_sel / cols - rows_fit + 1) * cols : 0;
    for (int j = first; j < n && (j - first) / cols < rows_fit; j++) {
        int x = (j % cols) * cw, y = ROWY(3) + ((j - first) / cols) * ch;
        char top[16], bot[16]; float v;
        int fg = C_FG;
        if (U.heat_mode == 0) {
            const Asset *a = &G.a[items[j]];
            v = a->prev_close > 0 ? a->price / a->prev_close - 1 : 0;
            snprintf(top, sizeof top, "%.12s", a->tk);
            fmt_pct(bot, v); fg = asset_color(a);
        } else if (U.heat_mode == 1) {
            const Port *p = &G.port[items[j]];
            v = p->congestion;
            snprintf(top, sizeof top, "%s %.8s", p->code, p->name);
            snprintf(bot, sizeof bot, "%3.0f%% q%.0f", v * 100, p->queue);
        } else {
            const Lane *l = &G.lane[items[j]];
            v = clampf(l->util - 0.3f, 0, 2);
            snprintf(top, sizeof top, "%s", l->code);
            snprintf(bot, sizeof bot, "util %.0f%%", l->util * 100);
        }
        gfx_fill(x + 1, y + 1, cw - 2, ch - 2, heat_bg(v, U.heat_mode));
        if (j == U.heat_sel) gfx_box(x, y, cw, ch, C_HI);
        gfx_text_px(x + 4, y + 1, top, fg, -1);
        gfx_text_px(x + 4, y + CH, bot, U.heat_mode == 0 ? pct_color(v) : cong_color(v), -1);
    }

}

int key_heat(int k) {
    int n = U.heat_mode == 0 ? G.nassets : U.heat_mode == 1 ? G.nports : G.nlanes;
    if (k == K_LEFT && U.heat_sel > 0) { U.heat_sel--; return 1; }
    if (k == K_RIGHT && U.heat_sel < n - 1) { U.heat_sel++; return 1; }
    if (k == K_UP && U.heat_sel >= 4) { U.heat_sel -= 4; return 1; }
    if (k == K_DOWN && U.heat_sel + 4 < n) { U.heat_sel += 4; return 1; }
    if (k == 'v' || k == 'V' || k == K_F7) { U.heat_mode = (U.heat_mode + 1) % 3; U.heat_sel = 0; return 1; }
    if (k == K_ENTER) {
        if (U.heat_mode == 0) {
            int j = 0;
            for (int i = 0; i < G.nassets; i++) if (!G.a[i].delisted) { if (j == U.heat_sel) { ui_goto_asset(i); break; } j++; }
        } else if (U.heat_mode == 1) { U.pcur = U.heat_sel; U.amode = AM_PORT; U.screen = SCR_ASSET; }
        else { U.lcur = U.heat_sel; U.amode = AM_LANE; U.screen = SCR_ASSET; }
        return 1;
    }
    if (k == K_ESC || k == K_BS) { U.screen = SCR_MARKET; return 1; }
    return 0;
}

/* ===================== ANALYTICS ===================== */
static int wi_fuel = 2, wi_dem = 2;   /* what-if steps */
static const float WI_FUEL[5] = { -0.3f, -0.15f, 0, 0.25f, 0.5f };
static const float WI_DEM[5] = { -0.25f, -0.1f, 0, 0.1f, 0.2f };

void scr_analytics(void) {
    char m[16], m2[16];
    gfx_rows(2, 1, C_BAR);
    gfx_text(0, 2, "Portfolio analytics", C_HI, C_BAR);
    double eq = equity_of(0);
    float ret = G.start_cash > 0 ? (float)(eq / G.start_cash - 1) : 0;
    fmt_money(m, eq);
    gfx_textf(22, 2, pct_color(ret), C_BAR, "%s %+.1f%%", m, ret * 100);
    /* equity curve */
    draw_series(0, ROWY(3), SCR_W, 4 * CH, G.eq_hist, HIST, C_UP);
    int r = 7;
    float util = player_utilization();
    gfx_textf(0, r, C_FG, -1, "Fleet use %3.0f%%", util * 100); draw_bar(16, r, 10, util, util > 0.8f ? C_UP : C_ORANGE);
    gfx_textf(28, r++, C_FG, -1, "Beta to HTVI %.2f", beta_to_index());
    gfx_textf(0, r, C_FG, -1, "Max drawdown %.1f%%", G.maxdd * 100);
    gfx_textf(28, r++, C_FG, -1, "Berth share %.1f%%", port_thru_owner(0) * 100);
    fmt_money(m, G.realized); fmt_money(m2, G.op_income * 1000);
    gfx_textf(0, r++, C_DIM, -1, "Realized %s  operations %s", m, m2);
    fmt_money(m, G.fees_paid); fmt_money(m2, G.borrow_paid + G.interest_paid);
    gfx_textf(0, r++, C_DIM, -1, "Fees %s  borrow+interest %s", m, m2);
    section(r++, " Exposure by commodity");
    double emax = 1;
    for (int c = 0; c < NUM_COM; c++) { double e = fabs(exposure_com(c)); if (e > emax) emax = e; }
    for (int c = 0; c < NUM_COM; c += 2) {
        for (int h = 0; h < 2 && c + h < NUM_COM; h++) {
            double e = exposure_com(c + h);
            int x = h * 27;
            fmt_money(m, e);
            gfx_textf(x, r, C_DIM, -1, "%-4s", COM_CODE[c + h]);
            gfx_textf(x + 5, r, e >= 0 ? C_UP : C_DN, -1, "%9s", m);
            draw_bar(x + 15, r, 10, (float)(fabs(e) / emax), e >= 0 ? C_UP : C_DN);
        }
        r++;
    }
    section(r++, " Exposure by lane (top)");
    int shown = 0;
    {
        int order[MAX_LANES], nl = 0;
        for (int l = 0; l < G.nlanes; l++) order[nl++] = l;
        for (int i = 1; i < nl; i++) { int v = order[i], j = i - 1; while (j >= 0 && fabs(exposure_lane(order[j])) < fabs(exposure_lane(v))) { order[j + 1] = order[j]; j--; } order[j + 1] = v; }
        for (int i = 0; i < nl && shown < 4; i++) {
            double e = exposure_lane(order[i]);
            if (fabs(e) < 1) break;
            fmt_money(m, e);
            gfx_textf((shown % 2) * 27, r + shown / 2, e >= 0 ? C_UP : C_DN, -1, "%-6s %10s", G.lane[order[i]].code, m);
            shown++;
        }
        if (!shown) gfx_text(1, r, "No lane exposure", C_DIM, -1);
        r += 2;
    }
    section(r++, " What if...");
    double after, delta;
    whatif(WI_FUEL[wi_fuel], WI_DEM[wi_dem], &after, &delta);
    fmt_money(m, delta);
    gfx_textf(0, r++, C_FG, -1, "Fuel %+.0f%%  demand %+.0f%%  -> net worth %s", WI_FUEL[wi_fuel] * 100, WI_DEM[wi_dem] * 100, m);
    (void)after;

}

int key_analytics(int k) {
    if (k == 'f' || k == 'F') { wi_fuel = (wi_fuel + 1) % 5; return 1; }
    if (k == 'd' || k == 'D') { wi_dem = (wi_dem + 1) % 5; return 1; }
    if (k == K_ESC || k == K_BS || k == K_F8) { U.screen = SCR_PORT; return 1; }
    return 0;
}
