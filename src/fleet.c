/* Vessels, berths, ports, capital projects.
 *
 * A vessel shuttles along its lane: SAIL to the next port, queue (WAIT) for
 * a free berth, work cargo at the berth (LOAD), then sail the other way.
 * Each leg is settled when the ship leaves the berth:
 *     revenue = capacity x load factor x lane rate (spot, or a locked rate)
 *     costs   = fuel (consumption x days x bunker price) + daily running
 *               costs + port dues (paid to whoever owns the berth)
 * Load factor follows the lane's utilisation and the operator's reliability
 * (on-time record), so reliable operators fill their ships better.
 *
 * Congestion is the smoothed queue per berth plus storms and strikes.
 * It slows handling, takes ships out of service (lowering lane supply,
 * which raises rates) and widens the market maker's spread on that port's
 * instruments (slippage). Congestion spills over to the other ports of the
 * same region as ships divert.
 *
 * Projects (cranes, warehouses, dredging, rail, new berths, newbuild ships)
 * cost cash now and pay off only when they finish: the investment lag. */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "game.h"
#include "internal.h"

static const int16_t PJ_DAYS[NUM_PJ] = { 60, 90, 120, 180, 180, 240 };
static const float PJ_COST[NUM_PJ] = { 6000, 8000, 15000, 20000, 25000, 0 };   /* $k */

int project_days(int kind) { return PJ_DAYS[kind]; }
float project_cost_k(int kind, int port) {
    float m = G.port[port].hub ? 1.3f : 1.0f;
    if (kind == PJ_DREDGE) m *= 1.0f + 0.5f * G.port[port].depth;
    return PJ_COST[kind] * m;
}

/* per unit per day at the base rate: running cost 42%, fuel 20% at $600/t */
static void pay(int owner, double usd);
static float unit_day(int type) { return COM_BASE[type] / 20.0f; }

/* ---------- ship management: speed, refits, dry dock ---------- */
/* sailing time and fuel by speed: fuel burn goes roughly with speed cubed */
static const float SP_TIME[NUM_SP] = { 1.0f, 1.35f, 1.15f, 0.88f };
static const float SP_FUEL[NUM_SP] = { 1.0f, 0.45f, 0.70f, 1.45f };
static const float SP_WEAR[NUM_SP] = { 1.0f, 0.70f, 0.85f, 1.40f };
float speed_time(int sp) { return SP_TIME[sp % NUM_SP]; }
float speed_fuel(int sp) { return SP_FUEL[sp % NUM_SP]; }

static float refit_fuel(int refits) {
    return (refits & RF_SCRUB ? 0.88f : 1.0f) * (refits & RF_ENGINE ? 0.85f : 1.0f);
}
/* refit price, % of a newbuild, and yard days */
static const float RF_PCT[NUM_RF] = { 0.04f, 0.08f, 0.02f, 0.03f };
static const uint8_t RF_DAYS[NUM_RF] = { 20, 30, 10, 15 };
static int rf_index(int rf) { for (int i = 0; i < NUM_RF; i++) if (rf == 1 << i) return i; return -1; }

float refit_cost_k(const Vessel *v, int rf) {
    int i = rf_index(rf);
    return i < 0 ? 0 : vessel_newbuild_k(v->type, v->size) * RF_PCT[i];
}
float drydock_cost_k(const Vessel *v) {
    return vessel_newbuild_k(v->type, v->size) * 0.015f * (1.0f + v->age * 0.05f) * (1.5f - 0.5f * v->cond);
}
int drydock_days(int bits) {
    int d = 12;
    for (int i = 0; i < NUM_RF; i++) if (bits & (1 << i) && RF_DAYS[i] > d) d = RF_DAYS[i];
    return d;
}
float berth_mult(const Berth *b) { return b->price > 0 ? b->price : 1.0f; }

float vessel_price_k(int type, int size, int newbuild) {
    int vx = -1;
    for (int i = 0; i < G.nassets; i++) if (G.a[i].kind == K_VSL) vx = i;
    return vessel_newbuild_k(type, size) * (newbuild ? 1.0f : 0.92f * (vx >= 0 ? G.a[vx].price / 1000.0f : 1) * 1.05f);
}

/* fuel and running costs of a leg */
static void leg_costs(int type, uint32_t cap, float days, int sp, int refits, float cond, double *fuel, double *opex) {
    *fuel = (double)cap * unit_day(type) * 0.20f / 600.0f * G.ec.fuel * days * (1.15f - 0.1f * cond) * speed_fuel(sp) * refit_fuel(refits);
    *opex = (double)cap * unit_day(type) * 0.42f * (days + 2.0f);
}

/* what a ship of this kind would net on its next leg at today's spot rate */
double leg_estimate(int type, int size, int lane, int sp, int refits, float cond, float *days_out) {
    const Lane *l = &G.lane[lane];
    float days = l->days * (1.0f + l->detour) * speed_time(sp);
    int ai = asset_of(K_RATE, type, lane, 0);
    if (ai < 0) { if (days_out) *days_out = days; return 0; }
    float util = G.a[ai].util;
    float load = clampf(util < 1.05f ? util : 1.05f, 0.2f, 1.0f);
    uint32_t cap = vessel_cap(type, size);
    double rev = (double)cap * load * G.a[ai].price, fuel, opex;
    leg_costs(type, cap, days, sp, refits, cond, &fuel, &opex);
    if (days_out) *days_out = days;
    return rev - fuel - opex;
}

static void start_dock(Vessel *v) {
    int vi = (int)(v - G.v);
    int bits = v->pending;
    float cost = drydock_cost_k(v);
    for (int i = 0; i < NUM_RF; i++) if (bits & (1 << i)) cost += refit_cost_k(v, 1 << i);
    pay(v->owner, -cost * 1000.0);
    v->maint_k += cost;
    v->state = VS_DOCK;
    v->eta = (int16_t)(drydock_days(bits) * HOURS_PER_DAY);
    if (v->owner == 0) {
        char m[16]; fmt_money(m, cost * 1000.0);
        log_add(0, "V%d %s into dry dock at %s, %d days, %s", vi, v->name, G.port[v->port].code, drydock_days(bits), m);
    }
}

static void end_dock(Vessel *v) {
    v->refits |= v->pending & 0x0F;
    v->pending = 0;
    v->cond = 1.0f;
    v->state = VS_WAIT; v->wait_h = 0;
    if (v->owner == 0) { log_add(1, "V%d %s back from dry dock", (int)(v - G.v), v->name); raise_pause("%s out of dry dock", v->name); }
}

float vessel_rate(const Vessel *v) {
    int ai = asset_of(K_RATE, v->type, v->lane, 0);
    return ai >= 0 ? G.a[ai].price : COM_BASE[v->type];
}

int berth_count(int owner) {
    int n = 0;
    for (int i = 0; i < G.nberths; i++) if (G.berth[i].owner == owner) n++;
    return n;
}

int vessel_count(int owner) {
    int n = 0;
    for (int i = 0; i < G.nvessels; i++) if (G.v[i].owner == owner) n++;
    return n;
}

/* berths are priced off the slot market, but on a 20-day average and
 * damped (square root), so a busy week does not double a harbor's value */
float berth_price_k(int port) {
    const Port *p = &G.port[port];
    int si = asset_of(K_SLOT, 0, 0, port);
    float slot = 1;
    if (si >= 0) {
        const Asset *a = &G.a[si];
        double sum = a->price; int n = 1;
        for (int k = 1; k < 20 && k <= G.hist_n; k++) sum += bar_close(si, (G.hist_pos - k + HIST * 4) % HIST), n++;
        slot = clampf(sqrtf((float)(sum / n) / a->base), 0.6f, 1.8f);
    }
    return p->fee * 260.0f * slot * (0.7f + p->reputation / 200.0f);
}

/* vessels + berths + warehouses, in dollars */
double fleet_value(int owner) {
    double v = 0;
    for (int i = 0; i < G.nvessels; i++) if (G.v[i].owner == owner) v += G.v[i].value * 1000.0;
    for (int i = 0; i < G.nberths; i++) if (G.berth[i].owner == owner) v += berth_price_k(G.berth[i].port) * 900.0;
    if (owner == 0) for (int p = 0; p < G.nports; p++) v += G.port[p].p_store * 60000.0;
    return v;
}

static void pay(int owner, double usd) {
    if (owner < 0 || owner >= G.nops) return;
    G.op[owner].cash += usd;
    if (owner == 0) G.op_income += usd;
}

/* ---------- berths ---------- */
static int free_berth(const Vessel *v, int port) {
    int vi = (int)(v - G.v);
    if (v->pref_berth >= 0 && G.berth[v->pref_berth].port == port && G.berth[v->pref_berth].vessel < 0) return v->pref_berth;
    int best = -1, bs = -99;
    for (int i = 0; i < G.nberths; i++) {
        const Berth *b = &G.berth[i];
        if (b->port != port || b->vessel >= 0) continue;
        if (b->reserved >= 0 && b->reserved != vi && G.v[b->reserved].owner == b->owner && G.v[b->reserved].port == port
            && (G.v[b->reserved].state == VS_WAIT || (G.v[b->reserved].state == VS_SAIL && G.v[b->reserved].eta < 24))) continue;
        int s = b->owner == v->owner ? 100 : (int)(20 - berth_mult(b) * 10 - (b->owner >= 0 ? 0.5f : 0));
        if (s > bs) { bs = s; best = i; }
    }
    return best;
}

static int handling_hours(const Vessel *v, const Port *p) {
    float h = 14.0f * (1 + v->size) * 8.0f / (p->cranes + 2);
    if (v->size > p->depth) h *= 1.5f;      /* tides, lightering */
    if (p->strike_days > 0) h *= 5.0f;
    if (p->storm_days > 0) h *= 1.8f;
    if (p->rail) h *= 0.85f;
    if (v->refits & RF_GEAR) h *= 0.75f;
    return (int)(h < 6 ? 6 : h > 400 ? 400 : h);
}

static void dock(Vessel *v, int b) {
    Berth *B = &G.berth[b];
    const Port *p = &G.port[v->port];
    B->vessel = (int16_t)(v - G.v);
    v->berth = (int16_t)b;
    v->state = VS_LOAD;
    v->eta = (int16_t)handling_hours(v, p);
    /* port dues to whoever owns the berth (or the port authority) */
    float dues = p->fee * 1000.0f * (0.6f + 0.25f * v->size) * berth_mult(B);
    int to = B->owner >= 0 ? B->owner : p->authority;
    if (to != v->owner) {
        pay(to, dues);
        pay(v->owner, -dues);
    }
    B->calls += 1; B->earned += dues / 1000.0f;
    /* reliability: on time if it waited less than a day */
    Operator *o = &G.op[v->owner];
    int late = v->wait_h > 24;
    o->reliability = o->reliability * 0.97f + (late ? 30.0f : 95.0f) * 0.03f;
    if (late) v->late++;
    v->wait_h = 0;
    G.port[v->port].thru_today += 1;
}

static void undock(Vessel *v) {
    if (v->berth >= 0) { G.berth[v->berth].vessel = -1; v->berth = -1; }
}

/* the leg starting now: book its revenue and costs */
static void depart(Vessel *v) {
    int vi = (int)(v - G.v);
    Lane *l = &G.lane[v->lane];
    undock(v);
    if (v->lay) { v->state = VS_LAID; v->lay = 0; if (v->owner == 0) log_add(0, "VESSEL %d %s laid up at %s", vi, v->name, G.port[v->port].code); return; }
    if (v->auto_dock && v->cond * 100 < v->auto_dock) v->pending |= RF_MAINT;
    if (v->pending) { start_dock(v); return; }
    int at = v->port;
    int to;
    int ballast = 0;
    if (at == l->a) to = l->b, v->dir = 0;
    else if (at == l->b) to = l->a, v->dir = 1;
    else { to = l->a; v->dir = 1; ballast = 1; }   /* repositioning to a new lane */
    float days = (ballast ? 8.0f : l->days * (1.0f + l->detour)) * speed_time(v->speed);
    int ai = asset_of(K_RATE, v->type, v->lane, 0);
    float util = ai >= 0 ? G.a[ai].util : 0.8f;
    float rel = G.op[v->owner].reliability;
    float load = ballast ? 0 : clampf((util < 1.05f ? util : 1.05f) * (0.85f + 0.15f * (rel - 50) / 50) + rnd_gauss() * 0.03f, 0.2f, 1.0f);
    const Port *pa = &G.port[at];
    if (pa->strike_days > 0) load *= 0.6f;
    float rate = v->locked > 0 ? v->locked : vessel_rate(v);
    double rev = (double)v->cap * load * rate;
    double fuel, opex;
    leg_costs(v->type, v->cap, days, v->speed, v->refits, v->cond, &fuel, &opex);
    double net = rev - fuel - opex;
    v->load = load;
    v->pnl_leg = (float)(net / 1000.0);
    v->pnl_ytd += v->pnl_leg;
    v->voyages++;
    v->locked = 0;
    pay(v->owner, net);
    if (v->owner >= 0) G.op[v->owner].voyages++;
    if (v->owner == 0) {
        char m[16]; fmt_money(m, net);
        log_add(net >= 0 ? 1 : -1, "V%d %s %s>%s %s load %d%%", vi, v->name, pa->code, G.port[to].code, m, (int)(load * 100));
    }
    v->port = (uint8_t)to;
    v->state = VS_SAIL;
    v->eta = (int16_t)(days * HOURS_PER_DAY);
}

/* ---------- hourly ---------- */
void fleet_hour(void) {
    for (int i = 0; i < G.nvessels; i++) {
        Vessel *v = &G.v[i];
        if (v->owner < 0) continue;
        switch (v->state) {
            case VS_SAIL: {
                float storm = G.ec.storm[G.port[v->port].region];
                if (rnd_f() >= storm * 0.4f) v->eta--;
                /* worn ships break down */
                if (v->cond < 0.55f && rnd_f() < (0.55f - v->cond) * 0.004f) {
                    int delay = 48 + rnd_int(72);
                    float cost = vessel_newbuild_k(v->type, v->size) * 0.005f;
                    v->eta = (int16_t)(v->eta + delay);
                    v->cond = clampf(v->cond + 0.05f, 0, 1);
                    v->breakdowns++; v->late++;
                    v->maint_k += cost;
                    pay(v->owner, -cost * 1000.0);
                    if (v->owner >= 0) G.op[v->owner].reliability = G.op[v->owner].reliability * 0.9f + 20.0f * 0.1f;
                    if (v->owner == 0) {
                        char m[16]; fmt_money(m, cost * 1000.0);
                        log_add(-1, "V%d %s BROKE DOWN: %dh late, repairs %s", i, v->name, delay, m);
                        raise_pause("%s broke down at sea", v->name);
                    }
                }
                if (v->eta <= 0) {
                    v->state = VS_WAIT; v->wait_h = 0;
                    if (v->lay) { v->state = VS_LAID; v->lay = 0; break; }
                }
                break;
            }
            case VS_WAIT: {
                if (G.port[v->port].storm_days > 0 && rnd_int(3)) { if (v->wait_h < 250) v->wait_h++; break; }
                int b = free_berth(v, v->port);
                if (b >= 0) dock(v, b);
                else if (v->wait_h < 250) v->wait_h++;
                break;
            }
            case VS_LOAD:
                if (--v->eta <= 0) depart(v);
                break;
            case VS_DOCK:
                if (--v->eta <= 0) end_dock(v);
                break;
            case VS_IDLE:
                v->state = VS_SAIL; v->port = G.lane[v->lane].a; v->eta = 24 * 3;
                break;
            default: break;
        }
    }
    /* congestion: queue per berth, occupancy, strikes and storms */
    static uint8_t waiting[MAX_PORTS], busy[MAX_PORTS];
    memset(waiting, 0, sizeof waiting); memset(busy, 0, sizeof busy);
    for (int i = 0; i < G.nvessels; i++) if (G.v[i].owner >= 0 && G.v[i].state == VS_WAIT && waiting[G.v[i].port] < 250) waiting[G.v[i].port]++;
    for (int i = 0; i < G.nberths; i++) if (G.berth[i].vessel >= 0) busy[G.berth[i].port]++;
    for (int p = 0; p < G.nports; p++) {
        Port *P = &G.port[p];
        float nb = P->nberths > 0 ? P->nberths : 1;
        float occ = busy[p] / nb;
        P->queue += (waiting[p] - P->queue) * 0.1f;
        P->occ += (occ - P->occ) * 0.05f;
        float target = P->queue / nb * 1.2f + occ * 0.25f + (P->strike_days > 0 ? 0.6f : 0) + (P->storm_days > 0 ? 0.35f : 0)
                     + (P->stored / (P->storage > 1 ? P->storage : 1) > 0.9f ? 0.2f : 0);
        P->congestion += (clampf(target, 0, 2) - P->congestion) * 0.04f;
    }
}

/* ---------- daily ---------- */
static void project_done(Project *pj) {
    Port *p = &G.port[pj->port];
    pj->active = 0;
    char who[24]; snprintf(who, sizeof who, "%s", pj->owner == 0 ? "Your" : G.op[pj->owner].name);
    switch (pj->kind) {
        case PJ_CRANE: p->cranes = (uint8_t)(p->cranes + 2 > 16 ? 16 : p->cranes + 2); break;
        case PJ_WAREHOUSE: p->storage += 100; if (pj->owner == 0) p->p_store += 100; break;
        case PJ_DREDGE: if (p->depth < 3) p->depth++; p->demand += 0.05f; break;
        case PJ_RAIL: p->rail = 1; p->demand += 0.12f; break;
        case PJ_BERTH:
            if (G.nberths < MAX_BERTHS) {
                Berth *b = &G.berth[G.nberths++];
                memset(b, 0, sizeof *b);
                b->port = pj->port; b->owner = pj->owner; b->vessel = -1; b->reserved = -1;
                p->nberths++;
            }
            break;
    }
    p->reputation = clampf(p->reputation + 3, 0, 100);
    if (pj->owner == 0) { log_add(1, "%s %s at %s is finished", who, PJ_NAME[pj->kind], p->code); raise_pause("%s at %s finished", PJ_NAME[pj->kind], p->code); }
    else news_add(0, NW_PORT, 255, "%s opens a %s at %s", who, PJ_NAME[pj->kind], p->code);
}

void fleet_day(void) {
    /* second-hand values follow the vessel index */
    int vx = -1;
    for (int i = 0; i < G.nassets; i++) if (G.a[i].kind == K_VSL) vx = i;
    float vsl = vx >= 0 ? G.a[vx].price / 1000.0f : 1;
    for (int i = 0; i < G.nvessels; i++) {
        Vessel *v = &G.v[i];
        if (v->owner < 0) continue;
        if (v->state == VS_BUILD) {
            if (--v->eta <= 0) {
                v->state = VS_IDLE; v->eta = 0;
                if (v->owner == 0) { log_add(1, "Newbuild V%d %s delivered", i, v->name); raise_pause("Newbuild %s delivered", v->name); }
            }
            continue;
        }
        if (v->state == VS_SAIL) v->cond = clampf(v->cond - 0.0011f * SP_WEAR[v->speed % NUM_SP] * (v->refits & RF_COAT ? 0.6f : 1.0f) * (1 + v->age * 0.02f), 0.2f, 1);
        /* AI captains pick a speed for the fuel price and the market */
        if (v->owner > 0 && (G.day + i) % 30 == 0) {
            int ai = asset_of(K_RATE, v->type, v->lane, 0);
            float util = ai >= 0 ? G.a[ai].util : 0.8f;
            int cost = G.op[v->owner].strat == ST_COST;
            v->speed = G.ec.fuel > 720 || cost ? (util < 0.8f ? SP_SLOW : SP_ECO) : util > 1.0f ? SP_FAST : SP_NORMAL;
            if (!v->auto_dock) v->auto_dock = 45;
        }
        if (v->state == VS_LAID) { v->cond = clampf(v->cond - 0.0001f, 0.2f, 1); pay(v->owner, -(double)v->cap * unit_day(v->type) * 0.08f); }
        if (G.day % DAYS_PER_YEAR == 0 && G.day) { v->age++; v->pnl_ytd = 0; v->maint_k = 0; }
        v->value = vessel_newbuild_k(v->type, v->size) * clampf(1.0f - v->age * 0.04f, 0.15f, 1) * vsl * (0.7f + 0.3f * v->cond);
        /* old, worn ships are scrapped */
        if (v->age > 28 && v->state == VS_SAIL && v->eta < 2 && rnd_int(60) == 0) {
            pay(v->owner, v->value * 1000.0 * 0.4);
            if (v->owner == 0) log_add(0, "V%d %s scrapped (age %d)", i, v->name, v->age);
            v->owner = -1;
        }
    }
    /* projects */
    for (int i = 0; i < MAX_PROJECTS; i++) if (G.pj[i].active && G.day >= G.pj[i].done_day) project_done(&G.pj[i]);
    /* ports: feeder calls, storage, warehouses, strikes and storms count down */
    for (int p = 0; p < G.nports; p++) {
        Port *P = &G.port[p];
        if (P->strike_days > 0) P->strike_days--;
        if (P->storm_days > 0) P->storm_days--;
        P->thru_avg = P->thru_avg * 0.9f + P->thru_today * 0.1f;
        P->thru_today = 0;
        /* feeder and coastal traffic: small calls on any berth */
        P->feeder = P->demand * (1 + P->hub) * G.ec.trade_idx * (P->strike_days ? 0.3f : 1.0f) * 1.5f;
        int calls = (int)(P->feeder + rnd_f());
        for (int c = 0; c < calls; c++) {
            int cand[24], n = 0;
            for (int b = 0; b < G.nberths && n < 24; b++) if (G.berth[b].port == p) cand[n++] = b;
            if (!n) break;
            /* cheaper berths win more of the feeder calls */
            float wsum = 0, w[24];
            for (int k = 0; k < n; k++) { float m = berth_mult(&G.berth[cand[k]]); w[k] = 1.0f / (m * m * m); wsum += w[k]; }
            float x = rnd_f() * wsum; int pick = n - 1;
            for (int k = 0; k < n; k++) { x -= w[k]; if (x <= 0) { pick = k; break; } }
            Berth *B = &G.berth[cand[pick]];
            float dues = P->fee * 1000.0f * 0.35f * berth_mult(B);
            int to = B->owner >= 0 ? B->owner : P->authority;
            pay(to, dues);
            B->calls += 1; B->earned += dues / 1000.0f;
        }
        float fill = clampf(0.35f + P->congestion * 0.35f + (P->rail ? -0.1f : 0) + rnd_gauss() * 0.03f, 0.05f, 1.0f);
        P->stored += (P->storage * fill - P->stored) * 0.1f;
        if (P->p_store > 0) pay(0, P->p_store * 1000.0 * (P->stored / P->storage) * 0.5 * (1 + P->congestion));
        /* reputation: clear ports earn it, jammed ports lose it */
        P->reputation = clampf(P->reputation + (0.5f - P->congestion) * 0.3f, 5, 100);
        if (G.day % 30 == 0) for (int b = 0; b < G.nberths; b++) if (G.berth[b].port == p) G.berth[b].calls = G.berth[b].earned = 0;
    }
    /* congestion spills over within a region as ships divert */
    for (int p = 0; p < G.nports; p++)
        for (int q = 0; q < G.nports; q++)
            if (p != q && G.port[p].region == G.port[q].region && G.port[p].congestion > G.port[q].congestion + 0.3f)
                G.port[q].congestion += (G.port[p].congestion - G.port[q].congestion) * 0.04f;
    /* lane detours follow the chokepoints */
    for (int l = 0; l < G.nlanes; l++) {
        Lane *L = &G.lane[l];
        float want = L->choke ? G.ec.choke[L->choke] * 0.45f : 0;
        L->detour += (want - L->detour) * 0.3f;
    }
}

/* ---------- actions (player and AI) ---------- */
static int fail(const char *fmt, const char *a) {
    snprintf(EV.msg, sizeof EV.msg, fmt, a);
    return 0;
}

int act_buy_vessel(int owner, int type, int size, int lane, int newbuild) {
    if (lane < 0 || lane >= G.nlanes) return fail("No such lane%s", "");
    if (asset_of(K_RATE, type, lane, 0) < 0) return fail("No %s trade on that lane", COM_CODE[type]);
    if (owner == 0 && is_hype(type) && scn_forbids(R_NOHYPE)) return fail("%s", scn_forbids(R_NOHYPE));
    size = clampi(size, 0, 3);
    float price = vessel_price_k(type, size, newbuild);
    if (G.op[owner].cash < price * 1000.0) return fail("Not enough cash for the ship%s", "");
    int vi = add_vessel(owner, type, size, lane);
    if (vi < 0) return fail("The world fleet is full%s", "");
    Vessel *v = &G.v[vi];
    G.op[owner].cash -= price * 1000.0;
    v->value = price;
    if (newbuild) { v->state = VS_BUILD; v->eta = PJ_DAYS[PJ_VESSEL]; v->age = 0; v->cond = 1; }
    else { v->state = VS_IDLE; v->age = (uint8_t)(5 + rnd_int(8)); }
    if (owner == 0) {
        char m[16]; fmt_money(m, price * 1000.0);
        log_add(0, "Bought V%d %s (%s) for %s", vi, v->name, COM_CODE[type], m);
        snprintf(EV.msg, sizeof EV.msg, "V%d %s: %s %s %s", vi, v->name, newbuild ? "ordered" : "bought", COM_CODE[type], m);
    }
    return 1;
}

int act_sell_vessel(int owner, int vi) {
    if (vi < 0 || vi >= G.nvessels || G.v[vi].owner != owner) return fail("Not your vessel%s", "");
    Vessel *v = &G.v[vi];
    if (v->state == VS_BUILD) return fail("Still being built%s", "");
    double price = v->value * 1000.0 * 0.95;
    /* an operator with the cash takes it over; else it is scrapped */
    int buyer = -1;
    for (int k = 0; k < 8; k++) { int o = 1 + rnd_int(G.nops - 1); if (o != owner && G.op[o].active && G.op[o].cash > price * 1.5) { buyer = o; break; } }
    undock(v);
    if (v->pref_berth >= 0) { G.berth[v->pref_berth].reserved = -1; v->pref_berth = -1; }
    G.op[owner].cash += buyer >= 0 ? price : price * 0.45;
    if (buyer >= 0) { G.op[buyer].cash -= price; v->owner = (int8_t)buyer; if (v->state == VS_LOAD || v->state == VS_WAIT) v->state = VS_IDLE; }
    else v->owner = -1;
    if (owner == 0) {
        char m[16]; fmt_money(m, buyer >= 0 ? price : price * 0.45);
        log_add(0, "Sold V%d %s %s %s", vi, v->name, buyer >= 0 ? "for" : "for scrap", m);
        snprintf(EV.msg, sizeof EV.msg, "Sold V%d %s: %s", vi, v->name, m);
    }
    return 1;
}

int act_buy_berth(int owner, int port) {
    if (port < 0 || port >= G.nports) return fail("No such port%s", "");
    int bi = -1;
    for (int i = 0; i < G.nberths; i++) if (G.berth[i].port == port && G.berth[i].owner < 0) { bi = i; break; }
    if (bi < 0) return fail("No public berth for sale at %s: invest in a new one", G.port[port].code);
    float price = berth_price_k(port);
    if (G.op[owner].cash < price * 1000.0) return fail("Not enough cash for a berth%s", "");
    G.op[owner].cash -= price * 1000.0;
    G.berth[bi].owner = (int8_t)owner;
    if (owner == 0) {
        char m[16]; fmt_money(m, price * 1000.0);
        log_add(0, "Bought BERTH %d at %s for %s", bi, G.port[port].code, m);
        snprintf(EV.msg, sizeof EV.msg, "BERTH %d at %s is yours: %s", bi, G.port[port].code, m);
    }
    return 1;
}

int act_sell_berth(int owner, int bi) {
    if (bi < 0 || bi >= G.nberths || G.berth[bi].owner != owner) return fail("Not your berth%s", "");
    double price = berth_price_k(G.berth[bi].port) * 1000.0 * 0.9;
    G.berth[bi].owner = -1;
    if (G.berth[bi].reserved >= 0) { G.v[G.berth[bi].reserved].pref_berth = -1; G.berth[bi].reserved = -1; }
    G.op[owner].cash += price;
    if (owner == 0) {
        char m[16]; fmt_money(m, price);
        log_add(0, "Sold BERTH %d at %s for %s", bi, G.port[G.berth[bi].port].code, m);
        snprintf(EV.msg, sizeof EV.msg, "Sold BERTH %d: %s", bi, m);
    }
    return 1;
}

int act_assign(int owner, int bi, int vi) {
    if (bi < 0 || bi >= G.nberths || G.berth[bi].owner != owner) return fail("BERTH is not yours%s", "");
    if (vi < 0 || vi >= G.nvessels || G.v[vi].owner != owner) return fail("VESSEL is not yours%s", "");
    Vessel *v = &G.v[vi];
    Berth *b = &G.berth[bi];
    if (b->reserved >= 0 && b->reserved != vi) G.v[b->reserved].pref_berth = -1;
    if (v->pref_berth >= 0 && v->pref_berth != bi) G.berth[v->pref_berth].reserved = -1;
    b->reserved = (int16_t)vi; v->pref_berth = (int16_t)bi;
    const Lane *l = &G.lane[v->lane];
    if (owner == 0) {
        if (b->port != l->a && b->port != l->b)
            snprintf(EV.msg, sizeof EV.msg, "Assigned, but %s is not on V%d's lane %s", G.port[b->port].code, vi, l->code);
        else snprintf(EV.msg, sizeof EV.msg, "BERTH %d (%s) reserved for V%d %s", bi, G.port[b->port].code, vi, v->name);
    }
    if (v->state == VS_WAIT && v->port == b->port && b->vessel < 0) dock(v, bi);
    return 1;
}

int act_route(int owner, int vi, int lane) {
    if (vi < 0 || vi >= G.nvessels || G.v[vi].owner != owner) return fail("Not your vessel%s", "");
    if (lane < 0 || lane >= G.nlanes) return fail("No such lane%s", "");
    Vessel *v = &G.v[vi];
    if (asset_of(K_RATE, v->type, lane, 0) < 0) return fail("No %s cargo on that lane", COM_CODE[v->type]);
    v->lane = (uint8_t)lane;
    if (v->state == VS_LAID) v->state = VS_IDLE;
    if (owner == 0) snprintf(EV.msg, sizeof EV.msg, "V%d %s moves to %s after this call", vi, v->name, G.lane[lane].code);
    return 1;
}

int act_layup(int owner, int vi) {
    if (vi < 0 || vi >= G.nvessels || G.v[vi].owner != owner) return fail("Not your vessel%s", "");
    Vessel *v = &G.v[vi];
    if (v->state == VS_LAID) { v->state = VS_IDLE; if (owner == 0) snprintf(EV.msg, sizeof EV.msg, "V%d %s back in service", vi, v->name); return 1; }
    if (v->state == VS_BUILD) return fail("Still being built%s", "");
    v->lay = 1;
    if (owner == 0) snprintf(EV.msg, sizeof EV.msg, "V%d %s lays up at its next port", vi, v->name);
    return 1;
}

int act_invest(int owner, int kind, int port) {
    if (port < 0 || port >= G.nports) return fail("No such port%s", "");
    if (kind < 0 || kind >= PJ_VESSEL) return fail("Unknown project%s", "");
    int own = G.port[port].authority == owner;
    for (int i = 0; i < G.nberths; i++) if (G.berth[i].port == port && G.berth[i].owner == owner) own = 1;
    if (!own) return fail("You need a berth at %s to invest there", G.port[port].code);
    float cost = project_cost_k(kind, port);
    if (G.op[owner].cash < cost * 1000.0) return fail("Not enough cash for the project%s", "");
    int slot = -1;
    for (int i = 0; i < MAX_PROJECTS; i++) if (!G.pj[i].active) { slot = i; break; }
    if (slot < 0) return fail("Too many projects under way%s", "");
    if (kind == PJ_DREDGE && G.port[port].depth >= 3) return fail("%s is already ultra-deep", G.port[port].code);
    if (kind == PJ_RAIL && G.port[port].rail) return fail("%s already has rail", G.port[port].code);
    Project *pj = &G.pj[slot];
    memset(pj, 0, sizeof *pj);
    pj->kind = (uint8_t)kind; pj->port = (uint8_t)port; pj->owner = (int8_t)owner; pj->active = 1;
    pj->start_day = (int16_t)G.day; pj->done_day = (int16_t)(G.day + PJ_DAYS[kind]); pj->cost = cost;
    G.op[owner].cash -= cost * 1000.0;
    if (owner == 0) {
        char m[16]; fmt_money(m, cost * 1000.0);
        log_add(0, "%s at %s started: %s, ready day %d", PJ_NAME[kind], G.port[port].code, m, pj->done_day + 1);
        snprintf(EV.msg, sizeof EV.msg, "%s at %s: %s, %d days", PJ_NAME[kind], G.port[port].code, m, PJ_DAYS[kind]);
    }
    return 1;
}

/* share of the player's fleet capacity earning cargo right now */
float player_utilization(void) {
    double cap = 0, used = 0;
    for (int i = 0; i < G.nvessels; i++) {
        const Vessel *v = &G.v[i];
        if (v->owner != 0 || v->state == VS_BUILD) continue;
        cap += v->cap;
        if (v->state == VS_SAIL || v->state == VS_LOAD) used += v->cap * v->load;
    }
    return cap > 0 ? (float)(used / cap) : 0;
}

float port_thru_owner(int owner) {
    float t = 0;
    for (int i = 0; i < G.nberths; i++) if (G.berth[i].owner == owner) t += G.berth[i].calls;
    return t;
}

int act_speed(int owner, int vi, int sp) {
    if (vi < 0 || vi >= G.nvessels || G.v[vi].owner != owner) return fail("Not your vessel%s", "");
    if (sp < 0 || sp >= NUM_SP) return fail("Speeds: slow eco normal fast%s", "");
    G.v[vi].speed = (uint8_t)sp;
    if (owner == 0) snprintf(EV.msg, sizeof EV.msg, "V%d %s now steams %s (from its next leg)", vi, G.v[vi].name, SP_NAME[sp]);
    return 1;
}

int act_drydock(int owner, int vi, int refit) {
    if (vi < 0 || vi >= G.nvessels || G.v[vi].owner != owner) return fail("Not your vessel%s", "");
    Vessel *v = &G.v[vi];
    if (v->state == VS_BUILD) return fail("Still being built%s", "");
    if (v->state == VS_DOCK) return fail("Already in dry dock%s", "");
    if (refit && (v->refits & refit)) return fail("That refit is already fitted%s", "");
    float cost = drydock_cost_k(v) + (refit ? refit_cost_k(v, refit) : 0);
    if (G.op[owner].cash < cost * 1000.0) return fail("Not enough cash for the yard%s", "");
    v->pending |= (uint8_t)(refit ? refit : 0) | RF_MAINT;
    /* a ship in port (not loading) goes straight in; otherwise on its next departure */
    if (v->state == VS_IDLE || v->state == VS_LAID || v->state == VS_WAIT) {
        if (v->state == VS_IDLE) v->port = G.lane[v->lane].a;
        start_dock(v);
        if (owner == 0) snprintf(EV.msg, sizeof EV.msg, "V%d %s into dry dock now", vi, v->name);
    } else if (owner == 0) snprintf(EV.msg, sizeof EV.msg, "V%d %s will dry dock after this call", vi, v->name);
    return 1;
}

int act_auto_dock(int owner, int vi, int pct) {
    if (vi < 0 || vi >= G.nvessels || G.v[vi].owner != owner) return fail("Not your vessel%s", "");
    G.v[vi].auto_dock = (uint8_t)clampi(pct, 0, 90);
    if (owner == 0) {
        if (pct) snprintf(EV.msg, sizeof EV.msg, "V%d dry docks itself below %d%% condition", vi, pct);
        else snprintf(EV.msg, sizeof EV.msg, "V%d: automatic dry dock off", vi);
    }
    return 1;
}

int act_berth_price(int owner, int port, float mult) {
    if (port < 0 || port >= G.nports) return fail("No such port%s", "");
    mult = clampf(mult, 0.5f, 2.0f);
    int n = 0;
    for (int i = 0; i < G.nberths; i++) if (G.berth[i].port == port && G.berth[i].owner == owner) { G.berth[i].price = mult; n++; }
    if (!n) return fail("You have no berth at %s", G.port[port].code);
    if (owner == 0) snprintf(EV.msg, sizeof EV.msg, "Dues at your %d berth%s in %s: x%.2f", n, n > 1 ? "s" : "", G.port[port].code, mult);
    return 1;
}
