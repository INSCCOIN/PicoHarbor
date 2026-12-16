/* The clock: one sim_tick() is one game hour; every 24th closes the day.
 *
 * Hourly: events fade, ships move (sailing, waiting, working cargo, dry
 * docks, fuel). Daily: the economy and the calendar, cargo generation and
 * spot rates, contracts, port congestion, crew and upkeep, interest, the
 * AI rivals, bankruptcy checks and the history kept for the charts.
 * Monthly: P&L lines roll over. */
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>
#include "game.h"
#include "internal.h"
#include "settings.h"

/* ---------- formatting ---------- */
extern const char *CUR;
void fmt_money(char *b, double v) {
    const char *s = v < 0 ? "-" : "";
    double a = fabs(v);
    if (a >= 1e9) sprintf(b, "%s%s%.2fB", s, CUR, a / 1e9);
    else if (a >= 1e6) sprintf(b, "%s%s%.2fM", s, CUR, a / 1e6);
    else if (a >= 1e4) sprintf(b, "%s%s%.1fk", s, CUR, a / 1e3);
    else sprintf(b, "%s%s%.0f", s, CUR, a);
}

void fmt_units(char *b, double v) {
    double a = fabs(v);
    if (a >= 1e6) sprintf(b, "%.1fM", v / 1e6);
    else if (a >= 1e4) sprintf(b, "%.0fk", v / 1e3);
    else sprintf(b, "%.0f", v);
}

static const char *const MON[12] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
void fmt_date(char *b, int day, int hour) {
    if (day < 0) day = 0;
    int y = day / DAYS_PER_YEAR + 1, d = day % DAYS_PER_YEAR;
    int n = CFG.date_fmt == 1 ? sprintf(b, "D%d", day + 1) : sprintf(b, "Y%d %s%02d", y, MON[d / 30], d % 30 + 1);
    if (hour >= 0) sprintf(b + n, " %02dh", hour);
}

void raise_pause(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    vsnprintf(EV.msg, sizeof EV.msg, fmt, ap);
    va_end(ap);
    EV.flags |= EV_PAUSE;
    log_add(0, "%s", EV.msg);
    game_sfx(SFX_ALERT);
}

/* average spot rate per cargo over the pairs that carry it, $ per unit per 1000 nm */
static float avg_rate(int c) {
    double s = 0, w = 0;
    for (int o = 0; o < G.nports; o++)
        for (int d = 0; d < G.nports; d++) {
            float g = G.gen[o][d][c];
            if (o == d || g <= 0) continue;
            float nm = port_dist(o, d);
            s += g * spot_rate(o, d, c) / (nm / 1000); w += g;
        }
    return w > 0 ? (float)(s / w) : 0;
}

static void daily_news(void) {
    if (!CFG.f_news || G.day % 7) return;
    /* the hottest pair this week */
    int bo = -1, bd = 0, bc = 0; float bp = 1.3f;
    for (int o = 0; o < G.nports; o++)
        for (int d = 0; d < G.nports; d++)
            for (int c = 0; c < NUM_CG; c++) {
                if (o == d || G.gen[o][d][c] < 1) continue;
                float p = pair_pressure(o, d, c);
                if (p > bp && G.gen[o][d][c] * spot_rate(o, d, c) > 2e5f) { bp = p; bo = o; bd = d; bc = c; }
            }
    if (bo >= 0) news_add(1, NW_MARKET, "%s %s>%s short of ships: rates x%.1f", CG_CODE[bc], G.port[bo].code, G.port[bd].code, bp);
}

static void day_close(void) {
    econ_day();
    cargo_day();
    ships_day();
    companies_day();
    daily_news();
    /* history */
    G.nw_hist[G.hist_pos] = (float)net_worth(0);
    G.cash_hist[G.hist_pos] = (float)G.co[0].cash;
    G.fuel_hist[G.hist_pos] = G.ec.fuel;
    for (int c = 0; c < NUM_CG; c++) G.rate_hist[c][G.hist_pos] = avg_rate(c);
    G.hist_pos = (int16_t)((G.hist_pos + 1) % HIST);
    if (G.hist_n < HIST) G.hist_n++;
    if (G.day % 30 == 0) companies_month();
    if (G.day % DAYS_PER_YEAR == 0) game_sfx(SFX_YEAR);
    else if (G.day % 30 == 0) game_sfx(SFX_MONTH);
    else if (G.day % 7 == 0) game_sfx(SFX_WEEK);
}

void sim_tick(void) {
    if (G.game_over) return;
    econ_hour();
    ships_hour();
    if (++G.hour >= HOURS_PER_DAY) {
        G.hour = 0;
        G.day++;
        day_close();
    }
}
