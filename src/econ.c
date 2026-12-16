/* The global economy and the event calendar.
 *
 * Demand: six sectors follow one shared trade cycle (a slow sine with its
 * own phase per sector) plus their own AR(1) noise. Each cargo takes its
 * demand from one sector (COM_SECTOR); the hype cargoes (LNG, EV batteries,
 * green ammonia) multiply in a sentiment that booms and busts.
 *
 * Fuel: bunker fuel is pulled toward a fair price set by trade volume,
 * inventories (fuel_inv) and the Strait of Hormuz, with daily noise. The
 * futures curve (fuel_fwd) is in contango when inventories are high and in
 * backwardation when tight.
 *
 * Events: the calendar keeps ~90 days of events scheduled. Some are known
 * ahead (fuel meetings, peak season, tariff deadlines, strike notices,
 * storm forecasts with a probability) and show on the Economy calendar;
 * others (canal blockages, hype swings) arrive unannounced. An event's
 * effect lasts for its duration and then fades. Effects cascade through the
 * fleet: a strike or storm slows a port, its queue grows, congestion takes
 * ships out of service, lane utilisation and rates rise, and a closed
 * chokepoint adds sailing days and pushes fuel up. */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "game.h"
#include "internal.h"

const char *const EVK_NAME[NUM_EVK] = { "Storm", "Strike", "Canal block", "Fuel meeting", "Tariff", "Peak season",
                                        "Holiday", "Hype swing", "Rate decision", "Sanctions" };
static const uint8_t LEAD[NUM_EVK] = { 10, 21, 0, 90, 45, 90, 90, 0, 90, 30 };   /* days shown ahead */

#define sec_noise G.ec.sec_noise
static const float SEC_AMP[NUM_SEC] = { 0.12f, 0.15f, 0.10f, 0.06f, 0.18f, 0.20f };
static const float SEC_PH[NUM_SEC]  = { 0.0f, 0.6f, 1.2f, 2.5f, 0.9f, -0.5f };

float season_factor(int day) {
    int d = ((day % DAYS_PER_YEAR) + DAYS_PER_YEAR) % DAYS_PER_YEAR;
    return 1.0f + 0.07f * sinf(6.2831853f * (d - 140) / DAYS_PER_YEAR);
}

void econ_init(void) {
    Econ *e = &G.ec;
    memset(e, 0, sizeof *e);
    e->cycle = rnd_range(0, 6.2831853f);
    e->cycle_amp = rnd_range(0.7f, 1.2f);
    e->fuel = e->fuel_fair = e->fuel_prev = rnd_range(520, 680);
    e->rate = rnd_range(0.03f, 0.055f);
    for (int i = 0; i < 3; i++) e->hype[i] = rnd_range(0.8f, 1.2f);
    for (int s = 0; s < NUM_SEC; s++) e->sector[s] = 1.0f + SEC_AMP[s] * e->cycle_amp * sinf(e->cycle + SEC_PH[s]);
    e->trade_idx = 1;
}

float com_demand(int com) {
    const Econ *e = &G.ec;
    float d = e->sector[COM_SECTOR[com]];
    if (is_hype(com)) d *= e->hype[com - NUM_CORE_COM];
    return d;
}

/* fuel forward: contango with a glut, backwardation when tight, plus where
 * the spot sits against its fair value (it is expected to drift back) */
float fuel_fwd(int months) {
    const Econ *e = &G.ec;
    float t = months / 12.0f;
    float carry = 0.06f * e->fuel_inv + 0.02f;
    float revert = (e->fuel_fair / (e->fuel > 1 ? e->fuel : 1) - 1) * (1 - expf(-t * 3));
    return e->fuel * expf(carry * t) * (1 + revert);
}

/* ---------- the calendar ---------- */
void event_text(const Event *ev, char *b, int len) {
    switch (ev->kind) {
        case EV_STORM:   snprintf(b, len, "Storm %s", REG_NAME[ev->target]); break;
        case EV_STRIKE:  snprintf(b, len, "Strike at %s", G.port[ev->target].code); break;
        case EV_CANAL:   snprintf(b, len, "%s blocked", CK_NAME[ev->target]); break;
        case EV_OPEC:    snprintf(b, len, "Fuel output %s", ev->dir > 0 ? "cut" : "hike"); break;
        case EV_TARIFF:  snprintf(b, len, "Tariff %s-%s", REG_CODE[ev->target >> 4], REG_CODE[ev->target & 15]); break;
        case EV_PEAK:    snprintf(b, len, "Peak season"); break;
        case EV_HOLIDAY: snprintf(b, len, "Lunar New Year"); break;
        case EV_HYPE:    snprintf(b, len, "%s %s", COM_CODE[NUM_CORE_COM + ev->target], ev->dir > 0 ? "boom" : "bust"); break;
        case EV_RATES:   snprintf(b, len, "Rates %s", ev->dir > 0 ? "hike" : "cut"); break;
        case EV_SANCTION:snprintf(b, len, "Sanctions %s", REG_CODE[ev->target]); break;
        default:         snprintf(b, len, "?"); break;
    }
}

static int region_present(int r) {
    for (int i = 0; i < G.nports; i++) if (G.port[i].region == r) return 1;
    return 0;
}

static int ck_present(int ck) {
    for (int i = 0; i < G.nlanes; i++) if (G.lane[i].choke == ck) return 1;
    return 0;
}

static Event *ev_slot(void) {
    for (int i = 0; i < MAX_EVENTS; i++) if (G.ev[i].done || (!G.ev[i].active && G.ev[i].dur == 0)) { memset(&G.ev[i], 0, sizeof G.ev[i]); return &G.ev[i]; }
    return NULL;
}

/* one random event somewhere ahead */
static void schedule_one(int start) {
    Event *e = ev_slot();
    if (!e) return;
    static const uint8_t W[NUM_EVK] = { 22, 14, 5, 8, 6, 0, 0, 7, 6, 3 };
    int tot = 0; for (int k = 0; k < NUM_EVK; k++) tot += W[k];
    int r = rnd_int(tot), k = 0;
    while (r >= W[k]) { r -= W[k]; k++; }
    e->kind = (uint8_t)k; e->start = (int16_t)start; e->sev = (uint8_t)(1 + rnd_int(3));
    e->known = LEAD[k] > 0; e->prob = 100; e->dir = rnd_int(2) ? 1 : -1;
    switch (k) {
        case EV_STORM: {
            int reg; int tries = 0;
            do { reg = rnd_int(NUM_REG); } while (!region_present(reg) && ++tries < 20);
            e->target = (uint8_t)reg; e->dur = (int16_t)(2 + rnd_int(5)); e->prob = (uint8_t)(40 + rnd_int(55));
            break;
        }
        case EV_STRIKE: {
            int p = rnd_int(G.nports);
            if (rnd_f() > G.port[p].labor_risk + 0.3f) { e->dur = 0; e->done = 1; return; }
            e->target = (uint8_t)p; e->dur = (int16_t)(3 + rnd_int(12)); e->prob = (uint8_t)(50 + rnd_int(45));
            break;
        }
        case EV_CANAL: {
            int ck = 1 + rnd_int(NUM_CK - 1);
            if (!ck_present(ck)) { e->done = 1; e->dur = 0; return; }
            e->target = (uint8_t)ck; e->dur = (int16_t)(5 + rnd_int(25)); e->known = rnd_int(4) == 0; e->prob = 100;
            break;
        }
        case EV_OPEC: e->dur = (int16_t)(20 + rnd_int(40)); e->prob = (uint8_t)(55 + rnd_int(40)); break;
        case EV_TARIFF: {
            int a = rnd_int(NUM_REG), b = rnd_int(NUM_REG);
            if (a == b || !region_present(a) || !region_present(b) || lane_of(a, b) < 0) { e->done = 1; e->dur = 0; return; }
            e->target = (uint8_t)(a << 4 | b); e->dur = (int16_t)(60 + rnd_int(120)); e->prob = (uint8_t)(35 + rnd_int(50));
            break;
        }
        case EV_HYPE: e->target = (uint8_t)rnd_int(3); e->dur = (int16_t)(15 + rnd_int(40)); e->prob = 100; break;
        case EV_RATES: e->dur = 1; e->prob = (uint8_t)(50 + rnd_int(45)); break;
        case EV_SANCTION: {
            int reg = rnd_int(NUM_REG);
            if (!region_present(reg) || reg <= RG_EA) { e->done = 1; e->dur = 0; return; }
            e->target = (uint8_t)reg; e->dur = (int16_t)(30 + rnd_int(90)); e->prob = (uint8_t)(30 + rnd_int(40));
            break;
        }
    }
}

static int has_event(int kind, int start) {
    for (int i = 0; i < MAX_EVENTS; i++) if (G.ev[i].kind == kind && !G.ev[i].done && G.ev[i].dur && G.ev[i].start == start) return 1;
    return 0;
}

void cal_schedule(void) {
    /* seasonal fixtures: Lunar New Year (day 35 of the year) and peak season (day 210) */
    int y0 = G.day / DAYS_PER_YEAR;
    for (int y = y0; y <= y0 + 1; y++) {
        int ln = y * DAYS_PER_YEAR + 35, pk = y * DAYS_PER_YEAR + 210;
        if (ln >= G.day && ln < G.day + 90 && !has_event(EV_HOLIDAY, ln)) {
            Event *e = ev_slot(); if (e) { e->kind = EV_HOLIDAY; e->start = (int16_t)ln; e->dur = 14; e->known = 1; e->prob = 100; e->sev = 2; e->dir = -1; }
        }
        if (pk >= G.day && pk < G.day + 90 && !has_event(EV_PEAK, pk)) {
            Event *e = ev_slot(); if (e) { e->kind = EV_PEAK; e->start = (int16_t)pk; e->dur = 60; e->known = 1; e->prob = 100; e->sev = 2; e->dir = 1; }
        }
    }
    /* random events: about one every four days, scheduled 30-90 days out */
    int pending = 0, last = G.day;
    for (int i = 0; i < MAX_EVENTS; i++) if (!G.ev[i].done && G.ev[i].dur && !G.ev[i].active) { pending++; if (G.ev[i].start > last) last = G.ev[i].start; }
    while (pending < 20 && last < G.day + 90) {
        last += 1 + rnd_int(7);
        schedule_one(last < G.day + 2 ? G.day + 2 : last);
        pending++;
    }
}

int event_visible(const Event *e) {
    if (e->done || !e->dur) return 0;
    if (e->active) return 1;
    return e->known && e->start - G.day <= LEAD[e->kind];
}

/* ---------- applying events ---------- */
static void event_start(Event *e) {
    if (rnd_int(100) >= e->prob) {   /* the forecast did not come true */
        char b[40]; event_text(e, b, sizeof b);
        if (event_visible(e)) news_add(0, NW_EVENT, 255, "%s called off", b);
        e->done = 1;
        return;
    }
    e->active = 1;
    Econ *ec = &G.ec;
    char b[40]; event_text(e, b, sizeof b);
    int tone = -1, pause = 0;
    switch (e->kind) {
        case EV_STORM:
            for (int p = 0; p < G.nports; p++) if (G.port[p].region == e->target) G.port[p].storm_days = e->dur;
            news_add(-1, NW_EVENT, 255, "%s: ports slow, ships wait offshore", b);
            break;
        case EV_STRIKE:
            G.port[e->target].strike_days = e->dur;
            news_add(-1, NW_PORT, 255, "Dockers walk out at %s for ~%d days", G.port[e->target].name, e->dur);
            for (int i = 0; i < G.nberths; i++) if (G.berth[i].port == e->target && G.berth[i].owner == 0) pause = 1;
            break;
        case EV_CANAL:
            ec->choke[e->target] = e->sev / 3.0f;
            news_add(-1, NW_EVENT, 255, "%s %s: ships reroute, fuel and rates jump", CK_NAME[e->target], e->sev >= 3 ? "closed" : "restricted");
            pause = 1;
            break;
        case EV_OPEC:
            ec->fuel_inv = clampf(ec->fuel_inv - e->dir * 0.35f * e->sev, -1, 1);
            tone = e->dir > 0 ? -1 : 1;
            news_add(tone, NW_POLICY, 255, "Producers %s output: bunker fuel %s", e->dir > 0 ? "cut" : "raise", e->dir > 0 ? "climbs" : "eases");
            if (e->sev >= 3) pause = 1;
            break;
        case EV_TARIFF:
            ec->tariff[e->target >> 4] |= (uint8_t)(1 << (e->target & 15));
            ec->tariff[e->target & 15] |= (uint8_t)(1 << (e->target >> 4));
            news_add(-1, NW_POLICY, 255, "%s in force: lane volumes drop", b);
            break;
        case EV_PEAK: news_add(1, NW_EVENT, 255, "Peak shipping season begins"); tone = 1; break;
        case EV_HOLIDAY: news_add(-1, NW_EVENT, 255, "Lunar New Year: Asian factories close"); break;
        case EV_HYPE:
            ec->hype[e->target] = clampf(ec->hype[e->target] * (e->dir > 0 ? 1.0f + 0.25f * e->sev : 1.0f - 0.15f * e->sev), 0.2f, 3.0f);
            news_add(e->dir, NW_EVENT, 255, "%s: %s demand %s", b, COM_NAME[NUM_CORE_COM + e->target], e->dir > 0 ? "soars" : "collapses");
            break;
        case EV_RATES:
            ec->rate = clampf(ec->rate + e->dir * 0.0025f * e->sev, 0.0f, 0.12f);
            news_add(-e->dir, NW_POLICY, 255, "Central banks %s rates to %.2f%%", e->dir > 0 ? "raise" : "cut", ec->rate * 100);
            break;
        case EV_SANCTION:
            ec->sanction[e->target] = 1;
            news_add(-1, NW_POLICY, 255, "Sanctions on %s: lanes there lose cargo", REG_NAME[e->target]);
            break;
    }
    if (pause) raise_pause("%s", b);
}

static void event_end(Event *e) {
    Econ *ec = &G.ec;
    e->active = 0; e->done = 1;
    char b[40]; event_text(e, b, sizeof b);
    switch (e->kind) {
        case EV_CANAL: ec->choke[e->target] = 0; news_add(1, NW_EVENT, 255, "%s reopens to traffic", CK_NAME[e->target]); break;
        case EV_TARIFF:
            ec->tariff[e->target >> 4] &= (uint8_t)~(1 << (e->target & 15));
            ec->tariff[e->target & 15] &= (uint8_t)~(1 << (e->target >> 4));
            news_add(1, NW_POLICY, 255, "%s lifted", b);
            break;
        case EV_SANCTION: ec->sanction[e->target] = 0; news_add(1, NW_POLICY, 255, "%s lifted", b); break;
        case EV_STRIKE: news_add(1, NW_PORT, 255, "Strike at %s ends", G.port[e->target].code); break;
        default: break;
    }
}

void econ_hour(void) {
    /* storms build up and fade within the day */
    for (int r = 0; r < NUM_REG; r++) G.ec.storm[r] *= 0.995f;
}

void econ_day(void) {
    Econ *e = &G.ec;
    /* events: start and end */
    for (int i = 0; i < MAX_EVENTS; i++) {
        Event *ev = &G.ev[i];
        if (ev->done || !ev->dur) continue;
        if (!ev->active && ev->start <= G.day) event_start(ev);
        if (ev->active && G.day >= ev->start + ev->dur) event_end(ev);
        if (ev->active && ev->kind == EV_STORM) e->storm[ev->target] = ev->sev / 3.0f;
    }
    cal_schedule();

    /* the trade cycle: one turn every 3-5 years */
    e->cycle += 6.2831853f / (DAYS_PER_YEAR * 4.0f);
    float tot = 0;
    for (int s = 0; s < NUM_SEC; s++) {
        sec_noise[s] = sec_noise[s] * 0.97f + rnd_gauss() * 0.006f;
        float v = 1.0f + SEC_AMP[s] * e->cycle_amp * sinf(e->cycle + SEC_PH[s]) + sec_noise[s] + e->sec_trend[s];
        e->sec_trend[s] *= 0.995f;           /* scenario nudges fade slowly */
        /* seasonal fixtures */
        for (int i = 0; i < MAX_EVENTS; i++) {
            const Event *ev = &G.ev[i];
            if (!ev->active) continue;
            if (ev->kind == EV_PEAK && s == SC_CONSUMER) v *= 1.08f;
            if (ev->kind == EV_HOLIDAY && (s == SC_CONSUMER || s == SC_INDUSTRY)) v *= 0.88f;
        }
        e->sector[s] = clampf(v, 0.4f, 1.8f);
        tot += e->sector[s];
    }
    e->trade_idx = tot / NUM_SEC;

    /* hype sentiment: a random walk pulled back toward 1 */
    for (int h = 0; h < 3; h++) e->hype[h] = clampf(e->hype[h] + 0.02f * (1 - e->hype[h]) + rnd_gauss() * 0.03f, 0.2f, 3.0f);

    /* fuel */
    e->fuel_prev = e->fuel;
    e->fuel_inv = clampf(e->fuel_inv * 0.985f + rnd_gauss() * 0.03f, -1, 1);
    e->fuel_fair = 600.0f * (1 + 0.35f * (e->trade_idx - 1)) * (1 - 0.35f * e->fuel_inv) * (1 + 0.45f * e->choke[CK_HORMUZ] + 0.1f * e->choke[CK_SUEZ]);
    e->fuel += (e->fuel_fair - e->fuel) * 0.05f + e->fuel * 0.012f * rnd_gauss();
    if (e->fuel < 150) e->fuel = 150;

    /* interest rates drift slowly toward 4% */
    e->rate = clampf(e->rate + (0.04f - e->rate) * 0.002f, 0, 0.12f);
    e->peak_season = season_factor(G.day) - 1;
    /* world trade grows ~3% a year: cargo demand keeps up with new ships */
    for (int i = 0; i < G.nassets; i++) if (G.a[i].kind == K_RATE) G.a[i].dem0 *= 1.0f + 0.03f / DAYS_PER_YEAR;
}
