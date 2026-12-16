/* Reused unchanged from PicoMarket (src/gfx.c). */
/* 4-bit framebuffer with row checksums so only changed rows go to the LCD. */
#include <string.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include "gfx.h"
#include "font6x12.h"
#include "font_tamzen.h"
#include "font_gohu.h"
#include "font_crisp.h"

/* the text font: all 6x12, so layouts stay the same */
static const uint8_t (*FONT)[12] = font6x12;
void gfx_set_font(int f) {
    static const uint8_t (*const ALL[4])[12] = { font6x12, font_tamzen, font_gohu, font_crisp };
    FONT = ALL[f >= 0 && f < 4 ? f : 0];
    gfx_invalidate();
}
#include "platform.h"

int gfx_bold, gfx_tabs_bottom;

/* currency signs the ASCII font lacks: 0x80 euro, 0x81 pound, 0x82 yen,
 * 0x83 rupee, 0x84 bitcoin, 0x85 won */
static const uint8_t extra6x12[6][12] = {
    {0x00,0x38,0x44,0x40,0xF0,0x40,0xF0,0x40,0x44,0x38,0x00,0x00},
    {0x00,0x30,0x48,0x40,0x40,0xF0,0x40,0x40,0x44,0xF8,0x00,0x00},
    {0x00,0x88,0x88,0x50,0x20,0xF8,0x20,0xF8,0x20,0x20,0x00,0x00},
    {0x00,0xF8,0x10,0xF8,0x10,0xE0,0x10,0x20,0x40,0x20,0x10,0x00},
    {0x50,0xF0,0x48,0x48,0x70,0x48,0x48,0x48,0xF0,0x50,0x00,0x00},
    {0x00,0x88,0x88,0xFC,0xA8,0xA8,0xFC,0x50,0x50,0x50,0x00,0x00},
};

uint32_t PALETTE[16] = {   /* Midnight, until the settings load */
    0x0A0E14, 0xE6EAF0, 0x8892A0, 0x2E3744, 0x34D399, 0xF87171, 0x0F3B2C, 0x47181C,
    0xFBBF24, 0x38BDF8, 0x111C30, 0xC084FC, 0xFB923C, 0x1E3A5F, 0xB8C2CF, 0x131A24
};

static uint8_t fb[SCR_W / 2 * SCR_H];
static uint32_t row_sum[SCR_H];

static inline void put(int x, int y, int c) {
    uint8_t *p = &fb[y * (SCR_W / 2) + (x >> 1)];
    if (x & 1) *p = (*p & 0xF0) | (c & 15);
    else       *p = (*p & 0x0F) | ((c & 15) << 4);
}

void gfx_pixel(int x, int y, int c) {
    if ((unsigned)x < SCR_W && (unsigned)y < SCR_H) put(x, y, c);
}

void gfx_clear(int c) { memset(fb, (c << 4) | c, sizeof fb); }

void gfx_fill(int x, int y, int w, int h, int c) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > SCR_W) w = SCR_W - x;
    if (y + h > SCR_H) h = SCR_H - y;
    if (w <= 0 || h <= 0) return;
    for (int yy = y; yy < y + h; yy++) {
        int xx = x, e = x + w;
        if (xx & 1) put(xx++, yy, c);
        int n = (e - xx) / 2;
        if (n > 0) { memset(&fb[yy * (SCR_W / 2) + xx / 2], (c << 4) | c, n); xx += n * 2; }
        if (xx < e) put(xx, yy, c);
    }
}

void gfx_line(int x0, int y0, int x1, int y1, int c) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        gfx_pixel(x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void gfx_char_px(int x, int y, char ch, int fg, int bg) {
    /* bands (title, section, selection) are painted first, with their edges:
     * text on them leaves the band showing rather than painting over it */
    if (bg == C_SEL || bg == C_PANEL || bg == C_BAR) bg = -1;
    unsigned char u = (unsigned char)ch;
    const uint8_t *g;
    if (u >= 0x80 && u <= 0x85) g = extra6x12[u - 0x80];
    else { if (u < 32 || u > 126) u = '?'; g = FONT[u - 32]; }
    for (int r = 0; r < CH; r++) {
        uint8_t bits = g[r];
        if (gfx_bold) bits |= (bits >> 1) & 0xF8;   /* keep the gap column clear */
        for (int c = 0; c < CW; c++) {
            if (bits & (0x80 >> c)) gfx_pixel(x + c, y + r, fg);
            else if (bg >= 0) gfx_pixel(x + c, y + r, bg);
        }
    }
}

void gfx_char_scaled(int x, int y, char ch, int scale, int fg) {
    unsigned char u = (unsigned char)ch;
    const uint8_t *g;
    if (u >= 0x80 && u <= 0x85) g = extra6x12[u - 0x80];
    else if (u < 32 || u > 126) return;
    else g = FONT[u - 32];
    for (int r = 0; r < CH; r++)
        for (int c = 0; c < CW; c++)
            if (g[r] & (0x80 >> c)) gfx_fill(x + c * scale, y + r * scale, scale, scale, fg);
}

void gfx_text_px(int x, int y, const char *s, int fg, int bg) {
    for (; *s; s++, x += CW) gfx_char_px(x, y, *s, fg, bg);
}

int gfx_text(int col, int row, const char *s, int fg, int bg) {
    int n = 0;
    for (; *s && col < COLS; s++, col++, n++)
        gfx_char_px(col * CW + 1, gfx_row_y(row), *s, fg, bg);
    return n;
}

int gfx_textf(int col, int row, int fg, int bg, const char *fmt, ...) {
    char buf[96];
    va_list ap; va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    return gfx_text(col, row, buf, fg, bg);
}

/* text row -> pixel y. With the tab bar at the bottom, row 1 (tabs) moves
 * to the last line and rows 2.. move up one. */
int gfx_row_y(int row) {
    if (gfx_tabs_bottom && row >= 1) row = row == 1 ? ROWS - 1 : row - 1;
    return TOP + row * CH;
}

/* Whole text rows. The three band colours come styled:
 *   C_BAR   title band with an accent underline
 *   C_PANEL section / column header with a hairline beneath
 *   C_SEL   selection bar with an accent edge on the left */
void gfx_rows(int row, int nrows, int bg) {
    for (int r = row; r < row + nrows; r++) {
        int y = gfx_row_y(r);
        gfx_fill(0, y, SCR_W, CH, bg);
        if (bg == C_BAR) gfx_fill(0, y + CH - 1, SCR_W, 1, C_HI);
        else if (bg == C_PANEL) gfx_fill(0, y + CH - 1, SCR_W, 1, C_DARK);
        else if (bg == C_SEL) gfx_fill(0, y, 2, CH, C_HI);
    }
}

/* a filled rectangle with its corner pixels cut */
void gfx_round(int x, int y, int w, int h, int c) {
    gfx_fill(x + 1, y, w - 2, h, c);
    gfx_fill(x, y + 1, 1, h - 2, c);
    gfx_fill(x + w - 1, y + 1, 1, h - 2, c);
}

/* a checkerboard of two colours: an in-between shade from the 16 */
void gfx_dither(int x, int y, int w, int h, int c1, int c2) {
    for (int yy = y; yy < y + h; yy++)
        for (int xx = x; xx < x + w; xx++) gfx_pixel(xx, yy, ((xx ^ yy) & 1) ? c1 : c2);
}

/* a soft drop shadow: every other pixel darkened to the background */
void gfx_shadow(int x, int y, int w, int h) {
    for (int yy = y; yy < y + h; yy++)
        for (int xx = x + ((x ^ yy) & 1); xx < x + w; xx += 2) gfx_pixel(xx, yy, C_BG);
}

void gfx_box(int x, int y, int w, int h, int c) {
    gfx_fill(x, y, w, 1, c); gfx_fill(x, y + h - 1, w, 1, c);
    gfx_fill(x, y, 1, h, c); gfx_fill(x + w - 1, y, 1, h, c);
}

void gfx_invalidate(void) { memset(row_sum, 0, sizeof row_sum); }

void gfx_flush(int force) {
    for (int y = 0; y < SCR_H; y++) {
        const uint8_t *r = &fb[y * (SCR_W / 2)];
        uint32_t h = 2166136261u;
        for (int i = 0; i < SCR_W / 2; i++) { h ^= r[i]; h *= 16777619u; }
        if (!force && h == row_sum[y]) continue;
        row_sum[y] = h;
        plat_lcd_row(y, r);
    }
    plat_lcd_done();
}
