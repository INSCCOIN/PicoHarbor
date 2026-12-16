/* The player's own scenarios and challenges.
 *
 * Each one is a plain text file in PicoHarbor/Challenges on the SD card:
 * NAME.scn for a scenario (a world with starting conditions and a goal) or
 * NAME.chal for a challenge (a world from a seed, a goal and rules). The
 * file name is the name shown in the picker. Files can be written or edited
 * on a PC; unknown keys are ignored and missing ones take their defaults.
 *
 * A share code carries everything except the name, description and records
 * in 20 letters and digits, written as 23 characters: XXXXX-XXXXX-XXXXX-XXXXX.
 * Bits, low first: type 1, seed 32, cash 5, ports 5, operators 5, fuel 2,
 * congestion 2, cycle 2, hype 2, disruption 3, harbor 3, fleet 3, goal 3,
 * target 10, months 5, rules 6, floor 7, checksum 4  = 100 bits. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include "game.h"
#include "platform.h"

#define DIR_NAME "Challenges"
static const char B32[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";

/* cash ladder: 100k, 200k, 500k, 1M ... 5B */
static double cash_of(int ci) {
    static const int M[3] = { 1, 2, 5 };
    ci = clampi(ci, 0, 31);
    double v = M[ci % 3] * 1e5;
    for (int k = 0; k < ci / 3; k++) v *= 10;
    return v;
}
static int cash_ci(double cash) {
    int best = 0;
    for (int i = 1; i < 32; i++) if (fabs(log(cash_of(i) / cash)) < fabs(log(cash_of(best) / cash))) best = i;
    return best;
}

void custom_defaults(Custom *c) {
    memset(c, 0, sizeof *c);
    snprintf(c->name, sizeof c->name, "My harbor");
    c->d.seed = 1234; c->d.cash = 50e6f; c->d.nports = 14; c->d.nops = 20;
    c->d.goal = GL_REACH; c->d.target = 150; c->d.months = 12;
    c->best = -1e9f;
}

/* ---------- bits ---------- */
static void put_bits(uint8_t *b, int *pos, uint32_t v, int n) {
    for (int i = 0; i < n; i++, (*pos)++) if (v & (1u << i)) b[*pos >> 3] |= (uint8_t)(1 << (*pos & 7));
}
static uint32_t get_bits(const uint8_t *b, int *pos, int n) {
    uint32_t v = 0;
    for (int i = 0; i < n; i++, (*pos)++) if (b[*pos >> 3] & (1 << (*pos & 7))) v |= 1u << i;
    return v;
}

void code_encode(const ScnDef *d, int chal, char *out) {
    uint8_t b[13] = { 0 };
    int p = 0;
    put_bits(b, &p, (uint32_t)chal, 1);
    put_bits(b, &p, d->seed, 32);
    put_bits(b, &p, (uint32_t)cash_ci(d->cash), 5);
    put_bits(b, &p, (uint32_t)clampi(d->nports - MIN_PORTS, 0, 31), 5);
    put_bits(b, &p, (uint32_t)clampi(d->nops - MIN_AI, 0, 31), 5);
    put_bits(b, &p, d->fuel & 3, 2);
    put_bits(b, &p, d->congest & 3, 2);
    put_bits(b, &p, d->cycle & 3, 2);
    put_bits(b, &p, d->hype & 3, 2);
    put_bits(b, &p, d->disrupt & 7, 3);
    put_bits(b, &p, d->harbor & 7, 3);
    put_bits(b, &p, d->fleet & 7, 3);
    put_bits(b, &p, d->goal & 7, 3);
    put_bits(b, &p, (uint32_t)clampi(d->target, 0, 1023), 10);
    put_bits(b, &p, (uint32_t)clampi(d->months, 1, 31), 5);
    put_bits(b, &p, d->restrict_ & 63, 6);
    put_bits(b, &p, d->floor_pct & 127, 7);
    uint32_t sum = 0;
    for (int i = 0; i < 12; i++) sum = sum * 31 + b[i];
    put_bits(b, &p, (hash32(sum) & 15), 4);
    int k = 0;
    p = 0;
    for (int i = 0; i < 20; i++) {
        if (i && i % 5 == 0) out[k++] = '-';
        out[k++] = B32[get_bits(b, &p, 5)];
    }
    out[k] = 0;
}

int code_decode(const char *s, ScnDef *d, int *chal) {
    uint8_t b[13] = { 0 };
    int p = 0, n = 0;
    for (; *s; s++) {
        int c = toupper((unsigned char)*s);
        if (c == '-' || c == ' ') continue;
        if (c == 'O') c = '0';
        if (c == 'I' || c == 'L') c = 'L';
        const char *q = strchr(B32, c);
        if (!q || n >= 20) return 0;
        put_bits(b, &p, (uint32_t)(q - B32), 5);
        n++;
    }
    if (n != 20) return 0;
    p = 0;
    memset(d, 0, sizeof *d);
    *chal = (int)get_bits(b, &p, 1);
    d->seed = get_bits(b, &p, 32);
    d->cash = (float)cash_of((int)get_bits(b, &p, 5));
    d->nports = (uint8_t)(MIN_PORTS + get_bits(b, &p, 5));
    d->nops = (uint8_t)(MIN_AI + get_bits(b, &p, 5));
    d->fuel = (uint8_t)get_bits(b, &p, 2);
    d->congest = (uint8_t)get_bits(b, &p, 2);
    d->cycle = (uint8_t)get_bits(b, &p, 2);
    d->hype = (uint8_t)get_bits(b, &p, 2);
    d->disrupt = (uint8_t)get_bits(b, &p, 3);
    d->harbor = (uint8_t)get_bits(b, &p, 3);
    d->fleet = (uint8_t)get_bits(b, &p, 3);
    d->goal = (uint8_t)get_bits(b, &p, 3);
    d->target = (int16_t)get_bits(b, &p, 10);
    d->months = (uint8_t)get_bits(b, &p, 5);
    d->restrict_ = (uint8_t)get_bits(b, &p, 6);
    d->floor_pct = (uint8_t)get_bits(b, &p, 7);
    uint32_t want = get_bits(b, &p, 4);
    uint8_t c[13]; memcpy(c, b, 13);
    c[12] &= 0x0F;   /* bits 96..99 are the checksum */
    uint32_t sum = 0;
    for (int i = 0; i < 12; i++) sum = sum * 31 + c[i];
    if ((hash32(sum) & 15) != want) return 0;
    if (d->goal >= NUM_GOAL || d->nports > MAX_PORTS || d->nops > MAX_AI) return 0;
    return 1;
}

/* ---------- files ---------- */
struct listctx { char (*names)[CUSTOM_NAME + 6]; int n, max; };
static int list_cb(const char *name, void *vctx) {
    struct listctx *c = vctx;
    const char *dot = strrchr(name, '.');
    if (!dot || (strcasecmp(dot, ".scn") && strcasecmp(dot, ".chal"))) return 1;
    if ((int)strlen(name) >= CUSTOM_NAME + 6) return 1;
    snprintf(c->names[c->n++], CUSTOM_NAME + 6, "%s", name);
    return c->n < c->max;
}

int custom_list(char names[][CUSTOM_NAME + 6], int max) {
    struct listctx c = { names, 0, max };
    plat_dir(DIR_NAME, list_cb, &c);
    /* alphabetical */
    for (int i = 1; i < c.n; i++) {
        char t[CUSTOM_NAME + 6]; memcpy(t, names[i], sizeof t);
        int j = i - 1;
        while (j >= 0 && strcasecmp(names[j], t) > 0) { memcpy(names[j + 1], names[j], sizeof t); j--; }
        memcpy(names[j + 1], t, sizeof t);
    }
    return c.n;
}

void custom_file(char *b, int len, const Custom *c) {
    snprintf(b, len, "%s/%s.%s", DIR_NAME, c->name, c->chal ? "chal" : "scn");
}

static const char *GOAL_KEY[NUM_GOAL] = { "reach", "end", "index", "short", "rank", "assets", "calls" };

int custom_save(const Custom *c) {
    char path[64]; custom_file(path, sizeof path, c);
    char buf[900]; int n = 0;
    const ScnDef *d = &c->d;
    char code[24]; code_encode(d, c->chal, code);
    n += snprintf(buf + n, sizeof buf - n, "# PicoHarbor %s. Edit freely; unknown keys are ignored.\n", c->chal ? "challenge" : "scenario");
    n += snprintf(buf + n, sizeof buf - n, "name=%s\ndesc1=%s\ndesc2=%s\ncode=%s\n", c->name, c->desc[0], c->desc[1], code);
    n += snprintf(buf + n, sizeof buf - n, "seed=%u\ncash=%.0f\nports=%d\noperators=%d\n", (unsigned)d->seed, d->cash, d->nports, d->nops);
    if (!c->chal)
        n += snprintf(buf + n, sizeof buf - n, "fuel=%d\ncongestion=%d\ncycle=%d\nhype=%d\ndisruption=%d\nharbor=%d\nfleet=%d\n",
                      d->fuel, d->congest, d->cycle, d->hype, d->disrupt, d->harbor, d->fleet);
    n += snprintf(buf + n, sizeof buf - n, "goal=%s\ntarget=%d\nmonths=%d\n", GOAL_KEY[d->goal % NUM_GOAL], d->target, d->months);
    n += snprintf(buf + n, sizeof buf - n, "rules=%s%s%s%s%s%s\nfloor=%d\n",
                  d->restrict_ & R_NOSHORT ? "noshort," : "", d->restrict_ & R_NOOPT ? "nooptions," : "",
                  d->restrict_ & R_NOFUT ? "nofutures," : "", d->restrict_ & R_NOHYPE ? "nohype," : "",
                  d->restrict_ & R_PHYS ? "physical," : "", d->restrict_ & R_FLOOR ? "floor," : "", d->floor_pct);
    n += snprintf(buf + n, sizeof buf - n, "tried=%u\nwon=%u\nbest=%.2f\n", c->tried, c->won, c->won ? c->best : 0.0f);
    void *f = plat_fopen(path, 1);
    if (!f) return 0;
    int ok = plat_fwrite(f, buf, n) == n;
    return plat_fclose(f) && ok;
}

int custom_load(const char *file, Custom *c) {
    char path[64]; snprintf(path, sizeof path, "%s/%s", DIR_NAME, file);
    custom_defaults(c);
    const char *dot = strrchr(file, '.');
    c->chal = dot && !strcasecmp(dot, ".chal");
    snprintf(c->name, sizeof c->name, "%.*s", (int)(dot ? dot - file : (long)strlen(file)) < CUSTOM_NAME - 1 ? (int)(dot ? dot - file : (long)strlen(file)) : CUSTOM_NAME - 1, file);
    void *f = plat_fopen(path, 0);
    if (!f) return 0;
    char buf[900];
    int n = plat_fread(f, buf, sizeof buf - 1);
    plat_fclose(f);
    if (n <= 0) return 0;
    buf[n] = 0;
    ScnDef *d = &c->d;
    for (char *line = strtok(buf, "\r\n"); line; line = strtok(NULL, "\r\n")) {
        if (line[0] == '#') continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        const char *k = line, *v = eq + 1;
        int iv = atoi(v);
        if (!strcmp(k, "desc1")) snprintf(c->desc[0], sizeof c->desc[0], "%s", v);
        else if (!strcmp(k, "desc2")) snprintf(c->desc[1], sizeof c->desc[1], "%s", v);
        else if (!strcmp(k, "seed")) d->seed = (uint32_t)strtoul(v, NULL, 10);
        else if (!strcmp(k, "cash")) d->cash = (float)atof(v);
        else if (!strcmp(k, "ports")) d->nports = (uint8_t)clampi(iv, MIN_PORTS, MAX_PORTS);
        else if (!strcmp(k, "operators")) d->nops = (uint8_t)clampi(iv, MIN_AI, MAX_AI);
        else if (!strcmp(k, "fuel")) d->fuel = (uint8_t)clampi(iv, 0, 2);
        else if (!strcmp(k, "congestion")) d->congest = (uint8_t)clampi(iv, 0, 3);
        else if (!strcmp(k, "cycle")) d->cycle = (uint8_t)clampi(iv, 0, 3);
        else if (!strcmp(k, "hype")) d->hype = (uint8_t)clampi(iv, 0, 2);
        else if (!strcmp(k, "disruption")) d->disrupt = (uint8_t)clampi(iv, 0, 4);
        else if (!strcmp(k, "harbor")) d->harbor = (uint8_t)clampi(iv, 0, 7);
        else if (!strcmp(k, "fleet")) d->fleet = (uint8_t)clampi(iv, 0, 7);
        else if (!strcmp(k, "goal")) { for (int g = 0; g < NUM_GOAL; g++) if (!strcmp(v, GOAL_KEY[g])) d->goal = (uint8_t)g; }
        else if (!strcmp(k, "target")) d->target = (int16_t)clampi(iv, 0, 1023);
        else if (!strcmp(k, "months")) d->months = (uint8_t)clampi(iv, 1, 24);
        else if (!strcmp(k, "rules")) {
            d->restrict_ = 0;
            if (strstr(v, "noshort")) d->restrict_ |= R_NOSHORT;
            if (strstr(v, "nooption")) d->restrict_ |= R_NOOPT;
            if (strstr(v, "nofuture")) d->restrict_ |= R_NOFUT;
            if (strstr(v, "nohype")) d->restrict_ |= R_NOHYPE;
            if (strstr(v, "physical")) d->restrict_ |= R_PHYS;
            if (strstr(v, "floor")) d->restrict_ |= R_FLOOR;
        }
        else if (!strcmp(k, "floor")) d->floor_pct = (uint8_t)clampi(iv, 0, 100);
        else if (!strcmp(k, "tried")) c->tried = (uint16_t)iv;
        else if (!strcmp(k, "won")) c->won = (uint16_t)iv;
        else if (!strcmp(k, "best")) c->best = (float)atof(v);
    }
    if (d->cash < 1e5f) d->cash = 1e5f;
    if (!c->won) c->best = -1e9f;
    return 1;
}

int custom_delete(const char *file) {
    char path[64]; snprintf(path, sizeof path, "%s/%s", DIR_NAME, file);
    return plat_fremove(path);
}

/* won: -1 = a new try, 0 = lost, 1 = won */
void custom_record(const char *file, int won, float ret) {
    Custom c;
    if (!custom_load(file, &c)) return;
    if (won < 0) c.tried++;
    else if (won) { c.won++; if (ret > c.best) c.best = ret; }
    custom_save(&c);
}
