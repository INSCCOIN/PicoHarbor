#pragma once
#include <stdint.h>

#define SCR_W 320
#define SCR_H 320
#define CW 6
#define CH 12
#define COLS 53
#define ROWS 26
#define TOP 4            /* pixel offset of text row 0 */

enum { C_BG, C_FG, C_DIM, C_DARK, C_UP, C_DN, C_UPBG, C_DNBG,
       C_HI, C_CYAN, C_BAR, C_MAG, C_ORANGE, C_SEL, C_LIGHT, C_PANEL };

void gfx_clear(int c);
void gfx_fill(int x, int y, int w, int h, int c);
void gfx_pixel(int x, int y, int c);
void gfx_line(int x0, int y0, int x1, int y1, int c);
void gfx_char_px(int x, int y, char ch, int fg, int bg);   /* bg < 0 = transparent */
void gfx_char_scaled(int x, int y, char ch, int scale, int fg);
void gfx_text_px(int x, int y, const char *s, int fg, int bg);
/* cell coordinates; returns columns written */
int  gfx_text(int col, int row, const char *s, int fg, int bg);
int  gfx_textf(int col, int row, int fg, int bg, const char *fmt, ...);
void gfx_rows(int row, int nrows, int bg);                  /* clear whole text rows */
void gfx_flush(int force);
void gfx_box(int x, int y, int w, int h, int c);
void gfx_round(int x, int y, int w, int h, int c);          /* filled, corners cut */
void gfx_dither(int x, int y, int w, int h, int c1, int c2);
void gfx_shadow(int x, int y, int w, int h);                /* half-tone drop shadow */
void gfx_set_font(int f);                                   /* 0 Spleen, 1 Tamzen, 2 Gohu, 3 Crisp */
void gfx_invalidate(void);                                  /* resend every row */
int  gfx_row_y(int row);                                    /* text row -> pixel y */
#define ROWY(r) gfx_row_y(r)
extern int gfx_bold, gfx_tabs_bottom;
