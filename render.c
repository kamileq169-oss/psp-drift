#include "render.h"
#include "font_data.h"
#include <malloc.h>
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspgu.h>

#define BUF_W 512
#define SCR_W 480
#define SCR_H 272

typedef struct { float u, v; uint32_t c; float x, y, z; } VTC;

#define FMT_VC3  (GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D)
#define FMT_VTC3 (GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D)
#define FMT_VC2  (GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D)
#define FMT_VTC2 (GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D)

static unsigned int __attribute__((aligned(16))) s_list[262144];

/* ----------------------------------------------------- arena dynamiczna */
#define A_GROUND 7000   /* ślady, cienie, plamy światła (VC) */
#define A_HUDC   9000
#define A_HUDT   9000   /* tekst (VTC, sprite = 2 wierzch.) */
#define A_PART   2400
#define A_GLOW   1200
#define A_MISC   900
#define A_SKID   7200   /* ślady opon (rysowane bezpośrednio, bez podziału) */
static VC  *a_ground, *a_hudc, *a_misc, *a_skid; static int n_skid; static VTC *a_hudt, *a_part, *a_glow, *a_groundT;
static int  n_ground, n_hudc, n_hudt, n_part, n_glow, n_misc, n_groundT;
#define A_GROUNDT 6000

static uint32_t *s_fontTex, *s_glowTex;
/* bufor na geometrie po podziale (patrz draw_safe) */
#define A_CLIP 120000
static VC *a_clip; static int n_clip;
static float s_vp[16];
static float s_view[16], s_proj[16];
static V3 s_camRight, s_camUp;

/* ----------------------------------------------------- macierze */
static void m_ident(float *m) { memset(m, 0, 64); m[0] = m[5] = m[10] = m[15] = 1; }
static void m_mul(float *o, const float *a, const float *b) {
    float r[16];
    for (int c = 0; c < 4; c++) for (int rr = 0; rr < 4; rr++) {
        float s = 0; for (int k = 0; k < 4; k++) s += a[k * 4 + rr] * b[c * 4 + k];
        r[c * 4 + rr] = s;
    }
    memcpy(o, r, 64);
}
static void m_trans(float *m, float x, float y, float z) { m_ident(m); m[12] = x; m[13] = y; m[14] = z; }
static void m_roty(float *m, float a) { m_ident(m); float c = cosf(a), s = sinf(a); m[0] = c; m[2] = -s; m[8] = s; m[10] = c; }
static void m_rotx(float *m, float a) { m_ident(m); float c = cosf(a), s = sinf(a); m[5] = c; m[6] = s; m[9] = -s; m[10] = c; }
static void m_rotz(float *m, float a) { m_ident(m); float c = cosf(a), s = sinf(a); m[0] = c; m[1] = s; m[4] = -s; m[5] = c; }
static void m_scale(float *m, float x, float y, float z) { m_ident(m); m[0] = x; m[5] = y; m[10] = z; }
static void m_persp(float *m, float fovDeg, float aspect, float zn, float zf) {
    memset(m, 0, 64);
    float f = 1.f / tanf(fovDeg * 0.5f * PI_F / 180.f);
    m[0] = f / aspect; m[5] = f; m[10] = (zf + zn) / (zn - zf); m[11] = -1.f; m[14] = 2.f * zf * zn / (zn - zf);
}
static void m_lookat(float *m, V3 e, V3 t, V3 up) {
    V3 f = { t.x - e.x, t.y - e.y, t.z - e.z };
    float l = sqrtf(f.x * f.x + f.y * f.y + f.z * f.z); f.x /= l; f.y /= l; f.z /= l;
    V3 s = { f.y * up.z - f.z * up.y, f.z * up.x - f.x * up.z, f.x * up.y - f.y * up.x };
    l = sqrtf(s.x * s.x + s.y * s.y + s.z * s.z); s.x /= l; s.y /= l; s.z /= l;
    V3 u = { s.y * f.z - s.z * f.y, s.z * f.x - s.x * f.z, s.x * f.y - s.y * f.x };
    m_ident(m);
    m[0] = s.x; m[4] = s.y; m[8] = s.z;   m[12] = -(s.x * e.x + s.y * e.y + s.z * e.z);
    m[1] = u.x; m[5] = u.y; m[9] = u.z;   m[13] = -(u.x * e.x + u.y * e.y + u.z * e.z);
    m[2] = -f.x; m[6] = -f.y; m[10] = -f.z; m[14] = f.x * e.x + f.y * e.y + f.z * e.z;
    s_camRight = s; s_camUp = u;
}
void r_get_cam_vectors(V3 *r, V3 *u) { *r = s_camRight; *u = s_camUp; }

/* ----------------------------------------------------- init */
void r_init(void) {
    a_ground = (VC *)memalign(16, sizeof(VC) * A_GROUND);
    a_hudc = (VC *)memalign(16, sizeof(VC) * A_HUDC);
    a_misc = (VC *)memalign(16, sizeof(VC) * A_MISC);
    a_skid = (VC *)memalign(16, sizeof(VC) * A_SKID);
    a_clip = (VC *)memalign(16, sizeof(VC) * A_CLIP);
    a_hudt = (VTC *)memalign(16, sizeof(VTC) * A_HUDT);
    a_part = (VTC *)memalign(16, sizeof(VTC) * A_PART);
    a_glow = (VTC *)memalign(16, sizeof(VTC) * A_GLOW);
    a_groundT = (VTC *)memalign(16, sizeof(VTC) * A_GROUNDT);
    /* tekstura czcionki 128x128 */
    s_fontTex = (uint32_t *)memalign(16, 128 * 128 * 4);
    memset(s_fontTex, 0, 128 * 128 * 4);
    for (int y = 0; y < 96; y++) for (int x = 0; x < 128; x++) {
        int bit = font_bits[y * 16 + (x >> 3)] & (0x80 >> (x & 7));
        s_fontTex[y * 128 + x] = bit ? 0xFFFFFFFFu : 0x00FFFFFFu;
    }
    /* znak stopnia (brak w atlasie) - glif 113 */
    { static const unsigned char deg[5] = { 0x18, 0x24, 0x24, 0x18, 0x00 };
      int ox = (113 & 15) * 8, oy = (113 >> 4) * 12 + 1;
      for (int y = 0; y < 5; y++) for (int x = 0; x < 8; x++)
          if (deg[y] & (0x80 >> x)) s_fontTex[(oy + y) * 128 + ox + x] = 0xFFFFFFFFu; }
    /* miękki okrąg 64x64 */
    s_glowTex = (uint32_t *)memalign(16, 64 * 64 * 4);
    for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) {
        float dx = (x - 31.5f) / 32.f, dy = (y - 31.5f) / 32.f, r = sqrtf(dx * dx + dy * dy);
        float a = clampf(1.f - r, 0, 1); a = a * a * (3.f - 2.f * a);
        s_glowTex[y * 64 + x] = ((uint32_t)(a * 255.f) << 24) | 0x00FFFFFFu;
    }
    sceKernelDcacheWritebackAll();

    sceGuInit();
    sceGuStart(GU_DIRECT, s_list);
    sceGuDrawBuffer(GU_PSM_8888, (void *)0, BUF_W);
    sceGuDispBuffer(SCR_W, SCR_H, (void *)0x88000, BUF_W);
    sceGuDepthBuffer((void *)0x110000, BUF_W);
    sceGuOffset(2048 - (SCR_W / 2), 2048 - (SCR_H / 2));
    sceGuViewport(2048, 2048, SCR_W, SCR_H);
    sceGuDepthRange(65535, 0);
    sceGuScissor(0, 0, SCR_W, SCR_H);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDepthFunc(GU_GEQUAL);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuFrontFace(GU_CW);
    sceGuShadeModel(GU_SMOOTH);
    sceGuDisable(GU_CULL_FACE);
    sceGuEnable(GU_CLIP_PLANES);
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);
}
void r_shutdown(void) { sceGuTerm(); }

void r_begin(void) { n_hudc = 0; n_hudt = 0; }

/* ----------------------------------------------------- HUD (2D) */
static void hud_quad(float x0, float y0, float x1, float y1, uint32_t c0, uint32_t c1) {
    if (n_hudc + 6 > A_HUDC) return;
    VC *v = &a_hudc[n_hudc]; n_hudc += 6;
    v[0] = (VC){ c0, x0, y0, 0 }; v[1] = (VC){ c0, x1, y0, 0 }; v[2] = (VC){ c1, x1, y1, 0 };
    v[3] = (VC){ c0, x0, y0, 0 }; v[4] = (VC){ c1, x1, y1, 0 }; v[5] = (VC){ c1, x0, y1, 0 };
}
void r_rect(float x, float y, float w, float h, uint32_t col) { hud_quad(x, y, x + w, y + h, col, col); }
void r_rect_grad(float x, float y, float w, float h, uint32_t top, uint32_t bottom) {
    if (n_hudc + 6 > A_HUDC) return;
    VC *v = &a_hudc[n_hudc]; n_hudc += 6;
    v[0] = (VC){ top, x, y, 0 }; v[1] = (VC){ top, x + w, y, 0 }; v[2] = (VC){ bottom, x + w, y + h, 0 };
    v[3] = (VC){ top, x, y, 0 }; v[4] = (VC){ bottom, x + w, y + h, 0 }; v[5] = (VC){ bottom, x, y + h, 0 };
}
void r_tri(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t col) {
    if (n_hudc + 3 > A_HUDC) return;
    VC *v = &a_hudc[n_hudc]; n_hudc += 3;
    v[0] = (VC){ col, x0, y0, 0 }; v[1] = (VC){ col, x1, y1, 0 }; v[2] = (VC){ col, x2, y2, 0 };
}
void r_line(float x0, float y0, float x1, float y1, float w, uint32_t col) {
    float dx = x1 - x0, dy = y1 - y0, l = sqrtf(dx * dx + dy * dy); if (l < 0.001f) return;
    float nx = -dy / l * w * 0.5f, ny = dx / l * w * 0.5f;
    if (n_hudc + 6 > A_HUDC) return;
    VC *v = &a_hudc[n_hudc]; n_hudc += 6;
    v[0] = (VC){ col, x0 + nx, y0 + ny, 0 }; v[1] = (VC){ col, x0 - nx, y0 - ny, 0 }; v[2] = (VC){ col, x1 - nx, y1 - ny, 0 };
    v[3] = (VC){ col, x0 + nx, y0 + ny, 0 }; v[4] = (VC){ col, x1 - nx, y1 - ny, 0 }; v[5] = (VC){ col, x1 + nx, y1 + ny, 0 };
}
void r_arc(float cx, float cy, float r0, float r1, float a0, float a1, uint32_t col) {
    int seg = (int)(fabsf(a1 - a0) / 0.12f) + 1; if (seg > 40) seg = 40;
    for (int i = 0; i < seg; i++) {
        float t0 = a0 + (a1 - a0) * i / seg, t1 = a0 + (a1 - a0) * (i + 1) / seg;
        float c0 = cosf(t0), s0 = sinf(t0), c1 = cosf(t1), s1 = sinf(t1);
        if (n_hudc + 6 > A_HUDC) return;
        VC *v = &a_hudc[n_hudc]; n_hudc += 6;
        v[0] = (VC){ col, cx + c0 * r0, cy + s0 * r0, 0 }; v[1] = (VC){ col, cx + c0 * r1, cy + s0 * r1, 0 }; v[2] = (VC){ col, cx + c1 * r1, cy + s1 * r1, 0 };
        v[3] = (VC){ col, cx + c0 * r0, cy + s0 * r0, 0 }; v[4] = (VC){ col, cx + c1 * r1, cy + s1 * r1, 0 }; v[5] = (VC){ col, cx + c1 * r0, cy + s1 * r0, 0 };
    }
}

static const unsigned short k_pl[18] = { 0x105, 0x107, 0x119, 0x142, 0x144, 0xF3, 0x15B, 0x17A, 0x17C, 0x104, 0x106, 0x118, 0x141, 0x143, 0xD3, 0x15A, 0x179, 0x17B };
#define GLYPH_DEG 113
static int next_glyph(const char **p) {
    const unsigned char *s = (const unsigned char *)*p; unsigned cp;
    if (s[0] < 0x80) { cp = s[0]; *p += 1; }
    else if ((s[0] & 0xE0) == 0xC0 && s[1]) { cp = ((s[0] & 0x1F) << 6) | (s[1] & 0x3F); *p += 2; }
    else { cp = '?'; *p += 1; }
    if (cp >= 32 && cp < 127) return (int)cp - 32;
    for (int i = 0; i < 18; i++) if (k_pl[i] == cp) return 95 + i;
    if (cp == 0xB0) return GLYPH_DEG;
    return '?' - 32;
}
float r_text_width(const char *s, float scale) { int n = 0; while (*s) { next_glyph(&s); n++; } return n * 8.f * scale; }
void r_text(float x, float y, const char *s, float scale, uint32_t col) {
    while (*s) {
        int g = next_glyph(&s);
        if (g != 0 && n_hudt + 2 <= A_HUDT) {
            int cx = g & 15, cy = g >> 4;
            /* GU_TRANSFORM_2D: UV podaje sie w texelach (nie 0..1) */
            float u0 = cx * 8.f, v0 = cy * 12.f, u1 = u0 + 8.f, v1 = v0 + 12.f;
            VTC *v = &a_hudt[n_hudt]; n_hudt += 2;
            v[0] = (VTC){ u0, v0, col, x, y, 0 }; v[1] = (VTC){ u1, v1, col, x + 8.f * scale, y + 12.f * scale, 0 };
        }
        x += 8.f * scale;
    }
}
void r_text_shadow(float x, float y, const char *s, float scale, uint32_t col) {
    r_text(x + scale, y + scale, s, scale, RGBA(0, 0, 0, (int)((col >> 24) * 0.8f)));
    r_text(x, y, s, scale, col);
}
void r_text_center(float cx, float y, const char *s, float scale, uint32_t col) {
    r_text_shadow(cx - r_text_width(s, scale) * 0.5f, y, s, scale, col);
}

/* ----------------------------------------------------- dynamiczne 3D */
static void gq(V3 a, V3 b, V3 c, V3 d, uint32_t ca, uint32_t cb, uint32_t cc, uint32_t cd) {
    if (n_ground + 6 > A_GROUND) return;
    VC *v = &a_ground[n_ground]; n_ground += 6;
    v[0] = (VC){ ca, a.x, a.y, a.z }; v[1] = (VC){ cb, b.x, b.y, b.z }; v[2] = (VC){ cc, c.x, c.y, c.z };
    v[3] = (VC){ ca, a.x, a.y, a.z }; v[4] = (VC){ cc, c.x, c.y, c.z }; v[5] = (VC){ cd, d.x, d.y, d.z };
}
static void tq_tile(float x0, float z0, float x1, float z1, float u0, float v0, float u1, float v1, float y, uint32_t col) {
    if (n_groundT + 6 > A_GROUNDT) return;
    VTC *v = &a_groundT[n_groundT]; n_groundT += 6;
    v[0] = (VTC){ u0, v0, col, x0, y, z0 }; v[1] = (VTC){ u1, v0, col, x1, y, z0 }; v[2] = (VTC){ u1, v1, col, x1, y, z1 };
    v[3] = (VTC){ u0, v0, col, x0, y, z0 }; v[4] = (VTC){ u1, v1, col, x1, y, z1 }; v[5] = (VTC){ u0, v1, col, x0, y, z1 };
}
/* duze plamy swiatla dzielone na kafelki, zeby nie znikaly w calosci */
static void tq_ground(float cx, float cz, float r, float y, uint32_t col) {
    int n = r > 5.f ? 3 : 2; float st = 2.f * r / n;
    for (int i = 0; i < n; i++) for (int j = 0; j < n; j++)
        tq_tile(cx - r + i * st, cz - r + j * st, cx - r + (i + 1) * st, cz - r + (j + 1) * st,
                (float)i / n, (float)j / n, (float)(i + 1) / n, (float)(j + 1) / n, y, col);
}
static void billboard(VTC *arr, int *n, int cap, float x, float y, float z, float size, uint32_t col) {
    if (*n + 6 > cap) return;
    V3 r = s_camRight, u = s_camUp; float h = size * 0.5f;
    V3 p0 = { x - r.x * h - u.x * h, y - r.y * h - u.y * h, z - r.z * h - u.z * h };
    V3 p1 = { x + r.x * h - u.x * h, y + r.y * h - u.y * h, z + r.z * h - u.z * h };
    V3 p2 = { x + r.x * h + u.x * h, y + r.y * h + u.y * h, z + r.z * h + u.z * h };
    V3 p3 = { x - r.x * h + u.x * h, y - r.y * h + u.y * h, z - r.z * h + u.z * h };
    VTC *v = &arr[*n]; *n += 6;
    v[0] = (VTC){ 0, 1, col, p0.x, p0.y, p0.z }; v[1] = (VTC){ 1, 1, col, p1.x, p1.y, p1.z }; v[2] = (VTC){ 1, 0, col, p2.x, p2.y, p2.z };
    v[3] = (VTC){ 0, 1, col, p0.x, p0.y, p0.z }; v[4] = (VTC){ 1, 0, col, p2.x, p2.y, p2.z }; v[5] = (VTC){ 0, 0, col, p3.x, p3.y, p3.z };
}

typedef struct { uint32_t top, hor, fog, over; float fogN, fogF; } Tod;
static const Tod k_tod[3] = {
    { RGBA(66, 122, 205, 255), RGBA(186, 212, 238, 255), RGBA(186, 208, 232, 255), RGBA(0, 0, 0, 0), 100, 340 },
    { RGBA(58, 66, 130, 255), RGBA(255, 172, 104, 255), RGBA(232, 152, 112, 255), RGBA(255, 120, 60, 42), 80, 310 },
    { RGBA(4, 7, 20, 255), RGBA(24, 32, 70, 255), RGBA(16, 22, 50, 255), RGBA(8, 12, 48, 122), 45, 240 },
};

static void draw_mesh(const Mesh *m, const float *model) {
    if (m->n <= 0) return;
    sceGuSetMatrix(GU_MODEL, (const ScePspFMatrix4 *)model);
    int off = 0;
    while (off < m->n) {
        int cnt = m->n - off; if (cnt > 30000) cnt = 30000;
        sceGuDrawArray(GU_TRIANGLES, FMT_VC3, cnt, 0, m->v + off);
        off += cnt;
    }
}

/* ---- bezpieczne rysowanie duzych trojkatow ----
   Sprzet PSP nie przycina trojkatow do bokow ekranu: jesli wierzcholek wypada daleko
   poza obszar 4096x4096 (albo za daleka plaszczyzne), znika CALY trojkat.
   Dlatego trojkaty niewidoczne odrzucamy, a "ryzykowne" dzielimy na mniejsze. */
typedef struct { VC v; float cx, cy, cw; } CV;
static CV cv_make(VC v) {
    const float *m = s_vp; CV o; o.v = v;
    o.cx = m[0] * v.x + m[4] * v.y + m[8] * v.z + m[12];
    o.cy = m[1] * v.x + m[5] * v.y + m[9] * v.z + m[13];
    o.cw = m[3] * v.x + m[7] * v.y + m[11] * v.z + m[15];
    return o;
}
static unsigned cv_out(const CV *p) {   /* po ktorej stronie widoku lezy */
    unsigned f = 0;
    if (p->cx > p->cw) f |= 1;
    if (p->cx < -p->cw) f |= 2;
    if (p->cy > p->cw) f |= 4;
    if (p->cy < -p->cw) f |= 8;
    if (p->cw < 0.6f) f |= 16;
    if (p->cw > 700.f) f |= 32;
    return f;
}
static float dist2(const VC *a, const VC *b) { float x = a->x - b->x, y = a->y - b->y, z = a->z - b->z; return x * x + y * y + z * z; }
static void tess(const CV *a, const CV *b, const CV *c, int depth) {
    if (cv_out(a) & cv_out(b) & cv_out(c)) return;            /* caly poza widokiem */
    const CV *p[3] = { a, b, c };
    int nearBad = 0, farBad = 0;
    for (int i = 0; i < 3; i++) {
        const CV *q = p[i];
        if (q->cw < 0.6f || fabsf(q->cx) > 6.f * q->cw || fabsf(q->cy) > 10.f * q->cw) nearBad = 1;
        else if (q->cw > 690.f) farBad = 1;
    }
    if ((nearBad || farBad) && depth < 24) {
        float ab = dist2(&a->v, &b->v), bc = dist2(&b->v, &c->v), ca = dist2(&c->v, &a->v);
        float mx = maxf_(ab, maxf_(bc, ca)), lim = nearBad ? 2.f : 20.f;
        if (mx > lim * lim) {
            const CV *i = a, *j = b, *k = c;                   /* dzielimy najdluzsza krawedz i-j */
            if (mx == bc) { i = b; j = c; k = a; } else if (mx == ca) { i = c; j = a; k = b; }
            VC m = { col_mix(i->v.c, j->v.c, 0.5f), (i->v.x + j->v.x) * 0.5f, (i->v.y + j->v.y) * 0.5f, (i->v.z + j->v.z) * 0.5f };
            CV cm = cv_make(m);
            tess(i, &cm, k, depth + 1); tess(&cm, j, k, depth + 1);
            return;
        }
    }
    if (n_clip + 3 > A_CLIP) return;
    a_clip[n_clip++] = a->v; a_clip[n_clip++] = b->v; a_clip[n_clip++] = c->v;
}
static void draw_safe(const VC *v, int n) {
    int start = n_clip;
    for (int i = 0; i + 2 < n; i += 3) {
        CV a = cv_make(v[i]), b = cv_make(v[i + 1]), c = cv_make(v[i + 2]);
        tess(&a, &b, &c, 0);
    }
    int cnt = n_clip - start; if (cnt <= 0) return;
    sceKernelDcacheWritebackRange(a_clip + start, (unsigned)cnt * sizeof(VC));
    float ident[16]; m_ident(ident);
    sceGuSetMatrix(GU_MODEL, (const ScePspFMatrix4 *)ident);
    for (int off = 0; off < cnt; off += 30000)
        sceGuDrawArray(GU_TRIANGLES, FMT_VC3, cnt - off > 30000 ? 30000 : cnt - off, 0, a_clip + start + off);
}

/* ---- odrzucanie niewidocznych fragmentów świata ---- */
static float s_fr[5][4];
static void frustum_setup(void) {
    const float *m = s_vp;
    float r0[4] = { m[0], m[4], m[8], m[12] }, r1[4] = { m[1], m[5], m[9], m[13] };
    float r2[4] = { m[2], m[6], m[10], m[14] }, r3[4] = { m[3], m[7], m[11], m[15] };
    for (int k = 0; k < 4; k++) {
        s_fr[0][k] = r3[k] + r0[k]; s_fr[1][k] = r3[k] - r0[k];
        s_fr[2][k] = r3[k] + r1[k]; s_fr[3][k] = r3[k] - r1[k];
        s_fr[4][k] = r3[k] + r2[k];
    }
    for (int i = 0; i < 5; i++) {
        float l = sqrtf(s_fr[i][0] * s_fr[i][0] + s_fr[i][1] * s_fr[i][1] + s_fr[i][2] * s_fr[i][2]);
        if (l > 1e-6f) for (int k = 0; k < 4; k++) s_fr[i][k] /= l;
    }
}
static int sphere_visible(float x, float y, float z, float r) {
    for (int i = 0; i < 5; i++) if (s_fr[i][0] * x + s_fr[i][1] * y + s_fr[i][2] * z + s_fr[i][3] < -r) return 0;
    return 1;
}
static void draw_world_chunks(V3 eye) {
    float ident[16]; m_ident(ident);
    for (int i = 0; i < g_nWchunk; i++) {
        const WChunk *c = &g_wchunk[i];
        if (!sphere_visible(c->cx, c->cy, c->cz, c->r)) continue;
        float dx = c->cx - eye.x, dy = c->cy - eye.y, dz = c->cz - eye.z;
        float d = sqrtf(dx * dx + dy * dy + dz * dz) - c->r;
        const VC *v = g_worldMesh.v + c->start;
        if (d > c->maxEdge * 4.f + 20.f) {          /* daleko i małe trójkąty: sprzęt poradzi sobie sam */
            sceGuSetMatrix(GU_MODEL, (const ScePspFMatrix4 *)ident);
            for (int off = 0; off < c->count; off += 30000)
                sceGuDrawArray(GU_TRIANGLES, FMT_VC3, c->count - off > 30000 ? 30000 : c->count - off, 0, v + off);
        } else draw_safe(v, c->count);
    }
}

static void set_tex(uint32_t *t, int w) {
    sceGuTexMode(GU_PSM_8888, 0, 0, 0);
    sceGuTexImage(0, w, w, w, t);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
}

void r_render(const Scene *sc) {
    const Tod *tod = &k_tod[sc->tod % 3];
    uint32_t cTop = tod->top, cHor = tod->hor, cFog = tod->fog, cOver = tod->over;
    float fogN = tod->fogN, fogF = tod->fogF;
    if (sc->bgCustom) { cTop = sc->bgTop; cHor = sc->bgHor; cFog = sc->bgHor; cOver = 0; }
    if (sc->rain) {
        uint32_t grey = sc->tod == 2 ? RGBA(18, 22, 34, 255) : RGBA(128, 136, 148, 255);
        cTop = col_mix(cTop, grey, 0.6f); cHor = col_mix(cHor, grey, 0.7f); cFog = col_mix(cFog, grey, 0.75f);
        fogN *= 0.3f; fogF *= 0.5f;
        if ((cOver >> 24) < 50) cOver = RGBA(20, 26, 40, 46);
    }
    n_ground = n_part = n_glow = n_misc = n_groundT = n_skid = 0;

    /* ----- kamera ----- */
    float eyeShake = 0;
    m_persp(s_proj, sc->cam.fov, 480.f / 272.f, 0.6f, 700.f);
    m_lookat(s_view, sc->cam.eye, sc->cam.target, (V3){ 0, 1, 0 });
    (void)eyeShake;
    m_mul(s_vp, s_proj, s_view);
    frustum_setup();
    n_clip = 0;

    /* ----- model samochodu ----- */
    float carM[16], tmp[16], tmp2[16];
    const Car *car = sc->car;
    const CarModel *cm = &g_model;
    if (sc->drawCar && car) {
        m_trans(carM, car->x, 0, car->z);
        m_roty(tmp, car->h); m_mul(carM, carM, tmp);
        m_rotx(tmp, car->pitch); m_mul(carM, carM, tmp);
        m_rotz(tmp, car->roll); m_mul(carM, carM, tmp);
        m_trans(tmp, 0, -cm->rideDrop, -cm->cgZ); m_mul(carM, carM, tmp);
    } else if (sc->showroom) {
        m_trans(carM, 0, 0.06f + sc->showDrop, 0);
        m_roty(tmp, sc->showAng); m_mul(carM, carM, tmp);
        m_trans(tmp, 0, -cm->rideDrop, -cm->cgZ); m_mul(carM, carM, tmp);
    } else m_ident(carM);

    /* ----- cienie, ślady, światła na ziemi ----- */
    if (sc->drawWorld && sc->w) {
        const SkidBuf *sk = sc->sk;
        if (sk) {
            for (int i = 0; i < sk->count; i++) {
                const SkidSeg *s = &sk->s[i];
                float age = sk->time - s->born;
                float a = clampf(1.f - age / 40.f, 0, 1) * 0.55f;
                if (a < 0.02f) continue;
                float dx = sc->cam.eye.x - s->x1, dz = sc->cam.eye.z - s->z1;
                if (dx * dx + dz * dz > 70.f * 70.f) continue;
                float ex = s->x1 - s->x0, ez = s->z1 - s->z0, l = sqrtf(ex * ex + ez * ez); if (l < 1e-4f) continue;
                float nx = -ez / l * s->w * 0.5f, nz = ex / l * s->w * 0.5f;
                uint32_t col = RGBA(10, 10, 12, (int)(a * 255));
                if (n_skid + 6 <= A_SKID) {
                    VC *q = &a_skid[n_skid]; n_skid += 6;
                    q[0] = (VC){ col, s->x0 + nx, 0.02f, s->z0 + nz }; q[1] = (VC){ col, s->x0 - nx, 0.02f, s->z0 - nz }; q[2] = (VC){ col, s->x1 - nx, 0.02f, s->z1 - nz };
                    q[3] = q[0]; q[4] = q[2]; q[5] = (VC){ col, s->x1 + nx, 0.02f, s->z1 + nz };
                }
            }
        }
        if (car && sc->drawCar) { /* cień pod autem */
            float s = sinf(car->h), c = cosf(car->h);
            float hl = (car->p.hullFront - car->p.hullRear) * 0.5f + 0.8f, hwid = car->p.hullR + 0.2f, cz0 = (car->p.hullFront + car->p.hullRear) * 0.5f;
            V3 p[4]; float sx[4] = { -1, 1, 1, -1 }, sz[4] = { -1, -1, 1, 1 };
            for (int k = 0; k < 4; k++) { float lx = sx[k] * hwid, lz = cz0 + sz[k] * hl; p[k] = (V3){ car->x + lx * c + lz * s, 0.025f, car->z - lx * s + lz * c }; }
            uint32_t sh = RGBA(0, 0, 0, 120);
            gq(p[0], p[1], p[2], p[3], sh, sh, sh, sh);
            /* poświata neonu */
            if (sc->neon > 0.01f) {
                uint32_t nc = col_alpha(g_neonColors[cm->cs.neon % 5], sc->neon * 0.75f);
                tq_ground(car->x, car->z, 3.2f, 0.03f, nc);
            }
            /* światła przednie na asfalt */
            if (sc->headlights && sc->tod > 0) {
                float L = 26.f, W0 = 1.4f, W1 = 8.f, f0 = car->p.hullFront;
                uint32_t cn = RGBA(255, 238, 190, 120), cf = RGBA(255, 238, 190, 0);
                for (int side = -1; side <= 1; side += 2) {
                    float ox = side * 0.7f;
                    V3 a = { car->x + (ox - W0 * 0.5f) * c + f0 * s, 0.03f, car->z - (ox - W0 * 0.5f) * s + f0 * c };
                    V3 b = { car->x + (ox + W0 * 0.5f) * c + f0 * s, 0.03f, car->z - (ox + W0 * 0.5f) * s + f0 * c };
                    float fz = f0 + L;
                    V3 d = { car->x + (ox + (side * 1.5f + 0) - W1 * 0.5f) * c + fz * s, 0.03f, car->z - (ox + side * 1.5f - W1 * 0.5f) * s + fz * c };
                    V3 e = { car->x + (ox + (side * 1.5f) + W1 * 0.5f) * c + fz * s, 0.03f, car->z - (ox + side * 1.5f + W1 * 0.5f) * s + fz * c };
                    gq(a, b, e, d, cn, cn, cf, cf);
                }
            }
        }
        /* plamy światła latarni (noc/zachód) */
        if (sc->tod > 0) for (int i = 0; i < sc->w->nLamps; i++) {
            float dx = sc->cam.eye.x - sc->w->lampX[i], dz = sc->cam.eye.z - sc->w->lampZ[i];
            if (dx * dx + dz * dz > 85.f * 85.f) continue;
            tq_ground(sc->w->lampX[i], sc->w->lampZ[i] + 1.8f, 15.f, 0.03f, RGBA(255, 214, 140, sc->tod == 2 ? 110 : 50));
            billboard(a_glow, &n_glow, A_GLOW, sc->w->lampX[i], 8.9f, sc->w->lampZ[i] + 1.8f, sc->tod == 2 ? 4.2f : 2.4f, RGBA(255, 226, 160, sc->tod == 2 ? 200 : 110));
        }
    }
    if (sc->showroom && !sc->drawWorld) {
        for (int k = 0; k < 28; k++) {
            float a0 = TAU_F * k / 28, a1 = TAU_F * (k + 1) / 28;
            uint32_t cin = RGBA(44, 48, 60, 255), cout_ = RGBA(18, 20, 28, 255), rim = RGBA(70, 80, 110, 255);
            V3 c0 = { 0, 0.02f, 0 };
            gq(c0, (V3){ cosf(a0) * 5.2f, 0.02f, sinf(a0) * 5.2f }, (V3){ cosf(a1) * 5.2f, 0.02f, sinf(a1) * 5.2f }, c0, cin, cout_, cout_, cin);
            gq((V3){ cosf(a0) * 5.2f, 0.03f, sinf(a0) * 5.2f }, (V3){ cosf(a0) * 5.5f, 0.03f, sinf(a0) * 5.5f }, (V3){ cosf(a1) * 5.5f, 0.03f, sinf(a1) * 5.5f }, (V3){ cosf(a1) * 5.2f, 0.03f, sinf(a1) * 5.2f }, rim, rim, rim, rim);
        }
        if (sc->neon > 0.01f) {} 
        tq_ground(0, 0, 7.5f, 0.035f, RGBA(90, 120, 220, 60));
    }
    /* ----- cząsteczki ----- */
    if (sc->fx) {
        for (int pass = 0; pass < 2; pass++) for (int i = 0; i < MAX_PART; i++) {
            const Particle *p = &sc->fx->p[i];
            if (!p->alive || p->additive != pass) continue;
            float t = 1.f - p->life / p->maxLife;
            float size = lerpf(p->s0, p->s1, t);
            float a = (1.f - t) * (1.f - t * 0.3f);
            uint32_t col = col_alpha(p->col, (p->col >> 24) / 255.f * a);
            VTC *arr = pass ? a_glow : a_part; int *n = pass ? &n_glow : &n_part; int cap = pass ? A_GLOW : A_PART;
            billboard(arr, n, cap, p->x, p->y, p->z, size, col);
        }
    }
    /* poświata świateł tylnych/hamulca w przestrzeni świata */
    if (sc->drawCar && car && sc->tod > 0 && !sc->hideCarBody) {
        float s = sinf(car->h), c = cosf(car->h);
        float zr = car->p.hullRear - 0.15f;
        float k = 0.35f + 0.65f * clampf(sc->brake, 0, 1);
        for (int sg = -1; sg <= 1; sg += 2) {
            float lx = sg * (g_cars[car->idx].body.hw - 0.22f);
            billboard(a_glow, &n_glow, A_GLOW, car->x + lx * c + zr * s, 0.75f, car->z - lx * s + zr * c, 0.9f + sc->brake * 0.7f, RGBA(255, 20, 20, (int)(110 * k)));
        }
    }

    sceKernelDcacheWritebackAll();

    /* =============================== rysowanie =============================== */
    sceGuStart(GU_DIRECT, s_list);
    sceGuClearColor(cHor);
    sceGuClearDepth(0);
    sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
    float ident[16]; m_ident(ident);
    sceGuSetMatrix(GU_PROJECTION, (const ScePspFMatrix4 *)s_proj);
    sceGuSetMatrix(GU_VIEW, (const ScePspFMatrix4 *)s_view);
    sceGuSetMatrix(GU_MODEL, (const ScePspFMatrix4 *)ident);
    sceGuDisable(GU_CULL_FACE); sceGuDisable(GU_FOG); sceGuDisable(GU_BLEND); sceGuDisable(GU_TEXTURE_2D);

    /* niebo – gradient 2D */
    sceGuDisable(GU_DEPTH_TEST); sceGuDepthMask(GU_TRUE);
    {
        VC *v = (VC *)sceGuGetMemory(sizeof(VC) * 6);
        float hy = SCR_H * 0.58f;
        v[0] = (VC){ cTop, 0, 0, 0 }; v[1] = (VC){ cTop, SCR_W, 0, 0 }; v[2] = (VC){ cHor, SCR_W, hy, 0 };
        v[3] = (VC){ cTop, 0, 0, 0 }; v[4] = (VC){ cHor, SCR_W, hy, 0 }; v[5] = (VC){ cHor, 0, hy, 0 };
        sceGuDrawArray(GU_TRIANGLES, FMT_VC2, 6, 0, v);
        VC *w = (VC *)sceGuGetMemory(sizeof(VC) * 6);
        w[0] = (VC){ cHor, 0, hy, 0 }; w[1] = (VC){ cHor, SCR_W, hy, 0 }; w[2] = (VC){ cHor, SCR_W, SCR_H, 0 };
        w[3] = (VC){ cHor, 0, hy, 0 }; w[4] = (VC){ cHor, SCR_W, SCR_H, 0 }; w[5] = (VC){ cHor, 0, SCR_H, 0 };
        sceGuDrawArray(GU_TRIANGLES, FMT_VC2, 6, 0, w);
    }
    if (sc->drawWorld) {
        /* panorama – widok bez translacji */
        float vn[16]; memcpy(vn, s_view, 64); vn[12] = vn[13] = vn[14] = 0;
        sceGuSetMatrix(GU_VIEW, (const ScePspFMatrix4 *)vn);
        float skyCol = sc->tod == 2 ? 0.28f : (sc->tod == 1 ? 0.78f : 1.f);
        (void)skyCol;
        /* ciemniejsza panorama nocą: tymczasowo przez overlay poniżej; tu zwykły rysunek */
        draw_mesh(&g_skyMesh, ident);
        sceGuSetMatrix(GU_VIEW, (const ScePspFMatrix4 *)s_view);
        /* słońce / księżyc */
        sceGuEnable(GU_TEXTURE_2D); sceGuEnable(GU_BLEND); sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xFFFFFFFF);
        set_tex(s_glowTex, 64);
        {
            float vn2[16]; memcpy(vn2, s_view, 64); vn2[12] = vn2[13] = vn2[14] = 0;
            sceGuSetMatrix(GU_VIEW, (const ScePspFMatrix4 *)vn2);
            VTC *v = (VTC *)sceGuGetMemory(sizeof(VTC) * 6);
            float cx = 300.f, cy = sc->tod == 1 ? 24.f : (sc->tod == 2 ? 120.f : 160.f), cz = 220.f, sz = sc->tod == 1 ? 120.f : (sc->tod == 2 ? 26.f : 50.f);
            uint32_t sc_ = sc->tod == 2 ? RGBA(200, 215, 255, 220) : (sc->tod == 1 ? RGBA(255, 190, 110, 230) : RGBA(255, 250, 220, 200));
            if (sc->rain) sc_ = col_alpha(sc_, 0.15f);
            v[0] = (VTC){ 0, 1, sc_, cx - sz, cy - sz, cz }; v[1] = (VTC){ 1, 1, sc_, cx + sz, cy - sz, cz }; v[2] = (VTC){ 1, 0, sc_, cx + sz, cy + sz, cz };
            v[3] = (VTC){ 0, 1, sc_, cx - sz, cy - sz, cz }; v[4] = (VTC){ 1, 0, sc_, cx + sz, cy + sz, cz }; v[5] = (VTC){ 0, 0, sc_, cx - sz, cy + sz, cz };
            sceGuDrawArray(GU_TRIANGLES, FMT_VTC3, 6, 0, v);
            sceGuSetMatrix(GU_VIEW, (const ScePspFMatrix4 *)s_view);
        }
        sceGuDisable(GU_TEXTURE_2D); sceGuDisable(GU_BLEND);
    }

    /* podłoże */
    {
        if (sc->drawWorld) { sceGuEnable(GU_FOG); sceGuFog(fogN, fogF, cFog); draw_safe(g_groundMesh.v, g_groundMesh.n); }
        sceGuEnable(GU_BLEND); sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
        if (n_skid) { float idm[16]; m_ident(idm); sceGuSetMatrix(GU_MODEL, (const ScePspFMatrix4 *)idm); sceGuDrawArray(GU_TRIANGLES, FMT_VC3, n_skid, 0, a_skid); }
        if (n_ground) draw_safe(a_ground, n_ground);
        /* plamy światła (addytywnie) */
        if (n_groundT) {
            sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xFFFFFFFF);
            sceGuEnable(GU_TEXTURE_2D); set_tex(s_glowTex, 64);
            sceGuDrawArray(GU_TRIANGLES, FMT_VTC3, n_groundT, 0, a_groundT);
            sceGuDisable(GU_TEXTURE_2D);
        }
        sceGuDisable(GU_BLEND);
    }

    /* obiekty z głębią */
    sceGuEnable(GU_DEPTH_TEST); sceGuDepthMask(GU_FALSE);
    if (sc->drawWorld) {
        draw_world_chunks(sc->cam.eye);
        /* stożki */
        const World *w = sc->w;
        for (int i = 0; i < w->nCone; i++) {
            const Cone *c = &w->cone[i];
            float dx = c->x - sc->cam.eye.x, dz = c->z - sc->cam.eye.z;
            if (dx * dx + dz * dz > 130.f * 130.f) continue;
            m_trans(tmp, c->x, c->y + (c->state == 2 ? 0.19f : 0.f), c->z);
            if (c->state != 0) {
                m_roty(tmp2, c->tiltAxis); m_mul(tmp, tmp, tmp2);
                m_rotx(tmp2, c->state == 2 ? 1.5f : c->rot); m_mul(tmp, tmp, tmp2);
            }
            draw_mesh(&g_coneMesh, tmp);
        }
    }
    /* samochód */
    if ((sc->drawCar && car) || sc->showroom) {
        if (!sc->hideCarBody) {
            draw_mesh(&cm->body, carM);
            draw_mesh(&cm->interior, carM);
            draw_mesh(&cm->lights, carM);
        }
        /* koła */
        for (int wi = 0; wi < 4; wi++) {
            int right = wi & 1, rear = wi >> 1;
            float xs = right ? -cm->trackHalf : cm->trackHalf, zs = rear ? cm->zAxR : cm->zAxF;
            float steer = (!rear && car) ? car->steerAng : 0, rot = car ? car->wheelRot[wi] : sc->time * 3.f;
            m_trans(tmp, xs, cm->wheelR, zs); m_mul(tmp, carM, tmp);
            m_roty(tmp2, steer); m_mul(tmp, tmp, tmp2);
            m_rotx(tmp2, rot); m_mul(tmp, tmp, tmp2);
            if (right) { m_scale(tmp2, -1, 1, 1); m_mul(tmp, tmp, tmp2); }
            draw_mesh(&cm->wheel[0], tmp);
        }
        /* szyby – półprzezroczyste */
        if (!sc->hideCarBody) {
            sceGuEnable(GU_BLEND); sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
            sceGuDepthMask(GU_TRUE);
            draw_mesh(&cm->glass, carM);
            if (sc->brake > 0.05f && sc->tod >= 0) {
                sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xFFFFFFFF);
                /* poświata hamulców – kolor skalowany alfą przez wierzchołki jest stały, więc skalujemy modelem */
                draw_mesh(&cm->tailglow, carM);
            }
            sceGuDepthMask(GU_FALSE); sceGuDisable(GU_BLEND);
        }
    }
    /* cząsteczki i poświaty */
    sceGuDepthMask(GU_TRUE);
    sceGuEnable(GU_BLEND); sceGuEnable(GU_TEXTURE_2D); set_tex(s_glowTex, 64);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    if (n_part) sceGuDrawArray(GU_TRIANGLES, FMT_VTC3, n_part, 0, a_part);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xFFFFFFFF);
    if (n_glow) sceGuDrawArray(GU_TRIANGLES, FMT_VTC3, n_glow, 0, a_glow);
    sceGuDisable(GU_TEXTURE_2D); sceGuDisable(GU_FOG);

    /* ----- 2D: filtr pory dnia, deszcz, HUD ----- */
    sceGuDisable(GU_DEPTH_TEST);
    sceGuEnable(GU_BLEND); sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    if ((cOver >> 24) > 0 && sc->drawWorld) {
        VC *v = (VC *)sceGuGetMemory(sizeof(VC) * 6);
        v[0] = (VC){ cOver, 0, 0, 0 }; v[1] = (VC){ cOver, SCR_W, 0, 0 }; v[2] = (VC){ cOver, SCR_W, SCR_H, 0 };
        v[3] = (VC){ cOver, 0, 0, 0 }; v[4] = (VC){ cOver, SCR_W, SCR_H, 0 }; v[5] = (VC){ cOver, 0, SCR_H, 0 };
        sceGuDrawArray(GU_TRIANGLES, FMT_VC2, 6, 0, v);
    }
    if (sc->rain && sc->drawWorld) {
        VC *v = (VC *)sceGuGetMemory(sizeof(VC) * 2 * 70);
        for (int i = 0; i < 70; i++) {
            uint32_t h = (uint32_t)i * 2654435761u;
            float x = (float)(h & 1023) / 1023.f * (SCR_W + 40), sp = 360.f + (float)((h >> 10) & 255);
            float y = fmodf(sc->time * sp + (float)((h >> 18) & 1023) * 0.5f, SCR_H + 30.f) - 15.f;
            float L = 10.f + (float)((h >> 5) & 7);
            v[i * 2] = (VC){ RGBA(210, 220, 235, 90), x, y, 0 }; v[i * 2 + 1] = (VC){ RGBA(210, 220, 235, 10), x - 3.f, y - L, 0 };
        }
        sceGuDrawArray(GU_LINES, FMT_VC2, 140, 0, v);
    }
    if (sc->flash > 0.01f) {
        uint32_t fc = RGBA(255, 255, 255, (int)(clampf(sc->flash, 0, 1) * 150));
        VC *v = (VC *)sceGuGetMemory(sizeof(VC) * 6);
        v[0] = (VC){ fc, 0, 0, 0 }; v[1] = (VC){ fc, SCR_W, 0, 0 }; v[2] = (VC){ fc, SCR_W, SCR_H, 0 };
        v[3] = (VC){ fc, 0, 0, 0 }; v[4] = (VC){ fc, SCR_W, SCR_H, 0 }; v[5] = (VC){ fc, 0, SCR_H, 0 };
        sceGuDrawArray(GU_TRIANGLES, FMT_VC2, 6, 0, v);
    }
    if (n_hudc) sceGuDrawArray(GU_TRIANGLES, FMT_VC2, n_hudc, 0, a_hudc);
    if (n_hudt) {
        sceGuEnable(GU_TEXTURE_2D); set_tex(s_fontTex, 128);
        sceGuTexFilter(GU_NEAREST, GU_NEAREST);
        sceGuDrawArray(GU_SPRITES, FMT_VTC2, n_hudt, 0, a_hudt);
        sceGuDisable(GU_TEXTURE_2D);
    }
    sceGuDisable(GU_BLEND);
    sceGuDepthMask(GU_FALSE);
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuSwapBuffers();
}
