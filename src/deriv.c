/* Options on key lane rates (and fuel, and the trade index), and the fair
 * value of rate futures.
 *
 * Options are European, cash-settled at expiry on the underlying's price,
 * OPT_LOT units per lot. They are priced with Black-Scholes on the
 * underlying's own volatility (EWMA of daily returns, annualised) plus a
 * small skew: out-of-the-money calls on freight are dearer, because rates
 * spike up far more often than they crash. Listed expiries are the next
 * three month-ends (day 30, 60, 90 of the cycle); strikes sit on a ladder
 * of 5% steps around spot.
 *
 * Written (short) options need margin: 20% of the underlying's notional
 * plus the option's value, less how far out of the money it is.
 *
 * Rate futures (e.g. "CNTN AS-EU 3M") are worth the spot rate rolled
 * toward its fair value over the tenor, times the seasonal change between
 * now and then: the "term structure" of freight. */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "game.h"
#include "internal.h"
#include "settings.h"

static float ncdf(float x) { return 0.5f * erfcf(-x * 0.70710678f); }

float bs_price(float S, float K, float T, float sig, float r, int put) {
    if (T <= 0 || sig <= 0) return put ? fmaxf(K - S, 0) : fmaxf(S - K, 0);
    float sq = sig * sqrtf(T);
    float d1 = (logf(S / K) + (r + 0.5f * sig * sig) * T) / sq, d2 = d1 - sq;
    float df = expf(-r * T);
    return put ? K * df * ncdf(-d2) - S * ncdf(-d1) : S * ncdf(d1) - K * df * ncdf(d2);
}

float bs_delta(float S, float K, float T, float sig, float r, int put) {
    if (T <= 0 || sig <= 0) return put ? (S < K ? -1.f : 0.f) : (S > K ? 1.f : 0.f);
    float d1 = (logf(S / K) + (r + 0.5f * sig * sig) * T) / (sig * sqrtf(T));
    return put ? ncdf(d1) - 1 : ncdf(d1);
}

float opt_sigma(int ai) {
    float s = G.a[ai].sigma * sqrtf((float)DAYS_PER_YEAR);
    return clampf(s, 0.08f, 2.5f);
}

int opt_expiry(int k) { return (G.day / 30 + 1 + k) * 30; }

float opt_strike(int ai, int k) {
    float S = G.a[ai].price;
    float step = S * 0.05f;
    float mag = powf(10.0f, floorf(log10f(step)));
    step = floorf(step / mag + 0.5f) * mag;
    if (step <= 0) step = 1;
    float atm = floorf(S / step + 0.5f) * step;
    return atm + (k - 4) * step;                  /* k = 0..8 */
}

static float skew_sigma(int ai, float K) {
    float S = G.a[ai].price, sig = opt_sigma(ai);
    float m = logf(K / S);
    int freight = G.a[ai].kind == K_RATE;
    return sig * (1 + (freight ? 0.35f : -0.15f) * m + 0.6f * m * m);
}

static float opt_price_at(int ai, int put, int expiry, float K) {
    float T = (expiry - G.day - G.hour / 24.0f) / (float)DAYS_PER_YEAR;
    return bs_price(G.a[ai].price, K, T, skew_sigma(ai, K), G.ec.rate, put);
}

float opt_mark(const OptPos *o) { return opt_price_at(o->ai, o->put, o->expiry, o->strike); }

double opt_value(void) {
    double v = 0;
    for (int i = 0; i < MAX_OPTS; i++) if (G.opt[i].active) v += (double)G.opt[i].qty * opt_mark(&G.opt[i]) * OPT_LOT;
    return v;
}

double opt_margin(void) {
    double m = 0;
    for (int i = 0; i < MAX_OPTS; i++) {
        const OptPos *o = &G.opt[i];
        if (!o->active || o->qty >= 0) continue;
        float S = G.a[o->ai].price;
        float otm = o->put ? fmaxf(S - o->strike, 0) : fmaxf(o->strike - S, 0);
        float per = fmaxf(0.2f * S - otm, 0.1f * S) + opt_mark(o);
        m += -o->qty * per * OPT_LOT;
    }
    return m;
}

/* buy (lots > 0) or write (lots < 0); closes against an existing position first */
int opt_trade(int ai, int put, int expiry, float strike, float lots) {
    const char *r;
    if ((r = scn_forbids(R_NOOPT))) { snprintf(EV.msg, sizeof EV.msg, "%s", r); return 0; }
    if (!CFG.f_options) { snprintf(EV.msg, sizeof EV.msg, "Options are off in Settings"); return 0; }
    if (!G.a[ai].key) { snprintf(EV.msg, sizeof EV.msg, "No options listed on %s", G.a[ai].tk); return 0; }
    float px = opt_price_at(ai, put, expiry, strike);
    /* the market maker's spread on options: 3% of the premium plus a tick */
    float fill = px * (1 + (lots > 0 ? 0.03f : -0.03f)) + (lots > 0 ? 0.01f : -0.01f);
    if (fill < 0.01f) fill = 0.01f;
    int slot = -1;
    for (int i = 0; i < MAX_OPTS; i++) {
        OptPos *o = &G.opt[i];
        if (o->active && o->ai == ai && o->put == put && o->expiry == expiry && fabsf(o->strike - strike) < 1e-3f) { slot = i; break; }
    }
    double cost = (double)lots * fill * OPT_LOT;
    if (lots > 0 && cost > G.op[0].cash + buying_power() * 0.5) { snprintf(EV.msg, sizeof EV.msg, "Not enough cash for the premium"); return 0; }
    if (lots < 0 && (slot < 0 || G.opt[slot].qty <= 0) && (r = scn_forbids(R_NOSHORT))) { snprintf(EV.msg, sizeof EV.msg, "%s", r); return 0; }
    if (lots < 0 && (slot < 0 || G.opt[slot].qty + lots < 0) && buying_power() < -lots * G.a[ai].price * OPT_LOT * 0.4f) {
        snprintf(EV.msg, sizeof EV.msg, "Not enough margin to write options"); return 0;
    }
    if (slot < 0) {
        for (int i = 0; i < MAX_OPTS; i++) if (!G.opt[i].active) { slot = i; break; }
        if (slot < 0) { snprintf(EV.msg, sizeof EV.msg, "Too many option positions"); return 0; }
        memset(&G.opt[slot], 0, sizeof G.opt[slot]);
        G.opt[slot].ai = (uint8_t)ai; G.opt[slot].put = (uint8_t)put; G.opt[slot].expiry = (int16_t)expiry;
        G.opt[slot].strike = strike; G.opt[slot].active = 1;
    }
    OptPos *o = &G.opt[slot];
    float before = o->qty;
    if (before == 0 || (before > 0) == (lots > 0)) o->cost = (o->cost * fabsf(before) + fill * fabsf(lots)) / (fabsf(before) + fabsf(lots));
    else {
        float c = fminf(fabsf(lots), fabsf(before));
        G.realized += (double)c * (fill - o->cost) * (before > 0 ? 1 : -1) * OPT_LOT;
        if (fabsf(lots) > fabsf(before)) o->cost = fill;
    }
    o->qty += lots;
    G.op[0].cash -= cost;
    double fee = fabs(lots) * 2.0; G.op[0].cash -= fee; G.fees_paid += fee;
    if (fabsf(o->qty) < 0.001f) o->active = 0;
    char p[16], k[16]; fmt_price(p, fill); fmt_price(k, strike);
    snprintf(EV.msg, sizeof EV.msg, "%s %.0f %s %s %s @ %s", lots > 0 ? "Bought" : "Sold", fabsf(lots), G.a[ai].tk, k, put ? "P" : "C", p);
    log_add(lots > 0 ? 1 : -1, "%s", EV.msg);
    game_sfx(lots > 0 ? SFX_OPT_BUY : SFX_OPT_SELL);
    return 1;
}

/* expiry: cash settlement at intrinsic value */
void opt_day(void) {
    for (int i = 0; i < MAX_OPTS; i++) {
        OptPos *o = &G.opt[i];
        if (!o->active || G.day < o->expiry) continue;
        float S = G.a[o->ai].price;
        float intr = o->put ? fmaxf(o->strike - S, 0) : fmaxf(S - o->strike, 0);
        double pay = (double)o->qty * intr * OPT_LOT;
        G.op[0].cash += pay;
        G.realized += (double)o->qty * (intr - o->cost) * OPT_LOT;
        char k[16], m[16]; fmt_price(k, o->strike); fmt_money(m, pay);
        log_add(pay >= 0 ? 1 : -1, "%s %s %s expired: %s", G.a[o->ai].tk, k, o->put ? "put" : "call", m);
        o->active = 0;
    }
}

float fut_fair(int ai) {
    const Asset *a = &G.a[ai];
    const Asset *u = &G.a[a->under];
    float t = a->tenor / 12.0f;
    float revert = 1 - expf(-t * 4.0f);
    float exp_px = u->price * powf(u->fair / u->price, revert);
    float sea = season_factor(G.day + a->tenor * 30) / season_factor(G.day);
    return exp_px * sea;
}
