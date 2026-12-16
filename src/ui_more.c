/* Saves, Help and the menus: main menu, new game, settings. */
#include <string.h>
#include <stdio.h>
#include <math.h>
#include "ui.h"
#include "internal.h"
#ifndef PICOHARBOR_VERSION
#define PICOHARBOR_VERSION "dev"
#endif

/* ===================== SAVES (F9) ===================== */
void scr_saves(void) {
    gfx_rows(2, 1, C_BAR);
    char info[64]; plat_fs_info(info, sizeof info);
    gfx_text(0, 2, info, plat_fs_ready() ? C_HI : C_DN, C_BAR);
    gfx_rows(3, 1, C_PANEL);
    gfx_text(0, 3, " Slot      Day   Net worth    Game", C_DIM, C_PANEL);
    for (int s = 0; s < NUM_SAVE_SLOTS; s++) {
        int row = 4 + s * 2;
        if (s == U.ssel) gfx_rows(row, 2, C_SEL);
        int32_t d; double e; uint32_t seed;
        gfx_textf(1, row, s == 0 ? C_DIM : C_FG, -1, "%s", s == 0 ? "Autosave" : "");
        if (s) gfx_textf(1, row, C_FG, -1, "Slot %d", s);
        if (slot_info(s, &d, &e, &seed)) {
            char m[16], t[32] = ""; fmt_money(m, e);
            slot_title(s, t, sizeof t);
            gfx_textf(10, row, C_FG, -1, "%4d  %11s", d + 1, m);
            gfx_textf(30, row, C_DIM, -1, "%.22s", t);
            gfx_textf(10, row + 1, C_DIM, -1, "seed %u  %s", (unsigned)seed, slot_file(s));
        } else gfx_text(10, row, "empty", C_DIM, -1);
    }
    if (U.confirm_slot >= 0) gfx_textf(0, 23, C_ORANGE, -1, "Press %c again to %s slot %d", U.confirm_key, U.confirm_key == 'S' ? "overwrite" : "delete", U.confirm_slot);
}

int key_saves(int k) {
    if (k == K_UP) { U.ssel = (U.ssel + NUM_SAVE_SLOTS - 1) % NUM_SAVE_SLOTS; U.confirm_slot = -1; return 1; }
    if (k == K_DOWN) { U.ssel = (U.ssel + 1) % NUM_SAVE_SLOTS; U.confirm_slot = -1; return 1; }
    int32_t d; double e; uint32_t s;
    int used = slot_info(U.ssel, &d, &e, &s);
    if (k == K_ENTER) {
        if (!used) { ui_msg(C_DIM, "That slot is empty"); return 1; }
        cpu_boost();
        if (load_game(U.ssel)) { start_world(); U.screen = SCR_COMPANY; ui_msg(C_UP, "Loaded %s", slot_file(U.ssel)); }
        else ui_msg(C_DN, "Could not read %s", slot_file(U.ssel));
        return 1;
    }
    if (k == 's' || k == 'S') {
        if (!U.have_game) return 1;
        if (U.ssel == 0) { ui_msg(C_DIM, "Slot 0 is the autosave: pick 1-8"); return 1; }
        if (used && CFG.confirm_overwrite && !(U.confirm_slot == U.ssel && U.confirm_key == 'S')) { U.confirm_slot = U.ssel; U.confirm_key = 'S'; return 1; }
        U.confirm_slot = -1;
        int ok = ui_save(U.ssel);
        ui_msg(ok ? C_UP : C_DN, ok ? "Saved to %s" : "Could not save %s", slot_file(U.ssel));
        return 1;
    }
    if (k == 'd' || k == 'D') {
        if (!used) return 1;
        if (!(U.confirm_slot == U.ssel && U.confirm_key == 'D')) { U.confirm_slot = U.ssel; U.confirm_key = 'D'; return 1; }
        U.confirm_slot = -1;
        ui_msg(slot_delete(U.ssel) ? C_UP : C_DN, "Slot %d deleted", U.ssel);
        return 1;
    }
    if (k == 'n' || k == 'N') { U.screen = SCR_NEWGAME; U.ng_sel = 0; return 1; }
    return 0;
}

/* ===================== HELP (F1) ===================== */
static const char *const HELP[][21] = {
    { "PicoHarbor: run a shipping line",
      "",
      "Cargo piles up between port pairs every day. Design",
      "loops of 2-6 port calls, put ships on them, and they",
      "carry what waits for the stops ahead: paid when it",
      "is delivered. 3-15 AI rival lines chase the same",
      "cargo; a crowded pair pays less, an empty one more.",
      "",
      "Order ships at the yard or buy them second-hand,",
      "set their speed, dry dock and refit them, take",
      "contracts, own berths and invest in ports, borrow",
      "from the bank, set crew wages. Sandbox: no goals.",
      "",
      "Screens: 1 Company 2 Routes 3 Fleet 4 Yard 5 Deals",
      "6 Ports 7 Map 8 Rivals 9 Bank 0 News/log/economy",
      "Space pause/run, + - speed, . step 1 hour,",
      "F2 step a day, F3 a week, F5 quick save, F4 log,",
      "F9 saves, F1 help, M main menu.",
      ": or Tab opens the command line. Esc goes back.",
      "", "Page 1/4" },
    { "Getting started",
      "",
      "1. 2 Routes, N: add ports with A (try two hubs far",
      "   apart, e.g. SHA and RTM, plus one between).",
      "   The estimate shows what a ship would earn on it",
      "   with today's cargo; H and Z change the ship.",
      "   Enter saves the loop.",
      "2. A on the route list puts ships on it. Idle ships",
      "   cost crew and upkeep for nothing.",
      "3. Watch 3 Fleet: load %, condition, where each is.",
      "4. 5 Deals: contracts pay above spot but bill you",
      "   for cargo you do not carry. Take ones your loops",
      "   already call at both ends of (marked *).",
      "5. Grow: 4 Yard (newbuilds take 5-11 months), the",
      "   bank (9) lends up to 60% of your fleet's value.",
      "",
      "Hulls carry different cargo: container ships take",
      "TEU and some reefers, bulkers dry bulk, tankers",
      "liquids, reefers fruit and meat, multi-purpose and",
      "heavy-lift ships project cargo and some of the rest.", "Page 2/4" },
    { "Ships, ports and money",
      "",
      "Speed: slow steaming saves fuel (cube of speed) but",
      "each loop takes longer. Eco engines burn 15% less,",
      "fast ones are 8% quicker and thirstier.",
      "Condition falls at sea; under 55% ships break down",
      "(days lost, repair bills). Dry dock restores it and",
      "fits refits: scrubber (cheaper fuel), hull coating",
      "(less fuel and wear), cargo gear (faster in port).",
      "",
      "Ports: ships queue when all berths are busy. Your",
      "own berths come first and cost 30% of the dues;",
      "rivals pay your price at them. Investments take",
      "months: cranes, warehouse, dredging (deeper), rail.",
      "Ships bigger than a port's depth pay to lighter.",
      "",
      "Crew wages (9 Bank) drive morale: faster port work,",
      "fewer breakdowns. Under 30, crews may refuse to sail.",
      "60 days with negative cash and net worth: bankrupt.", "", "Page 3/4" },
    { "Commands, saves, settings",
      "",
      "route new SHA SIN RTM     route R2 SHA SIN JEA",
      "assign #3 R2   speed #3 eco   dock #3   layup #3",
      "refit #3 scrubber   sell #3   autodock #3 50",
      "order cont mid eco SHA    take C4    wage 3",
      "berth buy RTM   dues RTM 1.2   invest crane RTM",
      "borrow 10m   repay 5m   step 3d   clock 8   save 2",
      "Admin: start with a period, .help lists them",
      "Saves: PicoHarbor/save1-8.phs, autosave.phs.",
      "Settings: PicoHarbor/settings.config (S here).",
      "",
      "Events: storms slow ports, strikes stop them, canal",
      "closures add the long way round, tariffs and",
      "sanctions cut cargo, peak season adds it.",
      "0 News, V: the economy and what is coming.",
      "",
      "Header: date, clock, cash, net worth, month P&L,",
      "return, battery and the CPU dot (green = boosting).",
      "", "Page 4/4" },
};
#define NHELP (int)(sizeof HELP / sizeof HELP[0])

void scr_help(void) {
    if (U.hpage >= NHELP) U.hpage = 0;
    gfx_rows(2, 1, C_BAR);
    gfx_text(0, 2, HELP[U.hpage][0], C_HI, C_BAR);
    for (int i = 1; i < 21; i++) if (HELP[U.hpage][i]) gfx_text(0, 2 + i, HELP[U.hpage][i], i == 20 ? C_DIM : C_FG, -1);
}

int key_help(int k) {
    if (k == K_RIGHT || k == '>' || k == K_DOWN) { U.hpage = (U.hpage + 1) % NHELP; return 1; }
    if (k == K_LEFT || k == '<' || k == K_UP) { U.hpage = (U.hpage + NHELP - 1) % NHELP; return 1; }
    if (k == 's' || k == 'S') { U.back = U.screen; U.screen = SCR_SETTINGS; return 1; }
    return 0;
}

/* ===================== MAIN MENU ===================== */
static const char *const MENU[] = { "Continue", "New game", "Load game", "Settings", "Help" };
#define NMENU 5

static void draw_logo(void) {
    /* a harbour crane over the water */
    int cx = SCR_W / 2;
    for (int i = 0; i < 9; i++) gfx_fill(0, 88 + i * 3, SCR_W, 1, (i & 1) ? C_DARK : C_PANEL);
    gfx_fill(cx - 70, 30, 4, 58, C_HI);
    gfx_fill(cx - 90, 30, 120, 3, C_HI);
    gfx_line(cx - 68, 32, cx - 40, 60, C_HI);
    gfx_fill(cx + 10, 33, 1, 30, C_DIM);
    gfx_fill(cx + 4, 63, 14, 8, C_ORANGE);
    gfx_fill(cx - 20, 72, 90, 14, C_DN);
    gfx_fill(cx - 14, 66, 20, 6, C_CYAN); gfx_fill(cx + 8, 66, 20, 6, C_UP); gfx_fill(cx + 30, 66, 20, 6, C_MAG);
    for (int i = 0; i < 10; i++) gfx_char_scaled(cx - 60 + i * 12, 6, "PicoHarbor"[i], 2, C_FG);
}

void scr_menu(void) {
    draw_logo();
    gfx_text(10, 9, " ships, routes and ports: a shipping line", C_DIM, -1);
    int32_t d; double e; uint32_t s;
    int have_auto = slot_info(0, &d, &e, &s);
    for (int i = 0; i < NMENU; i++) {
        int row = 11 + i * 2;
        int dis = i == 0 && !U.have_game && !have_auto;
        if (i == U.menu_sel) { gfx_round(12 * CW, ROWY(row) - 1, 29 * CW, CH + 1, C_SEL); gfx_fill(12 * CW, ROWY(row), 2, CH - 1, C_HI); }
        gfx_text(14, row, MENU[i], dis ? C_DARK : i == U.menu_sel ? C_HI : C_FG, -1);
        if (i == 0 && !U.have_game && have_auto) { char m[16]; fmt_money(m, e); gfx_textf(30, row, C_DIM, -1, "day %d", d + 1); }
    }
    char info[64]; plat_fs_info(info, sizeof info);
    gfx_text(1, 24, info, C_DIM, -1);
    draw_keys(0, 25, "Up/Dn Ent:choose");
    gfx_textf(44, 25, C_DARK, -1, "v%s", PICOHARBOR_VERSION);
}

int key_menu(int k) {
    if (k == K_UP) { U.menu_sel = (U.menu_sel + NMENU - 1) % NMENU; return 1; }
    if (k == K_DOWN) { U.menu_sel = (U.menu_sel + 1) % NMENU; return 1; }
    if (k == K_ESC && U.have_game) { U.screen = SCR_COMPANY; return 1; }
    if (k != K_ENTER) return 0;
    switch (U.menu_sel) {
        case 0:
            if (U.have_game) { U.screen = SCR_COMPANY; return 1; }
            cpu_boost();
            if (load_game(0)) { start_world(); ui_msg(C_UP, "Autosave loaded"); }
            else ui_msg(C_DN, "No game to continue");
            return 1;
        case 1: U.screen = SCR_NEWGAME; U.ng_sel = 0; return 1;
        case 2: if (!U.have_game) { /* the saves list works from the menu too */ }
            U.screen = SCR_SAVES; if (!U.have_game) { U.have_game = 0; }
            return 1;
        case 3: U.back = SCR_MENU; U.screen = SCR_SETTINGS; return 1;
        case 4: U.screen = SCR_HELP; return 1;
    }
    return 0;
}

/* ===================== NEW GAME ===================== */
#define NNG 7
void scr_newgame(void) {
    ui_title("New game", "a fresh world from a seed", C_DIM);
    static const char *const L[NNG] = { "Seed", "Starting cash", "Ports (8-24)", "AI rival lines (3-15)", "Berths you own", "Ships you own", "Start" };
    for (int i = 0; i < NNG; i++) {
        int row = 3 + i * 2;
        if (i == U.ng_sel) gfx_rows(row, 1, C_SEL);
        gfx_text(2, row, L[i], i == NNG - 1 ? C_HI : C_FG, -1);
        char v[24] = "";
        switch (i) {
            case 0: snprintf(v, sizeof v, "%u", (unsigned)U.ng.seed); break;
            case 1: fmt_money(v, U.ng.cash); break;
            case 2: snprintf(v, sizeof v, "%d", U.ng.nports); break;
            case 3: snprintf(v, sizeof v, "%d", U.ng.nais); break;
            case 4: snprintf(v, sizeof v, "%d", U.ng.harbor); break;
            case 5: snprintf(v, sizeof v, "%d", U.ng.fleet); break;
        }
        gfx_text(30, row, v, C_HI, -1);
    }
    gfx_text(1, 19, "Same seed + same sizes = the same world.", C_DIM, -1);
    gfx_text(1, 20, "Defaults come from Settings > World.", C_DIM, -1);
    draw_keys(0, 25, "Up/Dn </>:change 0-9:seed R:random Ent Esc");
}

int key_newgame(int k) {
    if (k == K_ESC) { U.screen = SCR_MENU; return 1; }
    if (k == K_UP) { U.ng_sel = (U.ng_sel + NNG - 1) % NNG; return 1; }
    if (k == K_DOWN) { U.ng_sel = (U.ng_sel + 1) % NNG; return 1; }
    int d = k == K_LEFT ? -1 : k == K_RIGHT ? 1 : 0;
    if (U.ng_sel == 0) {
        if (k >= '0' && k <= '9') { U.ng.seed = U.ng.seed * 10 + (uint32_t)(k - '0'); if (U.ng.seed > 999999999u) U.ng.seed %= 1000000000u; return 1; }
        if (k == K_BS) { U.ng.seed /= 10; return 1; }
        if (k == 'r' || k == 'R') { U.ng.seed = 1 + hash32(plat_ms()) % 999999; return 1; }
    }
    if (d) {
        switch (U.ng_sel) {
            case 0: U.ng.seed += (uint32_t)d; break;
            case 1: U.ng_cash_i = (U.ng_cash_i + d + NUM_START_CASH - 1) % (NUM_START_CASH - 1); U.ng.cash = START_CASH[U.ng_cash_i]; break;
            case 2: U.ng.nports = clampi(U.ng.nports + d, MIN_PORTS, MAX_PORTS); break;
            case 3: U.ng.nais = clampi(U.ng.nais + d, MIN_AI, MAX_AI); break;
            case 4: U.ng.harbor = clampi(U.ng.harbor + d, 0, 6); break;
            case 5: U.ng.fleet = clampi(U.ng.fleet + d, 0, 6); break;
        }
        return 1;
    }
    if (k == K_ENTER) {
        if (U.ng_sel != NNG - 1) { U.ng_sel = NNG - 1; return 1; }
        cpu_boost();
        world_new(&U.ng);
        start_world();
        ui_msg(C_UP, "New world, seed %u. Space starts the clock.", (unsigned)G.seed);
        return 1;
    }
    return 0;
}

/* ===================== SETTINGS ===================== */
static const char *const SECT[5] = { "Look", "Sound", "System & clock", "Options", "World defaults" };

void scr_settings(void) {
    const SetItem *it; int n = settings_items(&it);
    ui_title("Settings", "saved to settings.config", C_DIM);
    if (U.set_sel >= n) U.set_sel = n - 1;
    /* rows: section headers interleaved */
    int rows = 0, sel_row = 0;
    static int line_item[96];
    int last = -1;
    for (int i = 0; i < n && rows < 96; i++) {
        if (it[i].section != last) { last = it[i].section; line_item[rows++] = -1 - last; }
        if (i == U.set_sel) sel_row = rows;
        line_item[rows++] = i;
    }
    if (sel_row < U.set_scroll + 1) U.set_scroll = sel_row > 0 ? sel_row - 1 : 0;
    if (sel_row >= U.set_scroll + 21) U.set_scroll = sel_row - 20;
    for (int r = 0; r < 22 && U.set_scroll + r < rows; r++) {
        int li = line_item[U.set_scroll + r], row = 2 + r;
        if (li < 0) { section(row, SECT[-1 - li]); continue; }
        const SetItem *s = &it[li];
        if (li == U.set_sel) hl_row(row, C_SEL);
        gfx_text(1, row, s->label, C_FG, -1);
        char v[32];
        int x = *s->v;
        if (s->v == &CFG.theme) snprintf(v, sizeof v, "%s", theme_name(x));
        else if (s->v == &CFG.accent) snprintf(v, sizeof v, "%s", accent_name(x));
        else if (s->v == &CFG.updown) snprintf(v, sizeof v, "%s", updown_name(x));
        else if (s->v == &CFG.currency) snprintf(v, sizeof v, "%s", currency_name(x));
        else if (s->v == &CFG.custom_cash) fmt_money(v, x);
        else if (s->names) snprintf(v, sizeof v, "%s", s->names[x]);
        else snprintf(v, sizeof v, "%d", x);
        gfx_text(27, row, v, C_HI, -1);
    }
    draw_keys(0, 25, "Up/Dn </>:change Esc:save & back");
}

int key_settings(int k) {
    const SetItem *it; int n = settings_items(&it);
    if (k == K_UP) { U.set_sel = (U.set_sel + n - 1) % n; return 1; }
    if (k == K_DOWN) { U.set_sel = (U.set_sel + 1) % n; return 1; }
    if (k == K_PGDN) { U.set_sel = U.set_sel + 10 < n ? U.set_sel + 10 : n - 1; return 1; }
    if (k == K_PGUP) { U.set_sel = U.set_sel > 10 ? U.set_sel - 10 : 0; return 1; }
    if (k == K_LEFT || k == K_RIGHT || k == K_ENTER) {
        const SetItem *s = &it[U.set_sel];
        int d = k == K_LEFT ? -1 : 1;
        if (s->v == &CFG.custom_cash) {
            long long v = *s->v; v = d > 0 ? v * 2 : v / 2;
            *s->v = (int)(v < s->lo ? s->lo : v > s->hi ? s->hi : v);
        } else {
            int v = *s->v + d;
            if (v > s->hi) v = s->lo;
            if (v < s->lo) v = s->hi;
            *s->v = v;
        }
        settings_apply();
        features_changed();
        if (s->v == &CFG.speed) U.speed = CFG.speed;
        if (s->v == &CFG.volume || s->v == &CFG.sound) game_sfx(SFX_FILL);
        return 1;
    }
    if (k == K_ESC || k == K_BS) {
        int ok = settings_save();
        U.ng.nports = CFG.ports; U.ng.nais = CFG.operators; U.ng.harbor = CFG.harbor; U.ng.fleet = CFG.fleet;
        U.ng_cash_i = CFG.start_cash == CASH_CUSTOM ? 3 : CFG.start_cash; U.ng.cash = start_cash_value(CFG.start_cash);
        U.screen = U.back == SCR_MENU || !U.have_game ? SCR_MENU : SCR_HELP;
        ui_msg(ok ? C_UP : C_DIM, ok ? "Settings saved" : "Settings kept for this session (no SD card)");
        return 1;
    }
    return 0;
}
