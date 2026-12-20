#ifndef COMMON_H
#define COMMON_H
#include <math.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#define PI_F 3.14159265f
#define TAU_F 6.28318531f
#define GRAV 9.81f

typedef struct { float x, y, z; } V3;

static inline float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static inline float absf_(float v) { return v < 0 ? -v : v; }
static inline float signf_(float v) { return v < 0 ? -1.f : 1.f; }
static inline float minf_(float a, float b) { return a < b ? a : b; }
static inline float maxf_(float a, float b) { return a > b ? a : b; }
static inline float smooth01(float t) { t = clampf(t, 0, 1); return t * t * (3 - 2 * t); }
static inline float wrap_pi(float a) {
    while (a > PI_F) a -= TAU_F;
    while (a < -PI_F) a += TAU_F;
    return a;
}
/* wygładzanie niezależne od fps: zbliża a do b */
static inline float approach(float a, float b, float rate, float dt) {
    float k = 1.f - expf(-rate * dt);
    return a + (b - a) * k;
}
static inline float move_toward_f(float a, float b, float step) {
    if (a < b) return a + step < b ? a + step : b;
    return a - step > b ? a - step : b;
}

/* prosty, deterministyczny generator losowy */
static inline uint32_t rng_next(uint32_t *s) {
    *s = *s * 1664525u + 1013904223u;
    return (*s >> 8);
}
static inline float rng_f(uint32_t *s) { return (rng_next(s) & 0xFFFF) / 65535.0f; }
static inline float rng_range(uint32_t *s, float a, float b) { return a + (b - a) * rng_f(s); }

/* kolor ABGR (format PSP GU 8888) */
#define RGBA(r, g, b, a) ((((uint32_t)(a)) << 24) | (((uint32_t)(b)) << 16) | (((uint32_t)(g)) << 8) | ((uint32_t)(r)))
static inline uint32_t col_scale(uint32_t c, float k) {
    int r = (int)clampf((c & 255) * k, 0, 255);
    int g = (int)clampf(((c >> 8) & 255) * k, 0, 255);
    int b = (int)clampf(((c >> 16) & 255) * k, 0, 255);
    return (c & 0xFF000000u) | ((uint32_t)b << 16) | ((uint32_t)g << 8) | (uint32_t)r;
}
static inline uint32_t col_mix(uint32_t a, uint32_t b, float t) {
    int r = (int)(lerpf((float)(a & 255), (float)(b & 255), t));
    int g = (int)(lerpf((float)((a >> 8) & 255), (float)((b >> 8) & 255), t));
    int bl = (int)(lerpf((float)((a >> 16) & 255), (float)((b >> 16) & 255), t));
    int al = (int)(lerpf((float)((a >> 24) & 255), (float)((b >> 24) & 255), t));
    return RGBA(r, g, bl, al);
}
static inline uint32_t col_alpha(uint32_t c, float a) {
    int al = (int)(a * 255.f); if (al < 0) al = 0; if (al > 255) al = 255;
    return (c & 0x00FFFFFFu) | ((uint32_t)al << 24);
}

/* wejście gracza (wypełniane w main.c) */
typedef struct {
    float stickX, stickY;          /* -1..1 */
    unsigned held, pressed;        /* maski przycisków */
} Pad;

#define B_CROSS    (1u<<0)
#define B_CIRCLE   (1u<<1)
#define B_SQUARE   (1u<<2)
#define B_TRIANGLE (1u<<3)
#define B_L        (1u<<4)
#define B_R        (1u<<5)
#define B_START    (1u<<6)
#define B_SELECT   (1u<<7)
#define B_UP       (1u<<8)
#define B_DOWN     (1u<<9)
#define B_LEFT     (1u<<10)
#define B_RIGHT    (1u<<11)

#endif
