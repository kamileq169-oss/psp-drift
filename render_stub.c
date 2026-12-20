#include "../src/render.h"
static int calls = 0;
void r_init(void) {} void r_shutdown(void) {} void r_begin(void) {}
void r_rect(float x, float y, float w, float h, uint32_t c) { calls++; if (!isfinite(x+y+w+h)) { puts("BAD rect"); abort(); } }
void r_rect_grad(float x, float y, float w, float h, uint32_t a, uint32_t b) { calls++; }
void r_text(float x, float y, const char *s, float sc, uint32_t c) { calls++; if (!s) abort(); }
void r_text_shadow(float x, float y, const char *s, float sc, uint32_t c) { r_text(x,y,s,sc,c); }
void r_text_center(float x, float y, const char *s, float sc, uint32_t c) { r_text(x,y,s,sc,c); }
float r_text_width(const char *s, float sc) { int n = 0; while (*s) { if (((unsigned char)*s & 0xC0) != 0x80) n++; s++; } return n * 8.f * sc; }
void r_arc(float a, float b, float c, float d, float e, float f, uint32_t g) { calls++; }
void r_line(float a, float b, float c, float d, float e, uint32_t f) { calls++; }
void r_tri(float a, float b, float c, float d, float e, float f, uint32_t g) { calls++; }
void r_get_cam_vectors(V3 *r, V3 *u) {}
void r_render(const Scene *sc) {
    if (!isfinite(sc->cam.eye.x + sc->cam.eye.y + sc->cam.eye.z + sc->cam.target.x + sc->cam.target.z + sc->cam.fov)) { puts("BAD CAM"); abort(); }
    if (sc->car && !isfinite(sc->car->x + sc->car->z + sc->car->h + sc->car->pitch + sc->car->roll)) { puts("BAD CAR"); abort(); }
}
