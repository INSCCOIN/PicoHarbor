/* Scenarios and challenges: the picker, the goal screen (F6) and the
 * on-device editor for custom scenarios. Same flow as PicoMarket. */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include "ui.h"
#include "internal.h"

static char files[MAX_CUSTOM][CUSTOM_NAME + 6];
static int nfiles;
static Custom ed;                       /* the scenario being edited */
static char ed_orig[CUSTOM_NAME + 6];   /* its file before a rename */
static int confirm_del = -1;

enum { ROW_RANDOM = NUM_SCEN, ROW_CODE, ROW_SHARE, ROW_NEW, ROW_FILES };

void scen_open(void) {
    nfiles = plat_fs_ready() ? custom_list(files, MAX_CUSTOM) : 0;
    U.scn_typing = 0;
    confirm_del = -1;
    U.screen = SCR_SCEN;
}

static void begin(void) {
    start_world();
    char t[48]; scn_title(t, sizeof t);
    U.screen = SCR_GOAL;
    G.scn.seen = 1;
    ui_msg(C_UP, "%s: Space starts the clock", t);
}

static void scen_desc(int row, int r) {
    if (row < NUM_SCEN) {
        for (int i = 0; i < 4; i++) gfx_text(1, r + i, SCEN_DESC[row][i], C_FG, -1);
        if (REC.stried[row]) gfx_textf(1, r + 4, C_DIM, -1, "Tried %u, won %u%s", REC.stried[row], REC.sdone[row], REC.sdone[row] ? "" : "");
        if (REC.sdone[row]) gfx_textf(22, r + 4, C_UP, -1, "best %+.1f%%", REC.best[row]);
        return;
    }
    switch (row) {
        case ROW_RANDOM: gfx_text(1, r, "A challenge from a random 6-digit code.", C_FG, -1);
            gfx_text(1, r + 1, "World, conditions, goal and rules all come", C_FG, -1);
            gfx_text(1, r + 2, "from the code, so friends can play the same.", C_FG, -1);
            gfx_textf(1, r + 4, C_DIM, -1, "Challenges played %u, won %u", REC.cplayed, REC.cwon); return;
        case ROW_CODE: gfx_text(1, r, "Type a 6-digit challenge code.", C_FG, -1); return;
        case ROW_SHARE: gfx_text(1, r, "Type a 23-character share code from a", C_FG, -1);
            gfx_text(1, r + 1, "friend's custom scenario (dashes optional).", C_FG, -1); return;
        case ROW_NEW: gfx_text(1, r, "Design your own: world, conditions, goal,", C_FG, -1);
            gfx_textf(1, r + 1, C_FG, -1, "time limit and rules. Up to %d files in", MAX_CUSTOM);
            gfx_text(1, r + 2, "PicoHarbor/Challenges/.", C_FG, -1); return;
    }
    Custom c;
    if (custom_load(files[row - ROW_FILES], &c)) {
        gfx_text(1, r, c.desc[0][0] ? c.desc[0] : "(no description)", C_FG, -1);
        gfx_text(1, r + 1, c.desc[1], C_FG, -1);
        char code[24]; code_encode(&c.d, c.chal, code);
        gfx_textf(1, r + 2, C_DIM, -1, "%s, %d months, target %d", GOAL_NAME[c.d.goal % NUM_GOAL], c.d.months, c.d.target);
        gfx_textf(1, r + 3, C_HI, -1, "Code %s", code);
        gfx_textf(1, r + 4, C_DIM, -1, "Tried %u, won %u", c.tried, c.won);
        if (c.won) gfx_textf(24, r + 4, C_UP, -1, "best %+.1f%%", c.best);
    }
}

void scr_scen(void) {
    ui_title("Scenarios & challenges", "", C_DIM);
    int n = ROW_FILES + nfiles;
    if (U.scn_sel >= n) U.scn_sel = n - 1;
    if (U.scn_sel < 0) U.scn_sel = 0;
    if (U.scn_sel < U.scn_scroll) U.scn_scroll = U.scn_sel;
    if (U.scn_sel >= U.scn_scroll + 14) U.scn_scroll = U.scn_sel - 13;
    for (int r = 0; r < 14 && U.scn_scroll + r < n; r++) {
        int i = U.scn_scroll + r, row = 2 + r;
        if (i == U.scn_sel) hl_row(row, C_SEL);
        if (i < NUM_SCEN) {
            gfx_textf(1, row, C_FG, -1, "%d. %s", i + 1, SCEN_NAME[i]);
            if (REC.sdone[i]) gfx_text(40, row, "done", C_UP, -1);
        } else if (i == ROW_RANDOM) gfx_text(1, row, "Random challenge", C_HI, -1);
        else if (i == ROW_CODE) gfx_text(1, row, "Challenge by code...", C_HI, -1);
        else if (i == ROW_SHARE) gfx_text(1, row, "Play a share code...", C_HI, -1);
        else if (i == ROW_NEW) gfx_text(1, row, "+ New custom scenario", C_CYAN, -1);
        else gfx_textf(1, row, C_FG, -1, "  %s", files[i - ROW_FILES]);
    }
    section(16, " About");
    if (U.scn_typing) {
        gfx_textf(1, 17, C_FG, -1, "%s:", U.scn_sel == ROW_CODE ? "Challenge code" : "Share code");
        gfx_textf(1, 18, C_HI, -1, "%s_", U.scn_code);
        gfx_text(1, 20, "Enter: play  Esc: cancel", C_DIM, -1);
    } else scen_desc(U.scn_sel, 17);
    if (confirm_del >= 0) gfx_text(0, 23, "Press D again to delete this file", C_ORANGE, -1);
    draw_keys(0, 25, U.scn_sel >= ROW_FILES ? "Ent:play E:edit D:del Esc" : "Up/Dn Ent:play Esc:back");
}

int key_scen(int k) {
    int n = ROW_FILES + nfiles;
    if (U.scn_typing) {
        int len = (int)strlen(U.scn_code), max = U.scn_sel == ROW_CODE ? 6 : 23;
        if (k == K_ESC) { U.scn_typing = 0; return 1; }
        if (k == K_BS) { if (len) U.scn_code[len - 1] = 0; return 1; }
        if (k == K_ENTER) {
            U.scn_typing = 0;
            cpu_boost();
            if (U.scn_sel == ROW_CODE) {
                if (len == 0) return 1;
                scn_challenge((uint32_t)strtoul(U.scn_code, NULL, 10) % 1000000u);
                begin();
            } else {
                ScnDef d; int chal;
                if (!code_decode(U.scn_code, &d, &chal)) { ui_msg(C_DN, "That share code is not valid"); game_sfx(SFX_ERROR); return 1; }
                (void)chal;
                scn_build(&d, SK_CHAL, 0);
                begin();
            }
            return 1;
        }
        if (len < max && k < 127 && (isalnum(k) || k == '-')) {
            if (U.scn_sel == ROW_CODE && !isdigit(k)) return 1;
            U.scn_code[len] = (char)toupper(k); U.scn_code[len + 1] = 0;
        }
        return 1;
    }
    if (k == K_UP) { U.scn_sel = (U.scn_sel + n - 1) % n; confirm_del = -1; return 1; }
    if (k == K_DOWN) { U.scn_sel = (U.scn_sel + 1) % n; confirm_del = -1; return 1; }
    if (k == K_ESC || k == K_BS) { U.screen = U.have_game ? SCR_MARKET : SCR_MENU; return 1; }
    if (k == K_ENTER) {
        cpu_boost();
        if (U.scn_sel < NUM_SCEN) { scn_start(U.scn_sel); begin(); }
        else if (U.scn_sel == ROW_RANDOM) { scn_challenge(scn_random_code()); begin(); }
        else if (U.scn_sel == ROW_CODE || U.scn_sel == ROW_SHARE) { U.scn_typing = 1; U.scn_code[0] = 0; }
        else if (U.scn_sel == ROW_NEW) { custom_defaults(&ed); ed_orig[0] = 0; U.ed_custom = 0; U.ed_sel = 0; U.screen = SCR_EDIT; }
        else {
            Custom c;
            const char *f = files[U.scn_sel - ROW_FILES];
            if (!custom_load(f, &c)) { ui_msg(C_DN, "Could not read %s", f); return 1; }
            snprintf(SCN_NEXT_FILE, sizeof SCN_NEXT_FILE, "%s", f);
            scn_build(&c.d, SK_CUSTOM, 0);
            begin();
        }
        return 1;
    }
    if (U.scn_sel >= ROW_FILES) {
        const char *f = files[U.scn_sel - ROW_FILES];
        if (k == 'e' || k == 'E') {
            if (!custom_load(f, &ed)) return 1;
            snprintf(ed_orig, sizeof ed_orig, "%s", f);
            U.ed_custom = 1; U.ed_sel = 0; U.screen = SCR_EDIT;
            return 1;
        }
        if (k == 'd' || k == 'D') {
            if (confirm_del != U.scn_sel) { confirm_del = U.scn_sel; return 1; }
            confirm_del = -1;
            ui_msg(custom_delete(f) ? C_UP : C_DN, "Deleted %s", f);
            nfiles = custom_list(files, MAX_CUSTOM);
            return 1;
        }
    }
    return 0;
}

/* ===================== GOAL (F6) ===================== */
void scr_goal(void) {
    char t[48], b[64];
    scn_title(t, sizeof t);
    gfx_rows(2, 1, C_BAR);
    gfx_text(0, 2, t, C_HI, C_BAR);
    if (!G.scn.kind) {
        gfx_text(1, 4, "Free play: no goal, no time limit.", C_FG, -1);
        gfx_text(1, 6, "Pick a scenario or challenge from the main", C_DIM, -1);
        gfx_text(1, 7, "menu (M) to play for a goal.", C_DIM, -1);
        gfx_text(1, 9, "S: save this world as a custom scenario", C_DIM, -1);

        return;
    }
    const Scn *s = &G.scn;
    int r = 4;
    if (s->kind == SK_SCEN) for (int i = 0; i < 4; i++) gfx_text(1, r++, SCEN_DESC[s->id][i], C_FG, -1);
    r++;
    scn_goal_text(b, sizeof b);
    gfx_textf(1, r++, C_HI, -1, "Goal: %s", b);
    int left = s->end_day - G.day;
    gfx_textf(1, r++, C_FG, -1, "Time: %d months, %d days left", s->def.months, left > 0 ? left : 0);
    scn_restr_text(b, sizeof b);
    gfx_textf(1, r++, C_FG, -1, "Rules: %s", b);
    r++;
    int st = scn_progress(b, sizeof b);
    gfx_text(1, r++, b, st > 0 ? C_UP : st < 0 ? C_DN : C_HI, -1);
    float frac = s->end_day > 0 ? (float)G.day / s->end_day : 0;
    draw_bar(1, r++, 40, frac, C_CYAN);
    r++;
    if (s->state == SS_WON) gfx_text(1, r++, "GOAL COMPLETE!", C_UP, -1);
    else if (s->state == SS_LOST) gfx_text(1, r++, s->why == 2 ? "Failed: net worth fell too far" : "Failed: time ran out", C_DN, -1);
    if (s->state != SS_RUNNING) gfx_text(1, r++, "You can keep playing as free play.", C_DIM, -1);
    if (s->admin) gfx_text(1, r++, "Unranked: admin commands were used", C_ORANGE, -1);
    if (s->kind == SK_CHAL && s->code) gfx_textf(1, r++, C_DIM, -1, "Challenge code %06u", (unsigned)s->code);
    char code[24]; code_encode(&s->def, s->kind == SK_CHAL, code);
    gfx_textf(1, r++, C_DIM, -1, "Share code %s", code);

}

int key_goal(int k) {
    if (k == 's' || k == 'S') {
        custom_defaults(&ed);
        if (G.scn.kind) {
            ed.d = G.scn.def;
            ed.chal = G.scn.kind == SK_CHAL;
            char t[48]; scn_title(t, sizeof t);
            const char *p = strchr(t, ':'); p = p ? p + 2 : t;
            snprintf(ed.name, sizeof ed.name, "%.19s", p);
        } else {
            ed.d.seed = G.seed; ed.d.nports = G.nports; ed.d.nops = (uint8_t)(G.nops - 1);
            ed.d.cash = (float)G.start_cash;
        }
        ed_orig[0] = 0; U.ed_custom = 0; U.ed_sel = 0;
        U.screen = SCR_EDIT;
        return 1;
    }
    if (k == K_ESC || k == K_BS || k == K_ENTER || k == K_F6) { U.screen = U.have_game ? SCR_MARKET : SCR_MENU; return 1; }
    return 0;
}

/* ===================== EDITOR ===================== */
enum { E_NAME, E_KIND, E_SEED, E_CASH, E_PORTS, E_OPS, E_FUEL, E_CONG, E_CYCLE, E_HYPE, E_DISR, E_HARB, E_FLEET,
       E_GOAL, E_TARGET, E_MONTHS, E_NOSHORT, E_NOOPT, E_NOFUT, E_NOHYPE, E_PHYS, E_FLOOR, E_SAVE, E_PLAY, NUM_E };
static const char *const EL[NUM_E] = { "Name", "Type", "Seed", "Cash", "Ports", "AI operators", "Fuel", "Congestion",
    "Trade cycle", "Hype cargo", "Chokepoint", "Berths owned", "Ships owned", "Goal", "Target", "Months",
    "No shorting", "No options", "No futures", "No hype cargo", "Physical only", "Net worth floor %", "[ Save ]", "[ Save & play ]" };

static int ed_used(int f) {   /* challenges keep the code's random conditions */
    if (ed.chal && f >= E_FUEL && f <= E_FLEET) return 0;
    return 1;
}

static void ed_value(int f, char *v, int len) {
    static const char *const FU[3] = { "normal", "high", "shock" }, *const CY[4] = { "boom", "peak", "slump", "trough" };
    static const char *const HY[3] = { "none", "boom", "bust" };
    const ScnDef *d = &ed.d;
    switch (f) {
        case E_NAME: snprintf(v, len, "%s%s", ed.name, U.ed_typing ? "_" : ""); break;
        case E_KIND: snprintf(v, len, "%s", ed.chal ? "challenge (.chal)" : "scenario (.scn)"); break;
        case E_SEED: snprintf(v, len, "%u", (unsigned)d->seed); break;
        case E_CASH: fmt_money(v, d->cash); break;
        case E_PORTS: snprintf(v, len, "%d", d->nports); break;
        case E_OPS: snprintf(v, len, "%d", d->nops); break;
        case E_FUEL: snprintf(v, len, "%s", FU[d->fuel % 3]); break;
        case E_CONG: snprintf(v, len, "%d", d->congest); break;
        case E_CYCLE: snprintf(v, len, "%s", CY[d->cycle & 3]); break;
        case E_HYPE: snprintf(v, len, "%s", HY[d->hype % 3]); break;
        case E_DISR: snprintf(v, len, "%s", d->disrupt ? CK_NAME[d->disrupt] : "none"); break;
        case E_HARB: snprintf(v, len, "%d", d->harbor); break;
        case E_FLEET: snprintf(v, len, "%d", d->fleet); break;
        case E_GOAL: snprintf(v, len, "%s", GOAL_NAME[d->goal % NUM_GOAL]); break;
        case E_TARGET: snprintf(v, len, "%d", d->target); break;
        case E_MONTHS: snprintf(v, len, "%d", d->months); break;
        case E_NOSHORT: snprintf(v, len, "%s", d->restrict_ & R_NOSHORT ? "yes" : "no"); break;
        case E_NOOPT: snprintf(v, len, "%s", d->restrict_ & R_NOOPT ? "yes" : "no"); break;
        case E_NOFUT: snprintf(v, len, "%s", d->restrict_ & R_NOFUT ? "yes" : "no"); break;
        case E_NOHYPE: snprintf(v, len, "%s", d->restrict_ & R_NOHYPE ? "yes" : "no"); break;
        case E_PHYS: snprintf(v, len, "%s", d->restrict_ & R_PHYS ? "yes" : "no"); break;
        case E_FLOOR: if (d->restrict_ & R_FLOOR) snprintf(v, len, "%d", d->floor_pct); else snprintf(v, len, "off"); break;
        default: v[0] = 0;
    }
}

void scr_edit(void) {
    ui_title(U.ed_custom ? "Edit scenario" : "New scenario", "", C_DIM);
    int first = U.ed_sel > 19 ? U.ed_sel - 19 : 0;
    for (int r = 0; r < 20 && first + r < NUM_E; r++) {
        int f = first + r, row = 2 + r;
        if (f == U.ed_sel) hl_row(row, C_SEL);
        int used = ed_used(f);
        gfx_text(1, row, EL[f], !used ? C_DARK : f >= E_SAVE ? C_HI : C_FG, -1);
        if (!used || f >= E_SAVE) continue;
        char v[32]; ed_value(f, v, sizeof v);
        gfx_text(21, row, v, C_HI, -1);
    }
    char code[24]; code_encode(&ed.d, ed.chal, code);
    gfx_textf(0, 22, C_DIM, -1, "Share code %s", code);
    draw_keys(0, 25, U.ed_typing ? "Type the name, Enter done" : "Up/Dn </>:change Ent Esc:back");
}

static void ed_change(int f, int d) {
    ScnDef *s = &ed.d;
    switch (f) {
        case E_KIND: ed.chal = !ed.chal; break;
        case E_SEED: s->seed = (uint32_t)((int64_t)s->seed + d); break;
        case E_CASH: s->cash = d > 0 ? s->cash * 2 : s->cash / 2; if (s->cash < 1e5f) s->cash = 1e5f; if (s->cash > 5e9f) s->cash = 5e9f; break;
        case E_PORTS: s->nports = (uint8_t)clampi(s->nports + d, MIN_PORTS, MAX_PORTS); break;
        case E_OPS: s->nops = (uint8_t)clampi(s->nops + d, MIN_AI, MAX_AI); break;
        case E_FUEL: s->fuel = (uint8_t)((s->fuel + 3 + d) % 3); break;
        case E_CONG: s->congest = (uint8_t)((s->congest + 4 + d) % 4); break;
        case E_CYCLE: s->cycle = (uint8_t)((s->cycle + 4 + d) % 4); break;
        case E_HYPE: s->hype = (uint8_t)((s->hype + 3 + d) % 3); break;
        case E_DISR: s->disrupt = (uint8_t)((s->disrupt + NUM_CK + d) % NUM_CK); break;
        case E_HARB: s->harbor = (uint8_t)clampi(s->harbor + d, 0, 7); break;
        case E_FLEET: s->fleet = (uint8_t)clampi(s->fleet + d, 0, 7); break;
        case E_GOAL: s->goal = (uint8_t)((s->goal + NUM_GOAL + d) % NUM_GOAL); break;
        case E_TARGET: s->target = (int16_t)clampi(s->target + d * (s->goal == GL_RANK || s->goal == GL_THRU ? 1 : 5), 0, 1023); break;
        case E_MONTHS: s->months = (uint8_t)clampi(s->months + d, 1, 24); break;
        case E_NOSHORT: s->restrict_ ^= R_NOSHORT; break;
        case E_NOOPT: s->restrict_ ^= R_NOOPT; break;
        case E_NOFUT: s->restrict_ ^= R_NOFUT; break;
        case E_NOHYPE: s->restrict_ ^= R_NOHYPE; break;
        case E_PHYS: s->restrict_ ^= R_PHYS; break;
        case E_FLOOR:
            if (!(s->restrict_ & R_FLOOR)) { s->restrict_ |= R_FLOOR; if (!s->floor_pct) s->floor_pct = 50; }
            else { int v = s->floor_pct + d * 5; if (v <= 0 || v > 100) s->restrict_ &= ~R_FLOOR; else s->floor_pct = (uint8_t)v; }
            break;
    }
}

static int ed_save(void) {
    if (!plat_fs_ready()) { ui_msg(C_DN, "No SD card"); return 0; }
    if (!ed.name[0]) { ui_msg(C_DN, "Give it a name first"); return 0; }
    if (!U.ed_custom && custom_list(files, MAX_CUSTOM) >= MAX_CUSTOM) { ui_msg(C_DN, "Already %d custom files", MAX_CUSTOM); return 0; }
    char nf[CUSTOM_NAME + 6]; snprintf(nf, sizeof nf, "%s.%s", ed.name, ed.chal ? "chal" : "scn");
    if (ed_orig[0] && strcmp(ed_orig, nf)) custom_delete(ed_orig);
    if (!custom_save(&ed)) { ui_msg(C_DN, "Could not write the file"); return 0; }
    snprintf(ed_orig, sizeof ed_orig, "%s", nf);
    U.ed_custom = 1;
    ui_msg(C_UP, "Saved Challenges/%s", nf);
    return 1;
}

int key_edit(int k) {
    if (U.ed_typing) {
        int n = (int)strlen(ed.name);
        if (k == K_ENTER || k == K_ESC) { U.ed_typing = 0; return 1; }
        if (k == K_BS) { if (n) ed.name[n - 1] = 0; return 1; }
        if (n < CUSTOM_NAME - 1 && k < 127 && (isalnum(k) || k == ' ' || k == '-' || k == '_')) { ed.name[n] = (char)k; ed.name[n + 1] = 0; }
        return 1;
    }
    if (k == K_UP) { do U.ed_sel = (U.ed_sel + NUM_E - 1) % NUM_E; while (!ed_used(U.ed_sel)); return 1; }
    if (k == K_DOWN) { do U.ed_sel = (U.ed_sel + 1) % NUM_E; while (!ed_used(U.ed_sel)); return 1; }
    if (k == K_ESC) { scen_open(); return 1; }
    if (U.ed_sel == E_SEED) {
        if (k >= '0' && k <= '9') { ed.d.seed = (ed.d.seed * 10 + (uint32_t)(k - '0')) % 1000000000u; return 1; }
        if (k == K_BS) { ed.d.seed /= 10; return 1; }
    }
    if (U.ed_sel == E_TARGET) {
        if (k >= '0' && k <= '9') { ed.d.target = (int16_t)clampi(ed.d.target * 10 + (k - '0'), 0, 1023); if (ed.d.target > 1023) ed.d.target = (int16_t)(k - '0'); return 1; }
        if (k == K_BS) { ed.d.target /= 10; return 1; }
    }
    if (k == K_LEFT || k == K_RIGHT) { ed_change(U.ed_sel, k == K_LEFT ? -1 : 1); return 1; }
    if (k == K_ENTER) {
        if (U.ed_sel == E_NAME) { U.ed_typing = 1; return 1; }
        if (U.ed_sel == E_SAVE) { ed_save(); return 1; }
        if (U.ed_sel == E_PLAY) {
            if (!ed_save()) return 1;
            cpu_boost();
            snprintf(SCN_NEXT_FILE, sizeof SCN_NEXT_FILE, "%s", ed_orig);
            scn_build(&ed.d, SK_CUSTOM, 0);
            begin();
            return 1;
        }
        ed_change(U.ed_sel, 1);
        return 1;
    }
    return 0;
}
