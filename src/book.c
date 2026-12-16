/* The shared order book.
 *
 * Every instrument has one book: up to BOOK_DEPTH bids and asks. Quotes come
 * from three kinds of trader:
 *   - the market maker (owner -1) re-quotes every hour around a mid that
 *     follows the last trade and leans toward fair value. Its spread widens
 *     with volatility and with congestion at the port or lane the instrument
 *     belongs to: that is where slippage comes from;
 *   - AI operators (owner 1..40) hit the book with market orders and leave
 *     limit orders that live until the end of the day;
 *   - the player (owner 0): resting limit orders sit in the same book and
 *     are filled when someone trades through them.
 * A trade happens only when two quotes cross; its price is the resting
 * quote's price, so prices emerge from order flow. A market order that runs
 * out of quotes is filled by the market maker beyond its last level, at a
 * price impact proportional to the size left.
 *
 * Player order types (Order.type): market, limit (Day/GTC), stop, trailing
 * stop, TWAP (sliced hourly), bracket (entry, then a take-profit limit and a
 * stop-loss linked as one-cancels-other). */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "game.h"
#include "internal.h"
#include "settings.h"

const char *const OT_NAME[NUM_OT] = { "MKT", "LMT", "STOP", "TRAIL", "TWAP", "BRKT", "TP", "SL" };

static uint16_t taker_oid;
#define EPS_QTY 0.001f

float book_mid(int ai) {
    const Book *b = &G.book[ai];
    if (b->nb && b->na) return (b->bid[0].px + b->ask[0].px) * 0.5f;
    return G.a[ai].price;
}

float book_spread(int ai) {
    const Book *b = &G.book[ai];
    if (b->nb && b->na) return b->ask[0].px - b->bid[0].px;
    return 0;
}

/* congestion where the instrument lives: lane ends, or its port */
float asset_congestion(int ai) {
    const Asset *a = &G.a[ai];
    if (a->kind == K_RATE || (a->kind == K_FUT && a->under != 255 && G.a[a->under].kind == K_RATE)) {
        const Lane *l = &G.lane[a->lane];
        return (G.port[l->a].congestion + G.port[l->b].congestion) * 0.5f + l->detour;
    }
    if (a->kind == K_SLOT) return G.port[a->port].congestion;
    return 0;
}

static void remove_at(Quote *q, uint8_t *n, int i) {
    memmove(&q[i], &q[i + 1], sizeof(Quote) * (size_t)(*n - i - 1));
    (*n)--;
}

/* insert keeping price priority (bids high->low, asks low->high), time priority within a price */
static int insert_quote(int ai, int side, float px, float qty, int owner, uint16_t oid) {
    Book *b = &G.book[ai];
    Quote *q = side > 0 ? b->bid : b->ask;
    uint8_t *n = side > 0 ? &b->nb : &b->na;
    int i = 0;
    while (i < *n && (side > 0 ? q[i].px >= px : q[i].px <= px)) i++;
    if (*n >= BOOK_DEPTH) {
        /* full: drop the worst market-maker level to make room, else refuse */
        int drop = -1;
        for (int k = *n - 1; k >= 0; k--) if (q[k].owner == -1) { drop = k; break; }
        if (drop < 0 || drop < i) { if (drop < 0) return 0; }
        remove_at(q, n, drop);
        if (drop < i) i--;
    }
    memmove(&q[i + 1], &q[i], sizeof(Quote) * (size_t)(*n - i));
    q[i].px = px; q[i].qty = qty; q[i].owner = (int8_t)owner; q[i].oid = oid; q[i].pad = 0;
    (*n)++;
    return 1;
}

static void remove_oid(int ai, uint16_t oid) {
    Book *b = &G.book[ai];
    for (int i = b->nb - 1; i >= 0; i--) if (b->bid[i].owner == 0 && b->bid[i].oid == oid) remove_at(b->bid, &b->nb, i);
    for (int i = b->na - 1; i >= 0; i--) if (b->ask[i].owner == 0 && b->ask[i].oid == oid) remove_at(b->ask, &b->na, i);
}

void book_clear_owner(int owner) {
    for (int ai = 0; ai < G.nassets; ai++) {
        Book *b = &G.book[ai];
        for (int i = b->nb - 1; i >= 0; i--) if (b->bid[i].owner == owner) remove_at(b->bid, &b->nb, i);
        for (int i = b->na - 1; i >= 0; i--) if (b->ask[i].owner == owner) remove_at(b->ask, &b->na, i);
    }
}

/* ---------- fills ---------- */
Order *order_find(int id) {
    for (int i = 0; i < MAX_ORDERS; i++) if (G.ord[i].active && G.ord[i].id == id) return &G.ord[i];
    return NULL;
}

static void player_position(int ai, int side, float qty, float px) {
    double pos = G.ppos[ai], q = qty, s = side;
    if (pos == 0 || (pos > 0) == (side > 0)) {
        G.pavg[ai] = (fabs(pos) * G.pavg[ai] + q * px) / (fabs(pos) + q);
        G.ppos[ai] = pos + s * q;
    } else {
        double c = q < fabs(pos) ? q : fabs(pos);
        double pnl = c * (px - G.pavg[ai]) * (pos > 0 ? 1 : -1);
        G.realized += pnl;
        if (pos < 0) { G.short_realized += pnl; G.scn.short_pnl += pnl; }
        G.ppos[ai] = pos + s * q;
        if (q > fabs(pos)) G.pavg[ai] = px;
    }
    /* a tiny remainder left by fractional fills is closed at this price */
    if (fabs(G.ppos[ai]) < EPS_QTY) {
        if (G.ppos[ai] != 0) {
            double c = fabs(G.ppos[ai]);
            G.op[0].cash += G.ppos[ai] * px;
            G.realized += c * (px - G.pavg[ai]) * (G.ppos[ai] > 0 ? 1 : -1);
        }
        G.ppos[ai] = 0; G.pavg[ai] = 0;
    }
}

static void spawn_bracket(const Order *parent) {
    Order tp, sl;
    memset(&tp, 0, sizeof tp); memset(&sl, 0, sizeof sl);
    tp.ai = sl.ai = parent->ai;
    tp.side = sl.side = (int8_t)-parent->side;
    tp.qty = sl.qty = parent->filled;
    tp.tif = sl.tif = TIF_GTC;
    tp.type = OT_TP; tp.px = parent->tp;
    sl.type = OT_SL; sl.stop = parent->stop;
    int a = parent->tp > 0 ? order_place(&tp) : 0;
    int b = parent->stop > 0 ? order_place(&sl) : 0;
    Order *A = a ? order_find(a) : NULL, *B = b ? order_find(b) : NULL;
    if (A && B) { A->link = (uint16_t)b; B->link = (uint16_t)a; }
}

void on_fill(int owner, int ai, int side, float qty, float px, uint16_t oid) {
    if (qty <= 0) return;
    if (owner < 0) return;
    if (owner > 0) {
        Operator *o = &G.op[owner];
        o->pos[ai] += side * qty;
        if (fabsf(o->pos[ai]) < EPS_QTY) o->pos[ai] = 0;
        o->cash -= (double)side * qty * px;
        o->cash -= qty * px * 0.0005;
        return;
    }
    /* the player */
    double notional = (double)qty * px;
    double fee = notional * 0.001; if (fee < 10) fee = 10;
    G.op[0].cash -= side * notional + fee;
    G.fees_paid += fee;
    player_position(ai, side, qty, px);
    Order *o = oid ? order_find(oid) : NULL;
    if (o) {
        o->avg = (o->avg * o->filled + px * qty) / (o->filled + qty);
        o->filled += qty;
        if (o->filled >= o->qty - EPS_QTY) {
            o->active = 0;
            if (o->in_book) remove_oid(ai, o->id);
            if (o->link) { Order *l = order_find(o->link); if (l) { if (l->in_book) remove_oid(l->ai, l->id); l->active = 0; } }
            char q[16], p[16]; fmt_units(q, o->filled); fmt_price(p, o->avg);
            if (o->type != OT_MKT) log_add(side > 0 ? 1 : -1, "#%d %s %s %s %s @ %s filled", o->id, OT_NAME[o->type], side > 0 ? "BUY" : "SELL", q, G.a[ai].tk, p);
            if (o->type == OT_BRK) spawn_bracket(o);
            if (o->type != OT_MKT && o->type != OT_TWAP) { game_sfx(SFX_FILL); if (CFG.autopause_fill) raise_pause("Order #%d filled", o->id); }
        }
    }
    game_sfx(side > 0 ? SFX_BUY : SFX_SELL);
}

/* ---------- matching ---------- */
static float book_exec_oid(int ai, int side, float qty, float limit, int owner, float *avg_px, uint16_t oid) {
    Asset *a = &G.a[ai];
    Book *b = &G.book[ai];
    Quote *q = side > 0 ? b->ask : b->bid;
    uint8_t *n = side > 0 ? &b->na : &b->nb;
    float left = qty, cost = 0;
    float last_px = a->price;
    int i = 0;
    while (left > EPS_QTY && i < *n) {
        Quote *Q = &q[i];
        if (limit > 0 && (side > 0 ? Q->px > limit : Q->px < limit)) break;
        if (Q->owner == owner) { i++; continue; }      /* no trading with yourself */
        float take = left < Q->qty ? left : Q->qty;
        on_fill(Q->owner, ai, -side, take, Q->px, Q->oid);
        cost += take * Q->px; left -= take; last_px = Q->px;
        tape_add(ai, side > 0 ? owner : Q->owner, side > 0 ? Q->owner : owner, Q->px, take);
        Q->qty -= take;
        if (Q->qty <= EPS_QTY) remove_at(q, n, i);
    }
    /* a market order (or a marketable limit) the book could not fill: the
     * market maker fills the rest beyond its last level with price impact */
    if (left > EPS_QTY && limit <= 0) {
        float depth = a->vol_base > 1 ? a->vol_base / 6.0f : 50.0f;
        float impact = (0.004f + 0.02f * left / depth) * (1 + 2 * asset_congestion(ai));
        if (impact > 0.15f) impact = 0.15f;
        float px = last_px * (1 + side * impact);
        cost += left * px; last_px = px;
        tape_add(ai, side > 0 ? owner : -1, side > 0 ? -1 : owner, px, left);
        left = 0;
    }
    float done = qty - left;
    if (done > 0) {
        if (owner >= 0) on_fill(owner, ai, side, done, cost / done, oid);
        a->price = last_px;
        if (last_px > a->hi) a->hi = last_px;
        if (last_px < a->lo) a->lo = last_px;
        a->vol_today += done;
        float d = a->vol_base > 1 ? a->vol_base : 100;
        a->flow = clampf(a->flow + side * done / d, -3, 3);
    }
    if (avg_px) *avg_px = done > 0 ? cost / done : 0;
    return done;
}

float book_exec(int ai, int side, float qty, float limit, int owner, float *avg_px) {
    return book_exec_oid(ai, side, qty, limit, owner, avg_px, owner == 0 ? taker_oid : 0);
}

/* the market maker: pull its quotes, settle anything its new quotes cross, quote again */
void book_mm(int ai) {
    Asset *a = &G.a[ai];
    Book *b = &G.book[ai];
    for (int i = b->nb - 1; i >= 0; i--) if (b->bid[i].owner == -1) remove_at(b->bid, &b->nb, i);
    for (int i = b->na - 1; i >= 0; i--) if (b->ask[i].owner == -1) remove_at(b->ask, &b->na, i);
    if (a->delisted || a->halted) return;
    float lean = a->kind == K_INDEX || a->kind == K_FUT ? 0.25f : 0.06f;
    float mid = a->price + (a->fair - a->price) * lean;
    float base = a->kind == K_INDEX ? 0.0015f : a->kind == K_FUEL || a->kind == K_FUT ? 0.003f : 0.006f;
    float spread = base * (1 + 3 * asset_congestion(ai)) * (1 + fminf(a->sigma, 0.06f) * 8);
    float size = (a->vol_base > 10 ? a->vol_base : 200) / 16.0f;
    /* resting orders the new quotes would cross trade with the market maker at their price */
    float bid0 = mid * (1 - spread / 2), ask0 = mid * (1 + spread / 2);
    while (b->nb && b->bid[0].px >= ask0) {
        Quote Q = b->bid[0];
        remove_at(b->bid, &b->nb, 0);
        on_fill(Q.owner, ai, +1, Q.qty, Q.px, Q.oid);
        tape_add(ai, Q.owner, -1, Q.px, Q.qty);
        a->price = Q.px; a->vol_today += Q.qty;
        if (Q.px > a->hi) a->hi = Q.px;
    }
    while (b->na && b->ask[0].px <= bid0) {
        Quote Q = b->ask[0];
        remove_at(b->ask, &b->na, 0);
        on_fill(Q.owner, ai, -1, Q.qty, Q.px, Q.oid);
        tape_add(ai, -1, Q.owner, Q.px, Q.qty);
        a->price = Q.px; a->vol_today += Q.qty;
        if (Q.px < a->lo) a->lo = Q.px;
    }
    for (int k = 0; k < 4; k++) {
        float off = spread / 2 * (1 + 0.8f * k);
        insert_quote(ai, +1, mid * (1 - off), size * (1 + k * 0.7f), -1, 0);
        insert_quote(ai, -1, mid * (1 + off), size * (1 + k * 0.7f), -1, 0);
    }
}

/* AI limit orders rest until the end of the day */
void book_ai_limit(int ai, int side, float px, float qty, int owner) {
    float avg;
    float done = book_exec_oid(ai, side, qty, px, owner, &avg, 0);
    if (qty - done > EPS_QTY) insert_quote(ai, side, px, qty - done, owner, 0);
}

/* ---------- player orders ---------- */
int orders_open(void) {
    int n = 0;
    for (int i = 0; i < MAX_ORDERS; i++) if (G.ord[i].active) n++;
    return n;
}

static float weight(int ai) { int k = G.a[ai].kind; return k == K_INDEX || k == K_FUT ? 0.5f : 1.0f; }

int can_trade(int ai, int side, float qty, char *why, int len) {
    if (ai < 0 || ai >= G.nassets) { snprintf(why, len, "Unknown instrument"); return 0; }
    const Asset *a = &G.a[ai];
    if (a->delisted) { snprintf(why, len, "%s is delisted", a->tk); return 0; }
    if (a->halted) { snprintf(why, len, "%s is halted", a->tk); return 0; }
    if (qty <= 0) { snprintf(why, len, "Quantity must be above zero"); return 0; }
    const char *r;
    if ((r = scn_forbids(R_PHYS))) { snprintf(why, len, "%s", r); return 0; }
    if (a->kind == K_FUT && (r = scn_forbids(R_NOFUT))) { snprintf(why, len, "%s", r); return 0; }
    if (((a->kind == K_RATE && is_hype(a->com)) || !strcmp(a->tk, "HYPX")) && (r = scn_forbids(R_NOHYPE))) { snprintf(why, len, "%s", r); return 0; }
    double pos = G.ppos[ai];
    double after = pos + side * qty;
    if (after < -EPS_QTY && after < pos && (r = scn_forbids(R_NOSHORT))) { snprintf(why, len, "%s", r); return 0; }
    if (after < -EPS_QTY && after < pos && !CFG.f_short) { snprintf(why, len, "Shorting is off in Settings"); return 0; }
    /* added exposure needs buying power */
    double add = fabs(after) - fabs(pos);
    if (add > 0) {
        double need = add * a->price * weight(ai) * (after < 0 ? 0.5 : 1.0);
        if (need > buying_power() + 1) {
            char m[16]; fmt_money(m, buying_power());
            snprintf(why, len, "Not enough buying power (%s)", m);
            return 0;
        }
    }
    return 1;
}

static Order *new_slot(void) {
    for (int i = 0; i < MAX_ORDERS; i++) if (!G.ord[i].active) return &G.ord[i];
    return NULL;
}

int order_place(Order *in) {
    char why[64];
    int ai = in->ai;
    if (in->qty < EPS_QTY) { snprintf(EV.msg, sizeof EV.msg, "Quantity too small"); return 0; }
    /* exits of an existing position never need buying power */
    int exit_only = (in->type == OT_TP || in->type == OT_SL);
    if (!exit_only && in->type != OT_STP && in->type != OT_TRAIL && !can_trade(ai, in->side, in->qty, why, sizeof why)) {
        snprintf(EV.msg, sizeof EV.msg, "%s", why); game_sfx(SFX_ERROR); return 0;
    }
    if (in->type == OT_LMT && in->px <= 0) { snprintf(EV.msg, sizeof EV.msg, "A limit order needs a price"); return 0; }
    if ((in->type == OT_STP) && in->stop <= 0) { snprintf(EV.msg, sizeof EV.msg, "A stop order needs a trigger price"); return 0; }
    if (in->type == OT_TRAIL && (in->trail <= 0 || in->trail >= 0.9f)) { snprintf(EV.msg, sizeof EV.msg, "Trail must be 0.1-90%%"); return 0; }
    Order *o = new_slot();
    if (!o && in->type != OT_MKT) { snprintf(EV.msg, sizeof EV.msg, "Too many working orders"); return 0; }
    Order tmp;
    if (!o) o = &tmp;
    *o = *in;
    o->id = G.next_oid++; if (!G.next_oid) G.next_oid = 1;
    o->active = 1; o->filled = 0; o->avg = 0; o->in_book = 0; o->day = (int16_t)G.day;
    const Asset *a = &G.a[ai];
    char q[16]; fmt_units(q, o->qty);
    switch (o->type) {
        case OT_MKT: {
            float avg;
            taker_oid = o->id;
            float done = book_exec(ai, o->side, o->qty, 0, 0, &avg);
            taker_oid = 0;
            o->active = 0;
            char p[16]; fmt_price(p, avg);
            snprintf(EV.msg, sizeof EV.msg, "%s %s %s @ %s", o->side > 0 ? "Bought" : "Sold", q, a->tk, p);
            log_add(o->side > 0 ? 1 : -1, "%s %s %s @ %s (market)", o->side > 0 ? "BUY" : "SELL", q, a->tk, p);
            (void)done;
            return o->id;
        }
        case OT_LMT: case OT_TP: case OT_BRK: {
            float lim = o->px;
            if (o->type == OT_BRK && lim <= 0) {     /* a market entry */
                float avg;
                taker_oid = o->id; book_exec(ai, o->side, o->qty, 0, 0, &avg); taker_oid = 0;
                snprintf(EV.msg, sizeof EV.msg, "Bracket #%d entered", o->id);
                return o->id;
            }
            taker_oid = o->id;
            float avg; book_exec(ai, o->side, o->qty, lim, 0, &avg);
            taker_oid = 0;
            if (o->active && o->qty - o->filled > EPS_QTY) {
                if (insert_quote(ai, o->side, lim, o->qty - o->filled, 0, o->id)) o->in_book = 1;
                else { o->active = 0; snprintf(EV.msg, sizeof EV.msg, "The book is full at that price"); return 0; }
            }
            char p[16]; fmt_price(p, lim);
            snprintf(EV.msg, sizeof EV.msg, "#%d %s %s %s %s @ %s %s", o->id, OT_NAME[o->type], o->side > 0 ? "BUY" : "SELL", q, a->tk, p, o->tif == TIF_GTC ? "GTC" : "DAY");
            return o->id;
        }
        case OT_STP: case OT_SL: {
            char p[16]; fmt_price(p, o->stop);
            snprintf(EV.msg, sizeof EV.msg, "#%d %s %s %s %s at %s", o->id, OT_NAME[o->type], o->side > 0 ? "BUY" : "SELL", q, a->tk, p);
            return o->id;
        }
        case OT_TRAIL:
            o->peak = a->price;
            snprintf(EV.msg, sizeof EV.msg, "#%d TRAIL %s %s %s %.1f%%", o->id, o->side > 0 ? "BUY" : "SELL", q, a->tk, o->trail * 100);
            return o->id;
        case OT_TWAP:
            if (o->slices < 2) o->slices = 8;
            o->slices_left = o->slices;
            o->slice_qty = o->qty / o->slices;
            snprintf(EV.msg, sizeof EV.msg, "#%d TWAP %s %s %s over %dh", o->id, o->side > 0 ? "BUY" : "SELL", q, a->tk, o->slices);
            return o->id;
    }
    return o->id;
}

int order_cancel(int id) {
    Order *o = order_find(id);
    if (!o) return 0;
    if (o->in_book) remove_oid(o->ai, o->id);
    o->active = 0;
    return 1;
}

static void trigger(Order *o) {
    const Asset *a = &G.a[o->ai];
    float left = o->qty - o->filled;
    if (o->type == OT_SL || o->type == OT_STP || o->type == OT_TRAIL) {
        /* a stop that closes a position only sells what is left of it */
        if (o->type == OT_SL) {
            double pos = G.ppos[o->ai];
            if ((o->side < 0 && pos <= 0) || (o->side > 0 && pos >= 0)) { o->active = 0; return; }
            if (left > fabs(pos)) left = (float)fabs(pos);
        }
        float avg;
        taker_oid = o->id;
        book_exec(o->ai, o->side, left, 0, 0, &avg);
        taker_oid = 0;
        o->active = 0;
        char p[16]; fmt_price(p, avg);
        log_add(-1, "#%d %s triggered: %s %s @ %s", o->id, OT_NAME[o->type], o->side > 0 ? "bought" : "sold", a->tk, p);
        if (o->link) { Order *l = order_find(o->link); if (l) order_cancel(l->id); }
        raise_pause("%s %s triggered @ %s", a->tk, OT_NAME[o->type], p);
    }
}

void orders_hour(void) {
    for (int i = 0; i < MAX_ORDERS; i++) {
        Order *o = &G.ord[i];
        if (!o->active) continue;
        const Asset *a = &G.a[o->ai];
        float px = a->price;
        switch (o->type) {
            case OT_STP: case OT_SL:
                if ((o->side > 0 && px >= o->stop) || (o->side < 0 && px <= o->stop)) trigger(o);
                break;
            case OT_TRAIL:
                if (o->side < 0) { if (px > o->peak) o->peak = px; if (px <= o->peak * (1 - o->trail)) trigger(o); }
                else { if (px < o->peak || o->peak <= 0) o->peak = px; if (px >= o->peak * (1 + o->trail)) trigger(o); }
                break;
            case OT_TWAP: {
                if (!o->slices_left) { o->active = 0; break; }
                char why[64];
                float q = o->slices_left == 1 ? o->qty - o->filled : o->slice_qty;
                if (!can_trade(o->ai, o->side, q, why, sizeof why)) { log_add(-1, "#%d TWAP stopped: %s", o->id, why); o->active = 0; break; }
                float avg;
                taker_oid = o->id; book_exec(o->ai, o->side, q, 0, 0, &avg); taker_oid = 0;
                o->slices_left--;
                if (!o->slices_left || o->filled >= o->qty - EPS_QTY) {
                    char p[16], qq[16]; fmt_price(p, o->avg); fmt_units(qq, o->filled);
                    log_add(o->side, "#%d TWAP done: %s %s avg %s", o->id, qq, a->tk, p);
                    o->active = 0;
                    game_sfx(SFX_FILL);
                }
                break;
            }
            default: break;
        }
    }
}

void orders_day_end(void) {
    for (int i = 0; i < MAX_ORDERS; i++) {
        Order *o = &G.ord[i];
        if (o->active && o->tif == TIF_DAY && (o->type == OT_LMT)) {
            if (o->in_book) remove_oid(o->ai, o->id);
            o->active = 0;
            log_add(0, "#%d day order expired (%s)", o->id, G.a[o->ai].tk);
        }
    }
    /* AI quotes are day orders */
    for (int w = 1; w < G.nops; w++) book_clear_owner(w);
}
