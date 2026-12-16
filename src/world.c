/* The world: ports, sea distances, ship designs, and world generation.
 *
 * Ports sit in 14 sea basins. The distance between two ports is the sea
 * distance between their basins (a hand-made table, roughly real) plus the
 * way from each port to its basin's centre; inside one basin it is the
 * great-circle distance with a coastal factor. A closed chokepoint adds the
 * detour (round the Cape, Cape Horn, Lombok).
 *
 * Everything is drawn from G.rng after seeding, so the same seed and sizes
 * always build the same world. */
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <ctype.h>
#include <strings.h>
#include "game.h"
#include "internal.h"

Game G;
SimEvents EV;

const char *const REG_CODE[NUM_REG] = { "US", "EU", "AS", "ME", "SA", "AF", "IN", "OC" };
const char *const REG_NAME[NUM_REG] = { "N America", "Europe", "E Asia", "Mid East", "S America", "Africa", "S Asia", "Oceania" };
const char *const CK_NAME[NUM_CK] = { "-", "Suez", "Panama", "Hormuz", "Malacca" };
const char *const CG_CODE[NUM_CG] = { "CNTN", "DRYB", "LIQB", "REEF", "PROJ" };
const char *const CG_NAME[NUM_CG] = { "Containers", "Dry bulk", "Liquid bulk", "Reefer", "Project cargo" };
const char *const CG_UNIT[NUM_CG] = { "TEU", "t", "t", "FEU", "frt" };
const char *const SEC_NAME[NUM_SEC] = { "Consumer", "Industry", "Energy", "Agri/food", "Construction" };
const char *const HT_NAME[NUM_HT] = { "Container", "Bulk carrier", "Tanker", "Reefer", "Multi-purpose", "Heavy-lift" };
const char *const HT_CODE[NUM_HT] = { "CONT", "BULK", "TANK", "REEF", "MPP", "HVY" };
const char *const SZ_NAME[NUM_SZ] = { "feeder", "mid", "large", "mega" };
const char *const EN_NAME[NUM_EN] = { "standard", "eco", "fast" };
const char *const SP_NAME[NUM_SP] = { "normal", "slow", "eco", "fast" };
const char *const RF_NAME[NUM_RF] = { "Scrubber", "Hull coating", "Cargo gear" };
const char *const VS_NAME[] = { "idle", "queue", "in port", "at sea", "laid up", "building", "dry dock" };
const char *const PJ_NAME[NUM_PJ] = { "Crane", "Warehouse", "Dredging", "Rail link", "New berth" };

/* $ per unit per 1000 nm in a balanced market, and what drives each cargo */
const float CG_RATE[NUM_CG] = { 85, 4.2f, 4.8f, 380, 19 };
const uint8_t CG_SECTOR[NUM_CG] = { SC_CONSUMER, SC_BUILD, SC_ENERGY, SC_AGRI, SC_INDUSTRY };
const float SZ_SCALE[NUM_SZ] = { 1, 2, 3.5f, 5.5f };

/* ---------- ship designs ---------- */
/* capacity of a feeder, per cargo; bigger sizes scale by SZ_SCALE */
static const float HULL_CAP[NUM_HT][NUM_CG] = {
    /* CNTN   DRYB   LIQB  REEF  PROJ */
    { 1800,     0,     0,   60,     0 },   /* container: TEU + reefer plugs */
    {    0, 38000,     0,    0,     0 },   /* bulk */
    {    0,     0, 42000,    0,     0 },   /* tanker */
    {  150,     0,     0,  320,     0 },   /* reefer */
    {  500,  9000,     0,   20,  4000 },   /* multi-purpose */
    {    0,  5000,     0,    0,  7000 },   /* heavy-lift */
};
static const uint8_t HULL_MAIN[NUM_HT] = { CG_CNTN, CG_DRYB, CG_LIQB, CG_REEF, CG_PROJ, CG_PROJ };
static const float HULL_KNOTS[NUM_HT] = { 20, 14, 14.5f, 20, 15, 13 };
static const float HULL_FUEL[NUM_HT] = { 34, 24, 26, 30, 21, 23 };       /* t/day, feeder, normal speed */
static const float HULL_PRICE[NUM_HT] = { 24000, 17000, 21000, 19000, 17000, 24000 };   /* $k, feeder */
static const float SZ_PRICE[NUM_SZ] = { 1, 2.3f, 4.1f, 6.2f };
static const float SZ_FUEL[NUM_SZ] = { 1, 1.9f, 3.0f, 4.3f };
static const float SPEED_X[NUM_SP] = { 1.0f, 0.75f, 0.87f, 1.10f };

int hull_main(int hull) { return HULL_MAIN[hull % NUM_HT]; }
float ship_cap(int hull, int size, int cargo) { return HULL_CAP[hull % NUM_HT][cargo % NUM_CG] * SZ_SCALE[size & 3]; }
float ship_cap_total(int hull, int size) { return ship_cap(hull, size, hull_main(hull)); }
float ship_knots(int hull, int engine, int speed) {
    return HULL_KNOTS[hull % NUM_HT] * (engine == EN_FAST ? 1.08f : 1.0f) * SPEED_X[speed % NUM_SP];
}
float ship_fuel_day(const Ship *s, int sailing) {
    float x = SPEED_X[s->speed % NUM_SP];
    float f = HULL_FUEL[s->hull % NUM_HT] * SZ_FUEL[s->size & 3] * x * x * x;
    if (s->engine == EN_ECO) f *= 0.85f;
    if (s->engine == EN_FAST) f *= 1.25f;
    f *= 1.15f - 0.15f * s->cond;      /* a foul hull burns more */
    return sailing ? f : f * 0.1f;
}
float newbuild_price_k(int hull, int size, int engine, int refits) {
    float p = HULL_PRICE[hull % NUM_HT] * SZ_PRICE[size & 3];
    if (engine == EN_ECO) p *= 1.08f;
    if (engine == EN_FAST) p *= 1.12f;
    if (refits & RF_SCRUB) p *= 1.04f;
    if (refits & RF_COAT) p *= 1.02f;
    if (refits & RF_GEAR) p *= 1.03f;
    return p;
}
int newbuild_days(int size) { return 150 + 60 * (size & 3); }

/* ---------- ports ---------- */
enum { B_NAW, B_NAE, B_SAE, B_SAW, B_EUN, B_MED, B_WAF, B_SAF, B_RED, B_GULF, B_IND, B_SEA, B_EA, B_OC, NUM_B };
typedef struct { const char *name, *code; uint8_t reg, basin, hub; int16_t lon, lat; const char *exp, *imp; } PortDef;
/* exp / imp: weights 0-9 for CNTN DRYB LIQB REEF PROJ */
static const PortDef PORTS[] = {
    { "Los Angeles", "LAX", RG_NA, B_NAW, 1, -1182,  337, "62133", "92137" },
    { "Vancouver",   "VAN", RG_NA, B_NAW, 0, -1231,  493, "37311", "51113" },
    { "New York",    "NYC", RG_NA, B_NAE, 1,  -740,  407, "52213", "81348" },
    { "Savannah",    "SAV", RG_NA, B_NAE, 0,  -811,  321, "62123", "71124" },
    { "Houston",     "HOU", RG_NA, B_NAE, 0,  -953,  297, "33922", "41316" },
    { "Rotterdam",   "RTM", RG_EU, B_EUN, 1,    41,  519, "73414", "85948" },
    { "Hamburg",     "HAM", RG_EU, B_EUN, 0,    99,  535, "72116", "72247" },
    { "Antwerp",     "ANR", RG_EU, B_EUN, 0,    44,  512, "62515", "73525" },
    { "Felixstowe",  "FXT", RG_EU, B_EUN, 0,    13,  519, "51022", "72143" },
    { "Piraeus",     "PIR", RG_EU, B_MED, 0,   236,  379, "52123", "61236" },
    { "Algeciras",   "ALG", RG_EU, B_MED, 0,   -54,  361, "51111", "51121" },
    { "Shanghai",    "SHA", RG_EA, B_EA,  1,  1215,  312, "93228", "47524" },
    { "Ningbo",      "NGB", RG_EA, B_EA,  0,  1216,  299, "82127", "38423" },
    { "Shenzhen",    "SZX", RG_EA, B_EA,  0,  1141,  225, "91118", "32323" },
    { "Busan",       "PUS", RG_EA, B_EA,  0,  1290,  351, "71126", "35423" },
    { "Tokyo",       "TYO", RG_EA, B_EA,  0,  1398,  356, "61127", "57544" },
    { "Singapore",   "SIN", RG_EA, B_SEA, 1,  1038,   13, "83624", "73734" },
    { "Jebel Ali",   "JEA", RG_ME, B_GULF,1,   550,  250, "41612", "71248" },
    { "Ras Tanura",  "RTA", RG_ME, B_GULF,0,   501,  267, "10900", "21116" },
    { "Jeddah",      "JED", RG_ME, B_RED, 0,   392,  215, "31511", "61247" },
    { "Salalah",     "SLL", RG_ME, B_GULF,0,   540,  170, "51311", "41111" },
    { "Santos",      "SSZ", RG_SA, B_SAE, 1,  -463, -239, "48262", "62233" },
    { "Buenos Aires","BUE", RG_SA, B_SAE, 0,  -584, -346, "37262", "51123" },
    { "Cartagena",   "CTG", RG_SA, B_SAE, 0,  -755,  104, "41251", "42123" },
    { "Callao",      "CLL", RG_SA, B_SAW, 0,  -772, -121, "26151", "41224" },
    { "Durban",      "DUR", RG_AF, B_SAF, 1,   310, -299, "45222", "51334" },
    { "Mombasa",     "MBA", RG_AF, B_SAF, 0,   396,  -41, "21141", "52136" },
    { "Lagos",       "LOS", RG_AF, B_WAF, 0,    34,   64, "10900", "61346" },
    { "Tanger Med",  "TNG", RG_AF, B_MED, 0,   -55,  359, "51121", "51124" },
    { "Mumbai",      "NSA", RG_IN, B_IND, 1,   730,  190, "62224", "53434" },
    { "Colombo",     "CMB", RG_IN, B_IND, 0,   799,   69, "51031", "41123" },
    { "Chennai",     "MAA", RG_IN, B_IND, 0,   803,  131, "52113", "44223" },
    { "Chittagong",  "CGP", RG_IN, B_IND, 0,   918,  223, "51011", "36225" },
    { "Sydney",      "SYD", RG_OC, B_OC,  1,  1512, -339, "32232", "72333" },
    { "Port Hedland","PHE", RG_OC, B_OC,  0,  1186, -203, "09100", "11214" },
    { "Auckland",    "AKL", RG_OC, B_OC,  0,  1748, -368, "31171", "51222" },
};
#define NPORTDEF (int)(sizeof PORTS / sizeof PORTS[0])

/* basin centres (lon, lat x10) and sea distances between basins, nm */
static const int16_t B_POS[NUM_B][2] = {
    { -1200, 330 }, { -760, 330 }, { -480, -250 }, { -780, -110 }, { 30, 520 }, { 100, 370 }, { 20, 50 },
    { 340, -250 }, { 390, 210 }, { 530, 240 }, { 770, 140 }, { 1040, 10 }, { 1230, 310 }, { 1550, -340 } };
static const uint16_t B_DIST[NUM_B][NUM_B] = {
    /*        NAW   NAE   SAE   SAW   EUN   MED   WAF   SAF   RED  GULF   IND   SEA    EA    OC */
    /*NAW*/ {    0, 4900, 7000, 3600, 7800, 8500, 8500,10500,10800,11200, 9500, 7700, 5600, 6500 },
    /*NAE*/ { 4900,    0, 5000, 3500, 3400, 4500, 5000, 7000, 7600, 8700, 8500,10000,10600, 9500 },
    /*SAE*/ { 7000, 5000,    0, 4300, 5300, 5000, 3200, 3600, 6800, 7500, 6900, 8300,11000, 7800 },
    /*SAW*/ { 3600, 3500, 4300,    0, 6000, 6500, 6500, 7500, 9500,10000, 9600, 9600, 9300, 6400 },
    /*EUN*/ { 7800, 3400, 5300, 6000,    0, 2300, 4300, 6900, 4400, 6400, 6300, 8300,10500,11500 },
    /*MED*/ { 8500, 4500, 5000, 6500, 2300,    0, 3300, 5500, 1500, 3600, 4200, 6200, 8500, 9500 },
    /*WAF*/ { 8500, 5000, 3200, 6500, 4300, 3300,    0, 3000, 7000, 7000, 6500, 7700,10000, 8000 },
    /*SAF*/ {10500, 7000, 3600, 7500, 6900, 5500, 3000,    0, 3500, 3600, 3500, 5100, 7000, 5500 },
    /*RED*/ {10800, 7600, 6800, 9500, 4400, 1500, 7000, 3500,    0, 2400, 2500, 4400, 6800, 7000 },
    /*GULF*/{11200, 8700, 7500,10000, 6400, 3600, 7000, 3600, 2400,    0, 1400, 3600, 5800, 6500 },
    /*IND*/ { 9500, 8500, 6900, 9600, 6300, 4200, 6500, 3500, 2500, 1400,    0, 1800, 4300, 5000 },
    /*SEA*/ { 7700,10000, 8300, 9600, 8300, 6200, 7700, 5100, 4400, 3600, 1800,    0, 2200, 3900 },
    /*EA*/  { 5600,10600,11000, 9300,10500, 8500,10000, 7000, 6800, 5800, 4300, 2200,    0, 4600 },
    /*OC*/  { 6500, 9500, 7800, 6400,11500, 9500, 8000, 5500, 7000, 6500, 5000, 3900, 4600,    0 },
};

static uint8_t port_def[MAX_PORTS];   /* catalogue index of each world port (rebuilt from codes on load) */

static int basin_of(int p) {
    for (int i = 0; i < NPORTDEF; i++) if (!strcmp(PORTS[i].code, G.port[p].code)) return PORTS[i].basin;
    return B_EUN;
}

static int is_west(int b) { return b == B_NAW || b == B_SAW || b == B_EA || b == B_SEA || b == B_OC; }
static int is_europe_side(int b) { return b == B_EUN || b == B_MED || b == B_NAE || b == B_SAE || b == B_WAF; }
static int is_indian(int b) { return b == B_RED || b == B_GULF || b == B_IND || b == B_SAF; }

/* the chokepoint on the way, in order of importance */
static int basin_choke(int a, int b) {
    if (a == b) return CK_NONE;
    if (a == B_GULF || b == B_GULF) return CK_HORMUZ;
    /* Atlantic side <-> Indian Ocean / Asia via Suez */
    if ((a == B_EUN || a == B_MED || a == B_NAE) && (is_indian(b) || b == B_SEA || b == B_EA || b == B_OC) && b != B_SAF) return CK_SUEZ;
    if ((b == B_EUN || b == B_MED || b == B_NAE) && (is_indian(a) || a == B_SEA || a == B_EA || a == B_OC) && a != B_SAF) return CK_SUEZ;
    /* Pacific <-> Atlantic via Panama */
    if (((a == B_NAW || a == B_SAW) && is_europe_side(b)) || ((b == B_NAW || b == B_SAW) && is_europe_side(a))) return CK_PANAMA;
    if ((a == B_NAE && (b == B_EA || b == B_OC)) || (b == B_NAE && (a == B_EA || a == B_OC))) return CK_PANAMA;
    /* East Asia <-> Indian Ocean via Malacca */
    if ((a == B_EA && (is_indian(b) || b == B_WAF)) || (b == B_EA && (is_indian(a) || a == B_WAF))) return CK_MALACCA;
    (void)is_west;
    return CK_NONE;
}

static float gc_nm(float lon1, float lat1, float lon2, float lat2) {
    const float d2r = 0.01745329f;
    float dlat = (lat2 - lat1) * d2r, dlon = (lon2 - lon1) * d2r;
    float a = sinf(dlat / 2) * sinf(dlat / 2) + cosf(lat1 * d2r) * cosf(lat2 * d2r) * sinf(dlon / 2) * sinf(dlon / 2);
    return 2 * 3440.1f * atan2f(sqrtf(a), sqrtf(1 - a));
}

int port_choke(int a, int b) { return basin_choke(basin_of(a), basin_of(b)); }

/* distances are worked out once per day (or when a canal opens or closes) */
static float dist_cache[MAX_PORTS][MAX_PORTS];
static int32_t dist_day = -1;
static uint32_t dist_key;
static float port_dist_calc(int a, int b);

float port_dist(int a, int b) {
    if (a == b) return 0;
    uint32_t key = G.seed * 31u + G.nports;
    for (int k = 0; k < NUM_CK; k++) key = key * 131u + (uint32_t)(G.ec.choke[k] * 1000);
    if (dist_day != G.day || key != dist_key) {
        for (int i = 0; i < G.nports; i++) for (int j = 0; j < G.nports; j++) dist_cache[i][j] = i == j ? 0 : port_dist_calc(i, j);
        dist_day = G.day; dist_key = key;
    }
    return dist_cache[a][b];
}

static float port_dist_calc(int a, int b) {
    int ba = basin_of(a), bb = basin_of(b);
    const Port *A = &G.port[a], *B = &G.port[b];
    float d;
    if (ba == bb) d = gc_nm(A->lon / 10.0f, A->lat / 10.0f, B->lon / 10.0f, B->lat / 10.0f) * 1.25f + 120;
    else {
        d = B_DIST[ba][bb];
        d += 0.6f * gc_nm(A->lon / 10.0f, A->lat / 10.0f, B_POS[ba][0] / 10.0f, B_POS[ba][1] / 10.0f);
        d += 0.6f * gc_nm(B->lon / 10.0f, B->lat / 10.0f, B_POS[bb][0] / 10.0f, B_POS[bb][1] / 10.0f);
    }
    /* a closed chokepoint means the long way round */
    static const float DETOUR[NUM_CK] = { 0, 3300, 4500, 900, 700 };
    int ck = basin_choke(ba, bb);
    if (ck) d += DETOUR[ck] * G.ec.choke[ck];
    return d;
}

int find_port(const char *code) {
    for (int i = 0; i < G.nports; i++)
        if (!strcasecmp(G.port[i].code, code) || !strcasecmp(G.port[i].name, code)) return i;
    return -1;
}

/* ---------- names ---------- */
static const char *const CO_A[] = { "Blue", "Meridian", "Polar", "Iron", "Coral", "North", "Orient", "Atlas",
    "Harbor", "Tidal", "Silver", "Crown", "Gulf", "Pacific", "Amber", "Trident", "Delta", "Bright", "Cape", "Jade",
    "Granite", "Star", "Ocean", "Vela" };
static const char *const CO_B[] = { "Anchor", "Line", "Bulk", "Maritime", "Shipping", "Logistics", "Lines",
    "Carriers", "Freight", "Marine", "Tankers", "Express" };
void co_name(char *out, uint32_t h) { snprintf(out, 20, "%s %s", CO_A[h % 24], CO_B[(h >> 8) % 12]); }
static const char *const SH_A[] = { "Ever", "Aqua", "Sea", "Star", "Nord", "Terra", "Ocean", "Pan", "Med",
    "Hanse", "Gulf", "Sun" };
static const char *const SH_B[] = { "Aria", "Vega", "Lyra", "Orion", "Nova", "Tide", "Wave", "Gale", "Crest",
    "Pearl", "Comet", "Delta", "Pride", "Spirit", "Hope", "Glory" };
void ship_name(char *out, uint32_t h) { snprintf(out, 12, "%.4s %s", SH_A[h % 12], SH_B[(h >> 7) % 16]); }

/* ---------- building the world ---------- */
static void add_port(int def) {
    const PortDef *d = &PORTS[def];
    Port *p = &G.port[G.nports];
    port_def[G.nports] = (uint8_t)def;
    G.nports++;
    memset(p, 0, sizeof *p);
    snprintf(p->name, sizeof p->name, "%s", d->name);
    snprintf(p->code, sizeof p->code, "%s", d->code);
    p->region = d->reg; p->hub = d->hub; p->lon = d->lon; p->lat = d->lat;
    for (int c = 0; c < NUM_CG; c++) {
        p->exp[c] = (d->exp[c] - '0') / 9.0f * (d->hub ? 1.4f : 1.0f);
        p->imp[c] = (d->imp[c] - '0') / 9.0f * (d->hub ? 1.4f : 1.0f);
    }
    p->nberths = (uint8_t)(d->hub ? 6 + rnd_int(4) : 3 + rnd_int(3));
    p->cranes = (uint8_t)(d->hub ? 8 + rnd_int(4) : 3 + rnd_int(4));
    p->depth = (uint8_t)(d->hub ? 3 : 1 + rnd_int(2));
    p->rail = (uint8_t)(d->hub || rnd_int(3) == 0);
    p->reputation = rnd_range(50, 80);
    p->fee = (d->hub ? 55.0f : 30.0f) * rnd_range(0.8f, 1.2f);
    p->storage = d->hub ? 400 : 150;
    p->labor_risk = rnd_range(0.05f, 0.4f);
    p->congestion = rnd_range(0.05f, 0.3f);
}

static int have_port(int def) {
    for (int i = 0; i < G.nports; i++) if (port_def[i] == def) return 1;
    return 0;
}

static void pick_ports(int n) {
    G.nports = 0;
    static const char *const CORE[] = { "SHA", "RTM", "LAX", "SIN" };
    for (int k = 0; k < 4 && G.nports < n; k++)
        for (int i = 0; i < NPORTDEF; i++) if (!strcmp(PORTS[i].code, CORE[k])) add_port(i);
    /* one hub per region next, then anything */
    for (int pass = 0; pass < 2 && G.nports < n; pass++) {
        int order[NPORTDEF];
        for (int i = 0; i < NPORTDEF; i++) order[i] = i;
        for (int i = NPORTDEF - 1; i > 0; i--) { int j = rnd_int(i + 1), t = order[i]; order[i] = order[j]; order[j] = t; }
        for (int k = 0; k < NPORTDEF && G.nports < n; k++) {
            int i = order[k];
            if (have_port(i)) continue;
            if (pass == 0 && !PORTS[i].hub) continue;
            add_port(i);
        }
    }
}

int add_ship(int owner, int hull, int size, int engine, int port) {
    int si = -1;
    for (int i = 0; i < G.nships; i++) if (G.s[i].owner < 0) { si = i; break; }
    if (si < 0) { if (G.nships >= MAX_SHIPS) return -1; si = G.nships++; }
    Ship *s = &G.s[si];
    memset(s, 0, sizeof *s);
    s->owner = (int8_t)owner;
    s->hull = (uint8_t)hull; s->size = (uint8_t)size; s->engine = (uint8_t)engine;
    s->state = VS_IDLE; s->route = -1;
    s->port = s->from = (uint8_t)port;
    s->berth = -1;
    s->cond = 1; s->auto_dock = 50;
    s->value = newbuild_price_k(hull, size, engine, 0);
    ship_name(s->name, hash32(G.seed ^ (uint32_t)si * 2654435761u ^ (uint32_t)G.day * 7919u));
    return si;
}

void world_new(const NewGameOpts *o) {
    memset(&G, 0, sizeof G);
    G.version = SAVE_VERSION;
    G.seed = o->seed ? o->seed : 1;
    G.rng = 0x9E3779B97F4A7C15ULL ^ ((uint64_t)G.seed * 0xD1B54A32D192ED03ULL);
    for (int i = 0; i < 8; i++) rnd_u32();
    econ_init();
    pick_ports(clampi(o->nports, MIN_PORTS, MAX_PORTS));
    /* berths: public, owned by each port's authority */
    for (int p = 0; p < G.nports; p++)
        for (int b = 0; b < G.port[p].nberths && G.nberths < MAX_BERTHS; b++) {
            Berth *B = &G.berth[G.nberths++];
            B->port = (uint8_t)p; B->owner = -1; B->ship = -1;
        }
    cargo_init();
    /* companies: you, then the AI rivals */
    G.ncos = (uint8_t)(1 + clampi(o->nais, MIN_AI, MAX_AI));
    Company *me = &G.co[0];
    snprintf(me->name, sizeof me->name, "You");
    me->active = 1; me->strat = ST_PLAYER; me->home = 0;
    me->cash = o->cash; me->reliability = 75; me->morale = 65; me->wage = 2;
    for (int i = 1; i < G.ncos; i++) ai_init(i, (i - 1) % NUM_STRAT);
    /* your start: a few berths at the first hub and a few ships */
    for (int k = 0; k < o->harbor; k++) {
        for (int b = 0; b < G.nberths; b++) if (G.berth[b].port == 0 && G.berth[b].owner < 0) { G.berth[b].owner = 0; break; }
    }
    static const uint8_t START_HULL[6] = { HT_CONT, HT_BULK, HT_CONT, HT_TANK, HT_MPP, HT_REEF };
    for (int k = 0; k < o->fleet; k++) {
        int si = add_ship(0, START_HULL[k % 6], SZ_FEEDER + (k == 0), EN_STANDARD, 0);
        if (si >= 0) { G.s[si].age = (uint8_t)(3 + rnd_int(8)); G.s[si].cond = rnd_range(0.75f, 0.95f); G.s[si].value = ship_value_k(&G.s[si]); }
    }
    for (int i = 0; i < G.ncos; i++) G.co[i].start = G.co[i].peak = G.co[i].eq_month = net_worth(i);
    for (int k = 0; k < 4; k++) contracts_day();
    sale_refresh();
    cal_schedule();
    news_add(0, NW_EVENT, "%s founded: %d ports, %d rival lines", GAME_NAME, G.nports, G.ncos - 1);
}
