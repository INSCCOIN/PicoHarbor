/* Cargo between port pairs, spot freight rates, contracts and the
 * second-hand ship market.
 *
 * Every day each port pair (o, d) generates cargo of each kind:
 *   gen = K[c] * exp[o][c] * imp[d][c] * region affinity * sector demand
 *         * season * tariffs/sanctions * a mild distance falloff
 * A share of it waits at the origin for a ship (wait[o][d][c]); what is not
 * picked up drifts away to other carriers at ~3% a day.
 *
 * offer[o][d][c] is the capacity per day that all ships on loops calling at
 * both o and d put on that pair. The spot rate follows cargo against that
 * capacity, distance and fuel:
 *   rate = CG_RATE[c] * (nm/1000)^0.85 * pressure * fuel factor * events
 *   pressure = sqrt(cargo / (0.5 cargo + 0.7 capacity)), 0.5 .. 2.2
 * so a pair nobody serves pays well, and crowding a pair drives its rate
 * down for everyone on it. */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "game.h"
#include "internal.h"

static const float K_GEN[NUM_CG] = { 380, 11000, 11000, 110, 1200 };   /* units a day for a strong pair */

/* how much two regions trade with each other */
static const uint8_t REG_W[NUM_REG][NUM_REG] = {
    /*        NA  EU  EA  ME  SA  AF  IN  OC */
    /*NA*/ {  5,  9, 14,  5,  8,  4,  6,  5 },
    /*EU*/ {  9,  7, 14,  9,  7,  8,  8,  5 },
    /*EA*/ { 14, 14,  9, 10,  9,  8, 10, 10 },
    /*ME*/ {  5,  9, 10,  4,  4,  6, 11,  4 },
    /*SA*/ {  8,  7,  9,  4,  6,  5,  4,  3 },
    /*AF*/ {  4,  8,  8,  6,  5,  5,  7,  3 },
    /*IN*/ {  6,  8, 10, 11,  4,  7,  6,  5 },
    /*OC*/ {  5,  5, 10,  4,  3,  3,  5,  6 },
};

float pair_policy(int a, int b) {
    const Econ *e = &G.ec;
    int ra = G.port[a].region, rb = G.port[b].region;
    float f = 1;
    if (e->tariff[ra] & (1 << rb)) f *= 0.7f;
    if (e->sanction[ra] || e->sanction[rb]) f *= 0.5f;
    return f;
}

static float pair_gen(int o, int d, int c) {
    if (o == d) return 0;
    const Port *O = &G.port[o], *D = &G.port[d];
    float g = K_GEN[c] * O->exp[c] * D->imp[c] * REG_W[O->region][D->region] / 10.0f;
    g *= sec_demand(CG_SECTOR[c]) * season_factor(G.day) * pair_policy(o, d);
    if (c == CG_CNTN && G.ec.peak_season > 0) g *= 1 + G.ec.peak_season;
    float nm = port_dist(o, d);
    g *= powf(3000.0f / (nm + 2000.0f), 0.3f);
    /* a strike or storm at either end slows what gets shipped */
    if (O->strike_days > 0) g *= 0.4f;
    if (O->storm_days > 0) g *= 0.8f;
    if (O->rail) g *= 1.1f;
    /* reputation of the port (investment, reliability) helps it a little */
    g *= 0.85f + O->reputation * 0.003f;
    return g;
}

/* the capacity each route offers per day on its pairs */
static void compute_offer(void) {
    memset(G.offer, 0, sizeof G.offer);
    for (int i = 0; i < G.nships; i++) {
        const Ship *s = &G.s[i];
        if (s->owner < 0 || s->route < 0 || s->state == VS_LAID || s->state == VS_BUILD) continue;
        const Route *r = &G.r[s->route];
        if (!r->active || r->nstops < 2) continue;
        float days = 0;
        for (int k = 0; k < r->nstops; k++) days += port_dist(r->stop[k], r->stop[(k + 1) % r->nstops]) / (ship_knots(s->hull, s->engine, s->speed) * 24) + 1.5f;
        if (days < 1) days = 1;
        for (int a = 0; a < r->nstops; a++)
            for (int b = 0; b < r->nstops; b++) {
                if (a == b || r->stop[a] == r->stop[b]) continue;
                for (int c = 0; c < NUM_CG; c++) {
                    float cap = ship_cap(s->hull, s->size, c);
                    if (cap > 0) G.offer[r->stop[a]][r->stop[b]][c] += cap / days / (r->nstops - 1);
                }
            }
    }
}

float pair_pressure(int o, int d, int c) {
    float g = G.gen[o][d][c], off = G.offer[o][d][c];
    float p = sqrtf((g + 0.01f) / (0.5f * g + 0.7f * off + 0.01f));
    return clampf(p, 0.5f, 2.2f);
}

float spot_rate(int o, int d, int c) {
    if (o == d) return 0;
    float nm = port_dist(o, d);
    float r = CG_RATE[c] * powf(nm / 1000.0f, 0.85f) * pair_pressure(o, d, c);
    r *= 0.7f + 0.3f * G.ec.fuel / 600.0f;
    /* a closed chokepoint on the way: carriers charge for the risk too */
    int ck = port_choke(o, d);
    if (ck) r *= 1 + 0.25f * G.ec.choke[ck];
    return r;
}

void cargo_init(void) {
    memset(G.wait, 0, sizeof G.wait);
    for (int o = 0; o < G.nports; o++)
        for (int d = 0; d < G.nports; d++)
            for (int c = 0; c < NUM_CG; c++) {
                G.gen[o][d][c] = pair_gen(o, d, c);
                G.wait[o][d][c] = G.gen[o][d][c] * 0.35f * 10;
            }
}

/* ---------- contracts ---------- */
/* On the board a contract keeps its offer expiry in start and its length in
 * days in end; once taken, start/end are the days it runs. */
static void new_offer(Contract *ct) {
    memset(ct, 0, sizeof *ct);
    /* pick a pair with real cargo */
    for (int tries = 0; tries < 30; tries++) {
        int o = rnd_int(G.nports), d = rnd_int(G.nports), c = rnd_int(NUM_CG);
        if (o == d || G.gen[o][d][c] < K_GEN[c] * 0.04f) continue;
        ct->active = 1; ct->owner = -1; ct->from = (uint8_t)o; ct->to = (uint8_t)d; ct->cargo = (uint8_t)c;
        ct->kind = rnd_int(3) ? CT_VOLUME : CT_SHIPMENT;
        float base = spot_rate(o, d, c);
        if (ct->kind == CT_VOLUME) {
            /* a fixed weekly volume at a fixed rate, 3 to 12 months */
            ct->units = roundf(G.gen[o][d][c] * 7 * rnd_range(0.15f, 0.45f));
            ct->end = (int16_t)(90 + 30 * rnd_int(10));
            ct->rate = base * rnd_range(0.95f, 1.2f);
            ct->penalty = ct->rate * rnd_range(0.4f, 0.8f);
        } else {
            /* one parcel by a deadline */
            ct->units = roundf(G.gen[o][d][c] * rnd_range(4, 12));
            float days = port_dist(o, d) / (15 * 24.0f);
            ct->end = (int16_t)(days * rnd_range(1.6f, 2.6f) + 10);
            ct->rate = base * rnd_range(1.15f, 1.5f);
            ct->penalty = ct->rate * rnd_range(0.6f, 1.2f);
        }
        if (ct->units < 1) ct->units = 1;
        ct->start = (int16_t)(G.day + 10 + rnd_int(15));
        return;
    }
}

int contract_open(int owner) {
    int n = 0;
    for (int i = 0; i < MAX_CONTRACTS; i++) if (G.ct[i].active && G.ct[i].owner == owner) n++;
    return n;
}

int contract_accept(int owner, int ci) {
    if (ci < 0 || ci >= MAX_CONTRACTS) return 0;
    Contract *ct = &G.ct[ci];
    if (!ct->active || ct->owner >= 0) return 0;
    if (contract_open(owner) >= 8) return 0;
    int len = ct->end;
    ct->owner = (int8_t)owner;
    ct->start = (int16_t)G.day; ct->end = (int16_t)(G.day + len);
    ct->delivered = ct->due = 0;
    ct->backlog = ct->kind == CT_SHIPMENT ? ct->units : 0;
    ct->warned = 0;
    if (owner == 0) log_add(1, "Took %s %s %s>%s", ct->kind == CT_VOLUME ? "volume" : "shipment", CG_CODE[ct->cargo], G.port[ct->from].code, G.port[ct->to].code);
    return 1;
}

void contracts_day(void) {
    int board = 0;
    for (int i = 0; i < MAX_CONTRACTS; i++) {
        Contract *ct = &G.ct[i];
        if (!ct->active) continue;
        if (ct->owner < 0) {
            if (G.day >= ct->start) ct->active = 0; else board++;
            continue;
        }
        if (ct->kind == CT_VOLUME) {
            ct->backlog += ct->units / 7;
            /* more than two weeks behind: the shipper books it elsewhere and bills you */
            if ((G.day - ct->start) % 7 == 6 && ct->backlog - ct->due > 2 * ct->units) {
                float lost = ct->backlog - ct->due - 2 * ct->units;
                pay(ct->owner, PL_OTHER, -lost * ct->penalty);
                ct->backlog -= lost;
                if (G.co[ct->owner].reliability > 1) G.co[ct->owner].reliability -= 1;
                if (ct->owner == 0) log_add(-1, "Penalty %s>%s: %.0f %s short", G.port[ct->from].code, G.port[ct->to].code, lost, CG_UNIT[ct->cargo]);
            }
        }
        if (ct->kind == CT_SHIPMENT && !ct->warned && ct->end - G.day <= 7 && ct->delivered < ct->units) {
            ct->warned = 1;
            if (ct->owner == 0) raise_pause("Shipment %s>%s due in 7 days", G.port[ct->from].code, G.port[ct->to].code);
        }
        if (G.day >= ct->end) {
            float shortfall = ct->kind == CT_SHIPMENT ? ct->units - ct->delivered : 0;
            if (shortfall > 0.5f) {
                pay(ct->owner, PL_OTHER, -shortfall * ct->penalty);
                G.co[ct->owner].reliability = clampf(G.co[ct->owner].reliability - 3, 0, 100);
            } else G.co[ct->owner].reliability = clampf(G.co[ct->owner].reliability + 1, 0, 100);
            if (ct->owner == 0) log_add(shortfall > 0.5f ? -1 : 1, "Contract %s>%s ended%s", G.port[ct->from].code, G.port[ct->to].code, shortfall > 0.5f ? " short" : "");
            /* cargo still aboard for it is paid as spot */
            for (int s = 0; s < G.nships; s++)
                for (int l = 0; l < G.s[s].nlots; l++) if (G.s[s].lot[l].contract == i) G.s[s].lot[l].contract = -1;
            ct->active = 0;
        }
    }
    for (int i = 0; i < MAX_CONTRACTS && board < 10; i++)
        if (!G.ct[i].active && rnd_int(3) == 0) { new_offer(&G.ct[i]); if (G.ct[i].active) board++; }
}

/* ---------- second-hand ships ---------- */
void sale_refresh(void) {
    int n = 6 + rnd_int(MAX_FORSALE - 5);
    for (int i = 0; i < MAX_FORSALE; i++) {
        ForSale *f = &G.sale[i];
        memset(f, 0, sizeof *f);
        if (i >= n) continue;
        f->active = 1;
        f->hull = (uint8_t)rnd_int(NUM_HT);
        f->size = (uint8_t)(rnd_int(10) < 5 ? SZ_FEEDER : rnd_int(10) < 8 ? SZ_MID : SZ_LARGE);
        f->engine = (uint8_t)(rnd_int(5) == 0 ? EN_ECO : EN_STANDARD);
        f->age = (uint8_t)(4 + rnd_int(18));
        f->cond = rnd_range(0.55f, 0.95f);
        f->port = (uint8_t)rnd_int(G.nports);
        float nb = newbuild_price_k(f->hull, f->size, f->engine, 0);
        f->price = nb * clampf(1 - f->age * 0.035f, 0.15f, 1) * (0.6f + 0.4f * f->cond) * clampf(G.ec.trade_idx, 0.7f, 1.3f) * rnd_range(0.9f, 1.1f);
        ship_name(f->name, hash32(G.seed + (uint32_t)G.day * 31u + (uint32_t)i));
    }
}

int sale_buy(int owner, int i) {
    if (i < 0 || i >= MAX_FORSALE || !G.sale[i].active) return 0;
    ForSale *f = &G.sale[i];
    double cost = f->price * 1000.0;
    if (G.co[owner].cash < cost) return 0;
    int si = add_ship(owner, f->hull, f->size, f->engine, f->port);
    if (si < 0) return 0;
    pay(owner, PL_OTHER, 0);
    G.co[owner].cash -= cost;
    Ship *s = &G.s[si];
    memcpy(s->name, f->name, sizeof s->name);
    s->age = f->age; s->cond = f->cond;
    s->value = ship_value_k(s);
    f->active = 0;
    if (owner == 0) log_add(0, "Bought %s (%s %s)", s->name, SZ_NAME[s->size], HT_CODE[s->hull]);
    else news_add(0, NW_RIVAL, "%s buys %s %s", G.co[owner].name, SZ_NAME[s->size], HT_NAME[s->hull]);
    return 1;
}

void cargo_day(void) {
    compute_offer();
    for (int o = 0; o < G.nports; o++)
        for (int d = 0; d < G.nports; d++)
            for (int c = 0; c < NUM_CG; c++) {
                float g = pair_gen(o, d, c);
                G.gen[o][d][c] = g;
                G.wait[o][d][c] = G.wait[o][d][c] * 0.97f + g * 0.35f;
            }
    contracts_day();
    if (G.day % 7 == 0) sale_refresh();
}
