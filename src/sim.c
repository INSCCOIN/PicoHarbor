/* The clock: one sim_tick() is one game hour; every 24th closes the day.
 *
 * Fair values (asset_fair) are where the fundamentals meet the market:
 *   lane rate  = base x (utilisation / 0.88)^3 x (fuel / 600)^0.3
 *                utilisation = cargo demand / effective fleet capacity
 *                demand   = start demand x sector demand x season x policy
 *                capacity = ships on the lane, cut by detours (closed
 *                           canals) and by congestion at the two ends
 *   berth slot = port dues x occupancy x (1 + congestion^2) x reputation
 *   fuel       = the economy's bunker price
 *   futures    = the underlying, rolled along the curve (fuel_fwd) or
 *                expected to revert toward fair over the tenor
 *   indexes    = weighted geometric mean of their lane rates
 *   VSLX       = vessel values, following rates with a 0.6 elasticity
 * The log of each factor is kept per asset (Asset.drv) so the close can say
 * which one moved a price (news.c).
 *
 * Prices themselves only change by trading (book.c): every hour noise
 * traders, part informed by fair value, trade against the market maker,
 * whose quotes lean toward fair. AI operators trade on top (ai.c). */
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>
#include "game.h"
#include "internal.h"
#include "settings.h"

/* ---------- formatting ---------- */
extern const char *CUR;
void fmt_money(char *b, double v) {
    const char *s = v < 0 ? "-" : "";
    double a = fabs(v);
    if (a >= 1e9) sprintf(b, "%s%s%.2fB", s, CUR, a / 1e9);
    else if (a >= 1e6) sprintf(b, "%s%s%.2fM", s, CUR, a / 1e6);
    else if (a >= 1e4) sprintf(b, "%s%s%.1fk", s, CUR, a / 1e3);
    else sprintf(b, "%s%s%.0f", s, CUR, a);
}

void fmt_price(char *b, float p) {
    float a = fabsf(p);
    if (a >= 10000) sprintf(b, "%.0f", p);
    else if (a >= 1000) sprintf(b, "%.1f", p);
    else if (a >= 100) sprintf(b, "%.2f", p);
    else sprintf(b, "%.3f", p);
}

void fmt_units(char *b, double v) {
    double a = fabs(v);
    if (a >= 1e6) sprintf(b, "%.2fM", v / 1e6);
    else if (a >= 1e5) sprintf(b, "%.0fk", v / 1e3);
    else if (fabs(v - floor(v + 0.5)) < 0.005) sprintf(b, "%.0f", v);
    else sprintf(b, "%.2f", v);
}

static const char *const MON[12] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
void fmt_date(char *b, int day, int hour) {
    if (day < 0) day = 0;
    int y = day / DAYS_PER_YEAR + 1, d = day % DAYS_PER_YEAR;
    int n = CFG.date_fmt == 1 ? sprintf(b, "D%d", day + 1) : sprintf(b, "Y%d %s%02d", y, MON[d / 30], d % 30 + 1);
    if (hour >= 0) sprintf(b + n, " %02dh", hour);
}

void raise_pause(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    vsnprintf(EV.msg, sizeof EV.msg, fmt, ap);
    va_end(ap);
    EV.flags |= EV_PAUSE;
    game_sfx(SFX_ALERT);
}

/* ---------- packed history ---------- */
uint16_t pack_px(float p, float base) {
    if (p <= 0 || base <= 0) return 0;
    float v = 32768.0f + logf(p / base) * 2048.0f;
    return (uint16_t)(v < 1 ? 1 : v > 65535 ? 65535 : v + 0.5f);
}
float unpack_px(uint16_t v, float base) { return v ? base * expf((v - 32768.0f) / 2048.0f) : 0; }
static uint16_t pack_vol(float v) { float x = v > 0 ? logf(1 + v) * 2048.0f : 0; return (uint16_t)(x > 65535 ? 65535 : x); }
float bar_close(int ai, int idx) { return unpack_px(G.hist[ai][idx].c, G.a[ai].base); }
float bar_open(int ai, int idx)  { return unpack_px(G.hist[ai][idx].o, G.a[ai].base); }
float bar_hi(int ai, int idx)    { return unpack_px(G.hist[ai][idx].h, G.a[ai].base); }
float bar_lo(int ai, int idx)    { return unpack_px(G.hist[ai][idx].l, G.a[ai].base); }
float bar_vol(int ai, int idx)   { return expf(G.hist[ai][idx].v / 2048.0f) - 1; }

float asset_ret(int ai, int days) {
    if (days < 1 || G.hist_n < 1) return G.a[ai].price / G.a[ai].prev_close - 1;
    if (days > G.hist_n) days = G.hist_n;
    float c = bar_close(ai, (G.hist_pos - days + HIST * 4) % HIST);
    return c > 0 ? G.a[ai].price / c - 1 : 0;
}

/* ---------- fair values ---------- */
float lane_policy(int lane) {
    const Lane *l = &G.lane[lane];
    int ra = G.port[l->a].region, rb = G.port[l->b].region;
    float f = 1;
    if (G.ec.tariff[ra] & (1 << rb)) f *= 0.8f;
    if (G.ec.sanction[ra] || G.ec.sanction[rb]) f *= 0.65f;
    return f;
}

static float wavg_index(int which) {
    double s = 0, w = 0;
    for (int i = 0; i < G.nassets; i++) {
        const Asset *a = &G.a[i];
        if (a->kind != K_RATE || a->delisted) continue;
        int in = which == 0 || (which == 1 && (a->com == CM_CNTN || a->com == CM_REEF))
              || (which == 2 && (a->com == CM_DRYB || a->com == CM_LIQB || a->com == CM_PROJ)) || (which == 3 && is_hype(a->com));
        if (!in) continue;
        double wt = a->dem0 * a->base + 1;
        s += wt * log(a->price / a->base); w += wt;
    }
    return w > 0 ? (float)(1000.0 * exp(s / w)) : 1000;
}

float idx_value(void) { return G.a[G.idx_asset].price; }

float asset_fair(int ai) {
    Asset *a = &G.a[ai];
    for (int k = 0; k < NUM_DR; k++) a->drv[k] = 0;
    switch (a->kind) {
        case K_RATE: {
            const Lane *l = &G.lane[a->lane];
            /* the operators' ships plus a background charter fleet worth half
             * the lane's starting capacity, so one ship joining or leaving
             * moves rates without making them jump */
            float base_sup = a->dem0 / 0.88f;
            a->sup_s += (rate_supply(ai) - a->sup_s) * 0.01f;      /* ~4 days to absorb a move */
            float nom = 0.5f * base_sup + 0.5f * a->sup_s;
            float cyc = 2.0f * l->days + 2;
            float f_det = cyc / (2.0f * l->days * (1 + l->detour) + 2);
            float cyc2 = 2.0f * l->days * (1 + l->detour) + 2;
            float f_cong = cyc2 / (cyc2 + 3.0f * (G.port[l->a].congestion + G.port[l->b].congestion) + (G.port[l->a].strike_days || G.port[l->b].strike_days ? 4.0f : 0));
            float sup = nom * f_det * f_cong;
            a->supply = sup;
            float dem_f = com_demand(a->com), sea = season_factor(G.day), pol = lane_policy(a->lane);
            float dem = a->dem0 * dem_f * sea * pol;
            float util = sup > 1 ? dem / sup : 3.0f;
            a->util = clampf(util, 0.05f, 3.0f);
            float fuel = G.ec.fuel / 600.0f;
            /* freight is convex: rates rise faster as the fleet fills up */
            const float E = 2.2f;
            a->drv[DR_DEMAND] = E * logf(dem_f);
            a->drv[DR_SEASON] = E * logf(sea);
            a->drv[DR_POLICY] = E * logf(pol);
            a->drv[DR_CAPACITY] = -E * logf((nom > 1 ? nom : 1) / base_sup);
            a->drv[DR_DISRUPT] = -E * logf(f_det);
            a->drv[DR_CONGEST] = -E * logf(f_cong);
            a->drv[DR_FUEL] = 0.3f * logf(fuel);
            float m = clampf(powf(a->util / 0.88f, E), 0.3f, 4.5f);
            return lane_rate_base(a->com, a->lane) * m * powf(fuel, 0.3f);
        }
        case K_SLOT: {
            const Port *p = &G.port[a->port];
            float occ = 0.5f + p->occ, cong = 1 + p->congestion * p->congestion, rep = sqrtf(p->reputation / 70.0f);
            a->drv[DR_DEMAND] = logf(occ); a->drv[DR_CONGEST] = logf(cong);
            return p->fee * 48.0f * occ * cong * rep * (p->strike_days ? 0.85f : 1.0f);
        }
        case K_FUEL:
            a->drv[DR_FUEL] = logf(G.ec.fuel / 600.0f);
            return G.ec.fuel;
        case K_FUT: {
            const Asset *u = &G.a[a->under];
            if (u->kind == K_FUEL) {
                a->drv[DR_FUEL] = logf(G.ec.fuel / 600.0f);
                return u->price * fuel_fwd(a->tenor) / G.ec.fuel;
            }
            return fut_fair(ai);
        }
        case K_INDEX: {
            int which = ai == G.idx_asset ? 0 : a->com == CM_CNTN ? 1 : a->com == CM_DRYB ? 2 : 3;
            float v = wavg_index(which);
            /* the broad index also tracks world trade volume */
            if (which == 0) v *= 0.7f + 0.3f * G.ec.trade_idx;
            a->drv[DR_DEMAND] = logf(v / 1000.0f);
            return v;
        }
        case K_VSL: {
            float r = wavg_index(0) / 1000.0f;
            return 1000.0f * powf(r, 0.6f) * (0.9f + 0.1f * G.ec.trade_idx);
        }
    }
    return a->price;
}

/* ---------- money ---------- */
static float kind_weight(int ai) { int k = G.a[ai].kind; return k == K_INDEX || k == K_FUT ? 0.5f : 1.0f; }

double player_long_value(void) {
    double v = 0;
    for (int i = 0; i < G.nassets; i++) if (G.ppos[i] > 0) v += G.ppos[i] * G.a[i].price;
    return v;
}
double player_short_value(void) {
    double v = 0;
    for (int i = 0; i < G.nassets; i++) if (G.ppos[i] < 0) v -= G.ppos[i] * G.a[i].price;
    return v;
}

double equity_of(int op) {
    if (op == 0) {
        double e = G.op[0].cash;
        for (int i = 0; i < G.nassets; i++) if (G.ppos[i]) e += G.ppos[i] * G.a[i].price;
        return e + opt_value() + fleet_value(0);
    }
    const Operator *o = &G.op[op];
    double e = o->cash;
    for (int i = 0; i < G.nassets; i++) if (o->pos[i]) e += (double)o->pos[i] * G.a[i].price;
    return e + fleet_value(op);
}

double margin_required(void) {
    double m = 0;
    for (int i = 0; i < G.nassets; i++) {
        double v = fabs(G.ppos[i]) * G.a[i].price * kind_weight(i);
        m += G.ppos[i] > 0 ? 0.25 * v : 0.35 * v;
    }
    return m + opt_margin();
}

double buying_power(void) {
    double gross = 0;
    for (int i = 0; i < G.nassets; i++) gross += fabs(G.ppos[i]) * G.a[i].price * kind_weight(i);
    double bp = equity_of(0) * 2.0 - gross - opt_margin();
    return bp > 0 ? bp : 0;
}

double exposure_com(int com) {
    double e = 0;
    for (int i = 0; i < G.nassets; i++) {
        const Asset *a = &G.a[i];
        int c = a->kind == K_FUT && a->under != 255 ? G.a[a->under].com : a->com;
        if ((a->kind == K_RATE || (a->kind == K_FUT && G.a[a->under].kind == K_RATE)) && c == com) e += G.ppos[i] * a->price;
    }
    for (int i = 0; i < G.nvessels; i++) if (G.v[i].owner == 0 && G.v[i].type == com) e += G.v[i].value * 1000.0;
    return e;
}

double exposure_lane(int lane) {
    double e = 0;
    for (int i = 0; i < G.nassets; i++) {
        const Asset *a = &G.a[i];
        if ((a->kind == K_RATE || (a->kind == K_FUT && a->under != 255 && G.a[a->under].kind == K_RATE)) && a->lane == lane) e += G.ppos[i] * a->price;
    }
    for (int i = 0; i < G.nvessels; i++) if (G.v[i].owner == 0 && G.v[i].lane == lane) e += G.v[i].value * 1000.0;
    return e;
}

/* daily returns of net worth against the trade index */
float beta_to_index(void) {
    int n = G.hist_n < 90 ? G.hist_n : 90;
    if (n < 5) return 0;
    double sx = 0, sy = 0, sxx = 0, sxy = 0; int k = 0;
    for (int j = 1; j < n; j++) {
        int i0 = (G.hist_pos - n + j - 1 + HIST * 4) % HIST, i1 = (G.hist_pos - n + j + HIST * 4) % HIST;
        if (G.idx_hist[i0] <= 0 || G.eq_hist[i0] <= 0) continue;
        double x = G.idx_hist[i1] / G.idx_hist[i0] - 1, y = G.eq_hist[i1] / G.eq_hist[i0] - 1;
        sx += x; sy += y; sxx += x * x; sxy += x * y; k++;
    }
    if (k < 4) return 0;
    double vx = sxx / k - (sx / k) * (sx / k);
    return vx > 1e-12 ? (float)((sxy / k - sx / k * sy / k) / vx) : 0;
}

/* a what-if: fuel up by fuel_shock (0.5 = +50%) and demand down by demand_drop */
void whatif(float fuel_shock, float demand_drop, double *eq_after, double *delta) {
    double d = 0;
    float lf = logf(1 + fuel_shock), ld = logf(clampf(1 - demand_drop, 0.05f, 2));
    float rate_mv = 0.3f * lf + 3 * ld;
    for (int i = 0; i < G.nassets; i++) {
        if (!G.ppos[i]) continue;
        const Asset *a = &G.a[i];
        float mv = 0;
        switch (a->kind) {
            case K_RATE: case K_INDEX: mv = rate_mv; break;
            case K_FUEL: mv = lf; break;
            case K_FUT: mv = G.a[a->under].kind == K_FUEL ? lf : rate_mv; break;
            case K_SLOT: mv = ld; break;
            case K_VSL: mv = 0.6f * rate_mv; break;
        }
        mv = clampf(mv, -3, 3);
        d += G.ppos[i] * a->price * (exp(mv) - 1);
    }
    /* the fleet: values follow rates, and 90 days of fuel cost more */
    for (int i = 0; i < G.nvessels; i++) {
        const Vessel *v = &G.v[i];
        if (v->owner != 0) continue;
        d += v->value * 1000.0 * (exp(clampf(0.6f * rate_mv, -3, 3)) - 1);
        d -= (double)v->cap * COM_BASE[v->type] / 20.0 * 0.25 * fuel_shock * 90 * 0.6;
    }
    *delta = d;
    *eq_after = equity_of(0) + d;
}

/* ---------- the hour ---------- */
static void noise_trade(int ai) {
    Asset *a = &G.a[ai];
    if (a->delisted || a->halted) return;
    float per_hour = (a->vol_base > 1 ? a->vol_base : 1000) / HOURS_PER_DAY;
    int n = 1 + rnd_int(3);
    for (int k = 0; k < n; k++) {
        /* some flow is informed (follows fair value), the rest is noise */
        float gap = logf(a->fair / a->price);
        float sig = gap * 12.0f + rnd_gauss() * 0.9f - a->flow * 0.15f;
        int side = sig > 0 ? 1 : -1;
        float q = per_hour / n * rnd_range(0.2f, 1.1f) * (1 + fminf(fabsf(gap) * 3, 1.0f));
        float avg;
        book_exec(ai, side, q, 0, -2, &avg);
    }
}

static void check_alerts(void) {
    for (int i = 0; i < MAX_ALERTS; i++) {
        Alert *al = &G.alert[i];
        if (!al->active) continue;
        float p = G.a[al->ai].price;
        if ((al->above && p >= al->px) || (!al->above && p <= al->px)) {
            char b[16]; fmt_price(b, p);
            al->active = 0;
            log_add(0, "Alert: %s %s %s", G.a[al->ai].tk, al->above ? "above" : "below", b);
            raise_pause("Alert: %s at %s", G.a[al->ai].tk, b);
        }
    }
}

/* margin: a call gives three days to fix; then positions are closed */
static void margin_check(void) {
    double eq = equity_of(0), req = margin_required();
    if (eq >= req && eq > 0) {
        if (G.margin_call) { G.margin_call = 0; log_add(1, "Margin call cleared"); }
        return;
    }
    if (!G.margin_call) {
        G.margin_call = 3;
        char a[16], b[16]; fmt_money(a, eq); fmt_money(b, req);
        log_add(-1, "MARGIN CALL: equity %s < required %s", a, b);
        raise_pause("MARGIN CALL: add cash or cut positions (3 days)");
        return;
    }
    if (--G.margin_call > 0) { raise_pause("Margin call: %d day%s left", G.margin_call, G.margin_call > 1 ? "s" : ""); return; }
    /* liquidate the biggest positions until the account is healthy */
    for (int guard = 0; guard < G.nassets && equity_of(0) < margin_required(); guard++) {
        int big = -1; double bv = 0;
        for (int i = 0; i < G.nassets; i++) { double v = fabs(G.ppos[i]) * G.a[i].price; if (v > bv) { bv = v; big = i; } }
        if (big < 0) break;
        float avg; book_exec(big, G.ppos[big] > 0 ? -1 : 1, (float)fabs(G.ppos[big]), 0, 0, &avg);
        log_add(-1, "Forced close: %s", G.a[big].tk);
    }
    G.margin_call = 0;
    raise_pause("Positions were closed to meet the margin call");
    game_sfx(SFX_BANKRUPT);
}

static void day_close(void) {
    econ_day();
    fleet_day();
    ai_day();
    opt_day();
    /* fees and interest */
    double sv = 0;
    for (int i = 0; i < G.nassets; i++) if (G.ppos[i] < 0) sv += -G.ppos[i] * G.a[i].price * G.a[i].borrow;
    double borrow = sv / DAYS_PER_YEAR;
    G.op[0].cash -= borrow; G.borrow_paid += borrow;
    double cash = G.op[0].cash;
    double intr = cash < 0 ? -cash * (G.ec.rate + 0.02) / DAYS_PER_YEAR : -cash * G.ec.rate * 0.5 / DAYS_PER_YEAR;
    G.op[0].cash -= intr; if (intr > 0) G.interest_paid += intr;
    for (int w = 1; w < G.nops; w++) {
        Operator *o = &G.op[w];
        if (!o->active) continue;
        double c = o->cash;
        o->cash -= c < 0 ? -c * (G.ec.rate + 0.02) / DAYS_PER_YEAR : -c * G.ec.rate * 0.5 / DAYS_PER_YEAR;
        for (int i = 0; i < G.nassets; i++) if (o->pos[i] < 0) o->cash += o->pos[i] * G.a[i].price * G.a[i].borrow / DAYS_PER_YEAR;
    }
    /* reinvest idle cash, if the settings ask for it */
    if (CFG.reinvest == 1 && G.op[0].cash > G.start_cash * 0.2) {
        double spare = G.op[0].cash - G.start_cash * 0.2; float avg;
        if (can_trade(G.idx_asset, 1, (float)(spare / G.a[G.idx_asset].price), EV.msg, 0)) book_exec(G.idx_asset, 1, (float)(spare / G.a[G.idx_asset].price), 0, 0, &avg);
    } else if (CFG.reinvest == 2 && G.op[0].cash < 0) {
        /* pay down margin debt from the index position */
        float q = (float)(-G.op[0].cash / G.a[G.idx_asset].price);
        if (G.ppos[G.idx_asset] > 0) { if (q > G.ppos[G.idx_asset]) q = (float)G.ppos[G.idx_asset]; float avg; book_exec(G.idx_asset, -1, q, 0, 0, &avg); }
    }
    /* bars, volatility */
    for (int i = 0; i < G.nassets; i++) {
        Asset *a = &G.a[i];
        Bar *b = &G.hist[i][G.hist_pos];
        b->o = pack_px(a->open, a->base); b->h = pack_px(a->hi, a->base); b->l = pack_px(a->lo, a->base);
        b->c = pack_px(a->price, a->base); b->v = pack_vol(a->vol_today);
        float r = a->prev_close > 0 ? logf(a->price / a->prev_close) : 0;
        a->sigma = sqrtf(a->sigma * a->sigma * 0.94f + r * r * 0.06f);
        a->vol_avg = a->vol_avg * 0.9f + a->vol_today * 0.1f;
    }
    news_close();
    for (int i = 0; i < G.nassets; i++) {
        Asset *a = &G.a[i];
        a->prev_close = a->open = a->hi = a->lo = a->price;
        a->vol_today = 0;
        a->flow *= 0.5f;
        memcpy(a->drv_prev, a->drv, sizeof a->drv);
    }
    double eq = equity_of(0);
    G.eq_hist[G.hist_pos] = (float)eq;
    G.idx_hist[G.hist_pos] = G.a[G.idx_asset].price;
    G.fuel_hist[G.hist_pos] = G.ec.fuel;
    float cg = 0; for (int p = 0; p < G.nports; p++) cg += G.port[p].congestion;
    G.cong_hist[G.hist_pos] = G.nports ? cg / G.nports : 0;
    for (int s = 0; s < NUM_SEC; s++) G.sec_hist[s][G.hist_pos] = G.ec.sector[s];
    G.hist_pos = (int16_t)((G.hist_pos + 1) % HIST);
    if (G.hist_n < HIST) G.hist_n++;
    if (eq > G.peak_eq) G.peak_eq = eq;
    if (G.peak_eq > 0 && 1 - eq / G.peak_eq > G.maxdd) G.maxdd = 1 - eq / G.peak_eq;
    G.op[0].eq_prev = eq;
    margin_check();
    orders_day_end();
    scn_day();
    if (G.day % 30 == 0) ai_month();
    if (G.day % DAYS_PER_YEAR == 0) game_sfx(SFX_YEAR);
    else if (G.day % 30 == 0) game_sfx(SFX_MONTH);
    else if (G.day % 7 == 0) game_sfx(SFX_WEEK);
}

void sim_tick(void) {
    econ_hour();
    fleet_hour();
    for (int i = 0; i < G.nassets; i++) {
        Asset *a = &G.a[i];
        if (a->delisted) continue;
        a->fair = asset_fair(i);
        book_mm(i);
        noise_trade(i);
    }
    ai_hour();
    orders_hour();
    check_alerts();
    if (++G.hour >= HOURS_PER_DAY) {
        G.hour = 0;
        G.day++;
        day_close();
    }
}
