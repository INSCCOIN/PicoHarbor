/* Screens 2 Routes (list, loop editor) and 7 Map.
 *
 * A route is a loop of 2-6 port calls. The editor shows each leg, what an
 * example ship would earn on the loop at today's cargo and rates
 * (route_estimate), and the cargo waiting along it. */
#include <string.h>
#include <stdio.h>
#include <math.h>
#include "ui.h"
#include "internal.h"

/* ===================== the loop editor ===================== */
void route_editor_open(int ri) {
    U.redit = ri;
    U.ed_sel = 0;
    if (ri >= 0) { U.ed_n = G.r[ri].nstops; memcpy(U.ed_stops, G.r[ri].stop, (size_t)U.ed_n); }
    else U.ed_n = 0;
    /* estimate with the first of our ships on it, or our first ship */
    int si = -1;
    for (int i = 0; i < G.nships && ri >= 0; i++) if (G.s[i].owner == 0 && G.s[i].route == ri) { si = i; break; }
    if (si < 0) si = my_ship(0);
    if (si >= 0) { U.ed_hull = G.s[si].hull; U.ed_size = G.s[si].size; }
}

static void ed_add(int p) {
    if (U.ed_n >= MAX_STOPS) return;
    int at = U.ed_n ? U.ed_sel + 1 : 0;
    for (int k = U.ed_n; k > at; k--) U.ed_stops[k] = U.ed_stops[k - 1];
    U.ed_stops[at] = (uint8_t)p;
    U.ed_n++;
    U.ed_sel = at;
}

static void ed_pick_port(void) {
    pick_open("Add a port call", ed_add);
    for (int p = 0; p < G.nports; p++) pick_add(p, "%s %-13s %s%s", G.port[p].code, G.port[p].name, REG_CODE[G.port[p].region], G.port[p].hub ? " hub" : "");
}

static void editor(void) {
    char a[16], b[16];
    section(2, U.redit >= 0 ? " Edit route" : " New route");
    if (U.redit >= 0) gfx_textf(12, 2, C_HI, C_PANEL, "R%d", my_route_no(U.redit));
    for (int k = 0; k < MAX_STOPS; k++) {
        int row = 3 + k;
        if (k >= U.ed_n) { if (k == U.ed_n) gfx_text(2, row, "A adds a port call", C_DIM, -1); continue; }
        if (k == U.ed_sel) hl_row(row, C_SEL);
        int p = U.ed_stops[k], q = U.ed_stops[(k + 1) % U.ed_n];
        gfx_textf(0, row, C_FG, -1, "%d %s %-13s", k + 1, G.port[p].code, G.port[p].name);
        if (U.ed_n > 1) {
            float nm = port_dist(p, q);
            float kn = ship_knots(U.ed_hull, EN_STANDARD, SP_NORMAL);
            int ck = port_choke(p, q);
            gfx_textf(22, row, C_DIM, -1, "> %s %5.0fnm %4.1fd %s", G.port[q].code, nm, nm / (kn * 24), ck ? CK_NAME[ck] : "");
        }
    }
    section(10, " Estimate with a ship like");
    gfx_textf(27, 10, C_HI, C_PANEL, "%s %s", SZ_NAME[U.ed_size], HT_NAME[U.ed_hull]);
    if (U.ed_n >= 2) {
        float days;
        double v = route_estimate(0, U.ed_stops, U.ed_n, U.ed_hull, U.ed_size, EN_STANDARD, SP_NORMAL, &days);
        fmt_money(a, v); fmt_money(b, v / days);
        gfx_textf(0, 11, pct_color((float)v), -1, "Loop %.0f days  net %s a loop, %s a day", days, a, b);
    } else gfx_text(0, 11, "Needs at least two ports", C_DIM, -1);
    section(12, " Cargo waiting along the loop (for this hull)");
    int row = 13;
    for (int k = 0; k < U.ed_n && row < 24; k++) {
        int p = U.ed_stops[k];
        /* the two most valuable lots waiting here for later stops */
        for (int pass = 0; pass < 2 && row < 24; pass++) {
            int bd = -1, bc = 0; double bv = 0;
            static int used_d, used_c;
            for (int j = 1; j < U.ed_n; j++) {
                int d = U.ed_stops[(k + j) % U.ed_n];
                if (d == p) continue;
                for (int c = 0; c < NUM_CG; c++) {
                    if (ship_cap(U.ed_hull, U.ed_size, c) <= 0) continue;
                    if (pass && d == used_d && c == used_c) continue;
                    double v = G.wait[p][d][c] * spot_rate(p, d, c);
                    if (v > bv) { bv = v; bd = d; bc = c; }
                }
            }
            if (bd < 0) break;
            used_d = bd; used_c = bc;
            char u[12]; fmt_units(u, G.wait[p][bd][bc]); fmt_money(a, bv);
            gfx_textf(0, row++, C_FG, -1, "%s>%s %s %6s %-3s @%5.0f = %s", G.port[p].code, G.port[bd].code, CG_CODE[bc], u, CG_UNIT[bc], spot_rate(p, bd, bc), a);
        }
    }
}

static int editor_key(int k) {
    if (k == K_ESC) { U.redit = -1; return 1; }
    if (k == 'a' || k == 'A' || k == K_TAB) { if (U.ed_n < MAX_STOPS) ed_pick_port(); else ui_msg(C_DN, "A route has at most %d calls", MAX_STOPS); return 1; }
    if ((k == K_DEL || k == K_BS || k == 'x' || k == 'X') && U.ed_n) {
        for (int j = U.ed_sel; j < U.ed_n - 1; j++) U.ed_stops[j] = U.ed_stops[j + 1];
        U.ed_n--;
        if (U.ed_sel >= U.ed_n && U.ed_sel) U.ed_sel--;
        return 1;
    }
    if ((k == K_LEFT || k == K_RIGHT) && U.ed_n > 1) {
        int j = k == K_LEFT ? U.ed_sel - 1 : U.ed_sel + 1;
        if (j < 0 || j >= U.ed_n) return 1;
        uint8_t t = U.ed_stops[j]; U.ed_stops[j] = U.ed_stops[U.ed_sel]; U.ed_stops[U.ed_sel] = t;
        U.ed_sel = j;
        return 1;
    }
    if (k == 'h' || k == 'H') { U.ed_hull = (U.ed_hull + 1) % NUM_HT; return 1; }
    if (k == 'z' || k == 'Z') { U.ed_size = (U.ed_size + 1) % NUM_SZ; return 1; }
    if (k == K_ENTER) {
        if (U.redit >= 0) {
            if (route_set(0, U.redit, U.ed_stops, U.ed_n)) { ui_msg(C_UP, "Route R%d updated", my_route_no(U.redit)); U.redit = -1; }
            else ui_msg(C_DN, "A loop needs 2-6 calls, no port twice in a row");
        } else {
            int ri = route_new(0, U.ed_stops, U.ed_n);
            if (ri >= 0) {
                U.redit = -1;
                for (int i = 0; i < my_routes(); i++) if (my_route(i) == ri) U.rsel = i;
                ui_msg(C_UP, "Route R%d created: A assigns ships", my_route_no(ri));
            } else ui_msg(C_DN, U.ed_n < 2 ? "A loop needs at least 2 calls" : "Could not create the route");
        }
        return 1;
    }
    return list_key(k, &U.ed_sel, U.ed_n);
}

/* ===================== 2 ROUTES ===================== */
static int assign_route;
static void assign_pick(int si) {
    if (act_assign(0, si, assign_route)) ui_msg(C_UP, "%s assigned to R%d", G.s[si].name, my_route_no(assign_route));
    else ui_msg(C_DN, "Could not assign that ship");
}

void scr_routes(void) {
    if (U.redit != -1) { editor(); return; }
    int n = my_routes();
    if (U.rsel >= n) U.rsel = n ? n - 1 : 0;
    section(2, " R  Loop                     Ship Load  Net last mo");
    if (!n) {
        gfx_text(1, 4, "No routes yet. N starts a new loop:", C_FG, -1);
        gfx_text(1, 5, "pick 2-6 ports, see the estimate, Enter saves.", C_DIM, -1);
        gfx_text(1, 6, "Then A puts ships on it.", C_DIM, -1);
        return;
    }
    scroll_to(U.rsel, &U.rscroll, 10);
    char a[16], l[40];
    for (int r = 0; r < 10 && U.rscroll + r < n; r++) {
        int ri = my_route(U.rscroll + r), row = 3 + r;
        const Route *R = &G.r[ri];
        if (U.rscroll + r == U.rsel) hl_row(row, C_SEL);
        route_label(ri, l, sizeof l);
        float net = R->rev_lm - R->cost_lm;
        fmt_money(a, net);
        gfx_textf(0, row, C_FG, -1, "%2d %-24.24s %4d %3.0f%%", my_route_no(ri), l, route_ships(ri), R->load_avg * 100);
        gfx_textf(41, row, R->calls ? pct_color(net) : C_DIM, -1, "%11s", a);
    }
    /* the selected route */
    int ri = my_route(U.rsel);
    const Route *R = &G.r[ri];
    section(13, " This month");
    char b[16];
    fmt_money(a, R->rev_m); fmt_money(b, R->cost_m);
    gfx_textf(12, 13, C_FG, C_PANEL, "revenue %s  costs %s", a, b);
    int row = 14;
    for (int i = 0; i < G.nships && row < 24; i++) {
        const Ship *s = &G.s[i];
        if (s->owner != 0 || s->route != ri) continue;
        char w[16]; ship_where(s, w, sizeof w);
        gfx_textf(0, row++, C_FG, -1, "#%-2d %-11s %-4s %-6s %-10s %3.0f%% %3.0f%%", my_ship_no(i), s->name, HT_CODE[s->hull], SZ_NAME[s->size], w, s->load * 100, s->cond * 100);
    }
    if (row == 14) gfx_text(1, 14, "no ships: A assigns one", C_ORANGE, -1);
}

int key_routes(int k) {
    if (U.redit != -1) return editor_key(k);
    int n = my_routes();
    if (k == 'n' || k == 'N') { route_editor_open(-2); return 1; }
    if (!n) return 0;
    int ri = my_route(U.rsel);
    if (k == K_ENTER || k == 'e' || k == 'E') { route_editor_open(ri); return 1; }
    if (k == 'a' || k == 'A') {
        assign_route = ri;
        pick_open("Put which ship on this route?", assign_pick);
        for (int i = 0; i < G.nships; i++) {
            const Ship *s = &G.s[i];
            if (s->owner != 0 || s->state == VS_BUILD) continue;
            char w[16]; ship_where(s, w, sizeof w);
            pick_add(i, "#%-2d %-11s %-4s %-6s %-9s %s", my_ship_no(i), s->name, HT_CODE[s->hull], SZ_NAME[s->size], w, s->route == ri ? "on it" : s->route >= 0 ? "busy" : "");
        }
        return 1;
    }
    if (k == 'd' || k == 'D' || k == K_DEL) {
        if (route_delete(0, ri)) ui_msg(C_DIM, "Route deleted; its ships finish their leg and wait");
        return 1;
    }
    if (k == 'p' || k == 'P') { U.screen = SCR_MAP; U.map_route = U.rsel; return 1; }
    return list_key(k, &U.rsel, n);
}

/* ===================== 7 MAP ===================== */
#define LON0 (-130.0f)
#define LON1 (180.0f)
#define LAT0 (72.0f)
#define LAT1 (-50.0f)
static int map_x(float lon) { return (int)((lon - LON0) / (LON1 - LON0) * (SCR_W - 1)); }
static int map_y(float lat) { int y0 = ROWY(2), y1 = ROWY(24) - 2; return y0 + (int)((LAT0 - lat) / (LAT0 - LAT1) * (y1 - y0)); }

/* rough coastlines: lon, lat pairs in degrees, ended by 999 */
static const int16_t COAST[] = {
    /* North America */
    -165,62, -150,60, -135,58, -128,51, -125,49, -124,40, -117,32, -105,20, -92,15, -83,9, -78,8, -76,11,
    -83,15, -87,21, -97,20, -97,27, -90,30, -82,25, -80,32, -76,35, -74,40, -70,42, -66,44, -60,46, -55,52,
    -62,58, -78,62, -94,60, -95,70, -125,70, -160,70, -165,62, 999,
    /* South America */
    -78,8, -71,12, -60,10, -50,1, -35,-6, -39,-15, -41,-22, -48,-26, -54,-34, -58,-38, -65,-42, -68,-52,
    -74,-50, -73,-37, -71,-28, -70,-18, -77,-12, -81,-5, -80,1, -78,8, 999,
    /* Europe and northern Asia */
    -9,36, -9,43, -2,44, -4,48, 2,51, 8,54, 10,57, 5,59, 5,62, 15,68, 25,71, 40,67, 60,69, 80,73, 110,76,
    140,72, 165,68, 180,66, 999,
    /* Great Britain */
    -5,50, 1,51, 2,53, -2,56, -4,58, -6,57, -5,54, -5,50, 999,
    /* Africa */
    -6,36, -10,30, -17,21, -17,15, -12,8, -8,5, 2,6, 9,4, 9,-1, 12,-6, 12,-17, 15,-27, 18,-34, 25,-34,
    33,-28, 35,-24, 40,-15, 40,-5, 51,11, 43,12, 38,18, 33,28, 32,31, 20,32, 10,37, 0,36, -6,36, 999,
    /* Asia, Mediterranean to the Pacific */
    10,44, 15,41, 19,40, 23,37, 26,40, 30,41, 36,36, 36,32, 43,13, 52,16, 58,22, 56,26, 50,30, 48,30,
    57,25, 62,25, 67,25, 72,20, 77,8, 80,13, 87,21, 92,22, 98,16, 98,8, 103,1, 104,10, 109,12, 108,21,
    116,23, 121,30, 122,37, 126,37, 129,35, 130,42, 140,48, 143,59, 160,60, 165,68, 999,
    /* Japan */
    130,31, 135,34, 140,35, 142,40, 141,45, 999,
    /* Australia */
    114,-22, 122,-17, 130,-12, 137,-12, 142,-11, 146,-19, 153,-26, 151,-34, 146,-39, 138,-35, 130,-32,
    115,-34, 114,-22, 999,
    /* New Zealand */
    173,-35, 178,-38, 175,-41, 171,-44, 167,-46, 999,
    9999 };

static void coasts(void) {
    for (const int16_t *p = COAST; *p != 9999; p++) {
        while (*p != 999 && p[2] != 999) {
            gfx_line(map_x(p[0]), map_y(p[1]), map_x(p[2]), map_y(p[3]), C_DIM);
            p += 2;
        }
        while (*p != 999) p++;
    }
}

/* the short way across the Pacific: the date line wraps */
static float lon_delta(float a, float b) { float d = b - a; return d > 180 ? d - 360 : d < -180 ? d + 360 : d; }
static float lon_wrap(float l) { return l < LON0 ? l + 360 : l > LON1 + 50 ? l - 360 : l; }

static void sea_line(float lon1, float lat1, float lon2, float lat2, int col) {
    float d = lon_delta(lon1, lon2);
    gfx_line(map_x(lon1), map_y(lat1), map_x(lon1 + d), map_y(lat2), col);
    if (lon1 + d != lon2) gfx_line(map_x(lon2 - d), map_y(lat1), map_x(lon2), map_y(lat2), col);
}

static void ship_xy(const Ship *s, int *x, int *y) {
    const Port *A = &G.port[s->from], *B = &G.port[s->port];
    float t = s->state == VS_SAIL && s->leg_h > 0 ? 1 - s->eta / (float)s->leg_h : 1;
    if (s->state != VS_SAIL) A = B;
    float lon = lon_wrap(A->lon / 10.0f + lon_delta(A->lon / 10.0f, B->lon / 10.0f) * t), lat = A->lat / 10.0f + (B->lat - A->lat) / 10.0f * t;
    *x = map_x(lon); *y = map_y(lat);
}

static void draw_route(int ri, int col) {
    const Route *R = &G.r[ri];
    for (int k = 0; k < R->nstops; k++) {
        const Port *a = &G.port[R->stop[k]], *b = &G.port[R->stop[(k + 1) % R->nstops]];
        sea_line(a->lon / 10.0f, a->lat / 10.0f, b->lon / 10.0f, b->lat / 10.0f, col);
    }
}

void scr_map(void) {
    gfx_fill(0, ROWY(2), SCR_W, ROWY(24) - ROWY(2), C_BG);
    for (int lat = -40; lat <= 60; lat += 20) for (int x = 0; x < SCR_W; x += 4) gfx_pixel(x, map_y((float)lat), C_PANEL);
    coasts();
    int n = my_routes();
    if (U.map_route >= n) U.map_route = -1;
    for (int i = 0; i < n; i++) if (U.map_route < 0 || U.map_route == i) draw_route(my_route(i), U.map_route == i ? C_HI : C_CYAN);
    /* ports */
    for (int p = 0; p < G.nports; p++) {
        const Port *P = &G.port[p];
        int x = map_x(P->lon / 10.0f), y = map_y(P->lat / 10.0f);
        int own = 0; for (int b = 0; b < G.nberths; b++) if (G.berth[b].port == p && G.berth[b].owner == 0) own = 1;
        gfx_fill(x - 1, y - 1, 3, 3, own ? C_UP : cong_color(P->congestion));
        if (U.map_labels) gfx_text_px(x + 3 > SCR_W - 20 ? x - 20 : x + 3, y - 6, P->code, own ? C_UP : C_LIGHT, -1);
    }
    /* ships: rivals dim, yours bright */
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < G.nships; i++) {
            const Ship *s = &G.s[i];
            if (s->owner < 0 || s->state == VS_BUILD || (s->owner == 0) != pass) continue;
            int x, y; ship_xy(s, &x, &y);
            if (pass) gfx_fill(x - 1, y - 1, 3, 3, C_HI); else gfx_pixel(x, y, C_MAG);
        }
    gfx_rows(2, 1, C_BG);
    if (U.map_route >= 0) {
        char l[40]; route_label(my_route(U.map_route), l, sizeof l);
        gfx_textf(0, 2, C_HI, -1, "R%d %s", U.map_route + 1, l);
    } else gfx_textf(0, 2, C_DIM, -1, "All your routes  (yellow: your ships)");
}

int key_map(int k) {
    int n = my_routes();
    if (k == K_RIGHT || k == K_DOWN) { U.map_route = U.map_route + 1 >= n ? -1 : U.map_route + 1; return 1; }
    if (k == K_LEFT || k == K_UP) { U.map_route = U.map_route < 0 ? n - 1 : U.map_route - 1; return 1; }
    if (k == 'l' || k == 'L') { U.map_labels = !U.map_labels; return 1; }
    return 0;
}
