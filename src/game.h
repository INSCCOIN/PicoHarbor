/* PicoHarbor game state: the world, the market, the operators.
 *
 * Everything that is saved lives in one struct, G (see save.c). The UI
 * (ui*.c) only reads G and calls the action functions declared here, so the
 * simulation runs the same on the PicoCalc and in the desktop harness.
 *
 * Layout of the simulation, one file per system:
 *   world.c     seeded world generation: ports, lanes, berths, vessels,
 *               instruments and AI operators
 *   econ.c      global economy: sector demand cycles, fuel, weather,
 *               strikes, canal/strait disruptions, trade policy, calendar
 *   book.c      the shared order book, matching, player order types
 *   fleet.c     vessels, berths, voyages, congestion, investments,
 *               reputation
 *   sim.c       the hourly tick and daily close: fair values, market maker,
 *               history, margin, fees, analytics
 *   ai.c        AI operators: strategies, league, bankruptcies, entrants
 *   deriv.c     options on lane rates (Black-Scholes), futures curve
 *   news.c      news that explains itself, the log, the trade tape
 *   scenario.c  fixed scenarios, coded challenges, records
 *   custom.c    the player's own scenarios (.scn/.chal) and share codes
 *   save.c      chunked binary saves with packed history
 */
#pragma once
#include <stdint.h>

#define GAME_NAME      "PicoHarbor"
#define SAVE_VERSION   3
#define HOURS_PER_DAY  24
#define DAYS_PER_YEAR  360          /* 12 months of 30 days: the calendar stays simple */

/* ---- sizes ---- */
#define MAX_PORTS      24
#define MIN_PORTS      8
#define MAX_LANES      12
#define MAX_OPS        41           /* 0 = the player, 1..40 AI operators */
#define MIN_AI         12
#define MAX_AI         40
#define MAX_VESSELS    200
#define MAX_BERTHS     176
#define MAX_ASSETS     64
#define BOOK_DEPTH     10
#define MAX_ORDERS     40
#define HIST           160          /* daily bars kept per instrument */
#define MAX_NEWS       40
#define MAX_LOG        48
#define MAX_TAPE       48
#define MAX_EVENTS     40
#define MAX_PROJECTS   24
#define MAX_OPTS       24           /* player option positions */
#define NUM_SAVE_SLOTS 9            /* 0 = autosave, 1..8 */
#define MAX_WATCH      16
#define MAX_ALERTS     8

/* ---- regions and chokepoints ---- */
enum { RG_NA, RG_EU, RG_EA, RG_ME, RG_SA, RG_AF, RG_IN, RG_OC, NUM_REG };
enum { CK_NONE, CK_SUEZ, CK_PANAMA, CK_HORMUZ, CK_MALACCA, NUM_CK };
extern const char *const REG_CODE[NUM_REG];     /* "US","EU","AS",... */
extern const char *const REG_NAME[NUM_REG];
extern const char *const CK_NAME[NUM_CK];

/* ---- commodities: what moves, and what kind of ship moves it ---- */
enum { CM_CNTN, CM_DRYB, CM_LIQB, CM_REEF, CM_PROJ, CM_LNG, CM_EVB, CM_AMMO, NUM_COM };
#define NUM_CORE_COM 5               /* the first five; the rest are "hype" cargoes */
extern const char *const COM_CODE[NUM_COM];     /* "CNTN","DRYB",... */
extern const char *const COM_NAME[NUM_COM];
extern const char *const COM_UNIT[NUM_COM];     /* TEU, t, m3 ... */

/* ---- demand sectors (what drives each commodity) ---- */
enum { SC_CONSUMER, SC_INDUSTRY, SC_ENERGY, SC_AGRI, SC_BUILD, SC_GREEN, NUM_SEC };
extern const char *const SEC_NAME[NUM_SEC];

/* ---- ports ---- */
typedef struct {
    char name[14];
    char code[4];
    uint8_t region, nberths, berth0;   /* berths berth0 .. berth0+nberths-1 */
    uint8_t cranes;                    /* 1..12: handling speed */
    uint8_t depth;                     /* 0 shallow .. 3 ultra-deep (big ships) */
    uint8_t rail;                      /* hinterland rail link */
    int8_t  authority;                 /* operator that runs the port, -1 public */
    uint8_t hub;                       /* a regional hub: more cargo, more traffic */
    float   storage, stored;           /* warehouse capacity / use, in k units */
    float   congestion;                /* 0 clear .. 1 jammed .. up to 2 */
    float   queue;                     /* vessels waiting for a berth (smoothed) */
    float   reputation;                /* 0..100 */
    float   thru_today, thru_avg;      /* vessel calls */
    float   fee;                       /* port dues per call, $k */
    int16_t strike_days, storm_days;
    float   labor_risk, weather_risk;  /* 0..1 */
    float   demand;                    /* local cargo pull 0.5..1.5 */
    float   occ;                       /* berth occupancy 0..1 (smoothed) */
    float   p_store;                   /* the player's warehouse space here, k units */
    float   feeder;                    /* feeder calls per day */
} Port;

/* ---- lanes: a trade route between two ports ---- */
typedef struct {
    char code[6];                      /* "US-EU" */
    uint8_t a, b;                      /* port indexes */
    uint8_t choke;                     /* CK_* the route passes */
    uint16_t days;                     /* sailing time one way, days */
    float   demand;                    /* lane cargo weight */
    float   detour;                    /* extra time from disruption, 0..1 */
    float   util;                      /* fleet utilisation on the lane 0..1.2 */
} Lane;

/* ---- berths ---- */
typedef struct {
    uint8_t port;
    int8_t  owner;                     /* operator, -1 = port authority (public) */
    int16_t vessel;                    /* docked vessel, -1 free */
    int16_t reserved;                  /* vessel the owner assigned, -1 none */
    float   calls;                     /* calls this month */
    float   earned;                    /* dues earned this month, $k */
    float   price;                     /* v1.1: owner's dues multiplier, 0 = 1.0 */
} Berth;

/* ---- vessels ---- */
enum { VS_IDLE, VS_WAIT, VS_LOAD, VS_SAIL, VS_LAID, VS_BUILD, VS_DOCK };
/* speed setting: 0 is normal so older saves keep their behaviour */
enum { SP_NORMAL, SP_SLOW, SP_ECO, SP_FAST, NUM_SP };
extern const char *const SP_NAME[NUM_SP];
/* refits (bits) and the pending dry-dock flag */
enum { RF_SCRUB = 1, RF_ENGINE = 2, RF_COAT = 4, RF_GEAR = 8, NUM_RF = 4, RF_MAINT = 0x80 };
extern const char *const RF_NAME[NUM_RF];
extern const char *const VS_NAME[];
typedef struct {
    uint8_t type;                      /* commodity class it carries */
    int8_t  owner;                     /* operator, -1 = scrapped/for sale */
    uint8_t state, lane, dir;          /* dir 0: a->b, 1: b->a */
    uint8_t port;                      /* port it is at or heading to */
    uint8_t size;                      /* 0 feeder 1 mid 2 large 3 mega */
    uint8_t age;                       /* years */
    uint32_t cap;                      /* capacity, units */
    int16_t eta;                       /* hours left in this state */
    int16_t berth;                     /* berth in use, -1 */
    float   cond;                      /* 0..1 condition */
    float   load;                      /* fraction loaded this leg */
    float   locked;                    /* contract rate locked at loading, 0 = spot */
    float   value;                     /* market value, $k */
    float   pnl_leg, pnl_ytd;          /* $k */
    uint16_t voyages, late;
    int16_t pref_berth;                /* "assign BERTH n to VESSEL m" */
    uint8_t lay;                       /* lay up on arrival */
    uint8_t wait_h;                    /* hours waited for a berth this call */
    char    name[12];
    /* v1.1: ship management (zero in older saves = normal speed, no refits) */
    uint8_t speed;                     /* SP_* */
    uint8_t refits;                    /* RF_* bits fitted */
    uint8_t pending;                   /* RF_* bits + RF_MAINT to do at the next dry dock */
    uint8_t auto_dock;                 /* dry dock when condition % falls below; 0 off */
    uint16_t breakdowns;
    float   maint_k;                   /* maintenance and repairs paid this year, $k */
} Vessel;

/* ---- capital projects with an investment lag ---- */
enum { PJ_CRANE, PJ_WAREHOUSE, PJ_DREDGE, PJ_RAIL, PJ_BERTH, PJ_VESSEL, NUM_PJ };
extern const char *const PJ_NAME[NUM_PJ];
typedef struct {
    uint8_t kind, port, active, vtype;
    int8_t  owner;
    int16_t done_day, start_day;
    float   cost;                      /* $k */
} Project;

/* ---- tradable instruments ---- */
enum { K_RATE, K_SLOT, K_FUEL, K_INDEX, K_FUT, K_VSL, NUM_KIND };
extern const char *const KIND_NAME[NUM_KIND];
/* why a fair value moved, for news that explains itself */
enum { DR_DEMAND, DR_CAPACITY, DR_FUEL, DR_CONGEST, DR_DISRUPT, DR_FLOW, DR_SEASON, DR_POLICY, NUM_DR };
extern const char *const DR_NAME[NUM_DR];

typedef struct {
    char    tk[16];                    /* "CNTN US-EU", "SLOT RTM", "FUEL", "HTVI", "FUEL 3M" */
    uint8_t kind, com, lane, port;
    uint8_t under;                     /* futures: the underlying asset */
    uint8_t tenor;                     /* futures: months */
    uint8_t key;                       /* options listed */
    uint8_t delisted, halted;
    int16_t listed_day;
    float   price, prev_close, open, hi, lo;
    float   fair;                      /* fundamental value now */
    float   base;                      /* history packing reference */
    float   sigma;                     /* daily volatility estimate (EWMA) */
    float   vol_today, vol_avg;        /* units traded */
    float   borrow;                    /* annual short borrow fee */
    float   flow;                      /* order-flow pressure, decays */
    float   drv[NUM_DR];               /* log contributions to fair, for news */
    float   drv_prev[NUM_DR];
    float   dem0;                      /* rates: cargo demand at start, units/day */
    float   util;                      /* rates: demand / fleet supply */
    float   supply;                    /* rates: fleet capacity on the lane, units/day */
    float   vol_base;                  /* normal daily volume, units */
    float   sup_s;                     /* rates: smoothed nominal fleet capacity */
} Asset;

/* packed daily bar: log price around Asset.base, 1/2048 steps */
typedef struct { uint16_t o, h, l, c, v; } Bar;

/* ---- the shared order book ---- */
typedef struct { float px, qty; int8_t owner; uint8_t pad; uint16_t oid; } Quote;
typedef struct { Quote bid[BOOK_DEPTH], ask[BOOK_DEPTH]; uint8_t nb, na; } Book;

/* ---- player orders ---- */
enum { OT_MKT, OT_LMT, OT_STP, OT_TRAIL, OT_TWAP, OT_BRK, OT_TP, OT_SL, NUM_OT };
enum { TIF_DAY, TIF_GTC };
extern const char *const OT_NAME[NUM_OT];
typedef struct {
    uint16_t id;
    uint8_t  ai, type, tif, active;
    int8_t   side;                     /* +1 buy, -1 sell */
    uint16_t link;                     /* bracket: the other leg (OCO) */
    float    qty, filled;
    float    px;                       /* limit */
    float    stop;                     /* stop trigger / bracket stop */
    float    tp;                       /* bracket take-profit */
    float    trail;                    /* trailing: fraction, e.g. 0.05 */
    float    peak;                     /* best price seen (trailing) */
    float    avg;                      /* average fill */
    uint8_t  slices, slices_left;      /* TWAP */
    uint8_t  in_book;
    int16_t  day;
    float    slice_qty;
} Order;

/* ---- options ---- */
typedef struct {
    uint8_t ai, put, active;
    int16_t expiry;                    /* day */
    float   strike, qty;               /* qty > 0 long, < 0 written; lots */
    float   cost;                      /* premium paid per lot */
} OptPos;
#define OPT_LOT 10.0f                  /* units per option lot */

/* ---- operators ---- */
enum { ST_HUB, ST_NICHE, ST_COST, ST_SPEC, ST_VERT, ST_TRAMP, NUM_STRAT, ST_PLAYER = 255 };
extern const char *const STRAT_NAME[NUM_STRAT];
extern const char *const STRAT_DESC[NUM_STRAT];
typedef struct {
    char    name[20];
    uint8_t active, strat, focus_com, focus_lane, home;
    uint8_t joined_gen;                /* how many times this seat was refilled */
    float   skill;                     /* 0..1: signal quality */
    float   risk;                      /* 0.3..1.5 */
    float   reliability;               /* 0..100 on-time voyages */
    double  cash, start, eq_prev, peak, maxdd, eq_month;
    float   ret30;                     /* last 30 days return */
    float   pos[MAX_ASSETS];           /* AI instrument holdings, units */
    int16_t born_day;
    uint16_t voyages;
} Operator;

/* ---- economy ---- */
typedef struct {
    float sector[NUM_SEC];             /* demand level, 1 = normal */
    float sec_trend[NUM_SEC];          /* per-day drift */
    float cycle;                       /* global trade cycle phase, radians */
    float cycle_amp;
    float fuel, fuel_fair, fuel_prev;  /* $/t bunker */
    float fuel_inv;                    /* inventory -1 tight .. +1 glut */
    float rate;                        /* interest rate for margin, annual */
    float hype[3];                     /* sentiment for LNG, EVB, AMMO */
    float choke[NUM_CK];               /* 0 open .. 1 closed */
    uint8_t tariff[NUM_REG];           /* bitmask of partner regions under tariff */
    uint8_t sanction[NUM_REG];         /* 1 = sanctioned region */
    float storm[NUM_REG];              /* storm intensity now 0..1 */
    float trade_idx;                   /* world trade volume index (fundamental) */
    float peak_season;                 /* 0..1 */
    float sec_noise[NUM_SEC];          /* AR(1) noise per sector */
} Econ;

/* ---- calendar events ---- */
enum { EV_STORM, EV_STRIKE, EV_CANAL, EV_OPEC, EV_TARIFF, EV_PEAK, EV_HOLIDAY, EV_HYPE, EV_RATES, EV_SANCTION, NUM_EVK };
extern const char *const EVK_NAME[NUM_EVK];
typedef struct {
    uint8_t kind, target, sev, known;  /* known: on the calendar in advance */
    uint8_t active, done, prob;        /* prob: forecast probability % */
    int8_t  dir;                       /* +1 / -1 where it has a sign */
    int16_t start, dur;
} Event;

/* ---- news, log, tape ---- */
typedef struct { char text[60]; int8_t tone; uint8_t asset, kind; int16_t day; uint8_t hour; } News;
typedef struct { char text[60]; int8_t tone; int16_t day; uint8_t hour; } LogLine;
typedef struct { uint8_t ai; int8_t buyer, seller; uint8_t hour; float px, qty; int16_t day; } Tape;
enum { NW_MARKET, NW_EVENT, NW_OPER, NW_PORT, NW_POLICY };

/* ---- scenarios ---- */
#define NUM_SCEN 5
enum { SK_NONE, SK_SCEN, SK_CHAL, SK_CUSTOM };
enum { SS_RUNNING, SS_WON, SS_LOST };
enum { GL_REACH, GL_END, GL_INDEX, GL_SHORT, GL_RANK, GL_PHYS, GL_THRU, NUM_GOAL };
enum { R_NOSHORT = 1, R_NOOPT = 2, R_NOFUT = 4, R_NOHYPE = 8, R_PHYS = 16, R_FLOOR = 32 };
extern const char *const GOAL_NAME[NUM_GOAL];
#define CUSTOM_NAME 20
typedef struct {
    /* the world */
    uint32_t seed;
    float    cash;
    uint8_t  nports, nops;
    /* starting conditions (scenario) */
    uint8_t  fuel;                     /* 0 normal, 1 high, 2 shock */
    uint8_t  congest;                  /* 0..3 */
    uint8_t  cycle;                    /* 0 boom 1 peak 2 slump 3 trough */
    uint8_t  hype;                     /* 0 none 1 boom 2 bust */
    uint8_t  disrupt;                  /* 0 none, 1..4 a chokepoint closed */
    uint8_t  harbor;                   /* player starts owning N berths */
    uint8_t  fleet;                    /* player starts with N vessels */
    /* the goal */
    uint8_t  goal, months, restrict_, floor_pct;
    int16_t  target;
} ScnDef;

typedef struct {
    uint8_t  kind, id, state, why, seen, admin;
    uint32_t code;
    ScnDef   def;
    int16_t  start_day, end_day;
    double   start_eq;
    float    start_idx;
    double   short_pnl;
    float    best_thru;
    char     name[CUSTOM_NAME + 6];   /* custom: the file name */
} Scn;

typedef struct {
    uint16_t stried[NUM_SCEN], sdone[NUM_SCEN];
    float    best[NUM_SCEN];
    uint16_t cplayed, cwon;
} Records;
extern Records REC;

/* ---- price alerts ---- */
typedef struct { uint8_t ai, active; int8_t above; float px; } Alert;

/* ---- the whole game ---- */
typedef struct {
    uint32_t version;
    uint32_t seed;
    uint64_t rng;
    int32_t  day;
    int32_t  hour;
    double   start_cash;

    uint8_t  nports, nlanes, nops, nassets;
    uint16_t nvessels, nberths;

    Port     port[MAX_PORTS];
    Lane     lane[MAX_LANES];
    Berth    berth[MAX_BERTHS];
    Vessel   v[MAX_VESSELS];
    Project  pj[MAX_PROJECTS];
    Asset    a[MAX_ASSETS];
    Book     book[MAX_ASSETS];
    Operator op[MAX_OPS];
    Econ     ec;
    Event    ev[MAX_EVENTS];

    /* the player */
    double   ppos[MAX_ASSETS];         /* instrument units, < 0 short */
    double   pavg[MAX_ASSETS];         /* average cost */
    double   realized, fees_paid, borrow_paid, interest_paid, op_income;
    double   short_realized;
    Order    ord[MAX_ORDERS];
    uint16_t next_oid;
    OptPos   opt[MAX_OPTS];
    uint8_t  margin_call;              /* days left to fix, 0 = none */
    uint8_t  watch[MAX_WATCH], nwatch;
    Alert    alert[MAX_ALERTS];

    /* history */
    Bar      hist[MAX_ASSETS][HIST];
    int16_t  hist_pos, hist_n;
    float    eq_hist[HIST];            /* player net worth per day */
    float    idx_hist[HIST];           /* HTVI per day */
    float    fuel_hist[HIST];
    float    cong_hist[HIST];          /* average port congestion */
    float    sec_hist[NUM_SEC][HIST];

    News     news[MAX_NEWS];  int16_t news_head, news_n;
    LogLine  log[MAX_LOG];    int16_t log_head, log_n;
    Tape     tape[MAX_TAPE];  int16_t tape_head, tape_n;

    Scn      scn;
    uint8_t  reveal;                   /* admin: show fair values */
    uint8_t  idx_asset;                /* HTVI */
    double   peak_eq, maxdd;
} Game;

extern Game G;

/* events raised by the simulation for the UI */
#define EV_PAUSE 1
typedef struct { int flags; char msg[64]; } SimEvents;
extern SimEvents EV;

typedef struct { uint32_t seed; double cash; int nports, nops; int harbor, fleet; } NewGameOpts;

/* ---- rng.c ---- */
uint32_t rnd_u32(void);
float    rnd_f(void);
float    rnd_range(float a, float b);
int      rnd_int(int n);
float    rnd_gauss(void);
uint32_t hash32(uint32_t x);
float    clampf(float x, float lo, float hi);

/* ---- world.c ---- */
void   world_new(const NewGameOpts *o);
int    lane_of(int ra, int rb);              /* lane index joining two regions, -1 */
int    find_asset(const char *tk);           /* exact or loose ticker match, -1 */
int    find_port(const char *code);
int    asset_of(int kind, int com, int lane, int port);
void   op_name(char *out, uint32_t h);
void   vessel_name(char *out, uint32_t h);
int    add_vessel(int owner, int type, int size, int lane);
float  vessel_newbuild_k(int type, int size);  /* $k */

/* ---- econ.c ---- */
void   econ_init(void);
void   econ_hour(void);
void   econ_day(void);
float  com_demand(int com);                  /* demand multiplier for a commodity */
float  fuel_fwd(int months);                 /* fuel forward curve */
void   cal_schedule(void);                   /* keep 90 days of events scheduled */
void   event_text(const Event *e, char *b, int len);
float  season_factor(int day);

/* ---- fleet.c ---- */
void   fleet_hour(void);
void   fleet_day(void);
float  vessel_rate(const Vessel *v);         /* $/unit it would earn now */
double fleet_value(int owner);               /* vessels + berths + warehouses, $ */
int    berth_count(int owner);
int    vessel_count(int owner);
float  berth_price_k(int port);              /* $k to buy a berth */
int    act_buy_vessel(int owner, int type, int size, int lane, int newbuild);
int    act_sell_vessel(int owner, int vi);
int    act_buy_berth(int owner, int port);
int    act_sell_berth(int owner, int bi);
int    act_assign(int owner, int bi, int vi);
int    act_route(int owner, int vi, int lane);
int    act_layup(int owner, int vi);
int    act_invest(int owner, int kind, int port);
int    act_speed(int owner, int vi, int sp);
int    act_drydock(int owner, int vi, int refit);   /* refit: RF_* bit or 0 for maintenance only */
int    act_auto_dock(int owner, int vi, int pct);
int    act_berth_price(int owner, int port, float mult);  /* all the owner's berths there */
float  refit_cost_k(const Vessel *v, int rf);
float  drydock_cost_k(const Vessel *v);
int    drydock_days(int bits);
float  berth_mult(const Berth *b);
float  speed_time(int sp);
float  speed_fuel(int sp);
float  vessel_price_k(int type, int size, int newbuild);
double leg_estimate(int type, int size, int lane, int sp, int refits, float cond, float *days);  /* net $ per leg */
float  project_cost_k(int kind, int port);
int    project_days(int kind);
float  player_utilization(void);
float  port_thru_owner(int owner);

/* ---- book.c ---- */
float  book_exec(int ai, int side, float qty, float limit, int owner, float *avg_px);
void   book_mm(int ai);                      /* market maker refreshes its quotes */
void   book_clear_owner(int owner);
float  book_mid(int ai);
float  book_spread(int ai);
int    order_place(Order *o);                /* returns id, 0 on reject (EV.msg says why) */
int    order_cancel(int id);
void   orders_hour(void);
void   orders_day_end(void);
int    orders_open(void);
Order *order_find(int id);
int    can_trade(int ai, int side, float qty, char *why, int len);
void   on_fill(int owner, int ai, int side, float qty, float px, uint16_t oid);

/* ---- sim.c ---- */
void   sim_tick(void);
double equity_of(int op);
double player_long_value(void);
double player_short_value(void);
double margin_required(void);
double buying_power(void);
float  asset_fair(int ai);
float  idx_value(void);
float  beta_to_index(void);
float  asset_ret(int ai, int days);
void   fmt_money(char *b, double v);
void   fmt_price(char *b, float p);
void   fmt_date(char *b, int day, int hour);
void   fmt_units(char *b, double v);
float  bar_close(int ai, int idx);
float  bar_open(int ai, int idx);
float  bar_hi(int ai, int idx);
float  bar_lo(int ai, int idx);
float  bar_vol(int ai, int idx);
uint16_t pack_px(float p, float base);
float  unpack_px(uint16_t v, float base);
void   game_sfx(int kind);
enum { SFX_BUY, SFX_SELL, SFX_OPT_BUY, SFX_OPT_SELL, SFX_ERROR, SFX_FILL, SFX_ALERT, SFX_NEWS, SFX_BELL,
       SFX_BANKRUPT, SFX_WEEK, SFX_MONTH, SFX_YEAR };
void   raise_pause(const char *fmt, ...);
void   whatif(float fuel_shock, float demand_drop, double *eq_after, double *delta);
double exposure_com(int com);                /* $ net exposure */
double exposure_lane(int lane);

/* ---- ai.c ---- */
void   ai_init_op(int i, int strat, double cash);
void   ai_hour(void);
void   ai_day(void);
void   ai_month(void);
int    league_rank(int op);                  /* 1 = best */
void   league_order(int *out);               /* operators sorted by return */

/* ---- deriv.c ---- */
float  bs_price(float S, float K, float T, float sig, float r, int put);
float  bs_delta(float S, float K, float T, float sig, float r, int put);
float  opt_sigma(int ai);                    /* annualised */
int    opt_expiry(int k);                    /* k-th listed expiry day */
float  opt_strike(int ai, int k);            /* strike ladder around spot */
float  opt_mark(const OptPos *o);
int    opt_trade(int ai, int put, int expiry, float strike, float lots);
double opt_value(void);
double opt_margin(void);
void   opt_day(void);
float  fut_fair(int ai);

/* ---- news.c ---- */
void   news_add(int tone, int kind, int ai, const char *fmt, ...);
void   log_add(int tone, const char *fmt, ...);
void   tape_add(int ai, int buyer, int seller, float px, float qty);
void   news_close(void);                     /* explain the day's biggest moves */

/* ---- scenario.c ---- */
extern const char *const SCEN_NAME[NUM_SCEN];
extern const char *const SCEN_DESC[NUM_SCEN][4];
void   records_load(void);
void   records_result(void);
void   scn_start(int id);
void   scn_challenge(uint32_t code);
uint32_t scn_random_code(void);
void   scn_def_fixed(int id, ScnDef *d);
void   scn_def_code(uint32_t code, ScnDef *d);
void   scn_build(const ScnDef *d, int kind, int id);   /* new world from a definition */
void   scn_day(void);
const char *scn_forbids(int r);
void   scn_title(char *b, int len);
void   scn_goal_text(char *b, int len);
int    scn_progress(char *b, int len);
void   scn_restr_text(char *b, int len);
void   scn_admin(void);
extern char SCN_NEXT_FILE[CUSTOM_NAME + 6];   /* custom file for the next scn_build */

/* ---- custom.c ---- */
#define MAX_CUSTOM 64
typedef struct {
    char   name[CUSTOM_NAME];
    char   desc[2][48];
    uint8_t chal;                            /* 0 .scn, 1 .chal */
    ScnDef d;
    uint16_t tried, won;
    float  best;
} Custom;
int    custom_list(char names[][CUSTOM_NAME + 6], int max);
int    custom_load(const char *file, Custom *c);
int    custom_save(const Custom *c);
int    custom_delete(const char *file);
void   custom_file(char *b, int len, const Custom *c);
void   custom_defaults(Custom *c);
void   code_encode(const ScnDef *d, int chal, char *out);   /* 23 chars */
int    code_decode(const char *s, ScnDef *d, int *chal);    /* 1 ok */
void   custom_record(const char *file, int won, float ret);

/* ---- save.c ---- */
int    save_game(int slot);                  /* 1 ok */
int    load_game(int slot);
int    slot_info(int slot, int32_t *day, double *eq, uint32_t *seed);
const char *slot_file(int slot);
int    slot_delete(int slot);

/* ---- helpers ---- */
static inline int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline int is_hype(int com) { return com >= NUM_CORE_COM; }
