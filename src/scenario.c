/* Scenarios and challenges (same structure as PicoMarket's).
 *
 * A scenario is one of five fixed starts: a world from a fixed seed, bent
 * into shape (a fuel shock, jammed ports, a bulk slump...) with one goal.
 * A challenge is generated from a six-digit code: the code picks the world,
 * the starting conditions, a goal, a time limit and sometimes a rule, so
 * the same code gives everyone the same challenge. Custom scenarios
 * (custom.c) use the same ScnDef.
 *
 * The goal lives in G.scn and is saved with the game. It is checked at
 * every close; once won or lost the UI stops the clock and shows it.
 * Results go to PicoHarbor/records.txt unless admin commands were used. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "game.h"
#include "internal.h"
#include "platform.h"
#include "settings.h"

Records REC;
char SCN_NEXT_FILE[CUSTOM_NAME + 6];
#define REC_FILE "records.txt"

const char *const GOAL_NAME[NUM_GOAL] = { "Reach net worth", "Finish above", "Beat the index", "Short profits",
                                          "League place", "Grow your assets", "Berth calls" };

const char *const SCEN_NAME[NUM_SCEN] = { "Fuel shock", "Congestion crisis", "Small harbor growth",
                                          "Beat the operators", "Bulk winter" };
const char *const SCEN_DESC[NUM_SCEN][4] = {
    { "Producers slash output and the Strait of Hormuz",
      "is tense. Bunker fuel is about to spike and you",
      "run three ships. Goal: finish six months with",
      "110% of your starting net worth." },
    { "Strikes and storms have jammed the big hubs and",
      "you own three berths at a busy port. Queues pay",
      "berth owners. Goal: reach 130% of your starting",
      "net worth within nine months." },
    { "A sleepy harbor, two berths and $10M. Grow it:",
      "buy berths, ships, cranes and warehouses. Goal:",
      "physical assets worth 250% of your start within",
      "two years." },
    { "24 AI operators share the lanes and the book.",
      "Goal: after one year, have a better return than",
      "all but two of them (top 3 of the league).", "" },
    { "Construction is slumping and too many bulk ships",
      "were ordered. Dry bulk rates are heading down.",
      "Goal: make short-sale profits worth 15% of your",
      "starting net worth within a year." },
};

/* ---------- records ---------- */
void records_load(void) {
    memset(&REC, 0, sizeof REC);
    for (int i = 0; i < NUM_SCEN; i++) REC.best[i] = -1e9f;
    void *f = plat_fs_ready() ? plat_fopen(REC_FILE, 0) : NULL;
    if (!f) return;
    char buf[640];
    int n = plat_fread(f, buf, sizeof buf - 1);
    plat_fclose(f);
    if (n <= 0) return;
    buf[n] = 0;
    for (char *line = strtok(buf, "\n"); line; line = strtok(NULL, "\n")) {
        int k; float v; unsigned a, b;
        if (sscanf(line, "scenario%d=%u,%u,%f", &k, &a, &b, &v) == 4 && k >= 1 && k <= NUM_SCEN) {
            REC.stried[k - 1] = (uint16_t)a; REC.sdone[k - 1] = (uint16_t)b; REC.best[k - 1] = b ? v : -1e9f;
        } else if (sscanf(line, "challenges=%u,%u", &a, &b) == 2) { REC.cplayed = (uint16_t)a; REC.cwon = (uint16_t)b; }
    }
}

static void records_save(void) {
    if (!plat_fs_ready()) return;
    char buf[640]; int n = 0;
    n += snprintf(buf + n, sizeof buf - n, "# PicoHarbor records: scenarioN=tried,won,best return %%\n");
    for (int i = 0; i < NUM_SCEN; i++)
        n += snprintf(buf + n, sizeof buf - n, "scenario%d=%u,%u,%.2f\n", i + 1, REC.stried[i], REC.sdone[i], REC.sdone[i] ? REC.best[i] : 0.0f);
    n += snprintf(buf + n, sizeof buf - n, "challenges=%u,%u\n", REC.cplayed, REC.cwon);
    void *f = plat_fopen(REC_FILE, 1);
    if (!f) return;
    plat_fwrite(f, buf, n);
    plat_fclose(f);
}

static void record_start(void) {
    if (G.scn.kind == SK_SCEN) REC.stried[G.scn.id]++;
    else if (G.scn.kind == SK_CHAL) REC.cplayed++;
    else if (G.scn.kind == SK_CUSTOM) { char f[48]; snprintf(f, sizeof f, "%s", G.scn.name); custom_record(f, -1, 0); return; }
    records_save();
}

void records_result(void) {
    if (G.scn.admin) return;
    float ret = (float)((equity_of(0) / G.scn.start_eq - 1) * 100);
    int won = G.scn.state == SS_WON;
    if (G.scn.kind == SK_SCEN) {
        if (won) { REC.sdone[G.scn.id]++; if (ret > REC.best[G.scn.id]) REC.best[G.scn.id] = ret; }
    } else if (G.scn.kind == SK_CHAL) { if (won) REC.cwon++; }
    else if (G.scn.kind == SK_CUSTOM) { custom_record(G.scn.name, won, ret); return; }
    records_save();
}

void scn_admin(void) {
    if (G.scn.kind && !G.scn.admin) { G.scn.admin = 1; log_add(-1, "Admin command used: this run is unranked"); }
}

/* ---------- definitions ---------- */
void scn_def_fixed(int id, ScnDef *d) {
    memset(d, 0, sizeof *d);
    d->cash = 50e6f; d->nports = 14; d->nops = 20; d->months = 12;
    switch (id) {
        case 0: d->seed = 41017; d->fuel = 2; d->fleet = 3; d->goal = GL_END; d->target = 110; d->months = 6; break;
        case 1: d->seed = 77231; d->congest = 3; d->harbor = 3; d->goal = GL_REACH; d->target = 130; d->months = 9; d->nports = 16; break;
        case 2: d->seed = 9001; d->cash = 10e6f; d->harbor = 2; d->goal = GL_PHYS; d->target = 250; d->months = 24; d->nports = 12; break;
        case 3: d->seed = 52525; d->nops = 24; d->goal = GL_RANK; d->target = 3; break;
        case 4: d->seed = 31337; d->cycle = 2; d->goal = GL_SHORT; d->target = 15; d->nops = 18; break;
    }
}

void scn_def_code(uint32_t code, ScnDef *d) {
    memset(d, 0, sizeof *d);
    uint32_t h = hash32(code * 2654435761u + 12345);
    uint32_t h2 = hash32(h ^ 0xA5A5A5A5u);
    d->seed = h;
    static const float CASH[5] = { 5e6f, 10e6f, 25e6f, 50e6f, 100e6f };
    d->cash = CASH[h2 % 5];
    d->nports = (uint8_t)(8 + (h >> 3) % 17);
    d->nops = (uint8_t)(12 + (h >> 8) % 29);
    d->fuel = (uint8_t)((h2 >> 3) % 5 == 0 ? 1 + (h2 >> 6) % 2 : 0);
    d->congest = (uint8_t)((h2 >> 8) % 4);
    d->cycle = (uint8_t)((h2 >> 10) % 4);
    d->hype = (uint8_t)((h2 >> 12) % 6 < 2 ? (h2 >> 12) % 6 + 1 : 0);
    d->disrupt = (uint8_t)((h2 >> 15) % 6 == 0 ? 1 + (h2 >> 18) % 4 : 0);
    d->harbor = (uint8_t)((h2 >> 20) % 3 == 0 ? 1 + (h2 >> 22) % 3 : 0);
    d->fleet = (uint8_t)((h2 >> 24) % 3 == 0 ? 1 + (h2 >> 26) % 3 : 0);
    static const uint8_t MON[3] = { 3, 6, 12 };
    d->months = MON[(h >> 13) % 3];
    d->goal = (uint8_t)((h >> 15) % 6);
    switch (d->goal) {
        case GL_REACH: d->target = (int16_t)(110 + 10 * ((h >> 18) % 5) * d->months / 6); break;
        case GL_END:   d->target = (int16_t)(100 + 5 * ((h >> 18) % 5)); break;
        case GL_INDEX: d->target = (int16_t)(2 + (h >> 18) % 9); break;
        case GL_SHORT: d->target = (int16_t)(3 + (h >> 18) % 8); break;
        case GL_RANK:  d->target = (int16_t)(1 + (h >> 18) % 5); break;
        case GL_PHYS:  d->target = (int16_t)(120 + 20 * ((h >> 18) % 5)); break;
    }
    if ((h >> 22) % 3 == 0) {
        static const uint8_t R[5] = { R_NOSHORT, R_NOOPT, R_NOFUT, R_NOHYPE, R_FLOOR };
        d->restrict_ = R[(h >> 24) % 5];
        if (d->goal == GL_SHORT && d->restrict_ == R_NOSHORT) d->restrict_ = R_NOOPT;
        if (d->restrict_ == R_FLOOR) d->floor_pct = (uint8_t)(70 + 5 * ((h >> 27) % 4));
    }
}

uint32_t scn_random_code(void) {
    static uint32_t salt;
    salt += 0x9E3779B9u;
    return hash32(plat_ms() ^ salt) % 1000000;
}

/* bend a fresh world into the scenario's starting conditions */
static void settle_prices(void) {
    for (int k = 0; k < 2; k++)
        for (int i = 0; i < G.nassets; i++) G.a[i].fair = asset_fair(i);
    for (int i = 0; i < G.nassets; i++) {
        Asset *a = &G.a[i];
        a->price = a->prev_close = a->open = a->hi = a->lo = a->fair;
        book_mm(i);
    }
}

void scn_build(const ScnDef *d, int kind, int id) {
    NewGameOpts o = { d->seed, d->cash, d->nports ? d->nports : 14, d->nops ? d->nops : 20, d->harbor, d->fleet };
    world_new(&o);
    Econ *e = &G.ec;
    if (d->fuel) {
        e->fuel_inv = d->fuel == 2 ? -0.9f : -0.5f;
        e->fuel *= d->fuel == 2 ? 1.15f : 1.25f;
        if (d->fuel == 2) {   /* the shock is on the calendar, a week away */
            for (int i = 0; i < MAX_EVENTS; i++) if (G.ev[i].done || !G.ev[i].dur) {
                Event *ev = &G.ev[i]; memset(ev, 0, sizeof *ev);
                ev->kind = EV_OPEC; ev->start = 7; ev->dur = 60; ev->sev = 3; ev->dir = 1; ev->known = 1; ev->prob = 100;
                break;
            }
            for (int i = 0; i < MAX_EVENTS; i++) if (G.ev[i].done || !G.ev[i].dur) {
                Event *ev = &G.ev[i]; memset(ev, 0, sizeof *ev);
                ev->kind = EV_CANAL; ev->target = CK_HORMUZ; ev->start = 20; ev->dur = 25; ev->sev = 2; ev->known = 0; ev->prob = 100;
                break;
            }
        }
    }
    if (d->congest) {
        for (int p = 0; p < G.nports; p++) {
            G.port[p].congestion += d->congest * (G.port[p].hub ? 0.35f : 0.15f);
            G.port[p].queue += d->congest * (G.port[p].hub ? 2.0f : 0.5f);
            if (G.port[p].hub && d->congest >= 2 && rnd_int(2)) G.port[p].strike_days = (int16_t)(10 + rnd_int(20));
        }
    }
    static const float CYC[4] = { 1.3f, 2.3f, 4.2f, 5.4f };
    if (d->cycle || kind != SK_NONE) e->cycle = CYC[d->cycle & 3] - 0.6f;
    if (kind == SK_SCEN && id == 4) {   /* bulk winter: construction slumps, too many bulkers */
        e->sec_trend[SC_BUILD] = -0.3f;
        e->sec_trend[SC_INDUSTRY] = -0.1f;
        for (int i = 0; i < G.nassets; i++) if (G.a[i].kind == K_RATE && G.a[i].com == CM_DRYB)
            for (int k = 0; k < 3; k++) add_vessel(1 + rnd_int(G.nops - 1), CM_DRYB, 2, G.a[i].lane);
    }
    if (d->hype) for (int h = 0; h < 3; h++) e->hype[h] = d->hype == 1 ? 1.8f : 0.45f;
    if (d->disrupt) {
        int ck = clampi(d->disrupt, 1, NUM_CK - 1);
        e->choke[ck] = 1;
        for (int i = 0; i < MAX_EVENTS; i++) if (G.ev[i].done || !G.ev[i].dur) {
            Event *ev = &G.ev[i]; memset(ev, 0, sizeof *ev);
            ev->kind = EV_CANAL; ev->target = (uint8_t)ck; ev->start = 0; ev->dur = 45; ev->sev = 3; ev->active = 1; ev->prob = 100;
            break;
        }
        for (int l = 0; l < G.nlanes; l++) if (G.lane[l].choke == ck) G.lane[l].detour = 0.45f;
    }
    econ_day();
    G.day = 0;
    settle_prices();
    for (int i = 0; i < G.nops; i++) G.op[i].start = G.op[i].eq_prev = G.op[i].peak = G.op[i].eq_month = equity_of(i);
    G.start_cash = G.op[0].start; G.peak_eq = G.start_cash;
    memset(&G.scn, 0, sizeof G.scn);
    G.scn.kind = (uint8_t)kind; G.scn.id = (uint8_t)id; G.scn.def = *d;
    if (kind == SK_CUSTOM) snprintf(G.scn.name, sizeof G.scn.name, "%s", SCN_NEXT_FILE);
    G.scn.state = SS_RUNNING;
    G.scn.start_day = 0;
    G.scn.end_day = (int16_t)(d->months * 30);
    G.scn.start_eq = equity_of(0);
    G.scn.start_idx = G.a[G.idx_asset].price;
    char t[48]; scn_title(t, sizeof t);
    news_add(0, NW_EVENT, 255, "%s begins", t);
    record_start();
}

void scn_start(int id) {
    ScnDef d; scn_def_fixed(id, &d);
    scn_build(&d, SK_SCEN, id);
}

void scn_challenge(uint32_t code) {
    ScnDef d; scn_def_code(code, &d);
    scn_build(&d, SK_CHAL, 0);
    G.scn.code = code;
}

/* ---------- checking ---------- */
const char *scn_forbids(int r) {
    if (!G.scn.kind || G.scn.state != SS_RUNNING || !(G.scn.def.restrict_ & r)) return NULL;
    switch (r) {
        case R_NOSHORT: return "The goal's rules forbid short selling";
        case R_NOOPT:   return "The goal's rules forbid options";
        case R_NOFUT:   return "The goal's rules forbid futures";
        case R_NOHYPE:  return "The goal's rules forbid hype cargoes";
        case R_PHYS:    return "The goal's rules allow physical assets only";
    }
    return NULL;
}

static double phys_value(void) { return fleet_value(0); }

static void finish(int state, int why) {
    G.scn.state = (uint8_t)state; G.scn.why = (uint8_t)why; G.scn.seen = 0;
    records_result();
    raise_pause(state == SS_WON ? "GOAL COMPLETE! Press F6" : "Goal failed. Press F6");
    game_sfx(state == SS_WON ? SFX_YEAR : SFX_BANKRUPT);
}

void scn_day(void) {
    Scn *s = &G.scn;
    if (!s->kind || s->state != SS_RUNNING) return;
    const ScnDef *d = &s->def;
    double eq = equity_of(0), r = eq / s->start_eq;
    float thru = port_thru_owner(0);
    if (thru > s->best_thru) s->best_thru = thru;
    if ((d->restrict_ & R_FLOOR) && r * 100 < d->floor_pct) { finish(SS_LOST, 2); return; }
    if (eq <= 0) { finish(SS_LOST, 2); return; }
    int end = G.day >= s->end_day;
    switch (d->goal) {
        case GL_REACH: if (r * 100 >= d->target) { finish(SS_WON, 0); return; } break;
        case GL_SHORT: if (s->short_pnl >= s->start_eq * d->target / 100.0) { finish(SS_WON, 0); return; } break;
        case GL_PHYS:  if (phys_value() >= s->start_eq * d->target / 100.0) { finish(SS_WON, 0); return; } break;
        case GL_THRU:  if (thru >= d->target) { finish(SS_WON, 0); return; } break;
        default: break;
    }
    if (!end) return;
    int won = 0;
    switch (d->goal) {
        case GL_END: won = r * 100 >= d->target; break;
        case GL_INDEX: won = (r - 1 - (G.a[G.idx_asset].price / s->start_idx - 1)) * 100 >= d->target; break;
        case GL_RANK: won = league_rank(0) <= d->target; break;
        default: won = 0;
    }
    finish(won ? SS_WON : SS_LOST, 1);
}

/* ---------- text ---------- */
void scn_title(char *b, int len) {
    switch (G.scn.kind) {
        case SK_SCEN: snprintf(b, len, "Scenario: %s", SCEN_NAME[G.scn.id]); break;
        case SK_CHAL: snprintf(b, len, "Challenge %06u", (unsigned)G.scn.code); break;
        case SK_CUSTOM: { const char *dot = strrchr(G.scn.name, '.'); snprintf(b, len, "%.*s", dot ? (int)(dot - G.scn.name) : (int)strlen(G.scn.name), G.scn.name); break; }
        default: snprintf(b, len, "Free play"); break;
    }
}

void scn_goal_text(char *b, int len) {
    const ScnDef *d = &G.scn.def;
    switch (d->goal) {
        case GL_REACH: snprintf(b, len, "Reach %d%% of your starting net worth", d->target); break;
        case GL_END:   snprintf(b, len, "Finish with at least %d%% of your start", d->target); break;
        case GL_INDEX: snprintf(b, len, "Beat the HTVI index by %d points", d->target); break;
        case GL_SHORT: snprintf(b, len, "Short-sale profits of %d%% of your start", d->target); break;
        case GL_RANK:  snprintf(b, len, "Finish in the top %d of the league", d->target); break;
        case GL_PHYS:  snprintf(b, len, "Physical assets worth %d%% of your start", d->target); break;
        case GL_THRU:  snprintf(b, len, "%d calls a month at your berths", d->target); break;
    }
}

int scn_progress(char *b, int len) {
    const Scn *s = &G.scn;
    const ScnDef *d = &s->def;
    double r = equity_of(0) / s->start_eq;
    float frac = s->end_day > 0 ? (float)G.day / s->end_day : 0;
    switch (d->goal) {
        case GL_REACH: case GL_END:
            snprintf(b, len, "Net worth %.1f%% of start (goal %d%%)", r * 100, d->target);
            return r * 100 >= d->target ? 1 : r * 100 >= 100 + (d->target - 100) * frac ? 0 : -1;
        case GL_INDEX: {
            double diff = (r - 1 - (G.a[G.idx_asset].price / s->start_idx - 1)) * 100;
            snprintf(b, len, "Ahead of HTVI by %+.1f pts (goal %d)", diff, d->target);
            return diff >= d->target ? 1 : diff >= 0 ? 0 : -1;
        }
        case GL_SHORT: {
            double p = s->short_pnl / s->start_eq * 100;
            snprintf(b, len, "Short profits %.1f%% of start (goal %d%%)", p, d->target);
            return p >= d->target ? 1 : p >= d->target * frac ? 0 : -1;
        }
        case GL_RANK: {
            int rk = league_rank(0);
            snprintf(b, len, "League place %d of %d (goal top %d)", rk, G.nops, d->target);
            return rk <= d->target ? 1 : rk <= d->target * 2 ? 0 : -1;
        }
        case GL_PHYS: {
            double p = phys_value() / s->start_eq * 100;
            snprintf(b, len, "Physical assets %.0f%% of start (goal %d%%)", p, d->target);
            return p >= d->target ? 1 : p >= d->target * frac ? 0 : -1;
        }
        case GL_THRU: {
            float t = port_thru_owner(0);
            snprintf(b, len, "%.0f calls this month (goal %d)", t, d->target);
            return t >= d->target ? 1 : 0;
        }
    }
    b[0] = 0;
    return 0;
}

void scn_restr_text(char *b, int len) {
    const ScnDef *d = &G.scn.def;
    b[0] = 0;
    int n = 0;
    if (d->restrict_ & R_NOSHORT) n += snprintf(b + n, len - n, "no shorting ");
    if (d->restrict_ & R_NOOPT)   n += snprintf(b + n, len - n, "no options ");
    if (d->restrict_ & R_NOFUT)   n += snprintf(b + n, len - n, "no futures ");
    if (d->restrict_ & R_NOHYPE)  n += snprintf(b + n, len - n, "no hype cargo ");
    if (d->restrict_ & R_PHYS)    n += snprintf(b + n, len - n, "physical only ");
    if (d->restrict_ & R_FLOOR)   n += snprintf(b + n, len - n, "floor %d%% ", d->floor_pct);
    if (!n) snprintf(b, len, "none");
}
