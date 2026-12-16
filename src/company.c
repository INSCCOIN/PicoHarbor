/* Companies: money and the P&L, crew wages and morale, the bank, and the
 * AI rival lines.
 *
 * Bank: you can borrow up to 60% of what your ships and berths are worth.
 * The rate is the base rate plus 2% plus up to 6% more as the loan grows
 * against that value; interest is charged daily. A company with negative
 * cash and negative net worth for 60 days is bankrupt (game over for you; a
 * rival is replaced by a new line).
 *
 * Crew: one wage policy per company (0..4). Higher wages cost more and lift
 * morale toward 40 + 15 x level; morale speeds port handling, lowers the
 * breakdown risk, and under 30 crews may refuse to sail for a few days.
 *
 * AI rivals: each has a specialty (its hull type), a home hub and a risk
 * appetite. Once a week it puts idle ships on its best route or plans a new
 * loop (sampling candidate loops with route_estimate), drops loops that lost
 * money, takes contracts that fit its loops, adjusts speed to fuel, and
 * buys or orders ships and berths when it has cash. */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "game.h"
#include "internal.h"

const char *const STRAT_NAME[NUM_STRAT] = { "Liner", "Bulk", "Tanker", "Reefer", "Tramp", "Low-cost" };
const char *const STRAT_DESC[NUM_STRAT] = { "container loops between hubs", "dry bulk from mines and farms", "oil and gas",
    "fruit and meat", "multi-purpose and project cargo", "slow, cheap container service" };
const char *const PL_NAME[NUM_PL] = { "Revenue", "Fuel", "Crew", "Port dues", "Upkeep", "Interest", "Other" };
static const float WAGE_X[5] = { 0.75f, 0.9f, 1.0f, 1.15f, 1.35f };
static const float CREW_BASE[NUM_SZ] = { 5500, 7000, 8500, 10000 };
static const uint8_t STRAT_HULL[NUM_STRAT] = { HT_CONT, HT_BULK, HT_TANK, HT_REEF, HT_MPP, HT_CONT };

int admin_god;

void pay(int co, int line, double usd) {
    if (co < 0 || co >= MAX_COS) return;
    if (admin_god && co == 0 && usd < 0) return;   /* admin: no running costs */
    G.co[co].cash += usd;
    G.co[co].pl_m[line % NUM_PL] += (float)usd;
}

double net_worth(int co) { return G.co[co].cash + fleet_value(co) - G.co[co].loan; }
double credit_limit(int co) { return 0.6 * fleet_value(co); }
float loan_rate(int co) {
    double fv = fleet_value(co);
    float lev = fv > 0 ? (float)(G.co[co].loan / fv) : 1;
    return G.ec.rate + 0.02f + 0.06f * clampf(lev, 0, 1);
}
int act_borrow(int co, double usd) {
    double room = credit_limit(co) - G.co[co].loan;
    if (usd <= 0 || room <= 0) return 0;
    if (usd > room) usd = room;
    G.co[co].loan += usd; G.co[co].cash += usd;
    if (co == 0) log_add(0, "Borrowed %.1fm", usd / 1e6);
    return 1;
}
int act_repay(int co, double usd) {
    Company *c = &G.co[co];
    if (usd > c->loan) usd = c->loan;
    if (usd > c->cash) usd = c->cash;
    if (usd <= 0) return 0;
    c->loan -= usd; c->cash -= usd;
    if (co == 0) log_add(0, "Repaid %.1fm", usd / 1e6);
    return 1;
}
int act_wage(int co, int level) {
    if (level < 0 || level > 4) return 0;
    G.co[co].wage = (uint8_t)level;
    return 1;
}
float crew_cost_day(const Ship *s, int co) { return CREW_BASE[s->size & 3] * WAGE_X[G.co[co].wage % 5]; }

int league_rank(int co) {
    double me = net_worth(co);
    int r = 1;
    for (int i = 0; i < G.ncos; i++) if (i != co && G.co[i].active && net_worth(i) > me) r++;
    return r;
}

/* ---------- AI ---------- */
static int co_ports_ok(int p) { return p >= 0 && p < G.nports; }

static int pick_hub(void) {
    for (int tries = 0; tries < 20; tries++) { int p = rnd_int(G.nports); if (G.port[p].hub) return p; }
    return rnd_int(G.nports);
}

/* sample loops for this hull and keep the best net per day */
static int plan_route(int i, int hull, int size, int engine, int speed, uint8_t *best, float *best_pd) {
    Company *c = &G.co[i];
    int bn = 0; *best_pd = 0;
    int mc = hull_main(hull);
    for (int t = 0; t < 40; t++) {
        uint8_t st[MAX_STOPS];
        int n = 2 + (rnd_int(3) == 0) + (c->strat == ST_HUB && rnd_int(2));
        st[0] = (uint8_t)(rnd_int(2) ? c->home : rnd_int(G.nports));
        int ok = 1;
        for (int k = 1; k < n; k++) {
            /* lean toward ports that ship or take the main cargo */
            int p = -1;
            for (int u = 0; u < 6; u++) { int q = rnd_int(G.nports); if (p < 0 || G.port[q].imp[mc] + G.port[q].exp[mc] > G.port[p].imp[mc] + G.port[p].exp[mc]) p = q; }
            st[k] = (uint8_t)p;
            for (int j = 0; j < k; j++) if (st[j] == st[k]) ok = 0;
        }
        if (!ok) continue;
        float days;
        double v = route_estimate(i, st, n, hull, size, engine, speed, &days);
        if (days <= 0) continue;
        float pd = (float)(v / days);
        if (pd > *best_pd) { *best_pd = pd; bn = n; memcpy(best, st, (size_t)n); }
    }
    return bn;
}

static int routes_of(int i) { int n = 0; for (int r = 0; r < MAX_ROUTES; r++) if (G.r[r].active && G.r[r].owner == i) n++; return n; }

static void ai_place(int i, int si) {
    Ship *s = &G.s[si];
    /* best existing route of ours for this ship */
    int br = -1; float bpd = 0;
    for (int r = 0; r < MAX_ROUTES; r++) {
        const Route *R = &G.r[r];
        if (!R->active || R->owner != i) continue;
        float days;
        double v = route_estimate(i, R->stop, R->nstops, s->hull, s->size, s->engine, s->speed, &days);
        float pd = days > 0 ? (float)(v / days) / (1 + 0.6f * route_ships(r)) : 0;
        if (pd > bpd) { bpd = pd; br = r; }
    }
    uint8_t st[MAX_STOPS]; float pd;
    int n = routes_of(i) < 6 ? plan_route(i, s->hull, s->size, s->engine, s->speed, st, &pd) : 0;
    if (n && pd > 0 && pd > bpd * 1.3f) { int r = route_new(i, st, n); if (r >= 0) br = r; }
    if (br >= 0) act_assign(i, si, br);
    else if (s->state == VS_IDLE) act_layup(i, si);   /* nothing pays: lay it up and look again later */
}

static char avoid_name[20];   /* the line being replaced: its successor needs another name */

void ai_init(int i, int strat) {
    Company *c = &G.co[i];
    memset(c, 0, sizeof *c);
    c->active = 1;
    c->strat = (uint8_t)(strat % NUM_STRAT);
    c->gen++;
    char nm[20];
    for (int tries = 0; tries < 10; tries++) {
        co_name(nm, hash32(G.seed * 977u + (uint32_t)i * 131u + (uint32_t)G.day * 7u + (uint32_t)tries));
        int dup = 0;
        for (int j = 0; j < G.ncos; j++) if (j != i && G.co[j].active && !strcmp(G.co[j].name, nm)) dup = 1;
        if (!strcmp(nm, avoid_name)) dup = 1;
        if (!dup) break;
    }
    memcpy(c->name, nm, sizeof c->name);
    c->home = (uint8_t)pick_hub();
    c->skill = rnd_range(0.3f, 1.0f);
    c->risk = rnd_range(0.2f, 1.0f);
    c->reliability = rnd_range(60, 85);
    c->morale = rnd_range(55, 75);
    c->wage = (uint8_t)(c->strat == ST_COST ? 1 : 1 + rnd_int(3));
    c->cash = rnd_range(30e6f, 90e6f);
    c->born_day = (int16_t)G.day;
    int hull = STRAT_HULL[c->strat];
    int nsh = 2 + rnd_int(3);
    for (int k = 0; k < nsh; k++) {
        int h = c->strat == ST_TRAMP && (k & 1) ? HT_HEAVY : hull;
        int si = add_ship(i, h, rnd_int(3) ? SZ_MID : SZ_FEEDER, c->strat == ST_COST ? EN_ECO : EN_STANDARD, c->home);
        if (si < 0) break;
        Ship *s = &G.s[si];
        s->age = (uint8_t)(2 + rnd_int(12)); s->cond = rnd_range(0.7f, 0.95f);
        s->auto_dock = 55;
        if (c->strat == ST_COST) s->speed = SP_SLOW;
        s->value = ship_value_k(s);
    }
    c->start = c->peak = c->eq_month = net_worth(i);
}

void ai_replace(int i) {
    Company *c = &G.co[i];
    char old[20]; memcpy(old, c->name, sizeof old);
    memcpy(avoid_name, old, sizeof avoid_name);
    for (int s = 0; s < G.nships; s++) if (G.s[s].owner == i) { ship_unload_all(s); if (G.s[s].berth >= 0) G.berth[G.s[s].berth].ship = -1; G.s[s].owner = -1; }
    for (int b = 0; b < G.nberths; b++) if (G.berth[b].owner == i) { G.berth[b].owner = -1; G.berth[b].price = 0; }
    for (int r = 0; r < MAX_ROUTES; r++) if (G.r[r].owner == i) G.r[r].active = 0;
    for (int k = 0; k < MAX_CONTRACTS; k++) if (G.ct[k].owner == i) G.ct[k].active = 0;
    uint8_t gen = c->gen;
    ai_init(i, rnd_int(NUM_STRAT));
    c->gen = (uint8_t)(gen + 1);
    avoid_name[0] = 0;
    news_add(-1, NW_RIVAL, "%s goes bust; %s enters", old, c->name);
}

void ai_day(int i) {
    Company *c = &G.co[i];
    if (!c->active || (G.day + i) % 7) return;
    /* speed by fuel */
    int sp = c->strat == ST_COST ? SP_SLOW : G.ec.fuel > 800 ? SP_SLOW : G.ec.fuel > 650 ? SP_ECO : SP_NORMAL;
    for (int s = 0; s < G.nships; s++) if (G.s[s].owner == i) G.s[s].speed = (uint8_t)sp;
    /* drop loops that lost money last month */
    for (int r = 0; r < MAX_ROUTES; r++) {
        Route *R = &G.r[r];
        if (R->active && R->owner == i && R->calls > 6 && R->rev_lm < R->cost_lm * 0.75f && rnd_int(2)) route_delete(i, r);
    }
    /* idle ships to work */
    for (int s = 0; s < G.nships; s++) {
        Ship *S = &G.s[s];
        if (S->owner != i || S->route >= 0) continue;
        if (S->state == VS_IDLE || (S->state == VS_LAID && (G.day + s) % 28 < 7)) ai_place(i, s);
        /* laid up for half a year: sell it */
        if (S->state == VS_LAID && S->lay > 180) act_sell_ship(i, s);
    }
    /* contracts that fit a loop and a hull */
    for (int k = 0; k < MAX_CONTRACTS; k++) {
        Contract *ct = &G.ct[k];
        if (!ct->active || ct->owner >= 0 || contract_open(i) >= 3) continue;
        for (int r = 0; r < MAX_ROUTES; r++) {
            const Route *R = &G.r[r];
            if (!R->active || R->owner != i) continue;
            int hf = 0, ht = 0;
            for (int j = 0; j < R->nstops; j++) { if (R->stop[j] == ct->from) hf = 1; if (R->stop[j] == ct->to) ht = 1; }
            if (!hf || !ht) continue;
            /* capacity the loop puts on that cargo per week, against what the contract asks */
            float wk = 0, days = 0;
            for (int s = 0; s < G.nships; s++) {
                const Ship *S = &G.s[s];
                if (S->owner != i || S->route != r) continue;
                float cap = ship_cap(S->hull, S->size, ct->cargo);
                if (cap <= 0) continue;
                route_estimate(i, R->stop, R->nstops, S->hull, S->size, S->engine, S->speed, &days);
                if (days > 0) wk += cap * 7 / days;
            }
            float need = ct->kind == CT_VOLUME ? ct->units : ct->units * 7 / (ct->end > 1 ? ct->end : 1);
            if (wk > 0 && need < wk * 0.4f && rnd_f() < c->skill) { contract_accept(i, k); break; }
        }
    }
    /* growth */
    int nsh = ship_count(i);
    int total = 0; for (int s = 0; s < G.nships; s++) if (G.s[s].owner >= 0) total++;
    double nw = net_worth(i);
    if (nsh < 14 && total < MAX_SHIPS - 24 && c->cash > 25e6 && nw > c->start * 0.8 && rnd_f() < 0.3f + 0.4f * c->risk) {
        int hull = STRAT_HULL[c->strat];
        int best = -1;
        for (int k = 0; k < MAX_FORSALE; k++) {
            const ForSale *f = &G.sale[k];
            if (!f->active || f->price * 1000 > c->cash * 0.7) continue;
            if (f->hull != hull && !(c->strat == ST_TRAMP && f->hull == HT_HEAVY)) continue;
            if (best < 0 || f->price < G.sale[best].price) best = k;
        }
        if (best >= 0) sale_buy(i, best);
        else {
            int size = c->cash > 80e6 && rnd_f() < c->risk ? SZ_LARGE : SZ_MID;
            act_order_ship(i, hull, size, c->strat == ST_COST || G.ec.fuel > 650 ? EN_ECO : EN_STANDARD, 0, c->home);
        }
    }
    /* a berth at its home port when rich */
    if (c->cash > 60e6 && rnd_f() < 0.15f * c->risk && berth_count(i) < 4) act_buy_berth(i, c->home);
    /* debt */
    if (c->loan > 0 && c->cash > 30e6) act_repay(i, c->cash - 25e6);
    if (c->cash < 2e6) act_borrow(i, 8e6);
}

/* ---------- daily and monthly ---------- */
void companies_day(void) {
    for (int i = 0; i < G.ncos; i++) {
        Company *c = &G.co[i];
        if (!c->active) continue;
        if (c->loan > 0) pay(i, PL_INTEREST, -c->loan * loan_rate(i) / DAYS_PER_YEAR);
        /* morale drifts toward what the wages buy */
        float target = 40 + 15.0f * c->wage - (c->reliability < 50 ? 5 : 0);
        c->morale = clampf(c->morale + (target - c->morale) * 0.03f, 0, 100);
        c->reliability = clampf(c->reliability + (75 - c->reliability) * 0.002f, 0, 100);
        if (c->morale < 30 && rnd_f() < 0.02f) {
            for (int s = 0; s < G.nships; s++) if (G.s[s].owner == i && G.s[s].state == VS_BERTH) {
                G.s[s].eta += 72;
                if (i == 0) raise_pause("Crew of %s refuse to sail: low morale", G.s[s].name);
                break;
            }
        }
        /* cash trouble: emergency credit, then the clock to bankruptcy */
        if (c->cash < 0) act_borrow(i, -c->cash + 1e6);
        double nw = net_worth(i);
        if (c->cash < 0 && nw < 0) c->neg_days++; else c->neg_days = 0;
        if (c->neg_days == 30 && i == 0) raise_pause("Bank warning: 30 days to bankruptcy");
        if (c->neg_days >= 60) {
            if (i == 0) { G.game_over = 1; game_sfx(SFX_BANKRUPT); raise_pause("Bankrupt: the bank takes the fleet"); }
            else ai_replace(i);
            continue;
        }
        if (nw > c->peak) c->peak = nw;
        if (c->peak > 0) { float dd = (float)(1 - nw / c->peak); if (dd > c->maxdd) c->maxdd = dd; }
        if (i) ai_day(i);
    }
}

void companies_month(void) {
    for (int i = 0; i < G.ncos; i++) {
        Company *c = &G.co[i];
        memcpy(c->pl_lm, c->pl_m, sizeof c->pl_lm);
        memset(c->pl_m, 0, sizeof c->pl_m);
        double nw = net_worth(i);
        c->ret30 = c->eq_month != 0 ? (float)(nw / fabs(c->eq_month) - 1) : 0;
        c->eq_month = nw;
    }
    for (int r = 0; r < MAX_ROUTES; r++) {
        Route *R = &G.r[r];
        R->rev_lm = R->rev_m; R->cost_lm = R->cost_m; R->rev_m = R->cost_m = 0;
    }
    for (int b = 0; b < G.nberths; b++) G.berth[b].calls = G.berth[b].earned = 0;
    (void)co_ports_ok;
}

/* admin: a rival leaves the game, its ships, berths and routes freed */
void ai_remove(int i) {
    for (int s = 0; s < G.nships; s++) if (G.s[s].owner == i) { ship_unload_all(s); if (G.s[s].berth >= 0) G.berth[G.s[s].berth].ship = -1; G.s[s].owner = -1; }
    for (int b = 0; b < G.nberths; b++) if (G.berth[b].owner == i) { G.berth[b].owner = -1; G.berth[b].price = 0; }
    for (int r = 0; r < MAX_ROUTES; r++) if (G.r[r].owner == i) G.r[r].active = 0;
    for (int k = 0; k < MAX_CONTRACTS; k++) if (G.ct[k].owner == i) G.ct[k].active = 0;
    news_add(-1, NW_RIVAL, "%s leaves the trade", G.co[i].name);
    G.co[i].active = 0;
}
