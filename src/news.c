/* News, the player's log and the trade tape.
 *
 * News explains itself: at each close the biggest movers are compared with
 * yesterday's fair-value factors (Asset.drv, see sim.c). The factor that
 * changed most in the direction of the move is named as the reason, with
 * the detail behind it (which port is congested, which canal is closed,
 * which sector's demand moved). When no factor explains the move, it was
 * order flow. A daily line says how the trade index moved and which lane
 * or cargo led it. */
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>
#include "game.h"
#include "internal.h"
#include "settings.h"

void news_add(int tone, int kind, int ai, const char *fmt, ...) {
    if (!CFG.f_news && kind == NW_MARKET) return;
    News *n = &G.news[G.news_head];
    va_list ap; va_start(ap, fmt);
    vsnprintf(n->text, sizeof n->text, fmt, ap);
    va_end(ap);
    n->tone = (int8_t)tone; n->kind = (uint8_t)kind; n->asset = (uint8_t)ai;
    n->day = (int16_t)G.day; n->hour = (uint8_t)G.hour;
    G.news_head = (int16_t)((G.news_head + 1) % MAX_NEWS);
    if (G.news_n < MAX_NEWS) G.news_n++;
    if (kind != NW_MARKET) game_sfx(SFX_NEWS);
}

void log_add(int tone, const char *fmt, ...) {
    LogLine *l = &G.log[G.log_head];
    va_list ap; va_start(ap, fmt);
    vsnprintf(l->text, sizeof l->text, fmt, ap);
    va_end(ap);
    l->tone = (int8_t)tone; l->day = (int16_t)G.day; l->hour = (uint8_t)G.hour;
    G.log_head = (int16_t)((G.log_head + 1) % MAX_LOG);
    if (G.log_n < MAX_LOG) G.log_n++;
}

void tape_add(int ai, int buyer, int seller, float px, float qty) {
    /* only trades with an operator or the player on one side make the tape */
    if (buyer < 0 && seller < 0) return;
    Tape *t = &G.tape[G.tape_head];
    t->ai = (uint8_t)ai; t->buyer = (int8_t)buyer; t->seller = (int8_t)seller;
    t->px = px; t->qty = qty; t->day = (int16_t)G.day; t->hour = (uint8_t)G.hour;
    G.tape_head = (int16_t)((G.tape_head + 1) % MAX_TAPE);
    if (G.tape_n < MAX_TAPE) G.tape_n++;
}

/* the detail behind a factor, for a given instrument */
static void reason(int ai, int dr, int up, char *b, int len) {
    const Asset *a = &G.a[ai];
    const Lane *l = a->kind == K_RATE || (a->kind == K_FUT && a->under != 255) ? &G.lane[a->kind == K_FUT ? G.a[a->under].lane : a->lane] : NULL;
    switch (dr) {
        case DR_CONGEST:
            if (l) {
                const Port *p = G.port[l->a].congestion > G.port[l->b].congestion ? &G.port[l->a] : &G.port[l->b];
                snprintf(b, len, "congestion at %s %s", p->code, p->strike_days ? "(strike)" : p->storm_days ? "(storm)" : "");
            } else if (a->kind == K_SLOT) {
                const Port *p = &G.port[a->port];
                snprintf(b, len, "%s queues %s", up ? "longer" : "shorter", p->strike_days ? "(strike)" : p->storm_days ? "(storm)" : "");
            } else snprintf(b, len, "congestion");
            break;
        case DR_DISRUPT:
            snprintf(b, len, "%s %s", l && l->choke ? CK_NAME[l->choke] : "route", up ? "disruption" : "reopening");
            break;
        case DR_DEMAND:
            if (a->kind == K_RATE) snprintf(b, len, "%s demand %s", is_hype(a->com) ? COM_NAME[a->com] : SEC_NAME[COM_SECTOR[a->com]], up ? "up" : "down");
            else if (a->kind == K_SLOT) snprintf(b, len, "berth demand %s", up ? "up" : "down");
            else snprintf(b, len, "trade volumes %s", up ? "up" : "down");
            break;
        case DR_CAPACITY: snprintf(b, len, "ships %s the lane", up ? "left" : "joined"); break;
        case DR_FUEL: { char p[16]; fmt_price(p, G.ec.fuel); snprintf(b, len, "fuel at %s", p); break; }
        case DR_SEASON: snprintf(b, len, "seasonal %s", up ? "pickup" : "lull"); break;
        case DR_POLICY: snprintf(b, len, "%s", up ? "tariffs eased" : "tariffs/sanctions"); break;
        default: snprintf(b, len, "heavy %s", up ? "buying" : "selling"); break;
    }
}

static int explain(int ai, float move, char *b, int len) {
    const Asset *a = &G.a[ai];
    int best = DR_FLOW; float bv = 0, fund = 0;
    for (int k = 0; k < NUM_DR; k++) {
        float d = a->drv[k] - a->drv_prev[k];
        fund += d;
        if (d * move > bv) { bv = d * move; best = k; }
    }
    /* mostly unexplained by fundamentals: order flow */
    if (fabsf(fund) < fabsf(move) * 0.25f || bv < 1e-6f) best = DR_FLOW;
    reason(ai, best, move > 0, b, len);
    return best;
}

void news_close(void) {
    if (!CFG.f_news) return;
    /* the day's three biggest movers */
    int used[3] = { -1, -1, -1 };
    for (int r = 0; r < 3; r++) {
        int bi = -1; float bm = 0.03f;
        for (int i = 0; i < G.nassets; i++) {
            const Asset *a = &G.a[i];
            if (a->delisted || i == used[0] || i == used[1]) continue;
            float m = a->prev_close > 0 ? logf(a->price / a->prev_close) : 0;
            if (fabsf(m) > bm) { bm = fabsf(m); bi = i; }
        }
        if (bi < 0) break;
        used[r] = bi;
        const Asset *a = &G.a[bi];
        float m = a->price / a->prev_close - 1;
        char why[40]; explain(bi, logf(a->price / a->prev_close), why, sizeof why);
        news_add(m > 0 ? 1 : -1, NW_MARKET, bi, "%s %+.1f%%: %s", a->tk, m * 100, why);
    }
    /* the index, and what led it */
    const Asset *x = &G.a[G.idx_asset];
    float im = x->prev_close > 0 ? x->price / x->prev_close - 1 : 0;
    if (fabsf(im) > 0.008f) {
        int lead = -1; float lv = 0;
        for (int i = 0; i < G.nassets; i++) {
            const Asset *a = &G.a[i];
            if (a->kind != K_RATE) continue;
            float m = (a->price / a->prev_close - 1) * (a->dem0 * a->base + 1);
            if (m * im > lv) { lv = m * im; lead = i; }
        }
        if (lead >= 0) news_add(im > 0 ? 1 : -1, NW_MARKET, G.idx_asset, "HTVI %+.1f%%, led by %s %+.1f%%", im * 100, G.a[lead].tk, (G.a[lead].price / G.a[lead].prev_close - 1) * 100);
    }
}
