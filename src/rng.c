/* Reused from PicoMarket (src/rng.c): xorshift64* on G.rng, so worlds replay from a seed. */
#include <math.h>
#include "game.h"

uint32_t rnd_u32(void) {
    uint64_t x = G.rng;
    x ^= x >> 12; x ^= x << 25; x ^= x >> 27;
    G.rng = x;
    return (uint32_t)((x * 0x2545F4914F6CDD1DULL) >> 32);
}
float rnd_f(void) { return (rnd_u32() >> 8) * (1.0f / 16777216.0f); }
float rnd_range(float a, float b) { return a + (b - a) * rnd_f(); }
int rnd_int(int n) { return n <= 0 ? 0 : (int)(rnd_u32() % (uint32_t)n); }
float rnd_gauss(void) {
    float u1 = rnd_f(), u2 = rnd_f();
    if (u1 < 1e-7f) u1 = 1e-7f;
    return sqrtf(-2.0f * logf(u1)) * cosf(6.2831853f * u2);
}
uint32_t hash32(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16;
    return x;
}
float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }
int clampi(int x, int lo, int hi) { return x < lo ? lo : (x > hi ? hi : x); }
