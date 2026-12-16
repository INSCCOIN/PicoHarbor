/* Ships: voyages, port calls, cargo, dry docks, berths, port projects and
 * routes, with the actions the player and the AI share.
 *
 * A ship on a route sails its loop stop by stop. At each stop it waits for
 * a berth (its own company's first, then the port's, then a rival's at the
 * rival's price), and alongside it:
 *   1. unloads the lots bound here: paid on delivery, contracts credited;
 *   2. pays port dues (to the port, or to the company that owns the berth);
 *   3. loads contract cargo first, then spot cargo waiting here for any
 *      later stop of the loop, up to its free space for each cargo;
 * then handling time passes (cranes, size, strikes, storms, crew morale)
 * and it sails to the next stop. Fuel is burnt every hour, crew and upkeep
 * are paid daily. Wear lowers condition; below about 55% breakdowns start.
 * A dry dock restores condition and fits any refits booked. */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "game.h"
#include "internal.h"
#include "settings.h"

static const float SP_WEAR[NUM_SP] = { 1.0f, 0.7f, 0.85f, 1.4f };

/* ---------- money for one ship ---------- */
static void book(int si, int line, double usd) {
    Ship *s = &G.s[si];
    if (s->owner < 0) return;
    pay(s->owner, line, usd);
    s->pnl_ytd += (float)(usd / 1000);
    if (s->route >= 0) route_book(s->route, usd > 0 ? usd : 0, usd < 0 ? -usd : 0);
}

void route_book(int ri, double rev, double cost) {
    if (ri < 0 || ri >= MAX_ROUTES) return;
    G.r[ri].rev_m += (float)rev; G.r[ri].cost_m += (float)cost;
}

static float fuel_price(const Ship *s) { return G.ec.fuel * ((s->refits & RF_SCRUB) ? 0.82f : 1.0f); }

/* ---------- values and prices ---------- */
float ship_value_k(const Ship *s) {
    float nb = newbuild_price_k(s->hull, s->size, s->engine, s->refits);
    return nb * clampf(1 - s->age * 0.04f, 0.1f, 1) * (0.7f + 0.3f * s->cond) * clampf(0.8f + 0.2f * G.ec.trade_idx, 0.7f, 1.2f);
}
float drydock_cost_k(const Ship *s) {
    return 0.015f * newbuild_price_k(s->hull, s->size, s->engine, 0) * (1 + s->age * 0.05f) * (1.5f - 0.5f * s->cond);
}
int drydock_days(int bits) {
    int n = 0;
    for (int i = 0; i < NUM_RF; i++) if (bits & (1 << i)) n++;
    return 12 + 5 * n;
}
float refit_cost_k(const Ship *s, int rf) {
    static const float F[NUM_RF] = { 0.04f, 0.015f, 0.03f };
    for (int i = 0; i < NUM_RF; i++) if (rf == (1 << i)) return F[i] * newbuild_price_k(s->hull, s->size, s->engine, 0);
    return 0;
}
float berth_mult(const Berth *b) { return b->price > 0 ? b->price : 1.0f; }

/* a berth is worth several years of the dues it takes */
float berth_price_k(int p) {
    const Port *P = &G.port[p];
    float per_berth = (0.4f + P->calls_avg) / (P->nberths ? P->nberths : 1);
    return P->fee * 1.6f * per_berth * 360 * 4 * (0.8f + 0.2f * P->congestion) + P->fee * 150;
}
float project_cost_k(int kind, int p) {
    static const float C[NUM_PJ] = { 6000, 9000, 25000, 30000, 40000 };
    return C[kind % NUM_PJ] * (G.port[p].hub ? 1.3f : 1.0f);
}
int project_days(int kind) { static const int D[NUM_PJ] = { 60, 90, 180, 240, 300 }; return D[kind % NUM_PJ]; }

/* ---------- counts ---------- */
int ship_count(int owner) { int n = 0; for (int i = 0; i < G.nships; i++) if (G.s[i].owner == owner) n++; return n; }
int berth_count(int owner) { int n = 0; for (int i = 0; i < G.nberths; i++) if (G.berth[i].owner == owner) n++; return n; }
double fleet_value(int owner) {
    double v = 0;
    for (int i = 0; i < G.nships; i++) if (G.s[i].owner == owner) v += G.s[i].value * 1000.0;
    for (int i = 0; i < G.nberths; i++) if (G.berth[i].owner == owner) v += berth_price_k(G.berth[i].port) * 850.0;
    return v;
}
float fleet_load(int owner) {
    float t = 0; int n = 0;
    for (int i = 0; i < G.nships; i++) if (G.s[i].owner == owner && G.s[i].route >= 0) { t += G.s[i].load; n++; }
    return n ? t / n : 0;
}

/* ---------- cargo aboard ---------- */
static float used_frac(const Ship *s) {
    float f = 0;
    for (int l = 0; l < s->nlots; l++) {
        float cap = ship_cap(s->hull, s->size, s->lot[l].cargo);
        if (cap > 0) f += s->lot[l].units / cap;
    }
    return f;
}
float ship_cap_free(const Ship *s, int c) {
    float cap = ship_cap(s->hull, s->size, c);
    float f = 1 - used_frac(s);
    return cap > 0 && f > 0 ? cap * f : 0;
}
static void add_lot(Ship *s, int dest, int c, int ct, float u, float rev) {
    for (int l = 0; l < s->nlots; l++) {
        Lot *L = &s->lot[l];
        if (L->dest == dest && L->cargo == c && L->contract == ct) { L->units += u; L->revenue += rev; return; }
    }
    if (s->nlots >= MAX_LOTS) return;
    Lot *L = &s->lot[s->nlots++];
    L->dest = (uint8_t)dest; L->cargo = (uint8_t)c; L->contract = (int8_t)ct; L->units = u; L->revenue = rev;
}
static void drop_lot(Ship *s, int l) { s->lot[l] = s->lot[--s->nlots]; }

void ship_unload_all(int si) {
    Ship *s = &G.s[si];
    for (int l = 0; l < s->nlots; l++) {
        int ci = s->lot[l].contract;
        if (ci >= 0 && G.ct[ci].active) G.ct[ci].due -= s->lot[l].units;
    }
    s->nlots = 0;
}

static int route_has(const Route *r, int p) {
    for (int k = 0; k < r->nstops; k++) if (r->stop[k] == p) return 1;
    return 0;
}

/* ---------- berths ---------- */
static int pick_berth(const Ship *s, int si) {
    int best = -1; float bc = 1e9f;
    for (int b = 0; b < G.nberths; b++) {
        const Berth *B = &G.berth[b];
        if (B->port != s->port || B->ship >= 0) continue;
        float c = B->owner == s->owner ? 0.3f : B->owner < 0 ? 1.0f : berth_mult(B);
        if (c < bc) { bc = c; best = b; }
    }
    (void)si;
    return best;
}
static void free_berth(Ship *s) {
    if (s->berth >= 0 && s->berth < G.nberths) G.berth[s->berth].ship = -1;
    s->berth = -1;
}

/* ---------- a port call ---------- */
static float port_call(int si) {
    Ship *s = &G.s[si];
    Port *P = &G.port[s->port];
    const Route *r = s->route >= 0 ? &G.r[s->route] : NULL;
    float moved = 0;
    double rev = 0;
    /* 1. unload */
    for (int l = 0; l < s->nlots;) {
        Lot *L = &s->lot[l];
        int here = L->dest == s->port, orphan = !r || !route_has(r, L->dest);
        if (!here && !orphan) { l++; continue; }
        float cap = ship_cap(s->hull, s->size, L->cargo);
        moved += cap > 0 ? L->units / cap : 0;
        double pay_usd = here ? L->revenue : L->revenue * 0.5;   /* off-route cargo is handed on at a loss */
        if (L->contract >= 0 && G.ct[L->contract].active) {
            Contract *ct = &G.ct[L->contract];
            ct->due -= L->units;
            if (here) { ct->delivered += L->units; ct->backlog = fmaxf(0, ct->backlog - L->units); }
        }
        rev += pay_usd;
        drop_lot(s, l);
    }
    if (rev > 0) book(si, PL_REV, rev);
    /* 2. dues */
    float dues = P->fee * 1000 * powf(SZ_SCALE[s->size], 0.7f);
    if (s->size > P->depth) dues *= 1.5f;   /* lightering */
    if (s->berth >= 0) {
        Berth *B = &G.berth[s->berth];
        if (B->owner == s->owner) dues *= 0.3f;
        else {
            if (B->owner >= 0) { dues *= berth_mult(B); pay(B->owner, PL_REV, dues); }
            B->earned += dues / 1000;
        }
        B->calls += 1;
    }
    book(si, PL_PORT, -dues);
    /* 3. load: contracts first, then spot for the stops ahead */
    if (r && r->nstops >= 2) {
        for (int ci = 0; ci < MAX_CONTRACTS; ci++) {
            Contract *ct = &G.ct[ci];
            if (!ct->active || ct->owner != s->owner || ct->from != s->port || !route_has(r, ct->to) || G.day < ct->start) continue;
            float want = ct->backlog - ct->due;
            if (ct->kind == CT_VOLUME) want += ct->units / 7 * 3;   /* a little ahead of schedule */
            float take = fminf(want, ship_cap_free(s, ct->cargo));
            if (take <= 0.5f) continue;
            add_lot(s, ct->to, ct->cargo, ci, take, take * ct->rate);
            ct->due += take;
            if (ct->kind == CT_VOLUME && ct->due > ct->backlog) ct->backlog = ct->due;
            moved += take / ship_cap(s->hull, s->size, ct->cargo);
        }
        /* spot: the best-paying cargo for the space first, nearer stops break ties */
        struct { uint8_t d, c; float v; } cand[MAX_STOPS * NUM_CG];
        int nc = 0;
        for (int k = 1; k < r->nstops; k++) {
            int d = r->stop[(s->stop + k) % r->nstops];
            if (d == s->port) continue;
            for (int c = 0; c < NUM_CG; c++) {
                float cap = ship_cap(s->hull, s->size, c);
                if (cap <= 0 || G.wait[s->port][d][c] < cap * 0.01f) continue;
                cand[nc].d = (uint8_t)d; cand[nc].c = (uint8_t)c;
                cand[nc].v = spot_rate(s->port, d, c) * cap / (1 + 0.05f * k);
                nc++;
            }
        }
        for (int a = 1; a < nc; a++) for (int b = a; b > 0 && cand[b].v > cand[b - 1].v; b--) { __typeof__(cand[0]) t = cand[b]; cand[b] = cand[b - 1]; cand[b - 1] = t; }
        for (int q = 0; q < nc; q++) {
            int d = cand[q].d, c = cand[q].c;
            float cap = ship_cap(s->hull, s->size, c);
            float take = fminf(G.wait[s->port][d][c], ship_cap_free(s, c));
            if (take < cap * 0.01f) continue;
            G.wait[s->port][d][c] -= take;
            add_lot(s, d, c, -1, take, take * spot_rate(s->port, d, c));
            moved += take / cap;
        }
    }
    s->load = clampf(used_frac(s), 0, 1);
    if (r) { Route *rw = &G.r[s->route]; rw->load_avg = rw->load_avg * 0.9f + s->load * 0.1f; rw->calls++; }
    P->calls_today += 1;
    s->voyages++;
    G.co[s->owner].voyages++;
    s->pnl_last = (float)((rev - dues) / 1000);
    /* handling time */
    float h = 8 + 30 * moved * SZ_SCALE[s->size] / (P->cranes > 0 ? P->cranes / 6.0f : 0.2f);
    if (s->refits & RF_GEAR) h *= 0.7f;
    if (P->storm_days > 0) h *= 1.5f;
    if (s->size > P->depth) h += 24;
    h *= 1.3f - 0.006f * G.co[s->owner].morale;
    return clampf(h, 6, 160);
}

/* ---------- moving ---------- */
static int leg_hours(const Ship *s, int from, int to) {
    float h = port_dist(from, to) / ship_knots(s->hull, s->engine, s->speed);
    h *= 1 + 0.3f * G.ec.storm[G.port[to].region];
    return (int)clampf(h + 1, 1, 30000);
}

static void start_dock(int si) {
    Ship *s = &G.s[si];
    int bits = s->pending & 7;
    float cost = drydock_cost_k(s);
    for (int i = 0; i < NUM_RF; i++) if (bits & (1 << i)) cost += refit_cost_k(s, 1 << i);
    book(si, PL_MAINT, -cost * 1000.0);
    free_berth(s);
    s->state = VS_DOCK;
    s->eta = (int16_t)(drydock_days(bits) * 24);
    if (s->owner == 0) log_add(0, "%s into dry dock at %s", s->name, G.port[s->port].code);
}

static void depart(int si, int dest) {
    Ship *s = &G.s[si];
    free_berth(s);
    s->from = s->port; s->port = (uint8_t)dest;
    s->leg_h = s->eta = (int16_t)leg_hours(s, s->from, dest);
    s->state = VS_SAIL;
}

/* idle at a port: on a route, go to work */
static void start_route(int si) {
    Ship *s = &G.s[si];
    if (s->route < 0) return;
    const Route *r = &G.r[s->route];
    if (!r->active || r->nstops < 2) { s->route = -1; return; }
    for (int k = 0; k < r->nstops; k++) if (r->stop[k] == s->port) { s->stop = (uint8_t)k; s->state = VS_WAIT; s->wait_h = 0; return; }
    int bk = 0; float bd = 1e9f;
    for (int k = 0; k < r->nstops; k++) { float d = port_dist(s->port, r->stop[k]); if (d < bd) { bd = d; bk = k; } }
    s->stop = (uint8_t)bk;
    depart(si, r->stop[bk]);
}

static void leave_berth(int si) {
    Ship *s = &G.s[si];
    if (s->pending) { start_dock(si); return; }
    if (s->route < 0 || !G.r[s->route].active) {
        free_berth(s); s->state = VS_IDLE; s->route = -1;
        if (s->owner == 0 && CFG.autopause_fill) raise_pause("%s idle at %s", s->name, G.port[s->port].code);
        return;
    }
    const Route *r = &G.r[s->route];
    s->stop = (uint8_t)((s->stop + 1) % r->nstops);
    depart(si, r->stop[s->stop]);
}

static void breakdown(int si) {
    Ship *s = &G.s[si];
    int delay = 48 + rnd_int(73);
    s->eta = (int16_t)clampi(s->eta + delay, 0, 32000);
    s->breakdowns++;
    book(si, PL_MAINT, -0.005 * newbuild_price_k(s->hull, s->size, s->engine, 0) * 1000.0);
    Company *c = &G.co[s->owner];
    c->reliability = clampf(c->reliability - 2, 0, 100);
    if (s->owner == 0) raise_pause("%s broke down: %d h delay", s->name, delay);
}

static void deliver_newbuild(int si) {
    Ship *s = &G.s[si];
    double rest = newbuild_price_k(s->hull, s->size, s->engine, s->refits) * 700.0;
    Company *c = &G.co[s->owner];
    if (c->cash < rest) act_borrow(s->owner, rest - c->cash + 1e5);
    if (c->cash < rest) {   /* cannot pay: the yard holds it a week */
        s->eta = 7 * 24;
        if (s->owner == 0) raise_pause("%s ready: need %.1fm to take delivery", s->name, rest / 1e6);
        return;
    }
    c->cash -= rest;
    s->state = VS_IDLE; s->age = 0; s->cond = 1;
    s->value = ship_value_k(s);
    if (s->owner == 0) raise_pause("%s delivered at %s", s->name, G.port[s->port].code);
    else news_add(0, NW_RIVAL, "%s takes delivery of %s %s", c->name, SZ_NAME[s->size], HT_NAME[s->hull]);
}

void ships_hour(void) {
    for (int si = 0; si < G.nships; si++) {
        Ship *s = &G.s[si];
        if (s->owner < 0) continue;
        switch (s->state) {
            case VS_BUILD:
                if (--s->eta <= 0) deliver_newbuild(si);
                break;
            case VS_IDLE:
                if (s->pending) start_dock(si);
                else if (s->route >= 0) start_route(si);
                break;
            case VS_WAIT: {
                if (s->pending && (s->route < 0)) { start_dock(si); break; }
                int b = pick_berth(s, si);
                if (b < 0) { if (s->wait_h < 255) s->wait_h++; break; }
                s->berth = (int16_t)b; G.berth[b].ship = (int16_t)si;
                s->state = VS_BERTH;
                s->eta = (int16_t)port_call(si);
                break;
            }
            case VS_BERTH:
                if (G.port[s->port].strike_days > 0) break;
                if (--s->eta <= 0) leave_berth(si);
                break;
            case VS_SAIL: {
                float wear = 0.00005f * SP_WEAR[s->speed] * ((s->refits & RF_COAT) ? 0.8f : 1.0f);
                s->cond = clampf(s->cond - wear, 0, 1);
                book(si, PL_FUEL, -ship_fuel_day(s, 1) / 24 * fuel_price(s) * ((s->refits & RF_COAT) ? 0.95f : 1.0f));
                if (s->cond < 0.55f) {
                    float p = (0.55f - s->cond) * 0.004f * (1.5f - G.co[s->owner].morale / 100.0f);
                    if (rnd_f() < p) breakdown(si);
                }
                if (--s->eta <= 0) {
                    s->state = VS_WAIT; s->wait_h = 0;
                    if (s->route >= 0) {
                        const Route *r = &G.r[s->route];
                        int k0 = -1;
                        for (int k = 0; k < r->nstops; k++) if (r->stop[k] == s->port) k0 = k;
                        if (k0 < 0 || !r->active) s->state = VS_IDLE; else s->stop = (uint8_t)k0;
                    }
                    if (s->route < 0) { s->state = VS_IDLE; if (s->owner == 0 && CFG.autopause_fill) raise_pause("%s idle at %s", s->name, G.port[s->port].code); }
                }
                break;
            }
            case VS_DOCK:
                if (--s->eta <= 0) {
                    s->cond = 1;
                    s->refits |= s->pending & 7;
                    s->pending = 0;
                    s->state = VS_IDLE;
                    s->value = ship_value_k(s);
                    if (s->owner == 0) log_add(1, "%s out of dry dock", s->name);
                }
                break;
            default: break;
        }
        if (s->state == VS_WAIT || s->state == VS_BERTH || s->state == VS_IDLE)
            book(si, PL_FUEL, -ship_fuel_day(s, 0) / 24 * fuel_price(s));
    }
}

void ships_day(void) {
    /* ports: queues and congestion, strikes and storms count down */
    for (int p = 0; p < G.nports; p++) {
        Port *P = &G.port[p];
        int q = 0;
        for (int i = 0; i < G.nships; i++) if (G.s[i].owner >= 0 && G.s[i].state == VS_WAIT && G.s[i].port == p) q++;
        P->queue = (float)q;
        P->congestion = clampf(P->congestion * 0.8f + 0.2f * q / (P->nberths ? P->nberths : 1), 0, 2);
        P->calls_avg = P->calls_avg * 0.95f + P->calls_today * 0.05f;
        P->calls_today = 0;
        int occ = 0; for (int b = 0; b < G.nberths; b++) if (G.berth[b].port == p && G.berth[b].ship >= 0) occ++;
        P->occ = occ / (float)(P->nberths ? P->nberths : 1);
        if (P->strike_days > 0) P->strike_days--;
        if (P->storm_days > 0) P->storm_days--;
        P->reputation = clampf(P->reputation + (60 - P->reputation) * 0.002f - P->congestion * 0.02f, 0, 100);
    }
    /* ships: crew, upkeep, ageing, condition-based dry docks */
    for (int si = 0; si < G.nships; si++) {
        Ship *s = &G.s[si];
        if (s->owner < 0 || s->state == VS_BUILD) continue;
        float crew = crew_cost_day(s, s->owner), maint = newbuild_price_k(s->hull, s->size, s->engine, 0) * 0.08f * (1 + s->age * 0.05f);
        if (s->state == VS_LAID) { crew *= 0.2f; maint *= 0.3f; if (s->lay < 255) s->lay++; s->cond = clampf(s->cond - 0.0002f, 0, 1); }
        if (s->state == VS_DOCK) crew *= 0.5f;
        book(si, PL_CREW, -crew);
        book(si, PL_MAINT, -maint);
        s->maint_k += maint / 1000;
        if (G.day % DAYS_PER_YEAR == 0 && s->age < 250) { s->age++; s->pnl_ytd = 0; }
        if (s->auto_dock && s->cond * 100 < s->auto_dock && !s->pending && s->state != VS_DOCK) s->pending = RF_MAINT;
        s->value = ship_value_k(s);
    }
    /* port projects */
    for (int i = 0; i < MAX_PROJECTS; i++) {
        Project *pj = &G.pj[i];
        if (!pj->active || G.day < pj->done_day) continue;
        pj->active = 0;
        Port *P = &G.port[pj->port];
        switch (pj->kind) {
            case PJ_CRANE: if (P->cranes < 16) P->cranes += 2; P->reputation += 3; break;
            case PJ_WAREHOUSE: P->storage += 100; P->reputation += 5; break;
            case PJ_DREDGE: if (P->depth < 3) P->depth++; break;
            case PJ_RAIL: P->rail = 1; P->reputation += 8; break;
            case PJ_BERTH:
                if (G.nberths < MAX_BERTHS) {
                    Berth *B = &G.berth[G.nberths++];
                    memset(B, 0, sizeof *B);
                    B->port = pj->port; B->owner = pj->owner; B->ship = -1;
                    P->nberths++;
                }
                break;
        }
        P->reputation = clampf(P->reputation, 0, 100);
        if (pj->owner == 0) raise_pause("%s at %s finished", PJ_NAME[pj->kind], P->code);
    }
}

/* ---------- estimates for the UI and the AI ---------- */
static float loop_days(const uint8_t *st, int n, float knots) {
    float d = 0;
    for (int k = 0; k < n; k++) d += port_dist(st[k], st[(k + 1) % n]) / (knots * 24) + 1.5f;
    return d;
}

double route_estimate(int owner, const uint8_t *st, int n, int hull, int size, int engine, int speed, float *days) {
    (void)owner;
    if (n < 2) { if (days) *days = 0; return 0; }
    float kn = ship_knots(hull, engine, speed);
    float cyc = loop_days(st, n, kn);
    if (days) *days = cyc;
    double rev = 0;
    /* at each stop: what waits for the stops ahead over one loop, up to the ship's space */
    for (int a = 0; a < n; a++) {
        float frac = 0; double r = 0;
        for (int k = 1; k < n; k++) {
            int b = st[(a + k) % n];
            if (b == st[a]) continue;
            for (int c = 0; c < NUM_CG; c++) {
                float cap = ship_cap(hull, size, c);
                if (cap <= 0) continue;
                float u = fminf(G.gen[st[a]][b][c] * 0.35f * cyc + G.wait[st[a]][b][c] * 0.2f, cap);
                frac += u / cap;
                r += u * spot_rate(st[a], b, c);
            }
        }
        rev += frac > 1 ? r / frac : r;
    }
    Ship tmp; memset(&tmp, 0, sizeof tmp);
    tmp.hull = (uint8_t)hull; tmp.size = (uint8_t)size; tmp.engine = (uint8_t)engine; tmp.speed = (uint8_t)speed; tmp.cond = 1;
    double sea_days = cyc - 1.5f * n;
    double cost = ship_fuel_day(&tmp, 1) * sea_days * G.ec.fuel + ship_fuel_day(&tmp, 0) * 1.5f * n * G.ec.fuel;
    for (int a = 0; a < n; a++) cost += G.port[st[a]].fee * 1000 * powf(SZ_SCALE[size], 0.7f);
    cost += (crew_cost_day(&tmp, owner < 0 ? 0 : owner) + newbuild_price_k(hull, size, engine, 0) * 0.08f) * cyc;
    return rev - cost;
}

double leg_estimate(const Ship *s, int from, int to, float *days) {
    uint8_t st[2] = { (uint8_t)from, (uint8_t)to };
    float d;
    double v = route_estimate(s->owner, st, 2, s->hull, s->size, s->engine, s->speed, &d);
    if (days) *days = d / 2;
    return v / 2;
}

/* ---------- actions ---------- */
static int mine(int owner, int si) { return si >= 0 && si < G.nships && G.s[si].owner == owner && owner >= 0; }

int act_order_ship(int owner, int hull, int size, int engine, int refits, int port) {
    if (hull < 0 || hull >= NUM_HT || size < 0 || size >= NUM_SZ || engine < 0 || engine >= NUM_EN || port < 0 || port >= G.nports) return 0;
    double price = newbuild_price_k(hull, size, engine, refits) * 1000.0;
    Company *c = &G.co[owner];
    if (c->cash < price * 0.3) return 0;
    int si = add_ship(owner, hull, size, engine, port);
    if (si < 0) return 0;
    c->cash -= price * 0.3;
    Ship *s = &G.s[si];
    s->refits = (uint8_t)(refits & 7);
    s->state = VS_BUILD;
    s->eta = (int16_t)(newbuild_days(size) * 24);
    s->value = (float)(price * 0.3 / 1000);
    if (owner == 0) log_add(0, "Ordered %s %s %s, due in %d days", SZ_NAME[size], HT_CODE[hull], s->name, newbuild_days(size));
    else news_add(0, NW_RIVAL, "%s orders a %s %s", c->name, SZ_NAME[size], HT_NAME[hull]);
    return 1;
}

int act_sell_ship(int owner, int si) {
    if (!mine(owner, si)) return 0;
    Ship *s = &G.s[si];
    if (s->state == VS_BUILD || s->state == VS_SAIL || s->state == VS_DOCK) return 0;
    ship_unload_all(si);
    free_berth(s);
    G.co[owner].cash += s->value * 1000.0 * 0.92;
    if (owner == 0) log_add(0, "Sold %s for %.1fm", s->name, s->value * 0.92 / 1000);
    s->owner = -1; s->route = -1;
    return 1;
}

int act_assign(int owner, int si, int ri) {
    if (!mine(owner, si)) return 0;
    if (ri >= 0 && (ri >= MAX_ROUTES || !G.r[ri].active || G.r[ri].owner != owner)) return 0;
    Ship *s = &G.s[si];
    s->route = (int8_t)ri;
    if (s->state == VS_LAID) s->state = VS_IDLE;
    if (ri >= 0 && s->state == VS_SAIL) {
        /* on arrival it joins the loop: point stop at that port if it is on it */
        const Route *r = &G.r[ri];
        for (int k = 0; k < r->nstops; k++) if (r->stop[k] == s->port) s->stop = (uint8_t)k;
    }
    if (ri >= 0 && s->state == VS_WAIT) {
        const Route *r = &G.r[ri];
        if (!route_has(r, s->port)) s->state = VS_IDLE;
        else for (int k = 0; k < r->nstops; k++) if (r->stop[k] == s->port) s->stop = (uint8_t)k;
    }
    return 1;
}

int act_speed(int owner, int si, int sp) {
    if (!mine(owner, si) || sp < 0 || sp >= NUM_SP) return 0;
    G.s[si].speed = (uint8_t)sp;
    return 1;
}

int act_drydock(int owner, int si, int refit) {
    if (!mine(owner, si)) return 0;
    Ship *s = &G.s[si];
    if (s->state == VS_BUILD || s->state == VS_DOCK) return 0;
    refit &= 7 & ~s->refits;
    s->pending |= (uint8_t)(RF_MAINT | refit);
    if (s->state == VS_IDLE || s->state == VS_WAIT || s->state == VS_LAID) start_dock(si);
    return 1;
}

int act_auto_dock(int owner, int si, int pct) {
    if (!mine(owner, si)) return 0;
    G.s[si].auto_dock = (uint8_t)clampi(pct, 0, 90);
    return 1;
}

int act_layup(int owner, int si) {
    if (!mine(owner, si)) return 0;
    Ship *s = &G.s[si];
    if (s->state == VS_LAID) { s->state = VS_IDLE; s->lay = 0; return 1; }
    if (s->state != VS_IDLE && s->state != VS_WAIT) return 0;
    free_berth(s);
    s->route = -1; s->state = VS_LAID; s->lay = 0;
    return 1;
}

int act_buy_berth(int owner, int p) {
    if (p < 0 || p >= G.nports) return 0;
    int pub = 0, pick = -1;
    for (int b = 0; b < G.nberths; b++) if (G.berth[b].port == p && G.berth[b].owner < 0) { pub++; pick = b; }
    if (pub < 2) return 0;   /* the port keeps one public berth */
    double cost = berth_price_k(p) * 1000.0;
    if (G.co[owner].cash < cost) return 0;
    G.co[owner].cash -= cost;
    G.berth[pick].owner = (int8_t)owner; G.berth[pick].price = 0;
    if (owner == 0) log_add(0, "Bought a berth at %s", G.port[p].code);
    else news_add(0, NW_PORT, "%s buys a berth at %s", G.co[owner].name, G.port[p].code);
    return 1;
}

int act_sell_berth(int owner, int bi) {
    if (bi < 0 || bi >= G.nberths || G.berth[bi].owner != owner) return 0;
    G.co[owner].cash += berth_price_k(G.berth[bi].port) * 850.0;
    G.berth[bi].owner = -1; G.berth[bi].price = 0;
    return 1;
}

int act_berth_price(int owner, int p, float mult) {
    int n = 0;
    mult = clampf(mult, 0.5f, 3.0f);
    for (int b = 0; b < G.nberths; b++) if (G.berth[b].port == p && G.berth[b].owner == owner) { G.berth[b].price = mult; n++; }
    return n > 0;
}

int act_invest(int owner, int kind, int p) {
    if (kind < 0 || kind >= NUM_PJ || p < 0 || p >= G.nports) return 0;
    if (kind != PJ_BERTH) {
        int own = 0;
        for (int b = 0; b < G.nberths; b++) if (G.berth[b].port == p && G.berth[b].owner == owner) own = 1;
        if (!own) return 0;
    }
    if (kind == PJ_DREDGE && G.port[p].depth >= 3) return 0;
    if (kind == PJ_RAIL && G.port[p].rail) return 0;
    for (int i = 0; i < MAX_PROJECTS; i++) if (G.pj[i].active && G.pj[i].port == p && G.pj[i].kind == kind) return 0;
    double cost = project_cost_k(kind, p) * 1000.0;
    if (G.co[owner].cash < cost) return 0;
    for (int i = 0; i < MAX_PROJECTS; i++) {
        Project *pj = &G.pj[i];
        if (pj->active) continue;
        G.co[owner].cash -= cost;
        pj->active = 1; pj->kind = (uint8_t)kind; pj->port = (uint8_t)p; pj->owner = (int8_t)owner;
        pj->start_day = (int16_t)G.day; pj->done_day = (int16_t)(G.day + project_days(kind)); pj->cost = (float)(cost / 1000);
        if (owner == 0) log_add(0, "%s at %s: %d days", PJ_NAME[kind], G.port[p].code, project_days(kind));
        return 1;
    }
    return 0;
}

/* ---------- routes ---------- */
static int stops_ok(const uint8_t *st, int n) {
    if (n < 2 || n > MAX_STOPS) return 0;
    for (int k = 0; k < n; k++) {
        if (st[k] >= G.nports) return 0;
        if (st[k] == st[(k + 1) % n]) return 0;
    }
    return 1;
}

int route_new(int owner, const uint8_t *st, int n) {
    if (!stops_ok(st, n)) return -1;
    for (int i = 0; i < MAX_ROUTES; i++) {
        Route *r = &G.r[i];
        if (r->active) continue;
        memset(r, 0, sizeof *r);
        r->owner = (int8_t)owner; r->active = 1; r->nstops = (uint8_t)n;
        memcpy(r->stop, st, (size_t)n);
        return i;
    }
    return -1;
}

int route_set(int owner, int ri, const uint8_t *st, int n) {
    if (ri < 0 || ri >= MAX_ROUTES || !G.r[ri].active || G.r[ri].owner != owner || !stops_ok(st, n)) return 0;
    Route *r = &G.r[ri];
    r->nstops = (uint8_t)n;
    memcpy(r->stop, st, (size_t)n);
    /* ships keep going: re-point their stop index */
    for (int i = 0; i < G.nships; i++) {
        Ship *s = &G.s[i];
        if (s->owner < 0 || s->route != ri) continue;
        int k0 = -1;
        for (int k = 0; k < n; k++) if (st[k] == s->port) k0 = k;
        if (k0 >= 0) s->stop = (uint8_t)k0;
        else if (s->state == VS_WAIT) s->state = VS_IDLE;
        else s->stop = 0;
    }
    return 1;
}

int route_delete(int owner, int ri) {
    if (ri < 0 || ri >= MAX_ROUTES || !G.r[ri].active || G.r[ri].owner != owner) return 0;
    for (int i = 0; i < G.nships; i++) if (G.s[i].owner >= 0 && G.s[i].route == ri) {
        G.s[i].route = -1;
        if (G.s[i].state == VS_WAIT) G.s[i].state = VS_IDLE;
    }
    G.r[ri].active = 0;
    return 1;
}

int route_ships(int ri) {
    int n = 0;
    for (int i = 0; i < G.nships; i++) if (G.s[i].owner >= 0 && G.s[i].route == ri) n++;
    return n;
}

void route_label(int ri, char *b, int len) {
    const Route *r = &G.r[ri];
    int n = 0;
    b[0] = 0;
    for (int k = 0; k < r->nstops && n < len - 4; k++) n += snprintf(b + n, len - n, k ? "-%s" : "%s", G.port[r->stop[k]].code);
}
