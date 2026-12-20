#ifndef RENDER_H
#define RENDER_H
#include "model.h"
#include "fx.h"
#include "physics.h"

typedef struct { V3 eye, target; float fov; } Cam;

typedef struct {
    const World *w; const Car *car; const Fx *fx; const SkidBuf *sk;
    Cam cam;
    int  drawWorld, drawCar, hideCarBody;
    int  tod, rain;                 /* pora dnia 0..2, deszcz */
    float time;
    int  headlights; float brake, reverse;
    float neon;                     /* 0..1 */
    int  showroom; float showAng;   /* podgląd samochodu w garażu */
    float showDrop;
    float flash;                    /* błysk ekranu przy uderzeniu */
    int bgCustom; uint32_t bgTop, bgHor;
} Scene;

void r_init(void);
void r_shutdown(void);
void r_begin(void);
/* HUD (rysowane na końcu) */
void r_rect(float x, float y, float w, float h, uint32_t col);
void r_rect_grad(float x, float y, float w, float h, uint32_t top, uint32_t bottom);
void r_text(float x, float y, const char *s, float scale, uint32_t col);
void r_text_shadow(float x, float y, const char *s, float scale, uint32_t col);
void r_text_center(float cx, float y, const char *s, float scale, uint32_t col);
float r_text_width(const char *s, float scale);
void r_arc(float cx, float cy, float r0, float r1, float a0, float a1, uint32_t col);
void r_line(float x0, float y0, float x1, float y1, float w, uint32_t col);
void r_tri(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t col);
void r_render(const Scene *sc);
void r_get_cam_vectors(V3 *right, V3 *up);

#endif
