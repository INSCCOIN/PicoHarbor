/* PicoHarbor: a shipping company and port management game.
 *
 * You run a shipping line: design and order ships, build multi-stop
 * routes between ports, carry cargo that piles up between port pairs,
 * take contracts, manage speed, maintenance, crew wages and loans, and own
 * berths at the ports you call at. AI rival lines compete for the same
 * cargo. There is no stock market: freight rates come from cargo against
 * ships, fuel, the economy and events.
 *
 * All saved state lives in Game G (fixed arrays, no heap). Structs only
 * ever grow at the end so older saves of this format keep loading. */
#pragma once
#include <stdint.h>

#define GAME_NAME      "PicoHarbor"
#define SAVE_VERSION   10
#define HOURS_PER_DAY  24
#define DAYS_PER_YEAR  360          /* 12 months of 30 days */

/* ---- limits ---- */
#define MAX_PORTS      24
#define MIN_PORTS      8
#define MAX_COS        16           /* companies: 0 = you, 1..15 AI rivals */
#define MIN_AI         3
#define MAX_AI         15
#define MAX_SHIPS      160
#define MAX_BERTHS     176
#define MAX_ROUTES     48
#define MAX_STOPS      6
#define MAX_LOTS       12           /* cargo lots aboard one ship */
#define MAX_CONTRACTS  32
#define MAX_FORSALE    8            /* second-hand ships on offer */
#define MAX_PROJECTS   24
#define MAX_EVENTS     40
#define MAX_NEWS       40
#define MAX_LOG        48
#define HIST           120          /* days of history kept */
#define NUM_SAVE_SLOTS 9            /* 0 = autosave, 1..8 */

/* ---- geography ---- */
enum { RG_NA, RG_EU, RG_EA, RG_ME, RG_SA, RG_AF, RG_IN, RG_OC, NUM_REG };
enum { CK_NONE, CK_SUEZ, CK_PANAMA, CK_HORMUZ, CK_MALACCA, NUM_CK };
extern const char *const REG_CODE[NUM_REG];
extern const char *const REG_NAME[NUM_REG];
extern const char *const CK_NAME[NUM_CK];

/* ---- cargo ---- */
enum { CG_CNTN, CG_DRYB, CG_LIQB, CG_REEF, CG_PROJ, NUM_CG };
extern const char *const CG_CODE[NUM_CG];      /* "CNTN" ... */
extern const char *const CG_NAME[NUM_CG];
extern const char *const CG_UNIT[NUM_CG];      /* TEU, t, t, FEU, frt */

/* ---- demand sectors ---- */
enum { SC_CONSUMER, SC_INDUSTRY, SC_ENERGY, SC_AGRI, SC_BUILD, NUM_SEC };
extern const char *const SEC_NAME[NUM_SEC];

/* ---- ships ---- */
enum { HT_CONT, HT_BULK, HT_TANK, HT_REEF, HT_MPP, HT_HEAVY, NUM_HT };     /* hull types */
extern const char *const HT_NAME[NUM_HT];
extern const char *const HT_CODE[NUM_HT];
enum { SZ_FEEDER, SZ_MID, SZ_LARGE, SZ_MEGA, NUM_SZ };
extern const char *const SZ_NAME[NUM_SZ];
enum { EN_STANDARD, EN_ECO, EN_FAST, NUM_EN };
extern const char *const EN_NAME[NUM_EN];
enum { SP_NORMAL, SP_SLOW, SP_ECO, SP_FAST, NUM_SP };                       /* 0 normal */
extern const char *const SP_NAME[NUM_SP];
enum { RF_SCRUB = 1, RF_COAT = 2, RF_GEAR = 4, NUM_RF = 3, RF_MAINT = 0x80 };
extern const char *const RF_NAME[NUM_RF];
enum { VS_IDLE, VS_WAIT, VS_BERTH, VS_SAIL, VS_LAID, VS_BUILD, VS_DOCK };
extern const char *const VS_NAME[];

/* ---- ports ---- */
typedef struct {
    char    name[14];
    char    code[4];
    uint8_t region, hub;
    int16_t lon, lat;                  /* degrees x10, for distances and the map */
    uint8_t nberths, cranes;           /* cranes 1..16: handling speed */
    uint8_t depth;                     /* 0..3: the biggest ship size that fits */
    uint8_t rail;
    float   exp[NUM_CG], imp[NUM_CG];  /* how much of each cargo it ships out / takes in */
    float   congestion, queue, occ;    /* 0 clear .. 2 jammed */
    float   reputation;                /* 0..100 */
    float   fee;                       /* port dues per call, $k */
    float   storage, stored, p_store;  /* warehouse k units; p_store = yours */
    int16_t strike_days, storm_days;
    float   labor_risk;
    float   calls_today, calls_avg;
} Port;

typedef struct {
    uint8_t port;
    int8_t  owner;                     /* company, -1 = port authority */
    int16_t ship;                      /* ship alongside, -1 free */
    float   calls, earned;             /* this month: calls, dues $k */
    float   price;                     /* owner's dues multiplier, 0 = 1.0 */
} Berth;

/* a lot of cargo aboard a ship */
typedef struct {
    uint8_t dest, cargo;
    int8_t  contract;                  /* contract index, -1 spot */
    uint8_t pad;
    float   units, revenue;            /* $ paid on delivery */
} Lot;

typedef struct {
    char    name[12];
    int8_t  owner;                     /* company, -1 = gone */
    uint8_t hull, size, engine;
    uint8_t refits, pending;           /* RF_* fitted / booked for the next dry dock */
    uint8_t speed, auto_dock;          /* SP_*, dry dock below this condition % (0 off) */
    uint8_t state;
    int8_t  route;                     /* -1 none */
    uint8_t stop;                      /* index in the route of the port it is at / heading to */
    uint8_t port, from;                /* at / heading to, and where the leg started */
    uint8_t age, lay, wait_h, nlots;
    int16_t eta, leg_h;                /* hours left in this state, hours of this leg */
    int16_t berth;
    float   cond;                      /* 0..1 */
    float   value;                     /* $k */
    float   pnl_ytd, pnl_last;         /* $k: this year, last port call */
    float   load;                      /* fraction of capacity used leaving the last port */
    float   maint_k;
    uint16_t voyages, late, breakdowns;
    Lot     lot[MAX_LOTS];
} Ship;

/* ---- routes: a loop of port calls ---- */
typedef struct {
    int8_t  owner;
    uint8_t active, nstops;
    uint8_t stop[MAX_STOPS];
    float   rev_m, cost_m;             /* this month, $ */
    float   rev_lm, cost_lm;           /* last month */
    float   load_avg;                  /* average load leaving a port */
    uint16_t calls;
} Route;

/* ---- contracts ---- */
enum { CT_VOLUME, CT_SHIPMENT };
typedef struct {
    uint8_t kind, active, from, to, cargo;
    int8_t  owner;                     /* -1 = on the board */
    int16_t start, end;                /* days: offered until (board) / runs until */
    float   units;                     /* volume: per week; shipment: in total */
    float   rate;                      /* $ per unit delivered */
    float   penalty;                   /* $ per unit short */
    float   delivered, due, backlog;   /* units */
    uint8_t warned;
} Contract;

/* ---- ships for sale ---- */
typedef struct { uint8_t hull, size, engine, age, port, active; float cond, price; char name[12]; } ForSale;

/* ---- port projects ---- */
enum { PJ_CRANE, PJ_WAREHOUSE, PJ_DREDGE, PJ_RAIL, PJ_BERTH, NUM_PJ };
extern const char *const PJ_NAME[NUM_PJ];
typedef struct { uint8_t kind, port, active; int8_t owner; int16_t start_day, done_day; float cost; } Project;

/* ---- companies ---- */
enum { ST_HUB, ST_BULK, ST_TANKER, ST_REEFER, ST_TRAMP, ST_COST, NUM_STRAT, ST_PLAYER = 255 };
extern const char *const STRAT_NAME[NUM_STRAT];
extern const char *const STRAT_DESC[NUM_STRAT];
enum { PL_REV, PL_FUEL, PL_CREW, PL_PORT, PL_MAINT, PL_INTEREST, PL_OTHER, NUM_PL };
extern const char *const PL_NAME[NUM_PL];
typedef struct {
    char    name[20];
    uint8_t active, strat, home, gen;
    float   skill, risk;
    float   reliability;               /* 0..100 on-time calls */
    float   morale;                    /* 0..100 crew */
    uint8_t wage;                      /* 0..4 company wage policy */
    double  cash, loan, start, peak, eq_month;
    float   ret30, maxdd;
    float   pl_m[NUM_PL], pl_lm[NUM_PL];   /* this month / last month, $ */
    int16_t born_day, neg_days;        /* days with negative cash and equity */
    uint16_t voyages;
} Company;

/* ---- economy ---- */
typedef struct {
    float sector[NUM_SEC], sec_noise[NUM_SEC], sec_trend[NUM_SEC];
    float cycle, cycle_amp;
    float fuel, fuel_fair, fuel_prev, fuel_inv;
    float rate;                        /* base interest rate, annual */
    float choke[NUM_CK];               /* 0 open .. 1 closed */
    uint8_t tariff[NUM_REG], sanction[NUM_REG];
    float storm[NUM_REG];
    float trade_idx, peak_season;
} Econ;

enum { EV_STORM, EV_STRIKE, EV_CANAL, EV_OPEC, EV_TARIFF, EV_PEAK, EV_HOLIDAY, EV_RATES, EV_SANCTION, NUM_EVK };
extern const char *const EVK_NAME[NUM_EVK];
typedef struct {
    uint8_t kind, target, sev, known, active, done, prob;
    int8_t  dir;
    int16_t start, dur;
} Event;

typedef struct { char text[60]; int8_t tone; uint8_t kind; int16_t day; uint8_t hour; } News;
enum { NW_MARKET, NW_EVENT, NW_RIVAL, NW_PORT, NW_POLICY };

/* ---- the whole game ---- */
typedef struct {
    uint32_t version, seed;
    uint64_t rng;
    int32_t  day, hour;
    uint8_t  nports, ncos;
    uint16_t nships, nberths;

    Port     port[MAX_PORTS];
    Berth    berth[MAX_BERTHS];
    Ship     s[MAX_SHIPS];
    Route    r[MAX_ROUTES];
    Contract ct[MAX_CONTRACTS];
    ForSale  sale[MAX_FORSALE];
    Project  pj[MAX_PROJECTS];
    Company  co[MAX_COS];
    Econ     ec;
    Event    ev[MAX_EVENTS];

    /* cargo between port pairs: generated per day, waiting, capacity offered per day */
    float    gen[MAX_PORTS][MAX_PORTS][NUM_CG];
    float    wait[MAX_PORTS][MAX_PORTS][NUM_CG];
    float    offer[MAX_PORTS][MAX_PORTS][NUM_CG];

    /* history (player) */
    float    nw_hist[HIST], cash_hist[HIST], fuel_hist[HIST], rate_hist[NUM_CG][HIST];
    int16_t  hist_pos, hist_n;

    News     news[MAX_NEWS]; int16_t news_head, news_n;
    News     log[MAX_LOG];   int16_t log_head, log_n;
    uint8_t  game_over;
} Game;

extern Game G;

#define EV_PAUSE 1
typedef struct { int flags; char msg[64]; } SimEvents;
extern SimEvents EV;

typedef struct { uint32_t seed; double cash; int nports, nais, harbor, fleet; } NewGameOpts;

/* ---- rng.c ---- */
uint32_t rnd_u32(void);
float    rnd_f(void);
float    rnd_range(float a, float b);
int      rnd_int(int n);
float    rnd_gauss(void);
uint32_t hash32(uint32_t x);
float    clampf(float x, float lo, float hi);
int      clampi(int x, int lo, int hi);

/* ---- world.c ---- */
void   world_new(const NewGameOpts *o);
int    find_port(const char *code);
float  port_dist(int a, int b);                  /* sea distance, nautical miles, today (detours included) */
int    port_choke(int a, int b);                 /* chokepoint on the way, CK_NONE */
void   co_name(char *out, uint32_t h);
void   ship_name(char *out, uint32_t h);
float  ship_cap(int hull, int size, int cargo); /* units of that cargo it can carry */
float  ship_cap_total(int hull, int size);       /* in "slots" of its main cargo */
int    hull_main(int hull);                      /* its main cargo */
float  ship_knots(int hull, int engine, int speed);
float  ship_fuel_day(const Ship *s, int sailing); /* tonnes a day */
float  newbuild_price_k(int hull, int size, int engine, int refits);
int    newbuild_days(int size);
int    add_ship(int owner, int hull, int size, int engine, int port);

/* ---- econ.c ---- */
void   econ_init(void);
void   econ_hour(void);
void   econ_day(void);
float  sec_demand(int sec);
void   cal_schedule(void);
void   event_text(const Event *e, char *b, int len);
int    event_visible(const Event *e);
float  season_factor(int day);

/* ---- cargo.c: demand, rates, contracts, the second-hand market ---- */
void   cargo_init(void);
void   cargo_day(void);
float  spot_rate(int from, int to, int cargo);   /* $ per unit */
float  pair_pressure(int from, int to, int cargo);
void   contracts_day(void);
int    contract_accept(int owner, int ci);
int    contract_open(int owner);                 /* active contracts of a company */
void   sale_refresh(void);
int    sale_buy(int owner, int i);

/* ---- ship.c: voyages, port calls, dry docks, actions ---- */
void   ships_hour(void);
void   ships_day(void);
float  ship_cap_free(const Ship *s, int cargo);
float  ship_value_k(const Ship *s);
float  drydock_cost_k(const Ship *s);
int    drydock_days(int bits);
float  refit_cost_k(const Ship *s, int rf);
float  berth_mult(const Berth *b);
float  berth_price_k(int port);
float  project_cost_k(int kind, int port);
int    project_days(int kind);
double leg_estimate(const Ship *s, int from, int to, float *days);  /* net $ for one leg */
double route_estimate(int owner, const uint8_t *stops, int n, int hull, int size, int engine, int speed, float *days);
int    ship_count(int owner);
int    berth_count(int owner);
double fleet_value(int owner);                   /* ships + berths + warehouses, $ */
float  fleet_load(int owner);
int    act_order_ship(int owner, int hull, int size, int engine, int refits, int port);
int    act_sell_ship(int owner, int si);
int    act_assign(int owner, int si, int route); /* -1 takes it off its route */
int    act_speed(int owner, int si, int sp);
int    act_drydock(int owner, int si, int refit);
int    act_auto_dock(int owner, int si, int pct);
int    act_layup(int owner, int si);
int    act_buy_berth(int owner, int port);
int    act_sell_berth(int owner, int bi);
int    act_berth_price(int owner, int port, float mult);
int    act_invest(int owner, int kind, int port);
int    route_new(int owner, const uint8_t *stops, int n);   /* index, -1 */
int    route_set(int owner, int ri, const uint8_t *stops, int n);
int    route_delete(int owner, int ri);
int    route_ships(int ri);
void   route_label(int ri, char *b, int len);

/* ---- company.c: money, crew, bank, AI rivals ---- */
void   pay(int co, int line, double usd);        /* + income, - cost, booked to a P&L line */
double net_worth(int co);
double credit_limit(int co);
float  loan_rate(int co);
int    act_borrow(int co, double usd);
int    act_repay(int co, double usd);
int    act_wage(int co, int level);
float  crew_cost_day(const Ship *s, int co);
void   companies_day(void);
void   companies_month(void);
void   ai_init(int i, int strat);
void   ai_day(int i);
int    league_rank(int co);

/* ---- sim.c ---- */
void   sim_tick(void);
void   fmt_money(char *b, double v);
void   fmt_date(char *b, int day, int hour);
void   fmt_units(char *b, double v);
void   raise_pause(const char *fmt, ...);
void   game_sfx(int kind);
enum { SFX_BUY, SFX_SELL, SFX_ERROR, SFX_FILL, SFX_ALERT, SFX_NEWS, SFX_BELL, SFX_BANKRUPT, SFX_WEEK, SFX_MONTH, SFX_YEAR };

/* ---- news.c ---- */
void   news_add(int tone, int kind, const char *fmt, ...);
void   log_add(int tone, const char *fmt, ...);

/* ---- save.c ---- */
int    save_game(int slot);
int    load_game(int slot);
int    slot_info(int slot, int32_t *day, double *nw, uint32_t *seed);
int    slot_title(int slot, char *b, int len);
const char *slot_file(int slot);
int    slot_delete(int slot);
