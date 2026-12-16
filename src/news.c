/* News (the world, rivals, ports, policy) and the player's log. */
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include "game.h"
#include "internal.h"
#include "settings.h"

static void push(News *ring, int16_t *head, int16_t *n, int max, int tone, int kind, const char *fmt, va_list ap) {
    News *x = &ring[*head];
    vsnprintf(x->text, sizeof x->text, fmt, ap);
    x->tone = (int8_t)tone; x->kind = (uint8_t)kind;
    x->day = (int16_t)G.day; x->hour = (uint8_t)G.hour;
    *head = (int16_t)((*head + 1) % max);
    if (*n < max) (*n)++;
}

void news_add(int tone, int kind, const char *fmt, ...) {
    if (!CFG.f_news && kind == NW_MARKET) return;
    va_list ap; va_start(ap, fmt);
    push(G.news, &G.news_head, &G.news_n, MAX_NEWS, tone, kind, fmt, ap);
    va_end(ap);
    if (kind != NW_MARKET) game_sfx(SFX_NEWS);
}

void log_add(int tone, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    push(G.log, &G.log_head, &G.log_n, MAX_LOG, tone, 0, fmt, ap);
    va_end(ap);
}
