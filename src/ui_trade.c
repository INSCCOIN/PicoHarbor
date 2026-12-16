/* The order ticket and the ':' command line. */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <math.h>
#include "ui.h"
#include "internal.h"

/* ===================== ORDER TICKET ===================== */
/* fields: side, type, qty, price/stop/trail, tif, (bracket tp, sl) */
enum { TF_SIDE, TF_TYPE, TF_QTY, TF_PX, TF_TIF, TF_TP, TF_SL, TF_GO, NUM_TF };
static const int TICKET_TYPES[6] = { OT_MKT, OT_LMT, OT_STP, OT_TRAIL, OT_TWAP, OT_BRK };

static float default_qty(int ai) {
    const Asset *a = &G.a[ai];
    double pos = fabs(G.ppos[ai]);
    if (pos > 0) return (float)pos;
    float q = a->vol_base / 20;
    float budget = (float)(equity_of(0) * 0.05 / (a->price > 0 ? a->price : 1));
    if (q > budget) q = budget;
    if (q >= 100) q = floorf(q / 10) * 10; else if (q >= 1) q = floorf(q);
    return q > 0 ? q : 1;
}

void ticket_open(int ai, int side) {
    if (ai < 0 || ai >= G.nassets) return;
    memset(&U.t, 0, sizeof U.t);
    U.t.ai = (uint8_t)ai;
    U.t.side = (int8_t)side;
    U.t.type = OT_MKT;
    U.t.tif = TIF_DAY;
    U.t.qty = default_qty(ai);
    U.t.px = G.a[ai].price;
    U.t.stop = G.a[ai].price * (side > 0 ? 1.05f : 0.95f);
    U.t.trail = 0.05f;
    U.t.slices = 8;
    U.t.tp = G.a[ai].price * (side > 0 ? 1.10f : 0.90f);
    U.t_field = TF_QTY;
    U.t_edit = 0; U.t_buf[0] = 0;
    U.t_amend = 0;
    U.t_on = 1;
}

void ticket_amend(Order *o) {
    if (!o || !o->active) return;
    U.t = *o;
    U.t_amend = o->id;
    U.t_field = TF_PX;
    U.t_edit = 0; U.t_buf[0] = 0;
    U.t_on = 1;
}

static int field_used(int f) {
    int t = U.t.type;
    if (U.t_amend && (f == TF_SIDE || f == TF_TYPE)) return 0;
    if (f == TF_PX) return t != OT_MKT;
    if (f == TF_TIF) return t == OT_LMT || t == OT_BRK;
    if (f == TF_TP || f == TF_SL) return t == OT_BRK;
    return 1;
}

static float *field_val(int f) {
    switch (f) {
        case TF_QTY: return &U.t.qty;
        case TF_PX: return U.t.type == OT_STP ? &U.t.stop : U.t.type == OT_TRAIL ? &U.t.trail : &U.t.px;
        case TF_TP: return &U.t.tp;
        case TF_SL: return &U.t.stop;
    }
    return NULL;
}

void ticket_draw(void) {
    const Asset *a = &G.a[U.t.ai];
    int x = 4 * CW, y = ROWY(5), w = 45 * CW, h = 15 * CH;
    gfx_shadow(x + 3, y + 3, w, h);
    gfx_fill(x, y, w, h, C_PANEL);
    gfx_box(x, y, w, h, U.t.side > 0 ? C_UP : C_DN);
    int c = 6, r = 6;
    gfx_textf(c, r, U.t.side > 0 ? C_UP : C_DN, -1, "%s %s", U.t_amend ? "AMEND" : U.t.side > 0 ? "BUY" : "SELL", a->tk);
    char b1[16], b2[16];
    fmt_price(b1, book_mid(U.t.ai) - book_spread(U.t.ai) / 2);
    fmt_price(b2, book_mid(U.t.ai) + book_spread(U.t.ai) / 2);
    gfx_textf(c + 22, r++, C_DIM, -1, "%s / %s", b1, b2);
    char pos[16]; fmt_units(pos, G.ppos[U.t.ai]);
    gfx_textf(c, r++, C_DIM, -1, "You hold %s  units: %s", pos, a->kind == K_RATE ? COM_UNIT[a->com] : "units");
    static const char *const L[NUM_TF] = { "Side", "Type", "Quantity", "Price", "Time", "Take profit", "Stop loss", "[ Place order ]" };
    for (int f = 0; f < NUM_TF; f++) {
        int row = r + f;
        int used = field_used(f);
        if (f == U.t_field) gfx_fill(x + 2, ROWY(row), w - 4, CH, C_SEL);
        const char *lab = L[f];
        if (f == TF_PX) lab = U.t.type == OT_STP ? "Trigger" : U.t.type == OT_TRAIL ? "Trail %" : U.t.type == OT_TWAP ? "Hours" : U.t.type == OT_BRK ? "Entry (0=mkt)" : "Limit";
        if (f == TF_GO && U.t_amend) lab = "[ Amend order ]";
        gfx_text(c, row, lab, used ? (f == TF_GO ? C_HI : C_FG) : C_DARK, -1);
        if (!used || f == TF_GO) continue;
        char v[24] = "";
        if (U.t_edit && f == U.t_field) snprintf(v, sizeof v, "%s_", U.t_buf);
        else switch (f) {
            case TF_SIDE: snprintf(v, sizeof v, "%s", U.t.side > 0 ? "Buy" : "Sell / short"); break;
            case TF_TYPE: snprintf(v, sizeof v, "%s", OT_NAME[U.t.type]); break;
            case TF_QTY: fmt_units(v, U.t.qty); break;
            case TF_PX:
                if (U.t.type == OT_TRAIL) snprintf(v, sizeof v, "%.1f%%", U.t.trail * 100);
                else if (U.t.type == OT_TWAP) snprintf(v, sizeof v, "%d", U.t.slices);
                else fmt_price(v, *field_val(f));
                break;
            case TF_TIF: snprintf(v, sizeof v, "%s", U.t.tif == TIF_GTC ? "GTC" : "Day"); break;
            case TF_TP: fmt_price(v, U.t.tp); break;
            case TF_SL: fmt_price(v, U.t.stop); break;
        }
        gfx_text(c + 16, row, v, C_HI, -1);
    }
    double px = U.t.type == OT_MKT || (U.t.type == OT_BRK && U.t.px <= 0) || U.t.type == OT_TWAP || U.t.type == OT_TRAIL ? a->price
              : U.t.type == OT_STP ? U.t.stop : U.t.px;
    char tot[16]; fmt_money(tot, px * U.t.qty);
    char bp[16]; fmt_money(bp, buying_power());
    gfx_textf(c, r + NUM_TF, C_DIM, -1, "About %s  buying power %s", tot, bp);
    gfx_textf(c, r + NUM_TF + 1, C_DIM, -1, "Up/Dn </> 0-9:type H:half D:double");
}

static void ticket_commit_edit(void) {
    if (!U.t_edit) return;
    U.t_edit = 0;
    float v = (float)atof(U.t_buf);
    if (U.t_field == TF_PX && U.t.type == OT_TRAIL) U.t.trail = v / 100;
    else if (U.t_field == TF_PX && U.t.type == OT_TWAP) U.t.slices = (uint8_t)clampi((int)v, 2, 72);
    else { float *p = field_val(U.t_field); if (p) *p = v; }
}

static void ticket_place(void) {
    ticket_commit_edit();
    if (U.t_amend) {
        Order n = U.t;
        order_cancel(U.t_amend);
        n.qty -= n.filled;
        int id = order_place(&n);
        ui_msg(id ? C_UP : C_DN, "%s", id ? "Order amended" : EV.msg);
        U.t_on = 0;
        return;
    }
    Order o = U.t;
    if (o.type == OT_TWAP && o.slices < 2) o.slices = 8;
    if (o.type == OT_BRK) {   /* tp/sl relative to the side */
        if (o.side > 0 && (o.tp <= o.stop)) { ui_msg(C_DN, "Take profit must be above the stop"); return; }
        if (o.side < 0 && (o.tp >= o.stop)) { ui_msg(C_DN, "Take profit must be below the stop"); return; }
    }
    int id = order_place(&o);
    if (id) {
        game_sfx(o.side > 0 ? SFX_BUY : SFX_SELL);
        ui_msg(C_UP, "%s", EV.msg);
        U.t_on = 0;
    } else { game_sfx(SFX_ERROR); ui_msg(C_DN, "%s", EV.msg[0] ? EV.msg : "Order refused"); }
}

int ticket_key(int k) {
    if (k == K_ESC) { U.t_on = 0; U.t_edit = 0; return 1; }
    if (U.t_edit) {
        if ((k >= '0' && k <= '9') || k == '.') {
            int n = (int)strlen(U.t_buf);
            if (n < 14) { U.t_buf[n] = (char)k; U.t_buf[n + 1] = 0; }
            return 1;
        }
        if (k == K_BS) { int n = (int)strlen(U.t_buf); if (n) U.t_buf[n - 1] = 0; else U.t_edit = 0; return 1; }
        ticket_commit_edit();
        if (k == K_ENTER) return 1;
    }
    if (k == K_UP) { do U.t_field = (U.t_field + NUM_TF - 1) % NUM_TF; while (!field_used(U.t_field)); return 1; }
    if (k == K_DOWN || k == K_TAB) { do U.t_field = (U.t_field + 1) % NUM_TF; while (!field_used(U.t_field)); return 1; }
    int d = k == K_LEFT ? -1 : k == K_RIGHT ? 1 : 0;
    float *p = field_val(U.t_field);
    if (d) {
        switch (U.t_field) {
            case TF_SIDE: U.t.side = (int8_t)-U.t.side; break;
            case TF_TYPE: {
                int i = 0; for (int j = 0; j < 6; j++) if (TICKET_TYPES[j] == U.t.type) i = j;
                U.t.type = (uint8_t)TICKET_TYPES[(i + d + 6) % 6];
                if (U.t.type == OT_BRK) U.t.px = 0;
                else if (U.t.px <= 0) U.t.px = G.a[U.t.ai].price;
                break;
            }
            case TF_TIF: U.t.tif = U.t.tif == TIF_GTC ? TIF_DAY : TIF_GTC; break;
            case TF_PX:
                if (U.t.type == OT_TRAIL) { U.t.trail = clampf(U.t.trail + d * 0.005f, 0.005f, 0.5f); break; }
                if (U.t.type == OT_TWAP) { U.t.slices = (uint8_t)clampi(U.t.slices + d * 2, 2, 72); break; }
                /* fall through */
            default:
                if (p) {
                    float step = U.t_field == TF_QTY ? (*p >= 100 ? 10.0f : 1.0f) : G.a[U.t.ai].price * 0.005f;
                    if (U.t_field == TF_PX && *p <= 0) *p = G.a[U.t.ai].price;
                    *p += d * step;
                    if (*p < 0) *p = 0;
                }
        }
        return 1;
    }
    if (p && ((k >= '0' && k <= '9') || k == '.')) { U.t_edit = 1; U.t_buf[0] = (char)k; U.t_buf[1] = 0; return 1; }
    if ((k == 'h' || k == 'H') && U.t_field == TF_QTY) { U.t.qty /= 2; return 1; }
    if ((k == 'd' || k == 'D') && U.t_field == TF_QTY) { U.t.qty *= 2; return 1; }
    if ((k == 'a' || k == 'A') && U.t_field == TF_QTY) { U.t.qty = (float)fabs(G.ppos[U.t.ai]); return 1; }
    if (k == K_ENTER) {
        if (U.t_field == TF_GO) ticket_place();
        else if (U.t_field == TF_SIDE) U.t.side = (int8_t)-U.t.side;
        else U.t_field = TF_GO;
        return 1;
    }
    return 1;  /* the ticket is modal */
}

/* ===================== COMMAND LINE ===================== */
void cmd_draw(void) {
    gfx_rows(23, 3, C_BAR);
    gfx_textf(0, 23, C_DIM, C_BAR, "Command  (help for a list, Esc closes)");
    gfx_textf(0, 24, C_HI, C_BAR, ":%s_", U.cmd);
    gfx_text(0, 25, "Up/Dn: history", C_DIM, C_BAR);
}

int cmd_key(int k) {
    if (k == K_ESC) { U.cmd_on = 0; return 1; }
    if (k == K_ENTER) {
        U.cmd_on = 0;
        if (U.cmd_len) {
            memmove(U.cmd_hist[1], U.cmd_hist[0], sizeof U.cmd_hist[0] * 3);
            strcpy(U.cmd_hist[0], U.cmd);
            if (U.cmd_hn < 4) U.cmd_hn++;
            run_command(U.cmd);
        }
        return 1;
    }
    if (k == K_BS) { if (U.cmd_len) U.cmd[--U.cmd_len] = 0; else U.cmd_on = 0; return 1; }
    if (k == K_UP || k == K_DOWN) {
        if (!U.cmd_hn) return 1;
        U.cmd_hsel += k == K_UP ? 1 : -1;
        if (U.cmd_hsel >= U.cmd_hn) U.cmd_hsel = U.cmd_hn - 1;
        if (U.cmd_hsel < 0) { U.cmd_hsel = -1; U.cmd[0] = 0; U.cmd_len = 0; return 1; }
        strcpy(U.cmd, U.cmd_hist[U.cmd_hsel]);
        U.cmd_len = (int)strlen(U.cmd);
        return 1;
    }
    if (k >= 32 && k < 127 && U.cmd_len < 62) { U.cmd[U.cmd_len++] = (char)k; U.cmd[U.cmd_len] = 0; }
    return 1;
}

/* ---- parsing ---- */
#define MAXTOK 14
static char tokbuf[64];
static char *tok[MAXTOK];
static int ntok;

static void tokenize(const char *s) {
    snprintf(tokbuf, sizeof tokbuf, "%s", s);
    ntok = 0;
    for (char *p = tokbuf; *p && ntok < MAXTOK;) {
        while (*p == ' ') *p++ = 0;
        if (!*p) break;
        tok[ntok++] = p;
        while (*p && *p != ' ') p++;
    }
    for (int i = 0; i < ntok; i++) for (char *p = tok[i]; *p; p++) *p = (char)toupper((unsigned char)*p);
}

static int is(int i, const char *w) { return i < ntok && !strcmp(tok[i], w); }

/* "1800", "1.8K", "2m", "5%" */
static int num(int i, double *out) {
    if (i >= ntok) return 0;
    char *e; double v = strtod(tok[i], &e);
    if (e == tok[i]) return 0;
    if (*e == 'K') v *= 1e3, e++;
    else if (*e == 'M') v *= 1e6, e++;
    else if (*e == '%') e++;
    if (*e) return 0;
    *out = v;
    return 1;
}

/* an instrument from one or two tokens starting at *i; advances *i */
static int asset_at(int *i) {
    if (*i >= ntok) return -1;
    if (*i + 1 < ntok) {
        char two[40]; snprintf(two, sizeof two, "%s %s", tok[*i], tok[*i + 1]);
        int a = find_asset(two);
        if (a >= 0) { *i += 2; return a; }
    }
    int a = find_asset(tok[*i]);
    if (a >= 0) { (*i)++; return a; }
    return -1;
}

static int com_code(const char *s) {
    for (int c = 0; c < NUM_COM; c++) if (!strcmp(s, COM_CODE[c])) return c;
    return -1;
}

static int lane_code(const char *s) {
    for (int l = 0; l < G.nlanes; l++) {
        if (!strcmp(s, G.lane[l].code)) return l;
        char rev[8]; snprintf(rev, sizeof rev, "%.2s-%.2s", G.lane[l].code + 3, G.lane[l].code);
        if (!strcmp(s, rev)) return l;
    }
    return -1;
}

static int port_code(const char *s) {
    int p = find_port(s);
    if (p >= 0) return p;
    for (int q = 0; q < G.nports; q++) {
        char up[16]; int n = 0;
        for (const char *c = G.port[q].name; *c && n < 15; c++) up[n++] = (char)toupper((unsigned char)*c);
        up[n] = 0;
        if (!strncmp(up, s, strlen(s)) && strlen(s) >= 3) return q;
    }
    return -1;
}

/* "VESSEL 14", "V14", "14" */
static int index_after(int *i, const char *word, char letter) {
    if (is(*i, word)) (*i)++;
    if (*i >= ntok) return -1;
    const char *s = tok[*i];
    if (*s == letter) s++;
    char *e; long v = strtol(s, &e, 10);
    if (e == s || *e) return -1;
    (*i)++;
    return (int)v;
}

static int act_result(int ok, const char *fallback) {
    ui_msg(ok ? C_UP : C_DN, "%s", EV.msg[0] ? EV.msg : fallback);
    game_sfx(ok ? SFX_FILL : SFX_ERROR);
    return ok;
}

static void place(Order *o) {
    EV.msg[0] = 0;
    int id = order_place(o);
    if (id) { game_sfx(o->side > 0 ? SFX_BUY : SFX_SELL); ui_msg(C_UP, "%s", EV.msg); }
    else { game_sfx(SFX_ERROR); ui_msg(C_DN, "%s", EV.msg[0] ? EV.msg : "Order refused"); }
}

static void cmd_help(void) { U.screen = SCR_HELP; U.hpage = 1; }

/* buy|sell|bid|ask|short|cover|close|stop|twap|bracket ... */
static int cmd_trade(void) {
    int i = 0, side = 0;
    const char *v = tok[0];
    if (!strcmp(v, "BUY") || !strcmp(v, "BID") || !strcmp(v, "LONG")) side = 1;
    else if (!strcmp(v, "SELL") || !strcmp(v, "ASK") || !strcmp(v, "OFFER") || !strcmp(v, "SHORT")) side = -1;
    else if (!strcmp(v, "COVER") || !strcmp(v, "CLOSE")) {
        i = 1; int a = asset_at(&i);
        if (a < 0) { ui_msg(C_DN, "Which instrument?"); return 1; }
        double p = G.ppos[a];
        if (fabs(p) < 1e-6) { ui_msg(C_DIM, "No position in %s", G.a[a].tk); return 1; }
        Order o = { 0 }; o.ai = (uint8_t)a; o.side = p > 0 ? -1 : 1; o.qty = (float)fabs(p); o.type = OT_MKT;
        place(&o); return 1;
    } else return 0;
    i = 1;
    if (is(i, "VESSEL") || is(i, "SHIP") || is(i, "BERTH")) return 0;   /* physical: elsewhere */
    int a = asset_at(&i);
    if (a < 0) { ui_msg(C_DN, "Unknown instrument %s", i < ntok ? tok[i] : ""); return 1; }
    Order o = { 0 };
    o.ai = (uint8_t)a; o.side = (int8_t)side; o.type = OT_MKT; o.tif = TIF_DAY;
    double q;
    /* sell FUEL trail 5 : the whole position */
    if (is(i, "TRAIL")) {
        double t;
        if (!num(i + 1, &t)) { ui_msg(C_DN, "trail needs a percent: sell FUEL trail 5"); return 1; }
        o.type = OT_TRAIL; o.trail = (float)(t / 100);
        o.qty = (float)fabs(G.ppos[a]);
        if (o.qty <= 0) { ui_msg(C_DN, "No position in %s to trail", G.a[a].tk); return 1; }
        if ((G.ppos[a] > 0) != (side < 0)) { ui_msg(C_DN, "A trailing stop closes your position: use %s", G.ppos[a] > 0 ? "sell" : "buy"); return 1; }
        place(&o); return 1;
    }
    if (!num(i, &q)) {
        if (side < 0 && G.ppos[a] > 0 && !strcmp(v, "SELL")) q = G.ppos[a];
        else { ui_msg(C_DN, "How many? e.g. %s %s 500", v, G.a[a].tk); return 1; }
    } else i++;
    o.qty = (float)q;
    if (is(i, "@") || is(i, "AT")) {
        double px;
        if (!num(i + 1, &px)) { ui_msg(C_DN, "Price after @"); return 1; }
        o.type = OT_LMT; o.px = (float)px; i += 2;
    } else if (i < ntok && tok[i][0] == '@') {
        double px; char *e; px = strtod(tok[i] + 1, &e);
        o.type = OT_LMT; o.px = (float)px; i++;
    }
    if (!strcmp(v, "BID") || !strcmp(v, "ASK") || !strcmp(v, "OFFER")) {
        if (o.type != OT_LMT) { o.type = OT_LMT; o.px = side > 0 ? book_mid(a) - book_spread(a) / 2 : book_mid(a) + book_spread(a) / 2; }
    }
    while (i < ntok) {
        if (is(i, "GTC")) o.tif = TIF_GTC, i++;
        else if (is(i, "DAY")) o.tif = TIF_DAY, i++;
        else if (is(i, "TP")) { double x; if (num(i + 1, &x)) { o.tp = (float)x; o.type = OT_BRK; } i += 2; }
        else if (is(i, "SL")) { double x; if (num(i + 1, &x)) { o.stop = (float)x; o.type = OT_BRK; } i += 2; }
        else { ui_msg(C_DN, "Did not understand '%s'", tok[i]); return 1; }
    }
    if (o.type == OT_BRK) {
        if (o.tp <= 0 || o.stop <= 0) { ui_msg(C_DN, "A bracket needs tp and sl"); return 1; }
        if (o.px <= 0) o.px = 0;
    }
    place(&o);
    return 1;
}

static void cmd_stop(int i) {   /* stop TK QTY @ PX */
    int a = asset_at(&i);
    if (a < 0) { ui_msg(C_DN, "stop TK QTY @ PX"); return; }
    double q, px;
    if (!num(i, &q)) { q = fabs(G.ppos[a]); } else i++;
    if (is(i, "@") || is(i, "AT")) i++;
    if (!num(i, &px)) { ui_msg(C_DN, "stop needs a trigger price"); return; }
    Order o = { 0 };
    o.ai = (uint8_t)a; o.type = OT_STP; o.qty = (float)q; o.stop = (float)px;
    o.side = G.ppos[a] > 0 ? -1 : G.ppos[a] < 0 ? 1 : (px > G.a[a].price ? 1 : -1);
    place(&o);
}

static void cmd_twap(int i) {   /* twap buy TK QTY HOURS */
    int side = is(i, "BUY") ? 1 : is(i, "SELL") ? -1 : 0;
    if (!side) { ui_msg(C_DN, "twap buy|sell TK QTY HOURS"); return; }
    i++;
    int a = asset_at(&i);
    double q, h = 8;
    if (a < 0 || !num(i, &q)) { ui_msg(C_DN, "twap buy|sell TK QTY HOURS"); return; }
    num(i + 1, &h);
    Order o = { 0 };
    o.ai = (uint8_t)a; o.side = (int8_t)side; o.type = OT_TWAP; o.qty = (float)q; o.slices = (uint8_t)clampi((int)h, 2, 72);
    place(&o);
}

static void cmd_vessel_buy(int i) {   /* buy vessel CNTN AS-EU [size] [new] */
    int com = i < ntok ? com_code(tok[i]) : -1;
    if (com < 0) { ui_msg(C_DN, "buy vessel CNTN AS-EU [feeder|mid|large|mega] [new]"); return; }
    i++;
    int lane = i < ntok ? lane_code(tok[i]) : -1;
    if (lane < 0) { ui_msg(C_DN, "Which lane? e.g. AS-EU"); return; }
    i++;
    int size = 1, nb = 0;
    for (; i < ntok; i++) {
        if (is(i, "FEEDER")) size = 0; else if (is(i, "MID")) size = 1; else if (is(i, "LARGE")) size = 2; else if (is(i, "MEGA")) size = 3;
        else if (is(i, "NEW") || is(i, "NEWBUILD")) nb = 1;
    }
    EV.msg[0] = 0;
    act_result(act_buy_vessel(0, com, size, lane, nb), "Could not buy the vessel");
}

static int project_kind(const char *s) {
    if (!strncmp(s, "CRANE", 5)) return PJ_CRANE;
    if (!strncmp(s, "WARE", 4)) return PJ_WAREHOUSE;
    if (!strncmp(s, "DREDG", 5)) return PJ_DREDGE;
    if (!strncmp(s, "RAIL", 4)) return PJ_RAIL;
    if (!strncmp(s, "BERTH", 5)) return PJ_BERTH;
    return -1;
}

static void cmd_opt(int put, int i) {   /* call TK STRIKE LOTS [EXP#] */
    int a = asset_at(&i);
    double k, lots = 1, e = 1;
    if (a < 0 || !num(i, &k)) { ui_msg(C_DN, "%s TK STRIKE LOTS [1-3]", put ? "put" : "call"); return; }
    num(i + 1, &lots);
    num(i + 2, &e);
    if (!G.a[a].key) { ui_msg(C_DN, "No options on %s", G.a[a].tk); return; }
    /* snap to the nearest listed strike */
    int best = 0; float bd = 1e30f;
    for (int s = 0; s < 9; s++) { float d = fabsf(opt_strike(a, s) - (float)k); if (d < bd) { bd = d; best = s; } }
    EV.msg[0] = 0;
    int ok = opt_trade(a, put, opt_expiry(clampi((int)e, 1, 3) - 1), opt_strike(a, best), (float)lots);
    if (ok) { game_sfx(lots > 0 ? SFX_OPT_BUY : SFX_OPT_SELL); ui_msg(C_UP, "%s %.0f %s %s", lots > 0 ? "Bought" : "Wrote", fabs(lots), G.a[a].tk, put ? "put" : "call"); }
    else { game_sfx(SFX_ERROR); ui_msg(C_DN, "%s", EV.msg[0] ? EV.msg : "Option trade refused"); }
}

static void cmd_step(int i) {
    double n; int h = 24;
    if (i < ntok) {
        char *e; n = strtod(tok[i], &e);
        if (e == tok[i]) { ui_msg(C_DN, "step 3d | step 12h | step 1w"); return; }
        h = *e == 'H' ? (int)n : *e == 'W' ? (int)(n * 168) : (int)(n * 24);
    }
    step_hours(clampi(h, 1, 24 * 90));
}

void run_command(const char *line) {
    tokenize(line);
    if (!ntok) return;
    EV.msg[0] = 0;
    const char *v = tok[0];
    int i = 1;

    if (!U.have_game && strcmp(v, "HELP")) { ui_msg(C_DN, "Start or load a game first"); return; }

    /* physical business */
    if ((!strcmp(v, "BUY") || !strcmp(v, "SELL")) && ntok > 1) {
        int buy = v[0] == 'B';
        if (is(1, "VESSEL") || is(1, "SHIP")) {
            if (buy) cmd_vessel_buy(2);
            else { i = 1; int vi = index_after(&i, i < ntok && is(i, "SHIP") ? "SHIP" : "VESSEL", 'V'); act_result(act_sell_vessel(0, vi), "Could not sell"); }
            return;
        }
        if (is(1, "BERTH")) {
            if (buy) { int p = ntok > 2 ? port_code(tok[2]) : -1; if (p < 0) { ui_msg(C_DN, "buy berth PORT (e.g. RTM)"); return; } act_result(act_buy_berth(0, p), "Could not buy"); }
            else { i = 1; int bi = index_after(&i, "BERTH", 'B'); act_result(act_sell_berth(0, bi), "Could not sell"); }
            return;
        }
    }
    if (cmd_trade()) return;

    if (!strcmp(v, "STOP")) { cmd_stop(1); return; }
    if (!strcmp(v, "TWAP")) { cmd_twap(1); return; }
    if (!strcmp(v, "BRACKET")) {
        /* bracket buy TK QTY [@ PX] tp X sl Y -> the same as "buy ... tp X sl Y" */
        if (ntok < 2) { ui_msg(C_DN, "bracket buy TK QTY [@ PX] tp X sl Y"); return; }
        char rest[64] = ""; int n = 0;
        for (int k = 1; k < ntok; k++) n += snprintf(rest + n, sizeof rest - n, "%s ", tok[k]);
        tokenize(rest);
        if (!cmd_trade()) ui_msg(C_DN, "bracket buy|sell TK QTY ...");
        return;
    }
    if (!strcmp(v, "CANCEL")) {
        if (is(1, "ALL")) { int n = 0; for (int k = 0; k < MAX_ORDERS; k++) if (G.ord[k].active) { order_cancel(G.ord[k].id); n++; } ui_msg(C_HI, "%d order%s cancelled", n, n == 1 ? "" : "s"); return; }
        double id; if (ntok > 1 && tok[1][0] == '#') tok[1]++;
        if (!num(1, &id) || !order_cancel((int)id)) { ui_msg(C_DN, "No working order %s", ntok > 1 ? tok[1] : ""); return; }
        ui_msg(C_HI, "Order #%d cancelled", (int)id); return;
    }
    if (!strcmp(v, "ASSIGN")) {   /* assign BERTH 3 to VESSEL 14 */
        int bi = index_after(&i, "BERTH", 'B');
        if (is(i, "TO")) i++;
        int vi = index_after(&i, "VESSEL", 'V');
        if (bi < 0 || vi < 0) { ui_msg(C_DN, "assign BERTH 3 to VESSEL 14"); return; }
        act_result(act_assign(0, bi, vi), "Could not assign");
        return;
    }
    if (!strcmp(v, "ROUTE")) {    /* route VESSEL 14 AS-US */
        int vi = index_after(&i, "VESSEL", 'V');
        if (is(i, "TO")) i++;
        int l = i < ntok ? lane_code(tok[i]) : -1;
        if (vi < 0 || l < 0) { ui_msg(C_DN, "route VESSEL 14 AS-US"); return; }
        act_result(act_route(0, vi, l), "Could not reroute");
        return;
    }
    if (!strcmp(v, "LAYUP") || !strcmp(v, "UNLAY")) {
        int vi = index_after(&i, "VESSEL", 'V');
        act_result(act_layup(0, vi), "Could not lay up");
        return;
    }
    if (!strcmp(v, "SPEED") && ntok > 2) {   /* speed VESSEL 14 eco */
        int vi = index_after(&i, "VESSEL", 'V'), sp = -1;
        for (int k = 0; k < NUM_SP; k++) if (i < ntok && !strcasecmp(tok[i], SP_NAME[k])) sp = k;
        if (vi < 0 || sp < 0) { ui_msg(C_DN, "speed VESSEL 14 slow|eco|normal|fast"); return; }
        act_result(act_speed(0, vi, sp), "Speed not changed");
        return;
    }
    if (!strcmp(v, "DRYDOCK") || !strcmp(v, "DOCK") || !strcmp(v, "REFIT")) {   /* refit VESSEL 14 scrubber */
        int vi = index_after(&i, "VESSEL", 'V'), rf = 0;
        if (i < ntok) {
            if (!strncmp(tok[i], "SCRUB", 5)) rf = RF_SCRUB; else if (!strncmp(tok[i], "ENG", 3) || !strncmp(tok[i], "ECO", 3)) rf = RF_ENGINE;
            else if (!strncmp(tok[i], "COAT", 4) || !strncmp(tok[i], "HULL", 4)) rf = RF_COAT; else if (!strncmp(tok[i], "GEAR", 4) || !strncmp(tok[i], "CRANE", 5)) rf = RF_GEAR;
            else { ui_msg(C_DN, "refits: scrubber engine coating gear"); return; }
        }
        if (vi < 0) { ui_msg(C_DN, "drydock VESSEL 14 | refit VESSEL 14 scrubber|engine|coating|gear"); return; }
        act_result(act_drydock(0, vi, rf), "No dry dock");
        return;
    }
    if (!strcmp(v, "AUTODOCK")) {   /* autodock VESSEL 14 50 */
        int vi = index_after(&i, "VESSEL", 'V'); double pct = 0;
        if (vi < 0 || !num(i, &pct)) { ui_msg(C_DN, "autodock VESSEL 14 50  (0 = off)"); return; }
        act_result(act_auto_dock(0, vi, (int)pct), "");
        return;
    }
    if (!strcmp(v, "DUES") || !strcmp(v, "PRICE")) {   /* dues RTM 1.2  or  dues RTM 120 */
        int p = ntok > 1 ? port_code(tok[1]) : -1; double m;
        if (p < 0 || !num(2, &m)) { ui_msg(C_DN, "dues PORT 1.2  (x0.5-2.0 on your berths)"); return; }
        if (m > 3) m /= 100;
        act_result(act_berth_price(0, p, (float)m), "Could not set dues");
        return;
    }
    if (!strcmp(v, "INVEST")) {   /* invest crane RTM */
        int kind = ntok > 1 ? project_kind(tok[1]) : -1;
        int p = ntok > 2 ? port_code(tok[2]) : -1;
        if (kind < 0 || p < 0) { ui_msg(C_DN, "invest crane|warehouse|dredge|rail|berth PORT"); return; }
        act_result(act_invest(0, kind, p), "Could not invest");
        return;
    }
    if (!strcmp(v, "CALL") || !strcmp(v, "PUT")) { cmd_opt(v[0] == 'P', 1); return; }
    if (!strcmp(v, "ALERT")) {    /* alert TK > PX */
        int a = asset_at(&i); double px;
        int above = is(i, ">") ? 1 : is(i, "<") ? 0 : -1;
        if (a < 0 || above < 0 || !num(i + 1, &px)) { ui_msg(C_DN, "alert TK > PX  or  alert TK < PX"); return; }
        for (int k = 0; k < MAX_ALERTS; k++) if (!G.alert[k].active) {
            G.alert[k].active = 1; G.alert[k].ai = (uint8_t)a; G.alert[k].above = (int8_t)above; G.alert[k].px = (float)px;
            ui_msg(C_UP, "Alert set: %s %c %g", G.a[a].tk, above ? '>' : '<', px); return;
        }
        ui_msg(C_DN, "All %d alerts in use", MAX_ALERTS); return;
    }
    if (!strcmp(v, "WATCH")) {
        int a = asset_at(&i);
        if (a < 0) { ui_msg(C_DN, "watch TK"); return; }
        for (int k = 0; k < G.nwatch; k++) if (G.watch[k] == a) {
            memmove(&G.watch[k], &G.watch[k + 1], (size_t)(G.nwatch - k - 1)); G.nwatch--;
            ui_msg(C_HI, "%s removed from the watchlist", G.a[a].tk); return;
        }
        if (G.nwatch >= MAX_WATCH) { ui_msg(C_DN, "Watchlist full"); return; }
        G.watch[G.nwatch++] = (uint8_t)a;
        ui_msg(C_UP, "%s added to the watchlist", G.a[a].tk); return;
    }
    if (!strcmp(v, "GOTO") || !strcmp(v, "GO") || !strcmp(v, "SHOW")) {
        int a = asset_at(&i);
        if (a >= 0) { ui_goto_asset(a); return; }
        i = 1;
        if (is(1, "VESSEL") || (ntok > 1 && tok[1][0] == 'V' && isdigit((unsigned char)tok[1][1]))) {
            int vi = index_after(&i, "VESSEL", 'V');
            for (int j = 0; j < player_vessels(); j++) if (player_vessel(j) == vi) { U.vcur = j; U.amode = AM_VESSEL; U.screen = SCR_ASSET; return; }
            ui_msg(C_DN, "Not your vessel"); return;
        }
        int p = ntok > 1 ? port_code(tok[1]) : -1;
        if (p >= 0) { U.pcur = p; U.amode = AM_PORT; U.screen = SCR_ASSET; return; }
        int l = ntok > 1 ? lane_code(tok[1]) : -1;
        if (l >= 0) { U.lcur = l; U.amode = AM_LANE; U.screen = SCR_ASSET; return; }
        ui_msg(C_DN, "Nothing called %s", ntok > 1 ? tok[1] : ""); return;
    }
    if (!strcmp(v, "SPEED")) {   /* the clock */
        double s;
        if (is(1, "MAX")) U.speed = NSPEED - 1;
        else if (num(1, &s)) {
            int best = 0; float bd = 1e9f;
            for (int k = 0; k < NSPEED; k++) { float x = (float)atof(SPEED_TXT[k] + (SPEED_TXT[k][0] == 'x')); float d = fabsf(x - (float)s); if (d < bd) { bd = d; best = k; } }
            U.speed = best;
        } else { ui_msg(C_DN, "speed 0.25 .. 64 | speed max"); return; }
        U.running = 1;
        ui_msg(C_HI, "Speed %s", SPEED_TXT[U.speed]); return;
    }
    if (!strcmp(v, "PAUSE")) { U.running = 0; return; }
    if (!strcmp(v, "RUN") || !strcmp(v, "GO!")) { U.running = 1; return; }
    if (!strcmp(v, "STEP")) { cmd_step(1); return; }
    if (!strcmp(v, "GOAL")) { if (G.scn.kind) U.screen = SCR_GOAL; else ui_msg(C_DIM, "Free play: no goal"); return; }
    if (!strcmp(v, "SAVE")) {
        double s = 1; num(1, &s);
        int slot = clampi((int)s, 0, NUM_SAVE_SLOTS - 1);
        int ok = ui_save(slot);
        ui_msg(ok ? C_UP : C_DN, ok ? "Saved to %s" : "Could not save %s", slot_file(slot)); return;
    }
    if (!strcmp(v, "LOAD")) {
        double s = 0; num(1, &s);
        int slot = clampi((int)s, 0, NUM_SAVE_SLOTS - 1);
        cpu_boost();
        if (load_game(slot)) { start_world(); ui_msg(C_UP, "Loaded %s", slot_file(slot)); }
        else ui_msg(C_DN, "Could not load %s", slot_file(slot));
        return;
    }
    if (!strcmp(v, "HELP") || !strcmp(v, "?")) { cmd_help(); return; }
    if (!strcmp(v, "HEAT")) { U.screen = SCR_HEAT; return; }
    if (!strcmp(v, "CHART")) { int a = asset_at(&i); if (a >= 0) U.cur = a; U.screen = SCR_CHART; return; }
    if (!strcmp(v, "CHAIN") || !strcmp(v, "OPTIONS")) { int a = asset_at(&i); if (a >= 0) U.cur = a; U.screen = SCR_CHAIN; return; }
    /* admin: makes a scenario run unranked */
    if (!strcmp(v, "ADMIN")) {
        double x;
        if (is(1, "CASH") && num(2, &x)) { G.op[0].cash += x; scn_admin(); ui_msg(C_ORANGE, "Admin: cash adjusted (run unranked)"); return; }
        if (is(1, "FUEL") && num(2, &x)) { G.ec.fuel = (float)x; scn_admin(); ui_msg(C_ORANGE, "Admin: fuel set (run unranked)"); return; }
        ui_msg(C_DN, "admin cash N | admin fuel PX"); return;
    }
    if (!strcmp(v, "REVEAL")) { G.reveal = !G.reveal; if (G.reveal) scn_admin(); ui_msg(C_ORANGE, "Fair values %s", G.reveal ? "shown (run unranked)" : "hidden"); return; }
    ui_msg(C_DN, "Unknown command '%s' (try help)", tok[0]);
}
