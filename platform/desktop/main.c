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
    char cmd[600]; snprintf(cmd, sizeof cmd, "mkdir -p %s/PicoHarbor", sd_root);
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
        else if (!strcmp(line, "world")) {   /* world SEED PORTS RIVALS HARBOR FLEET */
            NewGameOpts o = { 1, 50e6, 14, 6, 2, 3 };
            sscanf(arg, "%u %d %d %d %d", &o.seed, &o.nports, &o.nais, &o.harbor, &o.fleet);
            world_new(&o); start_world(); U.dirty = 1; ui_frame();
        }
        else if (!strcmp(line, "screen")) { U.screen = atoi(arg); U.dirty = 1; ui_frame(); }
        else if (!strcmp(line, "save")) printf("save %d: %d\n", atoi(arg), save_game(atoi(arg)));
        else if (!strcmp(line, "load")) { printf("load %d: %d\n", atoi(arg), load_game(atoi(arg))); start_world(); U.dirty = 1; ui_frame(); }
        else if (!strcmp(line, "theme")) { CFG.theme = atoi(arg); settings_apply(); U.dirty = 1; ui_frame(); }
        else if (!strcmp(line, "font")) { CFG.font = atoi(arg); settings_apply(); U.dirty = 1; ui_frame(); }
        else if (!strcmp(line, "days")) { int n = atoi(arg); for (int i = 0; i < n * HOURS_PER_DAY; i++) sim_tick(); EV.flags = 0; U.dirty = 1; ui_frame(); }
        else if (!strcmp(line, "ships")) {
            for (int i = 0; i < G.nships; i++) { const Ship *v = &G.s[i]; if (v->owner != 0) continue;
                printf("#%d %s %s %s %s cond %.2f age %d sp %s ytd %.0fk load %.2f brk %d calls %d\n", my_ship_no(i), v->name, HT_CODE[v->hull], SZ_NAME[v->size], VS_NAME[v->state], v->cond, v->age, SP_NAME[v->speed], v->pnl_ytd, v->load, v->breakdowns, v->voyages); } }
        else if (!strcmp(line, "print")) printf("day %d hour %d nw %.0f cash %.0f screen %d ships %d routes %d berths %d msg '%s'\n",
            G.day, G.hour, net_worth(0), G.co[0].cash, U.screen, my_ships(), my_routes(), berth_count(0), U.msg);
    }
    fclose(f);
    return 0;
}

/* ---------------- self tests ---------------- */
static int fails;
#define CHECK(c, ...) do { if (c) { printf("  ok   "); } else { printf("  FAIL "); fails++; } printf(__VA_ARGS__); printf("\n"); } while (0)

static void new_world(uint32_t seed, int ports, int ais) {
    NewGameOpts o = { seed, 50e6, ports, ais, 2, 3 };
    world_new(&o);
    U.have_game = 1;
}
static void days(int n) { for (int i = 0; i < n * HOURS_PER_DAY; i++) { sim_tick(); EV.flags = 0; } }
static uint32_t state_hash(void) {
    uint32_t h = 2166136261u;
    for (int i = 0; i < G.ncos; i++) { uint32_t v = (uint32_t)(int64_t)G.co[i].cash; h = (h ^ v) * 16777619u; }
    for (int i = 0; i < G.nships; i++) { uint32_t v; memcpy(&v, &G.s[i].cond, 4); h = (h ^ v ^ G.s[i].port) * 16777619u; }
    return h;
}

static int selftest(void) {
    char cmd[80];
    printf("world generation\n");
    for (int np = MIN_PORTS; np <= MAX_PORTS; np += 8) for (int na = MIN_AI; na <= MAX_AI; na += 12) {
        new_world(7, np, na);
        int ok = 1;
        for (int i = 0; i < G.nports; i++) for (int j = 0; j < G.nports; j++) if (i != j && !(port_dist(i, j) > 50 && port_dist(i, j) < 20000)) ok = 0;
        CHECK(G.nports == np && G.ncos == na + 1 && G.nships > na && ok, "%d ports, %d rivals: %d ships, %d berths, distances sane", np, na, G.nships, G.nberths);
    }
    new_world(42, 14, 6);
    CHECK(port_dist(find_port("SHA"), find_port("RTM")) > 9000 && port_dist(find_port("SHA"), find_port("RTM")) < 13000, "SHA-RTM %.0f nm", port_dist(find_port("SHA"), find_port("RTM")));
    uint32_t h1 = (days(30), state_hash());
    new_world(42, 14, 6);
    uint32_t h2 = (days(30), state_hash());
    CHECK(h1 == h2, "same seed, same world after 30 days (%08x)", h1);

    printf("routes and cargo\n");
    new_world(5, 14, 6);
    run_command("route new SHA SIN RTM");
    CHECK(my_routes() == 1, "'route new SHA SIN RTM' (%s)", U.msg);
    for (int k = 1; k <= my_ships(); k++) { snprintf(cmd, sizeof cmd, "assign #%d R1", k); run_command(cmd); }
    int on = 0; for (int i = 0; i < G.nships; i++) on += G.s[i].owner == 0 && G.s[i].route == my_route(0);
    CHECK(on == my_ships(), "all %d ships assigned", on);
    days(60);
    int calls = 0; float load = 0; for (int i = 0; i < G.nships; i++) if (G.s[i].owner == 0) { calls += G.s[i].voyages; load += G.s[i].load; }
    CHECK(calls >= 6 && G.co[0].pl_lm[PL_REV] + G.co[0].pl_m[PL_REV] > 0, "60 days: %d port calls, revenue %.1fM", calls, (G.co[0].pl_lm[PL_REV] + G.co[0].pl_m[PL_REV]) / 1e6);
    CHECK(G.co[0].pl_lm[PL_FUEL] < 0 && G.co[0].pl_lm[PL_CREW] < 0 && G.co[0].pl_lm[PL_PORT] < 0, "fuel, crew and dues are paid");
    uint8_t st[3] = { (uint8_t)find_port("SHA"), (uint8_t)find_port("SIN"), (uint8_t)find_port("RTM") };
    float dn, ds;
    float f0 = G.ec.fuel; G.ec.fuel = 300;
    double en = route_estimate(0, st, 3, HT_CONT, SZ_FEEDER, EN_STANDARD, SP_NORMAL, &dn);
    double es = route_estimate(0, st, 3, HT_CONT, SZ_FEEDER, EN_STANDARD, SP_SLOW, &ds);
    CHECK(ds > dn * 1.2f && en / dn > es / ds, "fuel at $300/t: normal speed nets more a day (%.0f vs %.0f)", en / dn, es / ds);
    G.ec.fuel = 2000;
    en = route_estimate(0, st, 3, HT_CONT, SZ_FEEDER, EN_STANDARD, SP_NORMAL, &dn);
    es = route_estimate(0, st, 3, HT_CONT, SZ_FEEDER, EN_STANDARD, SP_SLOW, &ds);
    CHECK(es / ds > en / dn, "fuel at $2000/t: slow steaming nets more a day (%.0f vs %.0f)", es / ds, en / dn);
    G.ec.fuel = f0;
    int o = find_port("SHA"), d = find_port("RTM");
    float r0 = spot_rate(o, d, CG_CNTN);
    float off = G.offer[o][d][CG_CNTN]; G.offer[o][d][CG_CNTN] = off + G.gen[o][d][CG_CNTN] * 3;
    CHECK(spot_rate(o, d, CG_CNTN) < r0, "more ships on a pair lower its rate (%.0f -> %.0f)", r0, spot_rate(o, d, CG_CNTN));
    G.offer[o][d][CG_CNTN] = off;

    printf("contracts\n");
    int ci = -1;
    for (int i = 0; i < MAX_CONTRACTS; i++) G.ct[i].active = 0;
    Contract *ct = &G.ct[0];
    memset(ct, 0, sizeof *ct);
    ct->active = 1; ct->owner = -1; ct->kind = CT_VOLUME; ct->from = (uint8_t)o; ct->to = (uint8_t)d; ct->cargo = CG_CNTN;
    ct->units = 300; ct->rate = spot_rate(o, d, CG_CNTN) * 1.1f; ct->penalty = 100; ct->end = 90; ct->start = (int16_t)(G.day + 10);
    run_command("take C1");
    ci = 0;
    CHECK(G.ct[ci].owner == 0, "'take C1' (%s)", U.msg);
    days(60);
    CHECK(G.ct[ci].delivered > 0, "volume contract SHA>RTM: %.0f TEU delivered, backlog %.0f", G.ct[ci].delivered, G.ct[ci].backlog);

    printf("ships: speed, wear, dry dock, refits\n");
    int v0 = my_ship(0);
    snprintf(cmd, sizeof cmd, "speed #1 slow"); run_command(cmd);
    CHECK(G.s[v0].speed == SP_SLOW, "'%s' (%s)", cmd, U.msg);
    G.s[v0].auto_dock = 0;
    int brk0 = G.s[v0].breakdowns;
    for (int dd = 0; dd < 150 && G.s[v0].breakdowns == brk0; dd++) { G.s[v0].cond = 0.3f; days(1); }
    CHECK(G.s[v0].breakdowns > brk0, "a worn ship breaks down (%d)", G.s[v0].breakdowns);
    run_command("refit #1 scrubber");
    CHECK(G.s[v0].pending & RF_SCRUB, "'refit #1 scrubber' books the yard (%s)", U.msg);
    int docked = 0; for (int dd = 0; dd < 120 && !(G.s[v0].refits & RF_SCRUB); dd++) { days(1); docked |= G.s[v0].state == VS_DOCK; }
    CHECK(docked && (G.s[v0].refits & RF_SCRUB) && G.s[v0].cond > 0.95f, "dry dock fits the scrubber and restores condition (%.2f)", G.s[v0].cond);
    G.s[v0].cond = 0.4f; G.s[v0].auto_dock = 50;
    for (int dd = 0; dd < 120 && G.s[v0].state != VS_DOCK; dd++) days(1);
    CHECK(G.s[v0].state == VS_DOCK, "auto dry dock below 50%%");

    printf("shipyard and second-hand\n");
    G.co[0].cash += 200e6;
    double c0 = G.co[0].cash;
    int n0 = my_ships();
    run_command("order bulk mid eco SIN");
    int nb = -1; for (int i = 0; i < G.nships; i++) if (G.s[i].owner == 0 && G.s[i].state == VS_BUILD) nb = i;
    double price = newbuild_price_k(HT_BULK, SZ_MID, EN_ECO, 0) * 1000.0;
    CHECK(my_ships() == n0 + 1 && nb >= 0 && fabs(c0 - G.co[0].cash - price * 0.3) < 1, "'order bulk mid eco SIN': 30%% deposit (%s)", U.msg);
    days(newbuild_days(SZ_MID) + 2);
    CHECK(G.s[nb].state != VS_BUILD && G.s[nb].port == find_port("SIN"), "delivered at SIN after %d days", newbuild_days(SZ_MID));
    int si = -1; for (int i = 0; i < MAX_FORSALE; i++) if (G.sale[i].active) { si = i; break; }
    n0 = my_ships();
    CHECK(si >= 0 && sale_buy(0, si) && my_ships() == n0 + 1, "bought a second-hand ship");

    printf("ports and berths\n");
    new_world(11, 14, 10);
    G.co[0].cash += 300e6;
    int hub = -1; float best = 0;
    for (int p = 0; p < G.nports; p++) if (G.port[p].calls_avg >= best) { best = G.port[p].calls_avg; hub = p; }
    days(40);
    for (int p = 0; p < G.nports; p++) if (G.port[p].calls_avg > best) { best = G.port[p].calls_avg; hub = p; }
    int nb0 = berth_count(0);
    snprintf(cmd, sizeof cmd, "berth buy %s", G.port[hub].code); run_command(cmd);
    run_command(cmd);
    CHECK(berth_count(0) == nb0 + 2, "'%s' twice (%s)", cmd, U.msg);
    snprintf(cmd, sizeof cmd, "dues %s 3", G.port[hub].code); run_command(cmd);
    days(30 - G.day % 30); days(29);
    float hi = 0, lo = 0, earn_lo = 0;
    for (int b = 0; b < G.nberths; b++) if (G.berth[b].owner == 0 && G.berth[b].port == hub) hi += G.berth[b].calls;
    snprintf(cmd, sizeof cmd, "dues %s 0.5", G.port[hub].code); run_command(cmd);
    days(1); days(29);
    for (int b = 0; b < G.nberths; b++) if (G.berth[b].owner == 0 && G.berth[b].port == hub) { lo += G.berth[b].calls; earn_lo += G.berth[b].earned; }
    CHECK(lo > hi, "cheap dues win more rival calls at %s: %.0f vs %.0f", G.port[hub].code, lo, hi);
    int cr = G.port[hub].cranes;
    snprintf(cmd, sizeof cmd, "invest crane %s", G.port[hub].code); run_command(cmd);
    days(project_days(PJ_CRANE) + 1);
    CHECK(G.port[hub].cranes == cr + 2, "'%s' adds cranes after %d days", cmd, project_days(PJ_CRANE));

    printf("bank and crew\n");
    double loan0 = G.co[0].loan;
    run_command("borrow 10m");
    CHECK(fabs(G.co[0].loan - loan0 - 10e6) < 1, "'borrow 10m' (%s)", U.msg);
    days(31);
    CHECK(G.co[0].pl_lm[PL_INTEREST] < 0, "interest charged %.0f", G.co[0].pl_lm[PL_INTEREST]);
    run_command("repay 10m");
    CHECK(G.co[0].loan < loan0 + 1, "'repay 10m'");
    run_command("wage 4");
    float m0 = G.co[0].morale; days(30);
    CHECK(G.co[0].wage == 4 && G.co[0].morale > m0, "premium wages lift morale %.0f -> %.0f", m0, G.co[0].morale);

    printf("admin commands\n");
    run_command(".cash 123m");
    CHECK(fabs(G.co[0].cash - 123e6) < 1, "'.cash 123m' (%s)", U.msg);
    int ns = my_ships(); run_command(".ship tank large RTM");
    CHECK(my_ships() == ns + 1, "'.ship tank large RTM' (%s)", U.msg);
    run_command(".event canal suez 10");
    CHECK(G.ec.choke[CK_SUEZ] > 0, "'.event canal suez 10' closes Suez");
    run_command(".clear");
    CHECK(G.ec.choke[CK_SUEZ] == 0, "'.clear' reopens it");
    int day0 = G.day; run_command(".day 1000");
    CHECK(G.day == 999 || G.game_over, "'.day 1000' runs the clock from day %d", day0 + 1);
    run_command(".nonsense");
    CHECK(strstr(U.msg, "Unknown") != NULL, "unknown admin command reported");

    printf("save / load\n");
    CHECK(save_game(3), "save slot 3");
    uint32_t hs = state_hash(); int32_t dd = G.day;
    days(5);
    CHECK(load_game(3) && G.day == dd && state_hash() == hs, "load restores the same state");
    days(5); uint32_t a1 = state_hash();
    load_game(3); days(5);
    CHECK(state_hash() == a1, "replay after load is deterministic");

    printf("a long run\n");
    new_world(99, 24, 15);
    int bad = 0;
    for (int d2 = 0; d2 < 720; d2++) {
        days(1);
        for (int i = 0; i < G.ncos; i++) if (!isfinite(G.co[i].cash)) bad++;
        for (int i = 0; i < G.nships; i++) if (G.s[i].owner >= 0 && !(G.s[i].cond >= 0 && G.s[i].cond <= 1)) bad++;
    }
    int active = 0, ships = 0, routes = 0;
    for (int i = 1; i < G.ncos; i++) active += G.co[i].active;
    for (int i = 0; i < G.nships; i++) ships += G.s[i].owner > 0;
    for (int r = 0; r < MAX_ROUTES; r++) routes += G.r[r].active;
    CHECK(!bad && active == 15 && ships > 30 && routes > 10, "two years, 24 ports, 15 rivals: %d rival ships on %d routes", ships, routes);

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
        new_world(argc > 4 ? (uint32_t)atoi(argv[4]) : 1, 24, 15);
        int d = atoi(argv[2]);
        clock_t c0 = clock();
        days(d);
        printf("%d days, 24 ports, 15 rivals: %.3fs\n", d, (double)(clock() - c0) / CLOCKS_PER_SEC);
        return 0;
    }
    printf("usage: %s --selftest | --script FILE | --bench DAYS [--seed N]\n", argv[0]);
    return 1;
}
