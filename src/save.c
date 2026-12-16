/* Saves: PicoHarbor/save1.phs .. save8.phs, autosave.phs.
 *
 * A save is a small fixed header (so the Saves screen can list a slot
 * without reading all of it) followed by chunks:
 *     tag[4]  element size (u32)  element count (u32)  raw elements
 * one chunk per field of G, written as is: saves and loads are a few
 * block writes, not number formatting.
 *
 * Old saves still load: structs only ever grow at the end, a chunk's
 * elements are copied up to the smaller of the two sizes and the rest is
 * zero, unknown tags are skipped and missing chunks keep the zero default.
 * load_game() then repairs anything a newer version expects. */
#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include "game.h"
#include "platform.h"

#define MAGIC 0x32534850u   /* "PHS2": v2 saves; v1.x (market) saves are a different game */

typedef struct {
    uint32_t magic, version;
    int32_t  day;
    uint32_t seed;
    double   equity;
    char     title[32];
} Header;

typedef struct { char tag[4]; void *p; uint32_t size, count; } Field;

#define F1(t, f)  { t, &G.f, sizeof G.f, 1 }
#define FA(t, f)  { t, G.f, sizeof G.f[0], sizeof G.f / sizeof G.f[0] }
static const Field FIELDS[] = {
    F1("VERS", version), F1("SEED", seed), F1("RNG_", rng), F1("DAY_", day), F1("HOUR", hour),
    F1("NPRT", nports), F1("NCOS", ncos), F1("NSHP", nships), F1("NBRT", nberths),
    FA("PORT", port), FA("BRTH", berth), FA("SHIP", s), FA("ROUT", r), FA("CTRC", ct), FA("SALE", sale),
    FA("PROJ", pj), FA("COMP", co), F1("ECON", ec), FA("EVNT", ev),
    FA("GEN_", gen), FA("WAIT", wait), FA("OFFR", offer),
    FA("NWH_", nw_hist), FA("CSH_", cash_hist), FA("FUEH", fuel_hist), FA("RATH", rate_hist), F1("HPOS", hist_pos), F1("HN__", hist_n),
    FA("NEWS", news), F1("NWHD", news_head), F1("NWN_", news_n), FA("LOG_", log), F1("LGHD", log_head), F1("LGN_", log_n),
    F1("OVER", game_over),
};
#define NFIELDS (int)(sizeof FIELDS / sizeof FIELDS[0])

const char *slot_file(int slot) {
    static char b[16];
    if (slot == 0) return "autosave.phs";
    snprintf(b, sizeof b, "save%d.phs", slot);
    return b;
}

int save_game(int slot) {
    void *f = plat_fopen(slot_file(slot), 1);
    if (!f) return 0;
    Header h;
    memset(&h, 0, sizeof h);
    h.magic = MAGIC; h.version = SAVE_VERSION; h.day = G.day; h.seed = G.seed; h.equity = net_worth(0);
    snprintf(h.title, sizeof h.title, "%d ports, %d rivals", G.nports, G.ncos - 1);
    G.version = SAVE_VERSION;
    int ok = plat_fwrite(f, &h, sizeof h) == (int)sizeof h;
    for (int i = 0; i < NFIELDS && ok; i++) {
        const Field *fd = &FIELDS[i];
        uint32_t hdr[2] = { fd->size, fd->count };
        ok = plat_fwrite(f, fd->tag, 4) == 4 && plat_fwrite(f, hdr, 8) == 8;
        /* in pieces: FatFs writes whole sectors straight from our buffer */
        const uint8_t *p = fd->p;
        uint32_t left = fd->size * fd->count;
        while (ok && left) {
            int n = left > 4096 ? 4096 : (int)left;
            ok = plat_fwrite(f, p, n) == n;
            p += n; left -= (uint32_t)n;
        }
    }
    ok = plat_fclose(f) && ok;
    return ok;
}

static int read_all(void *f, void *dst, uint32_t n) {
    uint8_t *p = dst;
    while (n) {
        int k = plat_fread(f, p, n > 4096 ? 4096 : (int)n);
        if (k <= 0) return 0;
        p += k; n -= (uint32_t)k;
    }
    return 1;
}

static int skip(void *f, uint32_t n) {
    uint8_t tmp[256];
    while (n) { uint32_t k = n > sizeof tmp ? sizeof tmp : n; if (!read_all(f, tmp, k)) return 0; n -= k; }
    return 1;
}

int load_game(int slot) {
    void *f = plat_fopen(slot_file(slot), 0);
    if (!f) return 0;
    Header h;
    if (!read_all(f, &h, sizeof h) || h.magic != MAGIC || h.version > SAVE_VERSION) { plat_fclose(f); return 0; }
    memset(&G, 0, sizeof G);
    int ok = 1;
    for (;;) {
        char tag[4]; uint32_t hdr[2];
        if (plat_fread(f, tag, 4) != 4) break;
        if (!read_all(f, hdr, 8)) { ok = 0; break; }
        const Field *fd = NULL;
        for (int i = 0; i < NFIELDS; i++) if (!memcmp(FIELDS[i].tag, tag, 4)) { fd = &FIELDS[i]; break; }
        if (!fd) { if (!skip(f, hdr[0] * hdr[1])) { ok = 0; break; } continue; }
        uint32_t esz = hdr[0], cnt = hdr[1];
        uint32_t take = esz < fd->size ? esz : fd->size;
        for (uint32_t i = 0; i < cnt && ok; i++) {
            if (i < fd->count) {
                ok = read_all(f, (uint8_t *)fd->p + i * fd->size, take) && skip(f, esz - take);
            } else ok = skip(f, esz);
        }
        if (!ok) break;
    }
    plat_fclose(f);
    if (!ok || !G.nports) return 0;
    G.version = SAVE_VERSION;
    return 1;
}

int slot_info(int slot, int32_t *day, double *eq, uint32_t *seed) {
    void *f = plat_fs_ready() ? plat_fopen(slot_file(slot), 0) : NULL;
    if (!f) return 0;
    Header h;
    int ok = read_all(f, &h, sizeof h) && h.magic == MAGIC;
    plat_fclose(f);
    if (!ok) return 0;
    *day = h.day; *eq = h.equity; *seed = h.seed;
    return 1;
}

int slot_title(int slot, char *b, int len) {
    void *f = plat_fs_ready() ? plat_fopen(slot_file(slot), 0) : NULL;
    if (!f) return 0;
    Header h;
    int ok = read_all(f, &h, sizeof h) && h.magic == MAGIC;
    plat_fclose(f);
    if (ok) snprintf(b, len, "%.31s", h.title);
    return ok;
}

int slot_delete(int slot) { return plat_fremove(slot_file(slot)); }
