/* AI operators.
 *
 * Six strategies, each a mix of physical operations and trading:
 *   HUB    hub dominator: owns berths at its home port, invests in cranes,
 *          warehouses and dredging there, trades its port's slot contract
 *   NICHE  niche specialist: one cargo type; routes every ship to the best
 *          lane for it and sells forward rate contracts when rates are rich
 *   COST   cost leader: a big fleet of cheap second-hand ships bought when
 *          vessel values are low; lays ships up when rates fall below cost
 *   SPEC   speculator: few assets; trades rates, fuel, futures and indexes
 *          on value and momentum, long and short
 *   VERT   vertically integrated: ships plus berths, hedges fuel with
 *          futures and its freight income with short rate contracts
 *   TRAMP  tramp operator: no fixed lanes; moves ships to the richest lane
 *          for their type every few days
 *
 * Skill (0..1) is how much of an operator's signal is fair value and how
 * much is noise, so skilled operators make better calls and, over time,
 * climb the league. Every month investors move money from the worst
 * performers to the best. An operator whose net worth falls below 15% of
 * its start blows up: its trades are closed, its ships and berths sold, and
 * a new entrant takes the seat. A weak operator can instead be acquired by
 * a strong one with the cash to pay for it. */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "game.h"
#include "internal.h"

const char *const STRAT_NAME[NUM_STRAT] = { "Hub", "Niche", "Cost", "Spec", "Vert", "Tramp" };
const char *const STRAT_DESC[NUM_STRAT] = {
    "Owns berths at a home hub; invests in the port",
    "One cargo type, best lanes, sells rich rates",
    "Big cheap fleet; lays up when rates are low",
    "Trades rates, fuel and indexes, long and short",
    "Ships + berths; hedges fuel and freight",
    "Chases the richest lane with every ship",
};

static int pick_rate(int com) {
    int cand[MAX_ASSETS], n = 0;
    for (int i = 0; i < G.nassets; i++) if (G.a[i].kind == K_RATE && !G.a[i].delisted && (com < 0 || G.a[i].com == com)) cand[n++] = i;
    return n ? cand[rnd_int(n)] : -1;
}

static void give_berths(int op, int port, int n) {
    for (int b = 0; b < G.nberths && n > 0; b++)
        if (G.berth[b].port == port && G.berth[b].owner < 0) { G.berth[b].owner = (int8_t)op; n--; }
}

void ai_init_op(int i, int strat, double cash) {
    Operator *o = &G.op[i];
    uint8_t gen = o->joined_gen;
    memset(o, 0, sizeof *o);
    o->joined_gen = gen;
    op_name(o->name, hash32(G.seed * 31u + (uint32_t)i * 977u + gen * 7919u));
    o->active = 1;
    o->strat = (uint8_t)strat;
    o->skill = clampf(rnd_range(0.15f, 0.9f), 0, 1);
    o->risk = rnd_range(0.4f, 1.3f);
    o->reliability = rnd_range(55, 90);
    o->home = (uint8_t)rnd_int(G.nports);
    for (int k = 0; k < 4 && !G.port[o->home].hub; k++) o->home = (uint8_t)rnd_int(G.nports);
    int r = pick_rate(-1);
    o->focus_com = r >= 0 ? G.a[r].com : 0;
    o->focus_lane = r >= 0 ? G.a[r].lane : 0;
    o->cash = cash > 0 ? cash : rnd_range(20e6f, 120e6f);
    o->born_day = (int16_t)G.day;
    int nv = 0, nb = 0;
    switch (strat) {
        case ST_HUB:   nv = 2 + rnd_int(2); nb = 2 + rnd_int(2); break;
        case ST_NICHE: nv = 3 + rnd_int(3); break;
        case ST_COST:  nv = 5 + rnd_int(4); break;
        case ST_SPEC:  nv = rnd_int(2); o->cash *= 1.5; break;
        case ST_VERT:  nv = 3 + rnd_int(3); nb = 1 + rnd_int(2); break;
        case ST_TRAMP: nv = 3 + rnd_int(3); break;
    }
    if (cash > 0) nv = nv / 2, nb = 0;   /* new entrants start smaller */
    for (int k = 0; k < nv; k++) {
        int ri = pick_rate(strat == ST_NICHE ? o->focus_com : -1);
        if (ri < 0) break;
        int size = strat == ST_COST ? rnd_int(2) : 1 + rnd_int(3);
        int vi = add_vessel(i, G.a[ri].com, size, G.a[ri].lane);
        if (vi >= 0 && strat == ST_COST) G.v[vi].age = (uint8_t)(10 + rnd_int(12));
    }
    if (nb) give_berths(i, o->home, nb);
    if (strat == ST_HUB && G.port[o->home].authority < 0 && rnd_int(2)) G.port[o->home].authority = (int8_t)i;
}

/* ---------- trading ---------- */
static void trade_toward(int op, int ai, float target_units) {
    Operator *o = &G.op[op];
    Asset *a = &G.a[ai];
    if (a->delisted || a->halted) return;
    float diff = target_units - o->pos[ai];
    float lot = (a->vol_base > 1 ? a->vol_base : 1000) / 30.0f;
    if (fabsf(diff) < lot * 0.2f) return;
    float q = fabsf(diff) < lot ? fabsf(diff) : lot;
    int side = diff > 0 ? 1 : -1;
    if (side > 0 && o->cash < q * a->price * 0.5) return;   /* stay solvent */
    float avg;
    /* skilled traders work limit orders inside the spread; others cross it */
    if (o->skill > 0.6f && rnd_int(2)) {
        float px = book_mid(ai) * (1 - side * 0.001f);
        book_ai_limit(ai, side, px, q, op);
    } else book_exec(ai, side, q, 0, op, &avg);
}

static float signal(const Operator *o, int ai) {
    const Asset *a = &G.a[ai];
    float value = logf(a->fair / a->price);
    float mom = asset_ret(ai, 5);
    float noise = rnd_gauss() * 0.04f;
    return o->skill * value * 4.0f + (1 - o->skill) * (noise + mom * 0.5f);
}

static void ai_trade(int op) {
    Operator *o = &G.op[op];
    double eq = equity_of(op);
    if (eq <= 0) return;
    double budget = eq * 0.08 * o->risk;
    int ai = -1;
    switch (o->strat) {
        case ST_SPEC: ai = rnd_int(G.nassets); break;
        case ST_HUB: ai = asset_of(K_SLOT, 0, 0, o->home); break;
        case ST_NICHE: ai = asset_of(K_RATE, o->focus_com, o->focus_lane, 0); break;
        case ST_VERT:
            /* hedge fuel: long the 3-month future against the fleet's burn */
            for (int i = 0; i < G.nassets; i++) if (G.a[i].kind == K_FUT && G.a[i].tenor == 3 && G.a[G.a[i].under].kind == K_FUEL) {
                double burn = 0;
                for (int v = 0; v < G.nvessels; v++) if (G.v[v].owner == op) burn += G.v[v].cap * COM_BASE[G.v[v].type] / 20.0 * 0.25 / 600.0 * 30;
                trade_toward(op, i, (float)(burn * 0.5));
                return;
            }
            break;
        default: ai = pick_rate(-1); break;
    }
    if (ai < 0 || G.a[ai].delisted) return;
    float s = signal(o, ai);
    float tgt = (float)(clampf(s * 3, -1, 1) * budget / G.a[ai].price);
    /* ship owners are naturally long freight: they lean short contracts */
    if ((o->strat == ST_NICHE || o->strat == ST_COST || o->strat == ST_VERT) && G.a[ai].kind == K_RATE && tgt > 0) tgt *= 0.3f;
    if (o->strat != ST_SPEC && tgt < 0 && G.a[ai].kind != K_RATE) tgt = 0;
    trade_toward(op, ai, tgt);
}

void ai_hour(void) {
    for (int i = 1; i < G.nops; i++) {
        Operator *o = &G.op[i];
        if (!o->active) continue;
        int chance = o->strat == ST_SPEC ? 6 : 20;
        if (rnd_int(chance) == 0) ai_trade(i);
    }
}

/* ---------- operations, daily ---------- */
static float lane_score(int com, int lane, float skill) {
    int ai = asset_of(K_RATE, com, lane, 0);
    if (ai < 0) return -1;
    const Asset *a = &G.a[ai];
    float r = skill * a->fair + (1 - skill) * a->price;
    return r / a->base * (1 + rnd_gauss() * 0.1f * (1 - skill));
}

static void route_best(int op, int vi) {
    const Operator *o = &G.op[op];
    Vessel *v = &G.v[vi];
    int best = v->lane; float bs = lane_score(v->type, v->lane, o->skill) * 1.2f;    /* moving costs a ballast leg */
    for (int l = 0; l < G.nlanes; l++) {
        float s = lane_score(v->type, l, o->skill);
        if (s > bs) { bs = s; best = l; }
    }
    if (best != v->lane) act_route(op, vi, best);
}

static void blow_up(int op, int acquirer);

void ai_day(void) {
    for (int i = 1; i < G.nops; i++) {
        Operator *o = &G.op[i];
        if (!o->active) continue;
        double eq = equity_of(i);
        if (eq > o->peak) o->peak = eq;
        if (o->peak > 0 && 1 - eq / o->peak > o->maxdd) o->maxdd = 1 - eq / o->peak;
        if (eq < o->start * 0.15) { blow_up(i, -1); continue; }
        /* ships: reroute, lay up, reactivate */
        if (rnd_int(4) == 0) {
            int moved = 0;   /* one ship a day: the fleet does not stampede */
            for (int v = 0; v < G.nvessels; v++) {
                Vessel *V = &G.v[v];
                if (V->owner != i || V->state == VS_BUILD) continue;
                int ai = asset_of(K_RATE, V->type, V->lane, 0);
                float rr = ai >= 0 ? G.a[ai].price / G.a[ai].base : 1;
                if (!moved && (o->strat == ST_TRAMP || o->strat == ST_NICHE || rnd_int(4) == 0)) { int l0 = V->lane; route_best(i, v); moved = V->lane != l0; }
                if (o->strat == ST_COST && rr < 0.55f && V->state != VS_LAID && !V->lay) act_layup(i, v);
                if (V->state == VS_LAID && rr > 0.75f) act_layup(i, v);
            }
        }
        /* growth: buy ships or berths when flush with cash */
        if (o->cash > o->start * 0.6 && rnd_int(20) == 0) {
            int ri = -1;
            float best = 0;
            for (int k = 0; k < G.nassets; k++) {
                const Asset *a = &G.a[k];
                if (a->kind != K_RATE) continue;
                if (o->strat == ST_NICHE && a->com != o->focus_com) continue;
                float s = (o->skill * a->fair + (1 - o->skill) * a->price) / a->base * a->util / 0.88f;
                if (s > best) { best = s; ri = k; }
            }
            int vx = -1; for (int k = 0; k < G.nassets; k++) if (G.a[k].kind == K_VSL) vx = k;
            int cheap = vx >= 0 && G.a[vx].price < G.a[vx].fair * 1.02f;
            if (ri >= 0 && best > 1.15f && (o->strat != ST_COST || cheap))
                act_buy_vessel(i, G.a[ri].com, o->strat == ST_COST ? rnd_int(2) : 1 + rnd_int(3), G.a[ri].lane, o->strat != ST_COST && rnd_int(2));
        }
        if ((o->strat == ST_HUB || o->strat == ST_VERT) && o->cash > o->start * 0.5 && rnd_int(30) == 0) {
            if (!act_buy_berth(i, o->home)) act_invest(i, rnd_int(PJ_VESSEL), o->home);
        }
        EV.msg[0] = 0;   /* AI actions do not message the player */
    }
}

/* ---------- bankruptcies, acquisitions, capital flows ---------- */
static void blow_up(int op, int acquirer) {
    Operator *o = &G.op[op];
    /* close its trades at market */
    for (int ai = 0; ai < G.nassets; ai++) {
        if (!o->pos[ai]) continue;
        float avg;
        float q = fabsf(o->pos[ai]);
        if (acquirer > 0) { G.op[acquirer].pos[ai] += o->pos[ai]; o->pos[ai] = 0; continue; }
        book_exec(ai, o->pos[ai] > 0 ? -1 : 1, q, 0, op, &avg);
        o->pos[ai] = 0;
    }
    book_clear_owner(op);
    /* ships and berths: to the acquirer, or sold off */
    for (int v = 0; v < G.nvessels; v++) {
        if (G.v[v].owner != op) continue;
        if (acquirer > 0) { G.v[v].owner = (int8_t)acquirer; continue; }
        int buyer = 1 + rnd_int(G.nops - 1);
        if (buyer != op && G.op[buyer].active && G.op[buyer].cash > G.v[v].value * 1000.0) {
            G.op[buyer].cash -= G.v[v].value * 700.0;   /* distressed sale */
            G.v[v].owner = (int8_t)buyer;
        } else {
            if (G.v[v].berth >= 0) { G.berth[G.v[v].berth].vessel = -1; G.v[v].berth = -1; }
            G.v[v].owner = -1;
        }
    }
    for (int b = 0; b < G.nberths; b++) if (G.berth[b].owner == op) { G.berth[b].owner = (int8_t)(acquirer > 0 ? acquirer : -1); G.berth[b].reserved = -1; }
    for (int p = 0; p < G.nports; p++) if (G.port[p].authority == op) G.port[p].authority = (int8_t)(acquirer > 0 ? acquirer : -1);
    for (int k = 0; k < MAX_PROJECTS; k++) if (G.pj[k].active && G.pj[k].owner == op) G.pj[k].owner = (int8_t)(acquirer > 0 ? acquirer : -1);
    if (acquirer > 0) {
        news_add(0, NW_OPER, 255, "%s acquires %s", G.op[acquirer].name, o->name);
        G.op[acquirer].cash += o->cash > 0 ? o->cash : 0;
    } else {
        news_add(-1, NW_OPER, 255, "%s goes bankrupt; fleet sold", o->name);
        game_sfx(SFX_BANKRUPT);
    }
    /* a new entrant takes the seat */
    o->joined_gen++;
    double med = 0; int n = 0;
    for (int i = 1; i < G.nops; i++) if (i != op && G.op[i].active) { med += G.op[i].start; n++; }
    ai_init_op(op, rnd_int(NUM_STRAT), n ? med / n * 0.5 : 30e6);
    o->start = o->eq_prev = o->peak = o->eq_month = equity_of(op);
    news_add(1, NW_OPER, 255, "New entrant %s (%s) joins the league", o->name, STRAT_NAME[o->strat]);
}

void ai_month(void) {
    int order[MAX_OPS];
    league_order(order);
    int n = 0;
    for (int i = 0; i < G.nops; i++) if (order[i] > 0) n++;
    /* last month's return */
    for (int i = 1; i < G.nops; i++) {
        Operator *o = &G.op[i];
        if (!o->active) continue;
        double eq = equity_of(i);
        o->ret30 = o->eq_month > 0 ? (float)(eq / o->eq_month - 1) : 0;
        o->eq_month = eq;
    }
    G.op[0].ret30 = G.op[0].eq_month > 0 ? (float)(equity_of(0) / G.op[0].eq_month - 1) : 0;
    G.op[0].eq_month = equity_of(0);
    /* investors: from the bottom quarter to the top quarter */
    int k = n / 4, seen = 0;
    double pool = 0;
    for (int i = G.nops - 1; i >= 0 && seen < k; i--) {
        int op = order[i]; if (op <= 0) continue;
        double take = equity_of(op) * 0.05;
        if (G.op[op].cash > take) { G.op[op].cash -= take; pool += take; }
        seen++;
    }
    seen = 0;
    for (int i = 0; i < G.nops && seen < k; i++) {
        int op = order[i]; if (op <= 0) continue;
        G.op[op].cash += pool / (k ? k : 1);
        G.op[op].start += pool / (k ? k : 1);   /* new money is not return */
        seen++;
    }
    /* acquisitions: a strong operator buys a weak one */
    if (n > 4 && rnd_int(3) == 0) {
        int weak = order[G.nops - 1] > 0 ? order[G.nops - 1] : order[G.nops - 2];
        int strong = order[0] > 0 ? order[0] : order[1];
        if (weak > 0 && strong > 0 && weak != strong) {
            double we = equity_of(weak);
            if (we < G.op[weak].start * 0.45 && G.op[strong].cash > we * 1.3 && we > 0) {
                G.op[strong].cash -= we;
                blow_up(weak, strong);
            }
        }
    }
}

/* ---------- league ---------- */
static double op_ret(int op) {
    const Operator *o = &G.op[op];
    return o->start > 0 ? equity_of(op) / o->start - 1 : 0;
}

void league_order(int *out) {
    int n = 0;
    double r[MAX_OPS];
    for (int i = 0; i < G.nops; i++) if (G.op[i].active) { out[n] = i; r[i] = op_ret(i); n++; }
    for (int i = 1; i < n; i++) {
        int v = out[i], j = i - 1;
        while (j >= 0 && r[out[j]] < r[v]) { out[j + 1] = out[j]; j--; }
        out[j + 1] = v;
    }
    for (int i = n; i < MAX_OPS; i++) out[i] = -1;
}

int league_rank(int op) {
    int order[MAX_OPS];
    league_order(order);
    for (int i = 0; i < G.nops; i++) if (order[i] == op) return i + 1;
    return G.nops;
}
