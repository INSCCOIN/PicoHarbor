/* World generation.
 *
 * Everything here is drawn from G.rng after it is seeded, so the same seed
 * and the same sizes always build the same world:
 *   1. ports: the three core hubs (Asia, Europe, North America), then more
 *      regions and their hubs, then feeder ports;
 *   2. lanes: every catalogue route whose two regions are present;
 *   3. instruments: lane rates for the cargoes each lane carries, a berth
 *      slot contract per port, fuel and its futures, indexes, rate futures
 *      and the second-hand vessel index;
 *   4. operators (see ai.c) with their fleets and berths;
 *   5. cargo demand per rate instrument, set so the fleet starts ~88% used. */
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <ctype.h>
#include "game.h"
#include "internal.h"

Game G;
SimEvents EV;

const char *const REG_CODE[NUM_REG] = { "US", "EU", "AS", "ME", "SA", "AF", "IN", "OC" };
const char *const REG_NAME[NUM_REG] = { "N America", "Europe", "E Asia", "Mid East", "S America", "Africa", "S Asia", "Oceania" };
const char *const CK_NAME[NUM_CK] = { "-", "Suez", "Panama", "Hormuz", "Malacca" };
const char *const COM_CODE[NUM_COM] = { "CNTN", "DRYB", "LIQB", "REEF", "PROJ", "LNG", "EVB", "AMMO" };
const char *const COM_NAME[NUM_COM] = { "Containers", "Dry bulk", "Liquid bulk", "Reefer", "Project cargo",
                                        "LNG", "EV batteries", "Green ammonia" };
const char *const COM_UNIT[NUM_COM] = { "TEU", "t", "t", "FEU", "frt", "m3", "unit", "t" };
const char *const SEC_NAME[NUM_SEC] = { "Consumer", "Industry", "Energy", "Agri/food", "Construction", "Green tech" };
const char *const KIND_NAME[NUM_KIND] = { "Lane rate", "Berth slot", "Fuel", "Index", "Future", "Vessel idx" };
const char *const DR_NAME[NUM_DR] = { "demand", "fleet capacity", "fuel", "congestion", "disruption", "order flow",
                                      "season", "trade policy" };

/* $ per unit at a 20-day haul, and the sector that drives each cargo */
const float COM_BASE[NUM_COM] = { 1800, 24, 32, 3200, 140, 95, 260, 70 };
const uint8_t COM_SECTOR[NUM_COM] = { SC_CONSUMER, SC_BUILD, SC_ENERGY, SC_AGRI, SC_INDUSTRY, SC_ENERGY, SC_GREEN, SC_GREEN };
/* capacity by vessel size (feeder, mid, large, mega) */
static const uint32_t CAP[NUM_COM][4] = {
    { 2000, 6000, 12000, 20000 }, { 40000, 80000, 150000, 210000 }, { 50000, 110000, 160000, 300000 },
    { 600, 1200, 2000, 3000 },    { 8000, 15000, 24000, 32000 },    { 80000, 140000, 170000, 200000 },
    { 2000, 4000, 6500, 8000 },   { 20000, 40000, 60000, 80000 },
};

/* ---------- catalogues ---------- */
typedef struct { const char *name, *code; uint8_t reg, hub; } PortDef;
static const PortDef PORTS[] = {
    { "Los Angeles", "LAX", RG_NA, 1 }, { "Savannah", "SAV", RG_NA, 0 }, { "New York", "NYC", RG_NA, 0 },
    { "Houston", "HOU", RG_NA, 0 },     { "Vancouver", "VAN", RG_NA, 0 },
    { "Rotterdam", "RTM", RG_EU, 1 },   { "Hamburg", "HAM", RG_EU, 0 },   { "Antwerp", "ANR", RG_EU, 0 },
    { "Piraeus", "PIR", RG_EU, 0 },     { "Felixstowe", "FXT", RG_EU, 0 }, { "Algeciras", "ALG", RG_EU, 0 },
    { "Shanghai", "SHA", RG_EA, 1 },    { "Singapore", "SIN", RG_EA, 0 }, { "Busan", "PUS", RG_EA, 0 },
    { "Ningbo", "NGB", RG_EA, 0 },      { "Shenzhen", "SZX", RG_EA, 0 },  { "Tokyo", "TYO", RG_EA, 0 },
    { "Jebel Ali", "JEA", RG_ME, 1 },   { "Ras Tanura", "RTA", RG_ME, 0 }, { "Jeddah", "JED", RG_ME, 0 },
    { "Salalah", "SLL", RG_ME, 0 },
    { "Santos", "SSZ", RG_SA, 1 },      { "Callao", "CLL", RG_SA, 0 },    { "Cartagena", "CTG", RG_SA, 0 },
    { "Buenos Aires", "BUE", RG_SA, 0 },
    { "Durban", "DUR", RG_AF, 1 },      { "Tanger Med", "TNG", RG_AF, 0 }, { "Lagos", "LOS", RG_AF, 0 },
    { "Mombasa", "MBA", RG_AF, 0 },
    { "Mumbai", "NSA", RG_IN, 1 },      { "Colombo", "CMB", RG_IN, 0 },   { "Chennai", "MAA", RG_IN, 0 },
    { "Chittagong", "CGP", RG_IN, 0 },
    { "Sydney", "SYD", RG_OC, 1 },      { "Melbourne", "MEL", RG_OC, 0 }, { "Port Hedland", "PHE", RG_OC, 0 },
    { "Auckland", "AKL", RG_OC, 0 },
};
#define NPORTDEF (int)(sizeof PORTS / sizeof PORTS[0])

/* routes: regions, chokepoint, days one way, demand weight, cargo weights */
typedef struct { uint8_t ra, rb, ck; uint8_t days; float dem; uint8_t com[NUM_COM]; } LaneDef;
static const LaneDef LANES[] = {
    /*                          CNTN DRYB LIQB REEF PROJ LNG EVB AMMO */
    { RG_EA, RG_EU, CK_SUEZ,    30, 1.00f, { 9, 1, 0, 2, 3, 0, 6, 0 } },
    { RG_EA, RG_NA, CK_NONE,    16, 0.95f, { 9, 1, 0, 2, 2, 0, 6, 0 } },
    { RG_NA, RG_EU, CK_NONE,    10, 0.65f, { 7, 2, 3, 1, 3, 6, 0, 0 } },
    { RG_ME, RG_EA, CK_MALACCA, 15, 0.85f, { 3, 0, 9, 0, 2, 7, 0, 3 } },
    { RG_ME, RG_EU, CK_HORMUZ,  18, 0.60f, { 2, 0, 9, 0, 1, 4, 0, 5 } },
    { RG_EA, RG_OC, CK_NONE,    12, 0.55f, { 4, 9, 1, 3, 1, 5, 2, 4 } },
    { RG_SA, RG_EA, CK_NONE,    35, 0.60f, { 3, 9, 1, 5, 0, 0, 0, 0 } },
    { RG_SA, RG_NA, CK_PANAMA,  12, 0.50f, { 5, 3, 2, 6, 1, 0, 0, 0 } },
    { RG_AF, RG_EU, CK_NONE,    14, 0.40f, { 4, 5, 3, 6, 1, 0, 0, 0 } },
    { RG_IN, RG_EU, CK_SUEZ,    20, 0.50f, { 7, 1, 2, 1, 2, 0, 2, 0 } },
    { RG_IN, RG_EA, CK_MALACCA, 10, 0.60f, { 6, 3, 2, 1, 3, 0, 3, 0 } },
    { RG_EA, RG_AF, CK_MALACCA, 22, 0.40f, { 5, 2, 1, 1, 6, 0, 0, 0 } },
    { RG_OC, RG_NA, CK_NONE,    18, 0.35f, { 3, 1, 0, 6, 0, 3, 0, 0 } },
    { RG_ME, RG_IN, CK_HORMUZ,   6, 0.45f, { 3, 0, 8, 0, 1, 5, 0, 2 } },
};
#define NLANEDEF (int)(sizeof LANES / sizeof LANES[0])

/* ---------- names ---------- */
static const char *const OP_A[] = { "Blue", "Meridian", "Polar", "Iron", "Coral", "North", "Orient", "Atlas",
    "Harbor", "Tidal", "Silver", "Crown", "Gulf", "Pacific", "Amber", "Trident", "Delta", "Bright", "Cape", "Jade",
    "Granite", "Star", "Ocean", "Vela" };
static const char *const OP_B[] = { "Anchor", "Line", "Bulk", "Maritime", "Shipping", "Logistics", "Ports",
    "Carriers", "Freight", "Marine", "Tankers", "Express" };
void op_name(char *out, uint32_t h) {
    snprintf(out, 20, "%s %s", OP_A[h % 24], OP_B[(h >> 8) % 12]);
}
static const char *const VS_A[] = { "Ever", "Maersk", "Sea", "Star", "Nord", "Cosco", "Ocean", "Pan", "Med",
    "Hanse", "Gulf", "Sun" };
static const char *const VS_B[] = { "Aria", "Vega", "Lyra", "Orion", "Nova", "Tide", "Wave", "Gale", "Crest",
    "Pearl", "Comet", "Delta", "Pride", "Spirit", "Hope", "Glory" };
void vessel_name(char *out, uint32_t h) {
    snprintf(out, 12, "%.4s %s", VS_A[h % 12], VS_B[(h >> 7) % 16]);
}

const char *const VS_NAME[] = { "idle", "queue", "berth", "at sea", "laid up", "building", "dry dock" };
const char *const SP_NAME[NUM_SP] = { "normal", "slow", "eco", "fast" };
const char *const RF_NAME[NUM_RF] = { "Scrubber", "Eco engine", "Hull coating", "Cargo gear" };
const char *const PJ_NAME[NUM_PJ] = { "Crane", "Warehouse", "Dredging", "Rail link", "New berth", "Newbuild" };

/* ---------- lookups ---------- */
int lane_of(int ra, int rb) {
    for (int i = 0; i < G.nlanes; i++) {
        int a = G.port[G.lane[i].a].region, b = G.port[G.lane[i].b].region;
        if ((a == ra && b == rb) || (a == rb && b == ra)) return i;
    }
    return -1;
}

int find_port(const char *code) {
    for (int i = 0; i < G.nports; i++)
        if (!strcasecmp(G.port[i].code, code) || !strcasecmp(G.port[i].name, code)) return i;
    return -1;
}

int asset_of(int kind, int com, int lane, int port) {
    for (int i = 0; i < G.nassets; i++) {
        const Asset *a = &G.a[i];
        if (a->kind != kind || a->delisted) continue;
        if (kind == K_RATE && a->com == com && a->lane == lane) return i;
        if (kind == K_SLOT && a->port == port) return i;
        if (kind == K_FUEL) return i;
    }
    return -1;
}

/* "cntn us-eu", "CNTN-US-EU", "cntnuseu" all find CNTN US-EU */
static void squash(char *o, const char *s, int n) {
    int k = 0;
    for (; *s && k < n - 1; s++) if (isalnum((unsigned char)*s)) o[k++] = (char)toupper((unsigned char)*s);
    o[k] = 0;
}
int find_asset(const char *tk) {
    char want[24], have[24];
    squash(want, tk, sizeof want);
    if (!want[0]) return -1;
    for (int i = 0; i < G.nassets; i++) {
        if (G.a[i].delisted) continue;
        squash(have, G.a[i].tk, sizeof have);
        if (!strcmp(want, have)) return i;
    }
    /* a lane rate also answers to its lane reversed: CNTN EU-US */
    if (strlen(want) == 8) {
        char rev[24]; snprintf(rev, sizeof rev, "%.4s%.2s%.2s", want, want + 6, want + 4);
        for (int i = 0; i < G.nassets; i++) {
            if (G.a[i].delisted) continue;
            squash(have, G.a[i].tk, sizeof have);
            if (!strcmp(rev, have)) return i;
        }
    }
    return -1;
}

/* ---------- vessels ---------- */
float vessel_newbuild_k(int type, int size) {
    return CAP[type][size] * COM_BASE[type] * 3.5f / 1000.0f * (1.0f + 0.08f * size);
}

uint32_t vessel_cap(int type, int size) { return CAP[type % NUM_COM][size & 3]; }

int add_vessel(int owner, int type, int size, int lane) {
    int vi = -1;
    for (int i = 0; i < G.nvessels; i++) if (G.v[i].owner < 0 && G.v[i].state != VS_BUILD) { vi = i; break; }
    if (vi < 0) { if (G.nvessels >= MAX_VESSELS) return -1; vi = G.nvessels++; }
    Vessel *v = &G.v[vi];
    memset(v, 0, sizeof *v);
    v->type = (uint8_t)type; v->owner = (int8_t)owner; v->size = (uint8_t)size;
    v->cap = CAP[type][size];
    v->lane = (uint8_t)lane;
    v->dir = (uint8_t)rnd_int(2);
    v->port = v->dir ? G.lane[lane].b : G.lane[lane].a;
    v->state = VS_SAIL;
    v->eta = (int16_t)(rnd_int(G.lane[lane].days * HOURS_PER_DAY) + 1);
    v->berth = -1; v->pref_berth = -1;
    v->cond = rnd_range(0.7f, 1.0f);
    v->age = (uint8_t)rnd_int(15);
    v->load = rnd_range(0.75f, 0.95f);
    v->value = vessel_newbuild_k(type, size) * (1.0f - v->age * 0.04f);
    v->auto_dock = 50;
    vessel_name(v->name, hash32(G.seed ^ (uint32_t)vi * 2654435761u));
    return vi;
}

/* ---------- instruments ---------- */
static int new_asset(int kind, const char *tk, float price) {
    if (G.nassets >= MAX_ASSETS) return -1;
    int i = G.nassets++;
    Asset *a = &G.a[i];
    memset(a, 0, sizeof *a);
    snprintf(a->tk, sizeof a->tk, "%s", tk);
    a->kind = (uint8_t)kind;
    a->price = a->prev_close = a->open = a->hi = a->lo = a->fair = a->base = price;
    a->sigma = 0.02f;
    a->listed_day = -1;
    a->borrow = 0.03f;
    a->under = 255;
    a->vol_avg = a->vol_base = 3e7f / (price > 1 ? price : 1);   /* about $30M a day */
    return i;
}

float lane_rate_base(int com, int lane) {
    return COM_BASE[com] * (0.45f + 0.55f * G.lane[lane].days / 20.0f);
}

static void make_assets(void) {
    G.nassets = 0;
    /* lane rates: the heaviest (lane, cargo) pairs first, every cargo at least once */
    enum { MAXR = 28 };
    int have_com[NUM_COM] = { 0 };
    float score[MAX_LANES][NUM_COM];
    const LaneDef *def[MAX_LANES];
    for (int l = 0; l < G.nlanes; l++) {
        for (int d = 0; d < NLANEDEF; d++) {
            int ra = G.port[G.lane[l].a].region, rb = G.port[G.lane[l].b].region;
            if (LANES[d].ra == ra && LANES[d].rb == rb) def[l] = &LANES[d];
        }
        for (int c = 0; c < NUM_COM; c++) score[l][c] = def[l]->com[c] * G.lane[l].demand * rnd_range(0.8f, 1.2f);
    }
    int nrate = 0;
    for (int pass = 0; pass < 2 && nrate < MAXR; pass++) {
        for (;;) {
            int bl = -1, bc = -1; float best = 0.5f;
            for (int l = 0; l < G.nlanes; l++)
                for (int c = 0; c < NUM_COM; c++) {
                    if (pass == 0 && have_com[c]) continue;
                    if (score[l][c] > best) { best = score[l][c]; bl = l; bc = c; }
                }
            if (bl < 0 || nrate >= MAXR) break;
            score[bl][bc] = 0;
            char tk[16]; snprintf(tk, sizeof tk, "%s %s", COM_CODE[bc], G.lane[bl].code);
            int i = new_asset(K_RATE, tk, lane_rate_base(bc, bl));
            G.a[i].com = (uint8_t)bc; G.a[i].lane = (uint8_t)bl;
            G.a[i].sigma = is_hype(bc) ? 0.05f : 0.025f;
            G.a[i].borrow = is_hype(bc) ? 0.12f : 0.04f;
            have_com[bc] = 1; nrate++;
            if (pass == 0) break;
        }
    }
    /* options on the busiest lanes of each core cargo */
    for (int c = 0; c < NUM_COM; c++) {
        int best = -1;
        for (int i = 0; i < G.nassets; i++)
            if (G.a[i].kind == K_RATE && G.a[i].com == c && (best < 0 || G.lane[G.a[i].lane].demand > G.lane[G.a[best].lane].demand)) best = i;
        if (best >= 0 && (c < 3 || c == CM_LNG)) G.a[best].key = 1;
    }
    /* berth slots, one per port: $k per slot-day */
    for (int p = 0; p < G.nports; p++) {
        char tk[16]; snprintf(tk, sizeof tk, "SLOT %s", G.port[p].code);
        int i = new_asset(K_SLOT, tk, G.port[p].fee * 48.0f);
        G.a[i].port = (uint8_t)p; G.a[i].sigma = 0.02f;
    }
    /* fuel and its curve */
    int f = new_asset(K_FUEL, "FUEL", G.ec.fuel);
    G.a[f].key = 1; G.a[f].sigma = 0.022f; G.a[f].borrow = 0.02f;
    static const uint8_t TEN[3] = { 3, 6, 12 };
    for (int t = 0; t < 3; t++) {
        char tk[16]; snprintf(tk, sizeof tk, "FUEL %dM", TEN[t]);
        int i = new_asset(K_FUT, tk, fuel_fwd(TEN[t]));
        G.a[i].under = (uint8_t)f; G.a[i].tenor = TEN[t]; G.a[i].borrow = 0;
    }
    /* indexes */
    G.idx_asset = (uint8_t)new_asset(K_INDEX, "HTVI", 1000);
    G.a[G.idx_asset].key = 1; G.a[G.idx_asset].sigma = 0.012f;
    int ix;
    ix = new_asset(K_INDEX, "CNTX", 1000); G.a[ix].com = CM_CNTN;
    ix = new_asset(K_INDEX, "BULKX", 1000); G.a[ix].com = CM_DRYB;
    ix = new_asset(K_INDEX, "HYPX", 1000); G.a[ix].com = CM_LNG; G.a[ix].borrow = 0.10f;
    /* rate futures on the two busiest container lanes */
    int nf = 0;
    for (int i = 0; i < G.nassets && nf < 2; i++) {
        if (G.a[i].kind != K_RATE || G.a[i].com != CM_CNTN) continue;
        char tk[16]; snprintf(tk, sizeof tk, "%s 3M", G.a[i].tk);
        int j = new_asset(K_FUT, tk, G.a[i].price);
        if (j < 0) break;
        G.a[j].under = (uint8_t)i; G.a[j].tenor = 3; G.a[j].com = G.a[i].com; G.a[j].lane = G.a[i].lane; G.a[j].borrow = 0;
        nf++;
    }
    /* second-hand vessel values */
    new_asset(K_VSL, "VSLX", 1000);
}

/* ---------- the whole world ---------- */
static void pick_ports(int n) {
    int order[NUM_REG] = { RG_EA, RG_EU, RG_NA, RG_ME, RG_SA, RG_AF, RG_IN, RG_OC };
    for (int i = NUM_REG - 1; i > 3; i--) { int j = 3 + rnd_int(i - 2); int t = order[i]; order[i] = order[j]; order[j] = t; }
    int nreg = clampi(3 + (n - 5) / 3, 4, NUM_REG);
    uint8_t used[NPORTDEF] = { 0 };
    int k = 0;
    for (int r = 0; r < nreg && k < n; r++)
        for (int d = 0; d < NPORTDEF; d++) if (PORTS[d].reg == order[r] && PORTS[d].hub) { used[d] = 1; k++; }
    while (k < n) {   /* feeders in the chosen regions; more regions once those run out */
        int cand[NPORTDEF], nc = 0;
        for (int d = 0; d < NPORTDEF; d++) {
            if (used[d]) continue;
            int in = 0; for (int r = 0; r < nreg; r++) if (PORTS[d].reg == order[r]) in = 1;
            if (in) cand[nc++] = d;
        }
        if (!nc) { if (nreg < NUM_REG) { nreg++; for (int d = 0; d < NPORTDEF; d++) if (PORTS[d].reg == order[nreg - 1] && PORTS[d].hub) { used[d] = 1; k++; } continue; } break; }
        used[cand[rnd_int(nc)]] = 1; k++;
    }
    G.nports = 0;
    for (int d = 0; d < NPORTDEF && G.nports < MAX_PORTS; d++) {
        if (!used[d]) continue;
        Port *p = &G.port[G.nports++];
        memset(p, 0, sizeof *p);
        snprintf(p->name, sizeof p->name, "%s", PORTS[d].name);
        snprintf(p->code, sizeof p->code, "%s", PORTS[d].code);
        p->region = PORTS[d].reg; p->hub = PORTS[d].hub;
        p->nberths = (uint8_t)(p->hub ? 6 + rnd_int(3) : 3 + rnd_int(3));
        p->cranes = (uint8_t)(p->hub ? 6 + rnd_int(5) : 2 + rnd_int(4));
        p->depth = (uint8_t)(p->hub ? 2 + rnd_int(2) : rnd_int(3));
        p->rail = (uint8_t)(p->hub || rnd_int(3) == 0);
        p->authority = -1;
        p->storage = p->hub ? 400 : 150 + rnd_int(150);
        p->stored = p->storage * 0.5f;
        p->congestion = rnd_range(0.05f, 0.3f);
        p->reputation = rnd_range(55, 85);
        p->fee = (p->hub ? 90 : 45) * rnd_range(0.8f, 1.25f);
        p->labor_risk = rnd_range(0.05f, 0.4f);
        p->weather_risk = (p->region == RG_EA || p->region == RG_NA || p->region == RG_IN) ? rnd_range(0.3f, 0.7f) : rnd_range(0.05f, 0.35f);
        p->demand = p->hub ? rnd_range(1.0f, 1.4f) : rnd_range(0.6f, 1.0f);
    }
    /* berths */
    G.nberths = 0;
    for (int i = 0; i < G.nports; i++) {
        Port *p = &G.port[i];
        if (G.nberths + p->nberths > MAX_BERTHS) p->nberths = (uint8_t)(MAX_BERTHS - G.nberths);
        p->berth0 = (uint8_t)G.nberths;
        for (int b = 0; b < p->nberths; b++) {
            Berth *B = &G.berth[G.nberths++];
            B->port = (uint8_t)i; B->owner = -1; B->vessel = -1; B->reserved = -1;
        }
    }
}

static int region_port(int reg) {
    int hub = -1, cand[MAX_PORTS], n = 0;
    for (int i = 0; i < G.nports; i++) if (G.port[i].region == reg) { cand[n++] = i; if (G.port[i].hub) hub = i; }
    if (!n) return -1;
    if (hub >= 0 && rnd_f() < 0.7f) return hub;
    return cand[rnd_int(n)];
}

static void pick_lanes(void) {
    G.nlanes = 0;
    for (int d = 0; d < NLANEDEF && G.nlanes < MAX_LANES; d++) {
        int a = region_port(LANES[d].ra), b = region_port(LANES[d].rb);
        if (a < 0 || b < 0) continue;
        Lane *l = &G.lane[G.nlanes++];
        memset(l, 0, sizeof *l);
        l->a = (uint8_t)a; l->b = (uint8_t)b; l->choke = LANES[d].ck;
        l->days = LANES[d].days; l->demand = LANES[d].dem * rnd_range(0.85f, 1.15f);
        snprintf(l->code, sizeof l->code, "%s-%s", REG_CODE[LANES[d].ra], REG_CODE[LANES[d].rb]);
        l->util = 0.88f;
    }
}

/* a lane rate's fleet: vessels of its type on its lane, as units per day,
 * before detours and congestion (asset_fair applies those) */
float rate_supply(int ai) {
    const Asset *a = &G.a[ai];
    const Lane *l = &G.lane[a->lane];
    float s = 0;
    for (int i = 0; i < G.nvessels; i++) {
        const Vessel *v = &G.v[i];
        if (v->owner < 0 || v->type != a->com || v->lane != a->lane) continue;
        if (v->state == VS_LAID || v->state == VS_BUILD) continue;
        s += v->cap * 2.0f / (2.0f * l->days + 2.0f);   /* two loaded legs per round trip */
    }
    return s;
}

void world_new(const NewGameOpts *o) {
    memset(&G, 0, sizeof G);
    G.version = SAVE_VERSION;
    G.seed = o->seed ? o->seed : 1;
    G.rng = ((uint64_t)hash32(G.seed) << 32) | hash32(G.seed ^ 0x9E3779B9u) | 1;
    G.start_cash = o->cash > 0 ? o->cash : 50e6;
    G.day = 0; G.hour = 0;
    G.next_oid = 1;
    econ_init();
    pick_ports(clampi(o->nports, MIN_PORTS, MAX_PORTS));
    pick_lanes();
    make_assets();
    /* operators: seat 0 is the player */
    G.nops = (uint8_t)(1 + clampi(o->nops, MIN_AI, MAX_AI));
    Operator *me = &G.op[0];
    snprintf(me->name, sizeof me->name, "You");
    me->active = 1; me->strat = ST_PLAYER; me->reliability = 75;
    me->cash = me->start = me->eq_prev = me->peak = me->eq_month = G.start_cash;
    for (int i = 1; i < G.nops; i++) ai_init_op(i, (i - 1) % NUM_STRAT, 0);
    /* the player's harbor and fleet, if the game asks for them */
    if (o->harbor > 0) {
        int best = 0;   /* a mid-sized port on a lane, not a hub */
        for (int p = 0; p < G.nports; p++) if (!G.port[p].hub) { best = p; break; }
        Port *P = &G.port[best];
        P->authority = 0;
        int n = 0;
        for (int b = P->berth0; b < P->berth0 + P->nberths && n < o->harbor; b++) if (G.berth[b].owner < 0) { G.berth[b].owner = 0; n++; }
    }
    for (int k = 0; k < o->fleet; k++) {
        int ai = -1;
        for (int i = 0; i < G.nassets; i++) if (G.a[i].kind == K_RATE && (k == 0 ? G.a[i].com == CM_CNTN : 1) && rnd_int(3) == 0) { ai = i; break; }
        if (ai < 0) ai = 0;
        add_vessel(0, G.a[ai].com, 1, G.a[ai].lane);
    }
    /* demand: set so each lane starts ~88% used; lanes with no ships get some */
    for (int i = 0; i < G.nassets; i++) {
        Asset *a = &G.a[i];
        if (a->kind != K_RATE) continue;
        float s = rate_supply(i);
        if (s <= 0) {   /* no fleet yet: add one ship from the operator best suited */
            int best = 1 + rnd_int(G.nops - 1);
            add_vessel(best, a->com, 1, a->lane);
            s = rate_supply(i);
        }
        a->supply = a->sup_s = s;
        a->dem0 = s * 0.88f / (com_demand(a->com) * season_factor(0) * lane_policy(a->lane));
        a->util = 0.88f;
    }
    for (int i = 0; i < G.nassets; i++) { G.a[i].fair = asset_fair(i); }
    for (int i = 0; i < G.nassets; i++) {
        Asset *a = &G.a[i];
        a->price = a->prev_close = a->open = a->hi = a->lo = a->base = a->fair;
        a->vol_avg = a->vol_base = 3e7f / (a->price > 1 ? a->price : 1);
        book_mm(i);
    }
    cal_schedule();
    /* everyone's starting net worth includes the ships and berths they were given */
    for (int i = 0; i < G.nops; i++) {
        Operator *op = &G.op[i];
        op->start = op->eq_prev = op->peak = op->eq_month = equity_of(i);
    }
    G.start_cash = G.op[0].start;
    G.peak_eq = G.start_cash;
    news_add(0, NW_EVENT, 255, "Welcome to %s: %d ports, %d lanes, %d operators", GAME_NAME, G.nports, G.nlanes, G.nops - 1);
}
