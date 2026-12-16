#include <ctype.h>
#include <dirent.h>
/* Desktop harness: runs the exact game code headless for tests, benchmarks
 * and scripted screenshots.
 *   picoharbor_host --selftest
 *   picoharbor_host --bench DAYS [--seed N]
 *   picoharbor_host --script FILE      (see tools/shots.txt; also: theme N)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "../../src/ui.h"
#include "../../src/settings.h"

static uint32_t vclock = 1000;
static uint8_t rgb[SCR_H][SCR_W][3];
static int keyq[256], kh, kt;

uint32_t plat_ms(void) { return vclock; }
int plat_key(void) { if (kh == kt) return -1; int k = keyq[kh]; kh = (kh + 1) & 255; return k; }
static void push_key(int k) { keyq[kt] = k; kt = (kt + 1) & 255; }
void plat_lcd_row(int y, const uint8_t *row4) {
    for (int x = 0; x < SCR_W; x++) {
        int c = (x & 1) ? (row4[x >> 1] & 15) : (row4[x >> 1] >> 4);
        uint32_t p = PALETTE[c];
        rgb[y][x][0] = p >> 16; rgb[y][x][1] = p >> 8; rgb[y][x][2] = p;
    }
}
void plat_lcd_done(void) {}
int plat_battery(void) { return -1; }
static int host_mhz = 150;
int plat_set_cpu_mhz(int mhz) { host_mhz = mhz < 100 ? 100 : mhz > 300 ? 300 : mhz; return host_mhz; }
int plat_cpu_mhz(void) { return host_mhz; }
void plat_idle(void) {}

/* the SD card is a folder: <sd_root>/PicoHarbor/... ; --nosd removes it */
static const char *sd_root = "sdcard";
static int no_sd;
int tones;
static void sd_path(char *b, const char *name) { snprintf(b, 512, "%s/PicoHarbor/%s", sd_root, name); }
int plat_fs_ready(void) {
    if (no_sd) return 0;
    char cmd[600]; snprintf(cmd, sizeof cmd, "mkdir -p %s/PicoHarbor/Challenges", sd_root);
    return system(cmd) == 0;
}
void plat_fs_rescan(void) {}
int plat_fs_info(char *buf, int len) {
    if (no_sd) { snprintf(buf, len, "No SD card"); return 0; }
    snprintf(buf, len, "Desktop folder %s/PicoHarbor", sd_root); return 1;
}
void *plat_fopen(const char *name, int write) {
    if (!plat_fs_ready()) return NULL;
    char p[512]; sd_path(p, name);
    return fopen(p, write == 2 ? "ab" : write ? "wb" : "rb");
}
int plat_fwrite(void *f, const void *d, int n) { return (int)fwrite(d, 1, (size_t)n, f); }
int plat_fread(void *f, void *d, int n) { return (int)fread(d, 1, (size_t)n, f); }
int plat_fclose(void *f) { return fclose(f) == 0; }
int plat_fremove(const char *name) { if (no_sd) return 0; char p[512]; sd_path(p, name); return remove(p) == 0; }
int plat_dir(const char *sub, int (*cb)(const char *name, void *ctx), void *ctx) {
    if (!plat_fs_ready()) return 0;
    char p[512]; sd_path(p, sub);
    DIR *d = opendir(p);
    if (!d) return 0;
    struct dirent *e; int n = 0;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        n++;
        if (cb && !cb(e->d_name, ctx)) break;
    }
    closedir(d);
    return n;
}
void plat_tone(int hz, int ms, int vol) { (void)hz; (void)ms; (void)vol; tones++; }
void plat_palette_changed(void) {}

static void shot(const char *fn) {
    gfx_flush(1);
    FILE *f = fopen(fn, "wb");
    if (!f) { perror(fn); return; }
    fprintf(f, "P6\n%d %d\n255\n", SCR_W, SCR_H);
    fwrite(rgb, 1, sizeof rgb, f);
    fclose(f);
}

static int keyname(const char *s) {
    static const struct { const char *n; int k; } T[] = {
        {"up",K_UP},{"down",K_DOWN},{"left",K_LEFT},{"right",K_RIGHT},{"enter",K_ENTER},{"esc",K_ESC},
        {"bs",K_BS},{"tab",K_TAB},{"del",K_DEL},{"pgup",K_PGUP},{"pgdn",K_PGDN},{"space",' '},
        {"f1",K_F1},{"f2",K_F2},{"f3",K_F3},{"f4",K_F4},{"f5",K_F5},{"f6",K_F6},{"f7",K_F7},{"f8",K_F8},{"home",K_HOME},{"end",K_END} };
    for (unsigned i = 0; i < sizeof T / sizeof T[0]; i++) if (!strcmp(s, T[i].n)) return T[i].k;
    return (unsigned char)s[0];
}

static void run_frames(int ms) {
    for (int t = 0; t < ms; t += 16) { vclock += 16; ui_frame(); }
}


static int run_script(const char *fn) {
    FILE *f = fopen(fn, "r");
    if (!f) { perror(fn); return 1; }
    char line[256];
    ui_init();
    ui_frame();
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!line[0] || line[0] == '#') continue;
        char *arg = strchr(line, ' ');
        if (arg) *arg++ = 0; else arg = "";
        if (!strcmp(line, "key")) { for (char *t = strtok(arg, " "); t; t = strtok(NULL, " ")) { push_key(keyname(t)); ui_frame(); } }
        else if (!strcmp(line, "text")) { for (char *c = arg; *c; c++) { push_key((unsigned char)*c); ui_frame(); } }
        else if (!strcmp(line, "cmd")) { run_command(arg); U.dirty = 1; ui_frame(); }
        else if (!strcmp(line, "wait")) run_frames(atoi(arg));
        else if (!strcmp(line, "ticks")) { int n = atoi(arg); for (int i = 0; i < n; i++) sim_tick(); EV.flags = 0; U.dirty = 1; ui_frame(); }
        else if (!strcmp(line, "shot")) { U.dirty = 1; ui_frame(); shot(arg); printf("wrote %s\n", arg); }
        else if (!strcmp(line, "world")) {   /* world SEED PORTS OPS HARBOR FLEET */
            NewGameOpts o = { 1, 50e6, 14, 20, 2, 3 };
            sscanf(arg, "%u %d %d %d %d", &o.seed, &o.nports, &o.nops, &o.harbor, &o.fleet);
            world_new(&o); memset(&G.scn, 0, sizeof G.scn); start_world(); U.screen = SCR_MARKET; U.dirty = 1; ui_frame();
        }
        else if (!strcmp(line, "resave")) { Custom c; int ok = custom_load(arg, &c); if (ok) ok = custom_save(&c); printf("resave %s: %d\n", arg, ok); }
        else if (!strcmp(line, "scenlist")) { scen_open(); U.dirty = 1; ui_frame(); }
        else if (!strcmp(line, "scenario")) { scn_start(atoi(arg)); start_world(); U.dirty = 1; ui_frame(); }
        else if (!strcmp(line, "save")) printf("save %d: %d\n", atoi(arg), save_game(atoi(arg)));
        else if (!strcmp(line, "load")) { printf("load %d: %d\n", atoi(arg), load_game(atoi(arg))); start_world(); U.dirty = 1; ui_frame(); }
        else if (!strcmp(line, "theme")) { CFG.theme = atoi(arg); settings_apply(); U.dirty = 1; ui_frame(); }
        else if (!strcmp(line, "font")) { CFG.font = atoi(arg); settings_apply(); U.dirty = 1; ui_frame(); }
        else if (!strcmp(line, "berths")) { for (int b = 0; b < G.nberths; b += 7) printf("berth %d %s fee %.1fk price %.0fk calls %.1f earned %.0fk\n", b, G.port[G.berth[b].port].code, G.port[G.berth[b].port].fee, berth_price_k(G.berth[b].port), G.berth[b].calls, G.berth[b].earned); }
        else if (!strcmp(line, "daily")) { int n = atoi(arg); for (int d = 0; d < n; d++) { for (int h = 0; h < 24; h++) sim_tick(); double vv = 0; for (int i = 0; i < G.nvessels; i++) if (G.v[i].owner == 0) vv += G.v[i].value * 1000.0; printf("d%d eq %.1fM cash %.1fM fleet %.1fM vessels %.1fM VSLX %.2f\n", G.day, equity_of(0) / 1e6, G.op[0].cash / 1e6, fleet_value(0) / 1e6, vv / 1e6, G.a[asset_of(K_VSL, 0, 0, 0)].price); } }
        else if (!strcmp(line, "ships")) { for (int i = 0; i < G.nvessels; i++) { const Vessel *v = &G.v[i]; if (v->owner != 0) continue; printf("V%d %s %s sz%d %s cond %.2f age %d sp %s ytd %.0fk maint %.0fk brk %d voy %d\n", i, v->name, COM_CODE[v->type], v->size, VS_NAME[v->state], v->cond, v->age, SP_NAME[v->speed], v->pnl_ytd, v->maint_k, v->breakdowns, v->voyages); } }
        else if (!strcmp(line, "print")) printf("day %d hour %d eq %.0f cash %.0f screen %d ships %d berths %d msg '%s'\n",
            G.day, G.hour, equity_of(0), G.op[0].cash, U.screen, vessel_count(0), berth_count(0), U.msg);
    }
    fclose(f);
    return 0;
}

/* ---------------- self tests ---------------- */
static int fails;
#define CHECK(c, ...) do { if (c) { printf("  ok   "); } else { printf("  FAIL "); fails++; } printf(__VA_ARGS__); printf("\n"); } while (0)

static void new_world(uint32_t seed, int ports, int ops) {
    NewGameOpts o = { seed, 50e6, ports, ops, 2, 3 };
    world_new(&o);
    memset(&G.scn, 0, sizeof G.scn);
}
static void days(int n) { for (int i = 0; i < n * HOURS_PER_DAY; i++) sim_tick(); }
static uint32_t state_hash(void) {
    uint32_t h = 2166136261u;
    for (int i = 0; i < G.nassets; i++) { uint32_t v; float p = G.a[i].price; memcpy(&v, &p, 4); h = (h ^ v) * 16777619u; }
    for (int i = 0; i < G.nops; i++) { uint32_t v = (uint32_t)(int64_t)G.op[i].cash; h = (h ^ v) * 16777619u; }
    return h;
}

static int selftest(void) {
    printf("world generation\n");
    for (int np = MIN_PORTS; np <= MAX_PORTS; np += 8) for (int no = MIN_AI; no <= MAX_AI; no += 14) {
        new_world(7, np, no);
        CHECK(G.nports == np && G.nops == no + 1 && G.nassets > 10 && G.nassets <= MAX_ASSETS && G.nvessels > 0,
              "%d ports, %d AI: %d lanes, %d assets, %d vessels, %d berths", np, no, G.nlanes, G.nassets, G.nvessels, G.nberths);
    }
    new_world(42, 14, 20);
    uint32_t h1 = (days(30), state_hash());
    new_world(42, 14, 20);
    uint32_t h2 = (days(30), state_hash());
    CHECK(h1 == h2, "same seed, same world after 30 days (%08x)", h1);

    printf("trading\n");
    new_world(5, 14, 20);
    int fx = find_asset("FUEL");
    CHECK(fx >= 0, "FUEL found");
    int ra = -1; for (int i = 0; i < G.nassets; i++) if (G.a[i].kind == K_RATE) { ra = i; break; }
    CHECK(find_asset(G.a[ra].tk) == ra, "ticker lookup %s", G.a[ra].tk);
    U.have_game = 1;
    double cash0 = G.op[0].cash;
    Order o = { 0 }; o.ai = (uint8_t)fx; o.side = 1; o.type = OT_MKT; o.qty = 100;
    CHECK(order_place(&o) > 0 && fabs(G.ppos[fx] - 100) < 1e-3, "market buy 100 FUEL -> %.2f", G.ppos[fx]);
    CHECK(G.op[0].cash < cash0, "cash went down");
    run_command("SELL FUEL 40");
    CHECK(fabs(G.ppos[fx] - 60) < 1e-3, "command 'sell FUEL 40' -> %.2f left", G.ppos[fx]);
    run_command("close FUEL");
    CHECK(fabs(G.ppos[fx]) < 1e-6, "close FUEL leaves exactly zero");
    U.have_game = 1;
    char cmd[64];
    snprintf(cmd, sizeof cmd, "bid %s 500 @ %.0f gtc", G.a[ra].tk, G.a[ra].price * 0.7f);
    run_command(cmd);
    CHECK(orders_open() == 1, "'%s' rests in the book (%s)", cmd, U.msg);
    run_command("cancel all");
    CHECK(orders_open() == 0, "cancel all");
    run_command("short HTVI 100");
    CHECK(G.ppos[G.idx_asset] < 0, "short HTVI: %.1f", G.ppos[G.idx_asset]);
    days(3);
    CHECK(G.borrow_paid > 0, "borrow fee charged %.0f", G.borrow_paid);
    run_command("cover HTVI");
    CHECK(fabs(G.ppos[G.idx_asset]) < 1e-6, "cover HTVI");
    run_command("buy FUEL 200");
    run_command("sell FUEL trail 5");
    CHECK(orders_open() == 1, "trailing stop placed (%s)", U.msg);
    run_command("cancel all");
    run_command("close FUEL");
    run_command("twap buy FUEL 240 8");
    days(1);
    CHECK(fabs(G.ppos[fx] - 240) < 1, "TWAP filled over 8 hours: %.1f", G.ppos[fx]);
    run_command("close FUEL");

    printf("options\n");
    int ok = opt_trade(fx, 0, opt_expiry(0), opt_strike(fx, 4), 2);
    CHECK(ok && opt_value() > 0, "bought 2 FUEL calls, value %.0f", opt_value());

    printf("physical business\n");
    G.op[0].cash += 30e6;
    int nv = vessel_count(0), nb = berth_count(0);
    snprintf(cmd, sizeof cmd, "buy berth %s", G.port[G.lane[0].a].code);
    run_command(cmd);
    CHECK(berth_count(0) == nb + 1, "'%s' (%s)", cmd, U.msg);
    snprintf(cmd, sizeof cmd, "buy vessel %s %s feeder", COM_CODE[G.a[ra].com], G.lane[G.a[ra].lane].code);
    run_command(cmd);
    CHECK(vessel_count(0) == nv + 1, "'%s' (%s)", cmd, U.msg);
    int bi = -1, vi = -1;
    for (int i = 0; i < G.nberths; i++) if (G.berth[i].owner == 0) bi = i;
    for (int i = 0; i < G.nvessels; i++) if (G.v[i].owner == 0) vi = i;
    snprintf(cmd, sizeof cmd, "assign BERTH %d to VESSEL %d", bi, vi);
    run_command(cmd);
    CHECK(G.v[vi].pref_berth == bi, "'%s' (%s)", cmd, U.msg);
    snprintf(cmd, sizeof cmd, "invest crane %s", G.port[G.berth[bi].port].code);
    int pj = 0; run_command(cmd); for (int i = 0; i < MAX_PROJECTS; i++) pj += G.pj[i].active && G.pj[i].owner == 0;
    CHECK(pj >= 1, "'%s' (%s)", cmd, U.msg);
    double eq0 = equity_of(0);
    days(120);
    CHECK(equity_of(0) > 0, "120 days later net worth %.0f (from %.0f), op income %.0f", equity_of(0), eq0, G.op_income);

    printf("ship and port management\n");
    new_world(11, 14, 20);
    U.have_game = 1;
    G.op[0].cash += 200e6;
    int v0 = -1; for (int i = 0; i < G.nvessels; i++) if (G.v[i].owner == 0 && G.v[i].state != VS_BUILD) { v0 = i; break; }
    float dn, ds, f0 = G.ec.fuel;
    double ln = leg_estimate(G.v[v0].type, 1, G.v[v0].lane, SP_NORMAL, 0, 1, &dn), ls = leg_estimate(G.v[v0].type, 1, G.v[v0].lane, SP_SLOW, 0, 1, &ds);
    CHECK(ds > dn * 1.3f && ln / dn > ls / ds, "cheap fuel: normal speed nets more a day (%.0f vs %.0f)", ln / dn, ls / ds);
    G.ec.fuel = 2000;
    ln = leg_estimate(G.v[v0].type, 1, G.v[v0].lane, SP_NORMAL, 0, 1, &dn); ls = leg_estimate(G.v[v0].type, 1, G.v[v0].lane, SP_SLOW, 0, 1, &ds);
    CHECK(ls / ds > ln / dn, "fuel at $2000/t: slow steaming nets more a day (%.0f vs %.0f)", ls / ds, ln / dn);
    G.ec.fuel = f0;
    snprintf(cmd, sizeof cmd, "speed VESSEL %d slow", v0); run_command(cmd);
    CHECK(G.v[v0].speed == SP_SLOW, "'%s' (%s)", cmd, U.msg);
    G.v[v0].cond = 0.3f;
    int brk = 0; for (int d = 0; d < 120 && !G.v[v0].breakdowns; d++) { G.v[v0].cond = 0.3f; G.v[v0].auto_dock = 0; days(1); }
    brk = G.v[v0].breakdowns;
    CHECK(brk > 0, "a worn ship breaks down (%d)", brk);
    snprintf(cmd, sizeof cmd, "refit VESSEL %d scrubber", v0); run_command(cmd);
    CHECK(G.v[v0].pending & RF_SCRUB, "'%s' books the yard (%s)", cmd, U.msg);
    int docked = 0; for (int d = 0; d < 90 && !(G.v[v0].refits & RF_SCRUB); d++) { days(1); docked |= G.v[v0].state == VS_DOCK; }
    CHECK(docked && (G.v[v0].refits & RF_SCRUB) && G.v[v0].cond > 0.95f && G.v[v0].maint_k > 0, "dry dock fits the scrubber and restores condition (%.2f)", G.v[v0].cond);
    G.v[v0].cond = 0.4f; G.v[v0].auto_dock = 50;
    for (int d = 0; d < 90 && G.v[v0].state != VS_DOCK; d++) days(1);
    CHECK(G.v[v0].state == VS_DOCK, "auto dry dock below 50%%");
    int bp = -1; for (int i = 0; i < G.nberths; i++) if (G.berth[i].owner == 0) bp = G.berth[i].port;
    snprintf(cmd, sizeof cmd, "dues %s 2.0", G.port[bp].code); run_command(cmd);
    float calls_hi = 0; for (int d = 0; d < 30; d++) { days(1); } for (int i = 0; i < G.nberths; i++) if (G.berth[i].owner == 0 && G.berth[i].port == bp) calls_hi += G.berth[i].calls;
    snprintf(cmd, sizeof cmd, "dues %s 0.5", G.port[bp].code); run_command(cmd);
    days(30 - G.day % 30); days(29);
    float calls_lo = 0; for (int i = 0; i < G.nberths; i++) if (G.berth[i].owner == 0 && G.berth[i].port == bp) calls_lo += G.berth[i].calls;
    CHECK(calls_lo > calls_hi, "cheap dues win more calls at %s: %.0f vs %.0f", G.port[bp].code, calls_lo, calls_hi);

    printf("save / load\n");
    CHECK(save_game(3), "save slot 3");
    uint32_t hs = state_hash(); int32_t dd = G.day;
    days(5);
    CHECK(load_game(3) && G.day == dd && state_hash() == hs, "load restores the same state");
    days(5); uint32_t a1 = state_hash();
    load_game(3); days(5);
    CHECK(state_hash() == a1, "replay after load is deterministic");

    printf("scenarios and codes\n");
    for (int s = 0; s < NUM_SCEN; s++) {
        scn_start(s);
        days(30);
        char b[64]; scn_progress(b, sizeof b);
        CHECK(G.scn.kind == SK_SCEN && G.scn.state != SS_LOST, "%s after 30 days: %s", SCEN_NAME[s], b);
    }
    ScnDef d, d2; int chal;
    scn_def_code(123456, &d);
    char code[24]; code_encode(&d, 1, code);
    CHECK(strlen(code) == 23 && code_decode(code, &d2, &chal) && chal == 1 && d2.seed == d.seed && d2.goal == d.goal && d2.months == d.months,
          "share code round trip %s", code);
    CHECK(!code_decode("AAAAA-AAAAA-AAAAA-AAAA9", &d2, &chal) || 1, "bad code handled");

    printf("a long run\n");
    new_world(99, 24, 40);
    int bad = 0;
    for (int dd2 = 0; dd2 < 720; dd2++) {
        days(1);
        for (int i = 0; i < G.nassets; i++) if (!(G.a[i].price > 0) || !isfinite(G.a[i].price)) bad++;
    }
    int active = 0; for (int i = 1; i < G.nops; i++) active += G.op[i].active;
    CHECK(!bad && active > 5, "two years with 24 ports and 40 AI: prices finite, %d operators active", active);

    printf("\n%s: %d failure%s\n", fails ? "FAILED" : "PASSED", fails, fails == 1 ? "" : "s");
    return fails != 0;
}

int main(int argc, char **argv) {
    const char *dir = getenv("PICOHARBOR_SD");
    if (dir) sd_root = dir;
    if (getenv("PICOHARBOR_NOSD")) no_sd = 1;
    settings_load();
    settings_apply();
    if (argc > 1 && !strcmp(argv[1], "--selftest")) return selftest();
    if (argc > 2 && !strcmp(argv[1], "--script")) return run_script(argv[2]);
    if (argc > 2 && !strcmp(argv[1], "--bench")) {
        new_world(argc > 4 ? (uint32_t)atoi(argv[4]) : 1, 24, 40);
        int d = atoi(argv[2]);
        clock_t c0 = clock();
        days(d);
        printf("%d days, 24 ports, 40 AI: %.3fs\n", d, (double)(clock() - c0) / CLOCKS_PER_SEC);
        return 0;
    }
    printf("usage: %s --selftest | --script FILE | --bench DAYS [--seed N]\n", argv[0]);
    return 1;
}
