#include "model.h"

CarModel g_model;
WChunk g_wchunk[MAX_WCHUNK];
int g_nWchunk = 0;
Mesh g_worldMesh, g_groundMesh, g_skyMesh, g_coneMesh, g_lampGlowPos;

static inline V3 v3(float x, float y, float z) { V3 r = { x, y, z }; return r; }
static inline V3 vsub(V3 a, V3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline V3 vadd(V3 a, V3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline V3 vlerp(V3 a, V3 b, float t) { return v3(lerpf(a.x, b.x, t), lerpf(a.y, b.y, t), lerpf(a.z, b.z, t)); }
static inline V3 vcross(V3 a, V3 b) { return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
static inline float vdot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline V3 vnorm(V3 a) { float l = sqrtf(vdot(a, a)); if (l < 1e-9f) return v3(0, 1, 0); return v3(a.x / l, a.y / l, a.z / l); }

void mesh_init(Mesh *m, int cap, int deformable) {
    memset(m, 0, sizeof *m);
    m->cap = cap;
    m->v = (VC *)malloc(sizeof(VC) * (size_t)cap);
    if (deformable) {
        m->base = (V3 *)malloc(sizeof(V3) * (size_t)cap);
        m->tcol = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)cap / 3 + 4);
        m->tflag = (uint8_t *)malloc((size_t)cap / 3 + 4);
    }
}
void mesh_clear(Mesh *m) { m->n = 0; }

/* ---------------------------------------------------------------- cieniowanie */
static uint32_t shade(uint32_t col, V3 n, int flag, float y) {
    if (flag & 1) return col;
    float d = n.x * 0.35f + n.y * 0.80f + n.z * 0.45f;
    float k = 0.46f + 0.56f * maxf_(0.f, d) + 0.10f * n.y;
    if (flag & 2) k *= 0.86f + 0.26f * clampf(y / 1.5f, 0, 1);
    return col_scale(col, clampf(k, 0.30f, 1.2f));
}

static void add_tri(Mesh *m, V3 a, V3 b, V3 c, uint32_t col, int flag, V3 hint) {
    if (m->n + 3 > m->cap) return;
    V3 n = vcross(vsub(b, a), vsub(c, a));
    V3 cen = v3((a.x + b.x + c.x) / 3, (a.y + b.y + c.y) / 3, (a.z + b.z + c.z) / 3);
    if (vdot(n, vsub(cen, hint)) < 0) { V3 t = b; b = c; c = t; n = v3(-n.x, -n.y, -n.z); }
    n = vnorm(n);
    uint32_t sc = shade(col, n, flag, cen.y);
    int i = m->n;
    m->v[i].c = sc; m->v[i].x = a.x; m->v[i].y = a.y; m->v[i].z = a.z;
    m->v[i + 1].c = sc; m->v[i + 1].x = b.x; m->v[i + 1].y = b.y; m->v[i + 1].z = b.z;
    m->v[i + 2].c = sc; m->v[i + 2].x = c.x; m->v[i + 2].y = c.y; m->v[i + 2].z = c.z;
    if (m->base) {
        m->base[i] = a; m->base[i + 1] = b; m->base[i + 2] = c;
        m->tcol[i / 3] = col; m->tflag[i / 3] = (uint8_t)flag;
    }
    m->n += 3;
}
static void add_quad(Mesh *m, V3 a, V3 b, V3 c, V3 d, uint32_t col, int flag, V3 hint) {
    add_tri(m, a, b, c, col, flag, hint);
    add_tri(m, a, c, d, col, flag, hint);
}

void mesh_reshade(Mesh *m) {
    if (!m->base) return;
    for (int t = 0; t < m->n / 3; t++) {
        VC *p = &m->v[t * 3];
        V3 a = v3(p[0].x, p[0].y, p[0].z), b = v3(p[1].x, p[1].y, p[1].z), c = v3(p[2].x, p[2].y, p[2].z);
        V3 n = vnorm(vcross(vsub(b, a), vsub(c, a)));
        int fl = m->tflag[t];
        float disp = 0;
        for (int k = 0; k < 3; k++) { V3 d = vsub(v3(p[k].x, p[k].y, p[k].z), m->base[t * 3 + k]); disp += sqrtf(vdot(d, d)); }
        disp /= 3.f;
        uint32_t col = m->tcol[t];
        if (!(fl & 1) && disp > 0.004f) col = col_mix(col, RGBA(25, 22, 22, 255), clampf(disp * 2.8f, 0, 0.55f));
        uint32_t sc = shade(col, n, fl, (a.y + b.y + c.y) / 3);
        p[0].c = p[1].c = p[2].c = sc;
    }
}

void mesh_dent(Mesh *m, float lx, float ly, float lz, float dirx, float dirz, float radius, float depth) {
    if (!m->base) return;
    for (int i = 0; i < m->n; i++) {
        float dx = m->v[i].x - lx, dy = m->v[i].y - ly, dz = m->v[i].z - lz;
        float d = sqrtf(dx * dx + dy * dy + dz * dz);
        if (d > radius) continue;
        float f = 1.f - d / radius; f *= f;
        float ox = m->v[i].x - m->base[i].x, oy = m->v[i].y - m->base[i].y, oz = m->v[i].z - m->base[i].z;
        if (ox * ox + oy * oy + oz * oz > 0.30f * 0.30f) continue;
        m->v[i].x += dirx * depth * f; m->v[i].z += dirz * depth * f;
        m->v[i].y -= depth * f * 0.25f;
    }
    mesh_reshade(m);
}

/* ---------------------------------------------------------------- prymitywy */
static void box(Mesh *m, float cx, float cy, float cz, float hx, float hy, float hz, float rotY, uint32_t col, int flag) {
    float s = sinf(rotY), c = cosf(rotY);
    V3 p[8];
    for (int i = 0; i < 8; i++) {
        float x = (i & 1) ? hx : -hx, y = (i & 2) ? hy : -hy, z = (i & 4) ? hz : -hz;
        p[i] = v3(cx + x * c + z * s, cy + y, cz - x * s + z * c);
    }
    V3 h = v3(cx, cy, cz);
    add_quad(m, p[0], p[1], p[3], p[2], col, flag, h);   /* -z */
    add_quad(m, p[4], p[5], p[7], p[6], col, flag, h);   /* +z */
    add_quad(m, p[0], p[2], p[6], p[4], col, flag, h);   /* -x */
    add_quad(m, p[1], p[3], p[7], p[5], col, flag, h);   /* +x */
    add_quad(m, p[2], p[3], p[7], p[6], col, flag, h);   /* góra */
    add_quad(m, p[0], p[1], p[5], p[4], col, flag, h);   /* dół */
}
/* walec pionowy (oś Y), r0 u dołu, r1 u góry */
static void cyl_y(Mesh *m, float cx, float cz, float y0, float y1, float r0, float r1, int segs, uint32_t col, int cap) {
    V3 h = v3(cx, (y0 + y1) * 0.5f, cz);
    for (int i = 0; i < segs; i++) {
        float a0 = TAU_F * i / segs, a1 = TAU_F * (i + 1) / segs;
        V3 b0 = v3(cx + cosf(a0) * r0, y0, cz + sinf(a0) * r0), b1 = v3(cx + cosf(a1) * r0, y0, cz + sinf(a1) * r0);
        V3 t0 = v3(cx + cosf(a0) * r1, y1, cz + sinf(a0) * r1), t1 = v3(cx + cosf(a1) * r1, y1, cz + sinf(a1) * r1);
        add_quad(m, b0, b1, t1, t0, col, 0, h);
        if (cap && r1 > 0.001f) add_tri(m, v3(cx, y1, cz), t0, t1, col, 0, h);
    }
}
static void disc_x(Mesh *m, float x, float cy, float cz, float r0, float r1, int segs, uint32_t col, V3 hint) {
    for (int i = 0; i < segs; i++) {
        float a0 = TAU_F * i / segs, a1 = TAU_F * (i + 1) / segs;
        V3 p0 = v3(x, cy + cosf(a0) * r1, cz + sinf(a0) * r1), p1 = v3(x, cy + cosf(a1) * r1, cz + sinf(a1) * r1);
        if (r0 < 0.001f) add_tri(m, v3(x, cy, cz), p0, p1, col, 0, hint);
        else {
            V3 q0 = v3(x, cy + cosf(a0) * r0, cz + sinf(a0) * r0), q1 = v3(x, cy + cosf(a1) * r0, cz + sinf(a1) * r0);
            add_quad(m, q0, q1, p1, p0, col, 0, hint);
        }
    }
}

/* ---------------------------------------------------------------- nadwozie */
typedef struct { float z, yb, yt, hwb, hwt, crown, bulge; } Sec;
typedef struct { float zc, R; } Arch;      /* nadkole: oś koła i promień wycięcia */
#define GL_SIDE 1
#define GL_TOP 2
#define ARCH_SEG 10

static uint32_t stripe_col(uint32_t paint) {
    float lum = (paint & 255) * 0.3f + ((paint >> 8) & 255) * 0.59f + ((paint >> 16) & 255) * 0.11f;
    return lum > 130.f ? RGBA(28, 28, 34, 255) : RGBA(236, 236, 240, 255);
}

/* punkt na górnej krawędzi poprzecznej z wypukłością (korona) */
static V3 crown_pt(V3 l, V3 r, float u, float crown) {
    V3 p = vlerp(l, r, u);
    p.y += crown * 4.f * u * (1.f - u);
    return p;
}

/* czworokąt górny z pasami wzdłuż parametru u (0..1 między l-r) i wypukłością */
static void top_quad(Mesh *m, V3 la, V3 ra, V3 rb, V3 lb, uint32_t col, int flag, V3 hint, int stripes, uint32_t scol, float cra, float crb) {
    float edges[6]; uint32_t cols[5]; int nb;
    if (stripes == 0) { edges[0] = 0; edges[1] = 1; cols[0] = col; nb = 1; }
    else if (stripes == 1) { edges[0] = 0; edges[1] = 0.41f; edges[2] = 0.59f; edges[3] = 1; cols[0] = col; cols[1] = scol; cols[2] = col; nb = 3; }
    else { float e[6] = { 0, 0.30f, 0.38f, 0.62f, 0.70f, 1 }; for (int i = 0; i < 6; i++) edges[i] = e[i];
           cols[0] = col; cols[1] = scol; cols[2] = col; cols[3] = scol; cols[4] = col; nb = 5; }
    int curved = (cra > 0.002f || crb > 0.002f);
    for (int i = 0; i < nb; i++) {
        float u0 = edges[i], u1 = edges[i + 1];
        int pieces = curved ? (int)ceilf((u1 - u0) / 0.26f) : 1; if (pieces < 1) pieces = 1;
        for (int k = 0; k < pieces; k++) {
            float ua = lerpf(u0, u1, (float)k / pieces), ub = lerpf(u0, u1, (float)(k + 1) / pieces);
            add_quad(m, crown_pt(la, ra, ua, cra), crown_pt(la, ra, ub, cra), crown_pt(lb, rb, ub, crb), crown_pt(lb, rb, ua, crb), cols[i], flag, hint);
        }
    }
}

static void side_quad(Mesh *m, V3 ba, V3 ta, V3 tb, V3 bb, uint32_t col, int flag, V3 hint, int stripes, uint32_t scol) {
    if (stripes != 2 && stripes != 3) { add_quad(m, ba, ta, tb, bb, col, flag, hint); return; }
    float e[4] = { 0, 0.34f, 0.50f, 1 };
    uint32_t cs[3] = { col, scol, col };
    for (int i = 0; i < 3; i++)
        add_quad(m, vlerp(ba, ta, e[i]), vlerp(ba, ta, e[i + 1]), vlerp(bb, tb, e[i + 1]), vlerp(bb, tb, e[i]), cs[i], flag, hint);
}

/* interpolacja przekroju w punkcie z (sekcje mają malejące z) */
static void sec_at(const Sec *s, int n, float z, float *yb, float *yt, float *hwb, float *hwt, float *bul) {
    int i = 0;
    while (i + 2 < n && z < s[i + 1].z) i++;
    const Sec *a = &s[i], *b = &s[i + 1];
    float den = a->z - b->z;
    float t = den > 1e-6f ? clampf((a->z - z) / den, 0.f, 1.f) : 0.f;
    *yb = lerpf(a->yb, b->yb, t); *yt = lerpf(a->yt, b->yt, t);
    *hwb = lerpf(a->hwb, b->hwb, t); *hwt = lerpf(a->hwt, b->hwt, t);
    *bul = lerpf(a->bulge, b->bulge, t);
}
/* x powierzchni boku (strona +x) na wysokości y w punkcie z */
static float side_x(const Sec *s, int n, float z, float y) {
    float yb, yt, hb, ht, bu; sec_at(s, n, z, &yb, &yt, &hb, &ht, &bu);
    float f = yt - yb > 1e-5f ? clampf((y - yb) / (yt - yb), 0.f, 1.f) : 0.f;
    return lerpf(hb, ht, f) + bu * 4.f * f * (1.f - f);
}

/* bok nadwozia z prawdziwymi wycięciami na koła */
static void side_panel(Mesh *m, const Sec *s, int n, int sgn, const Arch *ar, int na, float wheelR,
                       uint32_t col, int flag, int stripes, uint32_t scol) {
    float zs[48]; int nz = 0;
    for (int i = 0; i < n && nz < 40; i++) zs[nz++] = s[i].z;
    for (int k = 0; k < na; k++) {
        zs[nz++] = ar[k].zc + ar[k].R; zs[nz++] = ar[k].zc - ar[k].R;
        for (int j = 1; j < ARCH_SEG; j++) zs[nz++] = ar[k].zc + ar[k].R * cosf(PI_F * j / ARCH_SEG);
    }
    for (int i = 1; i < nz; i++) { float v = zs[i]; int j = i - 1; while (j >= 0 && zs[j] < v) { zs[j + 1] = zs[j]; j--; } zs[j + 1] = v; }
    int sr = (stripes == 2 || stripes == 3);
    for (int i = 0; i + 1 < nz; i++) {
        float za = zs[i], zb = zs[i + 1];
        if (za - zb < 1e-4f) continue;
        float zm = (za + zb) * 0.5f;
        int in = -1;
        for (int k = 0; k < na; k++) if (fabsf(zm - ar[k].zc) < ar[k].R) in = k;
        float yba, yta, hba, hta, ba, ybb, ytb, hbb, htb, bb;
        sec_at(s, n, za, &yba, &yta, &hba, &hta, &ba); sec_at(s, n, zb, &ybb, &ytb, &hbb, &htb, &bb);
        float loA = yba, loB = ybb;
        if (in >= 0) {
            float R = ar[in].R, dA = za - ar[in].zc, dB = zb - ar[in].zc;
            loA = maxf_(yba, wheelR + sqrtf(maxf_(0.f, R * R - dA * dA)));
            loB = maxf_(ybb, wheelR + sqrtf(maxf_(0.f, R * R - dB * dB)));
        }
        float P4[4] = { 0, 0.34f, 0.50f, 1 }, P3[3] = { 0, 0.5f, 1 };
        int rows; const float *P;
        if (sr) { rows = 3; P = P4; } else { rows = 2; P = P3; }
        uint32_t cc[3] = { col, scol, col };
        for (int r = 0; r < rows; r++) {
            float fa0, fa1, fb0, fb1;
            if (sr) { fa0 = P4[r]; fa1 = P4[r + 1]; } else { fa0 = P3[r]; fa1 = P3[r + 1]; }
            fb0 = fa0; fb1 = fa1; (void)P;
            float a0 = maxf_(lerpf(yba, yta, fa0), loA), a1 = maxf_(lerpf(yba, yta, fa1), loA);
            float b0 = maxf_(lerpf(ybb, ytb, fb0), loB), b1 = maxf_(lerpf(ybb, ytb, fb1), loB);
            float ha = a1 - a0, hb = b1 - b0;
            if (ha < 1e-4f && hb < 1e-4f) continue;
            V3 hint = v3(0, (a0 + a1 + b0 + b1) * 0.25f, zm);
            V3 A0 = v3(sgn * side_x(s, n, za, a0), a0, za), A1 = v3(sgn * side_x(s, n, za, a1), a1, za);
            V3 B0 = v3(sgn * side_x(s, n, zb, b0), b0, zb), B1 = v3(sgn * side_x(s, n, zb, b1), b1, zb);
            uint32_t c = sr ? cc[r] : col;
            if (ha < 1e-4f) add_tri(m, A0, B0, B1, c, flag, hint);
            else if (hb < 1e-4f) add_tri(m, A0, A1, B0, c, flag, hint);
            else add_quad(m, A0, A1, B1, B0, c, flag, hint);
        }
    }
}

/* studnie kół: ciemna obudowa za wycięciem, żeby nie było widać wnętrza nadwozia */
static void wheel_wells(Mesh *m, const Sec *s, int n, const Arch *ar, int na, float wheelR, float depth) {
    uint32_t dark = RGBA(12, 12, 15, 255), mid = RGBA(26, 26, 30, 255);
    for (int k = 0; k < na; k++) for (int sgn = -1; sgn <= 1; sgn += 2) {
        float zc = ar[k].zc, R = ar[k].R;
        float pz[ARCH_SEG + 4], py[ARCH_SEG + 4]; int np = 0;
        float ybR, t1, t2, t3, t4;
        sec_at(s, n, zc + R, &ybR, &t1, &t2, &t3, &t4);
        pz[np] = zc + R; py[np++] = ybR;
        if (ybR < wheelR) { pz[np] = zc + R; py[np++] = wheelR; }
        for (int j = 1; j < ARCH_SEG; j++) { float a = PI_F * j / ARCH_SEG; pz[np] = zc + R * cosf(a); py[np++] = wheelR + R * sinf(a); }
        float ybL; sec_at(s, n, zc - R, &ybL, &t1, &t2, &t3, &t4);
        if (ybL < wheelR) { pz[np] = zc - R; py[np++] = wheelR; }
        pz[np] = zc - R; py[np++] = ybL;
        V3 O[ARCH_SEG + 4], I[ARCH_SEG + 4];
        for (int i = 0; i < np; i++) {
            float yy = py[i], ox = side_x(s, n, pz[i], yy);
            O[i] = v3(sgn * ox, yy, pz[i]); I[i] = v3(sgn * (ox - depth), yy, pz[i]);
        }
        V3 cen = v3(sgn * (side_x(s, n, zc, wheelR) - depth), wheelR, zc);
        V3 hint = v3(sgn * (side_x(s, n, zc, wheelR) - depth * 0.5f), wheelR, zc);
        for (int i = 0; i + 1 < np; i++) {
            add_quad(m, O[i], O[i + 1], I[i + 1], I[i], dark, 1, hint);
            add_tri(m, cen, I[i], I[i + 1], mid, 1, v3(sgn * 5.f, wheelR, zc));
        }
    }
}

static void loft(Mesh *body, Mesh *glass, const Sec *s, int n, const uint8_t *glassFlags, const uint32_t *sideCol, const uint32_t *topCol,
                 uint32_t capCol, int capF, int capB, int paintFlag, int stripes, uint32_t scol, uint32_t glassCol,
                 const Arch *ar, int na, float wheelR) {
    for (int i = 0; i + 1 < n; i++) {
        const Sec *a = &s[i], *b = &s[i + 1];
        V3 LBa = v3(a->hwb, a->yb, a->z), LTa = v3(a->hwt, a->yt, a->z), RTa = v3(-a->hwt, a->yt, a->z), RBa = v3(-a->hwb, a->yb, a->z);
        V3 LBb = v3(b->hwb, b->yb, b->z), LTb = v3(b->hwt, b->yt, b->z), RTb = v3(-b->hwt, b->yt, b->z), RBb = v3(-b->hwb, b->yb, b->z);
        V3 hint = v3(0, (a->yb + a->yt + b->yb + b->yt) * 0.25f, (a->z + b->z) * 0.5f);
        int gf = glassFlags ? glassFlags[i] : 0;
        /* góra */
        if (gf & GL_TOP) add_quad(glass, LTa, RTa, RTb, LTb, glassCol, 1, hint);
        else top_quad(body, LTa, RTa, RTb, LTb, topCol[i], paintFlag, hint, stripes == 1 || stripes == 3 ? (stripes == 3 ? 3 : 1) : 0, scol, a->crown, b->crown);
        /* boki */
        if (gf & GL_SIDE) { add_quad(glass, LBa, LTa, LTb, LBb, glassCol, 1, hint); add_quad(glass, RBa, RTa, RTb, RBb, glassCol, 1, hint); }
        else if (ar) { /* boki z nadkolami powstają niżej */ }
        else { side_quad(body, LBa, LTa, LTb, LBb, sideCol[i], paintFlag, hint, stripes, scol); side_quad(body, RBa, RTa, RTb, RBb, sideCol[i], paintFlag, hint, stripes, scol); }
        /* spód */
        add_quad(body, LBa, RBa, RBb, LBb, RGBA(18, 18, 20, 255), 1, hint);
    }
    if (ar) {
        side_panel(body, s, n, 1, ar, na, wheelR, sideCol[0], paintFlag, stripes, scol);
        side_panel(body, s, n, -1, ar, na, wheelR, sideCol[0], paintFlag, stripes, scol);
        wheel_wells(body, s, n, ar, na, wheelR, 0.30f);
    }
    if (capF) { const Sec *a = &s[0]; V3 h = v3(0, (a->yb + a->yt) / 2, a->z + 1.f);
        add_quad(body, v3(a->hwb, a->yb, a->z), v3(a->hwt, a->yt, a->z), v3(-a->hwt, a->yt, a->z), v3(-a->hwb, a->yb, a->z), capCol, paintFlag, h); (void)h; }
    if (capB) { const Sec *a = &s[n - 1]; V3 h = v3(0, (a->yb + a->yt) / 2, a->z - 1.f);
        add_quad(body, v3(a->hwb, a->yb, a->z), v3(a->hwt, a->yt, a->z), v3(-a->hwt, a->yt, a->z), v3(-a->hwb, a->yb, a->z), capCol, paintFlag, h); (void)h; }
}

/* ---------------------------------------------------------------- koła */
/* pierścień obrotowy wokół osi X: od (x0,r0) do (x1,r1) */
static void ring_x(Mesh *m, float x0, float r0, float x1, float r1, int segs, uint32_t colA, uint32_t colB, V3 hint) {
    for (int i = 0; i < segs; i++) {
        float a0 = TAU_F * i / segs, a1 = TAU_F * (i + 1) / segs;
        V3 p0 = v3(x0, cosf(a0) * r0, sinf(a0) * r0), p1 = v3(x0, cosf(a1) * r0, sinf(a1) * r0);
        V3 q0 = v3(x1, cosf(a0) * r1, sinf(a0) * r1), q1 = v3(x1, cosf(a1) * r1, sinf(a1) * r1);
        add_quad(m, p0, p1, q1, q0, (i & 1) ? colA : colB, 0, hint);
    }
}

static void build_wheel(Mesh *m, const CarDef *d, const CarState *cs) {
    mesh_clear(m);
    float R = d->body.wheelR, W = d->body.wheelW;
    uint32_t rim = g_rimColors[cs->rimColor % NUM_RIMCOL];
    uint32_t tireA = RGBA(22, 22, 24, 255), tireB = RGBA(34, 34, 36, 255), wallC = RGBA(28, 28, 30, 255);
    int segs = 18;
    float xi = -W * 0.5f, xo = W * 0.5f;           /* oś lokalna: +x na zewnątrz (lewe koło) */
    V3 hOut = v3(5, 0, 0), hIn = v3(-5, 0, 0), hMid = v3(0, 0, 0);
    /* opona: bieżnik + zaokrąglone ramiona + ściany boczne */
    ring_x(m, -W * 0.40f, R, W * 0.40f, R, segs, tireA, tireB, hMid);
    ring_x(m, W * 0.40f, R, W * 0.49f, R * 0.955f, segs, tireA, tireB, hMid);
    ring_x(m, -W * 0.40f, R, -W * 0.49f, R * 0.955f, segs, tireA, tireB, hMid);
    ring_x(m, W * 0.49f, R * 0.955f, W * 0.525f, R * 0.86f, segs, wallC, wallC, hOut);
    ring_x(m, W * 0.525f, R * 0.86f, W * 0.47f, R * 0.74f, segs, wallC, wallC, hOut);
    ring_x(m, -W * 0.49f, R * 0.955f, -W * 0.525f, R * 0.86f, segs, wallC, wallC, hIn);
    ring_x(m, -W * 0.525f, R * 0.86f, -W * 0.47f, R * 0.74f, segs, wallC, wallC, hIn);
    float rr = R * 0.72f;
    /* obręcz: beczka + tarcza hamulcowa widoczna między szprychami */
    ring_x(m, xi + 0.01f, rr, xo - 0.005f, rr * 0.98f, segs, col_scale(rim, 0.45f), col_scale(rim, 0.55f), hMid);
    disc_x(m, xo - 0.055f, 0, 0, rr * 0.16f, rr * 0.80f, segs, RGBA(78, 78, 84, 255), hOut);
    disc_x(m, xo - 0.062f, 0, 0, 0, rr * 0.30f, 10, RGBA(40, 40, 44, 255), hOut);
    switch (cs->rimStyle & 3) {
    case 0: /* stalowe z kołpakiem */
        disc_x(m, xo - 0.012f, 0, 0, 0, rr, 14, col_scale(rim, 0.62f), hOut);
        for (int i = 0; i < 5; i++) { float a = TAU_F * i / 5 + 0.3f; disc_x(m, xo - 0.005f, sinf(a) * rr * 0.60f, cosf(a) * rr * 0.60f, 0, rr * 0.12f, 6, RGBA(16, 16, 18, 255), hOut); }
        disc_x(m, xo - 0.004f, 0, 0, rr * 0.88f, rr, 14, col_scale(rim, 0.9f), hOut);
        disc_x(m, xo + 0.004f, 0, 0, 0, rr * 0.32f, 10, col_scale(rim, 1.05f), hOut);
        disc_x(m, xo + 0.008f, 0, 0, 0, rr * 0.12f, 6, RGBA(30, 30, 34, 255), hOut);
        break;
    case 1: /* 5 ramion */
        disc_x(m, xo - 0.035f, 0, 0, 0, rr, 12, RGBA(16, 16, 18, 255), hOut);
        for (int i = 0; i < 5; i++) {
            float a = TAU_F * i / 5; float ca = cosf(a), sa = sinf(a);
            V3 p0 = v3(xo, ca * rr * 0.12f - sa * rr * 0.10f, sa * rr * 0.12f + ca * rr * 0.10f);
            V3 p1 = v3(xo, ca * rr * 0.12f + sa * rr * 0.10f, sa * rr * 0.12f - ca * rr * 0.10f);
            V3 p2 = v3(xo, ca * rr * 0.98f + sa * rr * 0.19f, sa * rr * 0.98f - ca * rr * 0.19f);
            V3 p3 = v3(xo, ca * rr * 0.98f - sa * rr * 0.19f, sa * rr * 0.98f + ca * rr * 0.19f);
            add_quad(m, p0, p1, p2, p3, rim, 0, hOut);
        }
        disc_x(m, xo, 0, 0, rr * 0.92f, rr, 15, rim, hOut);
        disc_x(m, xo + 0.004f, 0, 0, 0, rr * 0.18f, 8, col_scale(rim, 1.1f), hOut);
        break;
    case 2: /* siatka */
        disc_x(m, xo - 0.035f, 0, 0, 0, rr, 12, RGBA(12, 12, 14, 255), hOut);
        for (int i = 0; i < 10; i++) {
            float a = TAU_F * i / 10; float ca = cosf(a), sa = sinf(a), hw_ = rr * 0.05f;
            V3 p0 = v3(xo, ca * rr * 0.10f - sa * hw_, sa * rr * 0.10f + ca * hw_), p1 = v3(xo, ca * rr * 0.10f + sa * hw_, sa * rr * 0.10f - ca * hw_);
            V3 p2 = v3(xo, ca * rr * 0.98f + sa * hw_, sa * rr * 0.98f - ca * hw_), p3 = v3(xo, ca * rr * 0.98f - sa * hw_, sa * rr * 0.98f + ca * hw_);
            add_quad(m, p0, p1, p2, p3, rim, 0, hOut);
        }
        disc_x(m, xo, 0, 0, rr * 0.90f, rr, 15, rim, hOut);
        disc_x(m, xo, 0, 0, 0, rr * 0.14f, 8, col_scale(rim, 0.8f), hOut);
        break;
    default: /* deep dish */
        disc_x(m, xo + 0.015f, 0, 0, rr * 0.80f, rr * 1.04f, 16, rim, hOut);
        disc_x(m, xo - 0.03f, 0, 0, 0, rr * 0.80f, 12, col_scale(rim, 0.35f), hOut);
        for (int i = 0; i < 6; i++) { float a = TAU_F * i / 6; disc_x(m, xo - 0.02f, sinf(a) * rr * 0.34f, cosf(a) * rr * 0.34f, 0, rr * 0.06f, 5, col_scale(rim, 1.0f), hOut); }
        disc_x(m, xo - 0.02f, 0, 0, 0, rr * 0.16f, 8, rim, hOut);
        break;
    }
}

/* ---------------------------------------------------------------- samochód */
void model_init(void) {
    CarModel *cm = &g_model;
    memset(cm, 0, sizeof *cm);
    mesh_init(&cm->body, 16000, 1);
    mesh_init(&cm->glass, 1800, 0);
    mesh_init(&cm->interior, 3200, 0);
    mesh_init(&cm->wheel[0], 3000, 0);
    mesh_init(&cm->wheel[1], 3000, 0);
    mesh_init(&cm->lights, 1800, 0);
    mesh_init(&cm->tailglow, 400, 0);
    mesh_init(&g_worldMesh, 90000, 0);
    mesh_init(&g_groundMesh, 4000, 0);
    mesh_init(&g_skyMesh, 6000, 0);
    mesh_init(&g_coneMesh, 400, 0);
}

static void paint_info(const CarState *cs, uint32_t *paint) { *paint = g_paints[cs->color % NUM_PAINTS]; }

/* ---------------------------------------------------------------- szczegóły */
static float sec_crown(const Sec *s, int n, float z) {
    int i = 0;
    while (i + 2 < n && z < s[i + 1].z) i++;
    float den = s[i].z - s[i + 1].z;
    float t = den > 1e-6f ? clampf((s[i].z - z) / den, 0.f, 1.f) : 0.f;
    return lerpf(s[i].crown, s[i + 1].crown, t);
}
/* wysokość górnej powierzchni nadwozia w punkcie (x,z) */
static float top_y(const Sec *s, int n, float z, float x) {
    float yb, yt, hb, ht, bu; sec_at(s, n, z, &yb, &yt, &hb, &ht, &bu);
    float u = clampf(0.5f - x / (2.f * maxf_(ht, 0.1f)), 0.f, 1.f);
    return yt + sec_crown(s, n, z) * 4.f * u * (1.f - u);
}
/* wąski pas przylegający do górnej powierzchni (linie pokrywy itp.) */
static void top_line(Mesh *m, const Sec *s, int n, float x, float z0, float z1, float w, float lift, uint32_t col) {
    int seg = 6;
    for (int i = 0; i < seg; i++) {
        float za = lerpf(z0, z1, (float)i / seg), zb = lerpf(z0, z1, (float)(i + 1) / seg);
        float ya = top_y(s, n, za, x) + lift, yb_ = top_y(s, n, zb, x) + lift;
        add_quad(m, v3(x - w, ya, za), v3(x + w, ya, za), v3(x + w, yb_, zb), v3(x - w, yb_, zb), col, 1, v3(x, -5.f, (za + zb) * 0.5f));
    }
}
/* tarcza w płaszczyźnie XY (patrzy wzdłuż Z) */
static void disc_z(Mesh *m, float cx, float cy, float z, float r0, float r1, int segs, uint32_t col, int flag, V3 hint) {
    for (int i = 0; i < segs; i++) {
        float a0 = TAU_F * i / segs, a1 = TAU_F * (i + 1) / segs;
        V3 p0 = v3(cx + cosf(a0) * r1, cy + sinf(a0) * r1, z), p1 = v3(cx + cosf(a1) * r1, cy + sinf(a1) * r1, z);
        if (r0 < 0.001f) add_tri(m, v3(cx, cy, z), p0, p1, col, flag, hint);
        else {
            V3 q0 = v3(cx + cosf(a0) * r0, cy + sinf(a0) * r0, z), q1 = v3(cx + cosf(a1) * r0, cy + sinf(a1) * r0, z);
            add_quad(m, q0, q1, p1, p0, col, flag, hint);
        }
    }
}
/* pas po wielokącie: dolna i górna krawędź, kolor per segment */
static void lamp_strip(Mesh *m, const V3 *lo, const V3 *hi, int n, const uint32_t *cols, V3 hint) {
    for (int i = 0; i + 1 < n; i++) add_quad(m, lo[i], lo[i + 1], hi[i + 1], hi[i], cols[i], 1, hint);
}

/* Charakterystyczne elementy SEAT-a Toledo II (typ 1M): reflektory klinowe, mały grill z emblematem,
   zderzaki w kolorze lakieru z czarnym dolnym wlotem, lampy tylne zachodzące na boki, czarny słupek B. */
static void seat_details(CarModel *cm, const BodyParams *b, const Sec *bs, int nbs, uint32_t paint, int lip) {
    Mesh *body = &cm->body, *lights = &cm->lights;
    float zf = b->zf, zr = b->zr, hw = b->hw;
    uint32_t black = RGBA(20, 20, 23, 255), plastic = RGBA(40, 40, 44, 255), chrome = RGBA(196, 200, 208, 255);
    uint32_t white = RGBA(240, 240, 235, 255);
    V3 inside = v3(0, 0.6f, 0);
    float dz = 0.012f;           /* odsunięcie nakładek od powierzchni (precyzja bufora głębi na PSP) */

    /* ---- przód: grill, wlot, tablica, halogeny, godło ---- */
    box(body, 0, 0.545f, zf + dz, 0.30f, 0.052f, 0.006f, 0, black, 0);                 /* grill */
    box(body, 0, 0.598f, zf + dz + 0.002f, 0.31f, 0.008f, 0.006f, 0, chrome, 1);
    box(body, 0, 0.490f, zf + dz + 0.002f, 0.31f, 0.007f, 0.006f, 0, chrome, 1);
    box(body, 0, 0.545f, zf + dz + 0.002f, 0.30f, 0.006f, 0.006f, 0, plastic, 0);       /* poprzeczka */
    disc_z(body, 0, 0.545f, zf + dz + 0.012f, 0.0f, 0.040f, 12, chrome, 1, v3(0, 0.5f, -5));  /* emblemat */
    disc_z(body, 0, 0.545f, zf + dz + 0.014f, 0.0f, 0.020f, 10, RGBA(150, 20, 28, 255), 1, v3(0, 0.5f, -5));
    box(body, 0, 0.452f, zf + dz, 0.62f, 0.006f, 0.005f, 0, black, 1);                  /* szczelina zderzaka */
    box(body, 0, 0.338f, zf + dz, 0.60f, 0.020f, 0.006f, 0, black, 0);                  /* dolny wlot */
    box(body, 0.50f, 0.385f, zf + dz, 0.11f, 0.040f, 0.006f, 0, black, 0);              /* boczne wloty */
    box(body, -0.50f, 0.385f, zf + dz, 0.11f, 0.040f, 0.006f, 0, black, 0);
    box(body, 0, 0.402f, zf + dz, 0.265f, 0.062f, 0.006f, 0, RGBA(26, 26, 30, 255), 0);       /* ramka tablicy */
    box(body, 0, 0.402f, zf + dz + 0.004f, 0.255f, 0.054f, 0.004f, 0, white, 1);                /* tablica */
    for (int sg = -1; sg <= 1; sg += 2) {
        disc_z(body, sg * 0.50f, 0.385f, zf + dz + 0.008f, 0, 0.048f, 10, RGBA(14, 14, 16, 255), 0, v3(0, 0.5f, -5));
        disc_z(lights, sg * 0.50f, 0.385f, zf + dz + 0.016f, 0, 0.036f, 10, RGBA(255, 244, 200, 255), 1, v3(0, 0.5f, -5));
    }
    /* ---- reflektory ---- */
    {
        static const float qx[7] = { 0.30f, 0.66f, 0.745f, 0.80f, 0.846f, 0.856f, 0.860f };
        static const float qz[7] = { 0.0f, 0.0f, 0.0f, -0.054f, -0.105f, -0.30f, -0.42f };
        V3 hlo[7], hhi[7], blo[7], bhi[7];
        for (int sg = -1; sg <= 1; sg += 2) {
            for (int i = 0; i < 7; i++) {
                float z = zf + qz[i];
                float yb_, yt_, h1, h2, bu; sec_at(bs, nbs, z, &yb_, &yt_, &h1, &h2, &bu);
                float hi = yt_ - 0.012f, lo = hi - (i < 3 ? 0.135f : 0.135f - 0.022f * (i - 2));
                float x = qx[i];
                int front = i < 3;
                hhi[i] = v3(sg * (x + (front ? 0 : 0.014f)), hi, z + (front ? dz + 0.014f : 0.0f));
                hlo[i] = v3(sg * (x + (front ? 0 : 0.014f)), lo, z + (front ? dz + 0.014f : 0.0f));
                bhi[i] = v3(sg * (x + (front ? 0 : 0.006f)), hi + 0.010f, z + (front ? dz + 0.006f : 0.0f));
                blo[i] = v3(sg * (x + (front ? 0 : 0.006f)), lo - 0.010f, z + (front ? dz + 0.006f : 0.0f));
            }
            uint32_t hc[6] = { black, black, black, black, black, black };
            lamp_strip(body, blo, bhi, 7, hc, inside);                                    /* obudowa */
            uint32_t lc[6] = { RGBA(255, 248, 220, 255), RGBA(250, 244, 226, 255), RGBA(255, 244, 200, 255),
                               RGBA(255, 170, 40, 255), RGBA(255, 176, 50, 255), RGBA(236, 236, 228, 255) };
            lamp_strip(lights, hlo, hhi, 7, lc, inside);
            /* wewnętrzny reflektor (ciemny pasek wewnątrz klosza) */
            V3 rlo[3], rhi[3];
            for (int i = 0; i < 3; i++) { rlo[i] = hlo[i]; rhi[i] = hhi[i]; rlo[i].y += 0.040f; rhi[i].y -= 0.040f; rlo[i].z += 0.003f; rhi[i].z += 0.003f; }
            uint32_t rc[2] = { RGBA(150, 154, 160, 255), RGBA(120, 124, 130, 255) };
            lamp_strip(lights, rlo, rhi, 3, rc, inside);
            /* migacz boczny w błotniku */
            float zrep = zf - 0.62f, xs = side_x(bs, nbs, zrep, 0.66f) + 0.010f;
            box(lights, sg * xs, 0.66f, zrep, 0.008f, 0.020f, 0.045f, 0, RGBA(255, 160, 30, 255), 1);
        }
    }
    /* ---- maska i szyba ---- */
    for (int sg = -1; sg <= 1; sg += 2) top_line(body, bs, nbs, sg * 0.66f, zf - 0.34f, b->zWsBase + 0.10f, 0.0045f, 0.004f, RGBA(8, 8, 10, 255));
    top_line(body, bs, nbs, 0, zf - 0.30f, zf - 0.72f, 0.004f, 0.004f, RGBA(8, 8, 10, 255));
    box(body, 0, top_y(bs, nbs, b->zWsBase + 0.05f, 0) + 0.014f, b->zWsBase + 0.05f, 0.62f, 0.012f, 0.045f, 0, RGBA(16, 16, 19, 255), 0);   /* wlot powietrza pod szybą */
    for (int sg = -1; sg <= 1; sg += 2) {                                                                                  /* wycieraczki */
        float wz = b->zWsBase + 0.12f;
        box(body, sg * 0.28f, top_y(bs, nbs, wz, sg * 0.28f) + 0.020f, wz, 0.27f, 0.005f, 0.010f, sg * 0.10f, RGBA(10, 10, 12, 255), 0);
    }
    /* ---- tył ---- */
    box(body, 0, 0.27f, zr - dz, 0.62f, 0.040f, 0.006f, 0, black, 0);                  /* dolna nakładka zderzaka */
    box(body, 0, 0.485f, zr - dz, 0.62f, 0.005f, 0.005f, 0, RGBA(8, 8, 10, 255), 1);    /* szczelina klapy/zderzaka */
    box(body, 0, 0.620f, zr - dz, 0.265f, 0.062f, 0.006f, 0, RGBA(26, 26, 30, 255), 0);
    box(body, 0, 0.620f, zr - dz - 0.004f, 0.255f, 0.054f, 0.004f, 0, white, 1);        /* tablica */
    disc_z(body, 0, 0.755f, zr - dz - 0.006f, 0, 0.040f, 12, chrome, 1, v3(0, 0.5f, 5));  /* emblemat */
    disc_z(body, 0, 0.755f, zr - dz - 0.008f, 0, 0.020f, 10, RGBA(150, 20, 28, 255), 1, v3(0, 0.5f, 5));
    box(body, 0, 0.855f, zr - dz, 0.30f, 0.008f, 0.005f, 0, chrome, 1);
    box(body, 0, 0.455f, zr - dz, 0.62f, 0.014f, 0.005f, 0, RGBA(150, 20, 24, 255), 1);       /* pas odblaskowy */
    if (lip) box(body, 0, 0.215f, zr + 0.02f, hw * 0.92f, 0.020f, 0.15f, 0, black, 0);
    {
        static const float tx[6] = { 0.36f, 0.70f, 0.775f, 0.835f, 0.852f, 0.856f };
        static const float tz[6] = { 0.0f, 0.0f, 0.0f, 0.060f, 0.22f, 0.36f };
        V3 tlo[6], thi[6], blo[6], bhi[6];
        for (int sg = -1; sg <= 1; sg += 2) {
            for (int i = 0; i < 6; i++) {
                float z = zr + tz[i];
                float yb_, yt_, h1, h2, bu; sec_at(bs, nbs, z, &yb_, &yt_, &h1, &h2, &bu);
                float hi = yt_ - 0.035f, lo = hi - (i < 3 ? 0.20f : 0.20f - 0.035f * (i - 2));
                int rear = i < 3;
                float off = rear ? 0.0f : 0.014f;
                tlo[i] = v3(sg * (tx[i] + off), lo, z - (rear ? dz + 0.012f : 0.0f));
                thi[i] = v3(sg * (tx[i] + off), hi, z - (rear ? dz + 0.012f : 0.0f));
                blo[i] = v3(sg * (tx[i] + (rear ? 0 : 0.006f)), lo - 0.010f, z - (rear ? dz + 0.004f : 0.0f));
                bhi[i] = v3(sg * (tx[i] + (rear ? 0 : 0.006f)), hi + 0.010f, z - (rear ? dz + 0.004f : 0.0f));
            }
            uint32_t hc[5] = { black, black, black, black, black };
            lamp_strip(body, blo, bhi, 6, hc, inside);
            uint32_t tc[5] = { RGBA(196, 22, 28, 255), RGBA(206, 24, 30, 255), RGBA(255, 150, 30, 255), RGBA(186, 20, 26, 255), RGBA(150, 16, 22, 255) };
            lamp_strip(lights, tlo, thi, 6, tc, v3(0, 0.6f, 0));
            box(lights, sg * 0.45f, 0.585f, zr - dz - 0.008f, 0.070f, 0.022f, 0.004f, 0, RGBA(240, 240, 240, 255), 1);   /* światło cofania */
            box(lights, sg * 0.18f, 0.455f, zr - dz - 0.010f, 0.020f, 0.014f, 0.004f, 0, RGBA(255, 120, 20, 255), 1);   /* odblask */
        }
    }
    /* poświata hamulców dopasowana do lamp */
    for (int sg = -1; sg <= 1; sg += 2) box(&cm->tailglow, sg * 0.56f, 0.76f, zr - dz - 0.02f, 0.20f, 0.10f, 0.02f, 0, RGBA(255, 40, 40, 255), 1);

    /* ---- boki: listwy ochronne, progi, słupek B, uszczelki szyb ---- */
    for (int sg = -1; sg <= 1; sg += 2) {
        float za = b->zAxF - 0.45f, zb2 = b->zAxR + 0.45f, zm = (za + zb2) * 0.5f;
        float ym = 0.64f;
        for (int k = 0; k < 4; k++) {         /* listwa dzielona na odcinki, żeby szła po wybrzuszeniu boku */
            float z0 = lerpf(za, zb2, k / 4.f), z1 = lerpf(za, zb2, (k + 1) / 4.f), zc = (z0 + z1) * 0.5f;
            float x = side_x(bs, nbs, zc, ym) + 0.008f;
            box(body, sg * x, ym, zc, 0.010f, 0.032f, (z0 - z1) * 0.5f + 0.003f, 0, RGBA(36, 36, 40, 255), 0);
        }
        (void)zm;
        float ys = b->yBot + 0.04f;
        for (int k = 0; k < 4; k++) {         /* próg */
            float z0 = lerpf(za - 0.0f, zb2, k / 4.f), z1 = lerpf(za, zb2, (k + 1) / 4.f), zc = (z0 + z1) * 0.5f;
            float x = side_x(bs, nbs, zc, ys) + 0.008f;
            box(body, sg * x, ys, zc, 0.010f, 0.034f, (z0 - z1) * 0.5f + 0.003f, 0, RGBA(22, 22, 25, 255), 0);
        }
        float yb = b->yBelt;
        float xb = side_x(bs, nbs, (b->zWsBase + b->zRearEnd) * 0.5f, yb - 0.005f) + 0.004f;
        box(body, sg * (xb - 0.035f), yb + 0.003f, (b->zWsBase + b->zRearEnd) * 0.5f, 0.012f, 0.010f, (b->zWsBase - b->zRearEnd) * 0.5f, 0, RGBA(14, 14, 17, 255), 0);
    }
    /* antena */
    cyl_y(body, -0.50f, b->zRoofF - 0.30f, b->yRoof + 0.01f, b->yRoof + 0.50f, 0.007f, 0.003f, 4, RGBA(16, 16, 18, 255), 0);
    cyl_y(body, -0.50f, b->zRoofF - 0.30f, b->yRoof, b->yRoof + 0.025f, 0.022f, 0.016f, 6, RGBA(20, 20, 22, 255), 1);
    /* klapa bagażnika / klapa tylna – uchwyt i lekki spojler na krawędzi dachu (liftback) */
    box(body, 0, b->yDeck + 0.032f, b->zRearEnd + 0.010f, 0.60f, 0.016f, 0.075f, 0, paint, 2);
}

void model_build_car(int ci, const CarState *cs) {
    CarModel *cm = &g_model;
    const CarDef *d = &g_cars[ci]; const BodyParams *b = &d->body;
    cm->carIdx = ci; cm->cs = *cs;
    cm->cgZ = b->zAxF - d->cgFront; cm->wheelR = b->wheelR; cm->wheelW = b->wheelW;
    cm->trackHalf = d->track * 0.5f; cm->zAxF = b->zAxF; cm->zAxR = b->zAxR;
    cm->rideDrop = 0.028f * cs->lowered;
    mesh_clear(&cm->body); mesh_clear(&cm->glass); mesh_clear(&cm->interior); mesh_clear(&cm->lights); mesh_clear(&cm->tailglow);
    uint32_t paint; paint_info(cs, &paint);
    uint32_t scol = stripe_col(paint);
    uint32_t glassCol = cs->tint ? RGBA(10, 14, 20, 215) : RGBA(70, 100, 125, 150);
    uint32_t black = RGBA(22, 22, 25, 255), plastic = RGBA(46, 46, 50, 255);
    float hw = b->hw, cr = b->crown, bu = b->bulge;

    /* --- dolna część nadwozia --- */
    Sec bs[8];
    float zr = b->zr, zf = b->zf;
    bs[0] = (Sec){ zf, b->yBot + 0.12f, b->yHood - 0.16f - b->noseDrop, hw * 0.86f, hw * 0.84f };
    bs[1] = (Sec){ zf - 0.10f, b->yBot + 0.02f, b->yHood - 0.07f - b->noseDrop * 0.5f, hw * 0.97f, hw * 0.96f };
    bs[2] = (Sec){ zf - 0.55f, b->yBot, b->yHood, hw, hw * 0.97f };
    bs[3] = (Sec){ b->zWsBase + 0.05f, b->yBot, b->yBelt - 0.01f, hw, hw * 0.96f };
    bs[4] = (Sec){ b->zRearEnd + 0.10f, b->yBot, b->yBelt + 0.01f, hw, hw * 0.96f };
    bs[5] = (Sec){ zr + 0.55f, b->yBot, b->yDeck, hw, hw * 0.95f };
    bs[6] = (Sec){ zr + 0.08f, b->yBot + 0.02f, b->yDeck - 0.05f, hw * 0.97f, hw * 0.93f };
    bs[7] = (Sec){ zr, b->yBot + 0.12f, b->yDeck - 0.15f, hw * 0.90f, hw * 0.88f };
    if (b->boxy) { bs[0].yt = b->yHood - 0.08f; bs[1].yt = b->yHood - 0.03f; }
    if (b->notch) { bs[4].z = b->zRearEnd + 0.1f; bs[4].yt = b->yDeck; }
    {   /* wypukłość pokryw i boków */
        static const float cf[8] = { 0.0f, 0.35f, 0.95f, 0.55f, 0.0f, 0.85f, 0.40f, 0.0f };
        static const float bf[8] = { 0.25f, 0.8f, 1.0f, 1.0f, 1.0f, 1.0f, 0.8f, 0.25f };
        for (int i = 0; i < 8; i++) { bs[i].crown = cr * cf[i]; bs[i].bulge = bu * bf[i]; }
    }
    uint32_t sideC[7], topC[7];
    for (int i = 0; i < 7; i++) { sideC[i] = paint; topC[i] = paint; }
    Arch arc[2] = { { b->zAxF, b->wheelR + 0.075f }, { b->zAxR, b->wheelR + 0.075f } };
    loft(&cm->body, &cm->glass, bs, 8, NULL, sideC, topC, paint, 1, 1, 2, cs->stripes, scol, glassCol, arc, 2, b->wheelR);

    /* --- kabina --- */
    float rl = b->zRoofF - b->zRoofR;
    float zB1 = b->zRoofF - rl * 0.46f, zB2 = b->zRoofF - rl * 0.54f;
    float yb = b->yBelt;
    Sec cs_[6];
    cs_[0] = (Sec){ b->zWsBase, yb, yb + 0.005f, hw - 0.06f, hw - 0.06f };
    cs_[1] = (Sec){ b->zRoofF, yb, b->yRoof, hw - 0.05f, b->cabW };
    cs_[2] = (Sec){ zB1, yb, b->yRoof, hw - 0.05f, b->cabW };
    cs_[3] = (Sec){ zB2, yb, b->yRoof, hw - 0.05f, b->cabW };
    cs_[4] = (Sec){ b->zRoofR, yb, b->yRoof, hw - 0.05f, b->cabW };
    cs_[5] = (Sec){ b->zRearEnd, b->yDeck - 0.01f, b->yDeck + 0.005f, hw - 0.07f, hw - 0.08f };
    if (b->boxy) { cs_[5].yt = b->yDeck + 0.04f; }
    cs_[2].crown = cs_[3].crown = cr * 1.2f;
    uint8_t gfl[5] = { GL_TOP, GL_SIDE, 0, GL_SIDE, GL_TOP };
    uint32_t cside[5] = { paint, paint, black, paint, paint }, ctop[5] = { paint, paint, paint, paint, paint };
    loft(&cm->body, &cm->glass, cs_, 6, gfl, cside, ctop, paint, 0, 0, 2, (cs->stripes == 1 || cs->stripes == 3) ? cs->stripes : 0, scol, glassCol, NULL, 0, 0);
    /* słupki A i C: dopełnienie boczne ostatniego segmentu jako karoseria */
    {
        V3 hint = v3(0, 1.0f, (b->zWsBase + b->zRoofF) * 0.5f);
        add_tri(&cm->glass, v3(hw - 0.06f, yb, b->zWsBase), v3(hw - 0.05f, yb, b->zRoofF), v3(b->cabW, b->yRoof, b->zRoofF), glassCol, 1, hint);
        add_tri(&cm->glass, v3(-hw + 0.06f, yb, b->zWsBase), v3(-hw + 0.05f, yb, b->zRoofF), v3(-b->cabW, b->yRoof, b->zRoofF), glassCol, 1, hint);
        V3 hr = v3(0, 1.0f, (b->zRoofR + b->zRearEnd) * 0.5f);
        add_tri(&cm->body, v3(hw - 0.05f, yb, b->zRoofR), v3(b->cabW, b->yRoof, b->zRoofR), v3(hw - 0.07f, b->yDeck, b->zRearEnd), paint, 2, hr);
        add_tri(&cm->body, v3(-hw + 0.05f, yb, b->zRoofR), v3(-b->cabW, b->yRoof, b->zRoofR), v3(-hw + 0.07f, b->yDeck, b->zRearEnd), paint, 2, hr);
        /* tył kabiny – zamknięcie bagażnika/klapy */
        add_quad(&cm->body, v3(hw - 0.07f, b->yDeck, b->zRearEnd), v3(-hw + 0.07f, b->yDeck, b->zRearEnd), v3(-hw + 0.07f, b->yDeck - 0.02f, b->zRearEnd - 0.01f), v3(hw - 0.07f, b->yDeck - 0.02f, b->zRearEnd - 0.01f), paint, 2, v3(0, 5, 0));
        /* czarne ramki A-słupków i klamry szyb */
        for (int sg = -1; sg <= 1; sg += 2) {
            V3 p0 = v3(sg * (hw - 0.06f), yb, b->zWsBase), p1 = v3(sg * (hw - 0.05f), yb, b->zRoofF), p2 = v3(sg * b->cabW, b->yRoof, b->zRoofF);
            V3 q2 = v3(sg * (b->cabW - 0.03f), b->yRoof, b->zRoofF);
            add_quad(&cm->body, p0, p2, q2, v3(sg * (hw - 0.10f), yb, b->zWsBase), RGBA(14, 14, 17, 255), 1, v3(0, 0.5f, 0)); (void)p1;
        }
    }
    /* podszewka dachu */
    box(&cm->interior, 0, b->yRoof - 0.06f, (b->zRoofF + b->zRoofR) * 0.5f, b->cabW - 0.04f, 0.015f, rl * 0.5f, 0, RGBA(120, 116, 106, 255), 0);

    /* --- detale na nadwoziu --- */
    int fl = 0;
    if (ci != 0) {
        /* grill i zderzaki */
        box(&cm->body, 0, b->yHood - 0.27f, zf - 0.07f, hw * 0.40f, 0.075f, 0.05f, 0, black, 0);
        box(&cm->body, 0, b->yBot + 0.22f, zf - 0.10f, hw * 0.92f, 0.12f, 0.12f, 0, plastic, fl);
        box(&cm->body, 0, b->yBot + 0.23f, zf - 0.02f, hw * 0.45f, 0.05f, 0.08f, 0, black, 0);
        if (cs->lip) box(&cm->body, 0, b->yBot + 0.07f, zf - 0.14f, hw * 0.95f, 0.025f, 0.16f, 0, black, 0);
        box(&cm->body, 0, b->yBot + 0.22f, zr + 0.10f, hw * 0.92f, 0.12f, 0.12f, 0, plastic, fl);
        box(&cm->body, 0, b->yBot + 0.40f, zr + 0.025f, 0.26f, 0.075f, 0.018f, 0, RGBA(240, 240, 235, 255), 1);   /* tablica tył */
        box(&cm->body, 0, b->yBot + 0.30f, zf - 0.005f, 0.26f, 0.07f, 0.018f, 0, RGBA(240, 240, 235, 255), 1);    /* tablica przód */
    } else if (cs->lip) {
        box(&cm->body, 0, b->yBot + 0.04f, zf - 0.10f, hw * 0.88f, 0.022f, 0.15f, 0, black, 0);
    }
    /* lusterka: obudowa w kolorze lakieru + ciemne lustro */
    for (int sgn = -1; sgn <= 1; sgn += 2) {
        float mz = b->zWsBase - 0.22f, mx = sgn * (hw + 0.09f);
        box(&cm->body, mx, yb + 0.10f, mz, 0.09f, 0.06f, 0.07f, 0, paint, 2);
        box(&cm->body, sgn * (hw + 0.03f), yb + 0.05f, mz, 0.04f, 0.02f, 0.03f, 0, black, 0);
        box(&cm->body, mx, yb + 0.10f, mz - 0.072f, 0.075f, 0.050f, 0.004f, 0, RGBA(36, 46, 56, 255), 1);
    }
    /* linie drzwi, klamki */
    for (int sgn = -1; sgn <= 1; sgn += 2) {
        float yc = (yb + b->yBot + 0.25f) * 0.5f, hh = (yb - b->yBot - 0.28f) * 0.5f;
        float zl[3] = { zB1 + 0.45f, zB2 - 0.55f, b->zWsBase - 0.45f };
        for (int k = 0; k < 3; k++) {
            float x = sgn * (side_x(bs, 8, zl[k], yc) + 0.005f);
            box(&cm->body, x, yc, zl[k], 0.006f, hh, 0.007f, 0, RGBA(10, 10, 12, 255), 1);
        }
        float zh[2] = { zB1 + 0.15f, zB2 - 0.25f };
        for (int k = 0; k < 2; k++) {
            float x = sgn * (side_x(bs, 8, zh[k], yb - 0.05f) + 0.010f);
            box(&cm->body, x, yb - 0.05f, zh[k], 0.012f, 0.014f, 0.065f, 0, ci == 0 ? paint : black, ci == 0 ? 2 : 0);
        }
        if (ci != 0) box(&cm->body, sgn * (hw + 0.012f), b->yBot + 0.13f, (b->zAxF + b->zAxR) * 0.5f, 0.012f, 0.04f, (b->zAxF - b->zAxR) * 0.35f, 0, black, 0);
    }
    /* wydech */
    box(&cm->body, hw * 0.55f, b->yBot + 0.07f, zr + 0.01f, 0.045f, 0.045f, 0.10f, 0, RGBA(150, 150, 158, 255), 0);
    if (ci == 3) box(&cm->body, -hw * 0.55f, b->yBot + 0.07f, zr + 0.01f, 0.045f, 0.045f, 0.10f, 0, RGBA(150, 150, 158, 255), 0);

    /* spoilery */
    float zs = zr + 0.35f, ys = b->yDeck;
    switch (cs->spoiler & 3) {
    case 1: box(&cm->body, 0, ys + 0.045f, zr + 0.10f, hw * 0.86f, 0.015f, 0.12f, 0, paint, 2); break;
    case 2:
        for (int sgn = -1; sgn <= 1; sgn += 2) box(&cm->body, sgn * hw * 0.6f, ys + 0.12f, zs, 0.03f, 0.13f, 0.10f, 0, black, 0);
        box(&cm->body, 0, ys + 0.27f, zs, hw * 1.0f, 0.02f, 0.20f, 0, black, 0);
        for (int sgn = -1; sgn <= 1; sgn += 2) box(&cm->body, sgn * (hw + 0.0f), ys + 0.27f, zs, 0.025f, 0.07f, 0.22f, 0, black, 0);
        break;
    case 3: box(&cm->body, 0, ys + 0.075f, zr + 0.14f, hw * 0.88f, 0.03f, 0.13f, 0, paint, 2); break;
    }

    /* światła (bez cieniowania) */
    if (ci != 0) {
        uint32_t headC = RGBA(255, 246, 215, 255), indC = RGBA(255, 160, 30, 255), tailC = RGBA(190, 20, 24, 255), revC = RGBA(240, 240, 240, 255);
        float ly = b->yHood - 0.20f;
        for (int sgn = -1; sgn <= 1; sgn += 2) {
            float x = sgn * (hw - 0.28f);
            if (b->lamp == 0) { box(&cm->lights, x, ly, zf - 0.34f, 0.24f, 0.07f, 0.11f, 0, headC, 1); box(&cm->lights, sgn * (hw - 0.07f), ly - 0.02f, zf - 0.33f, 0.05f, 0.04f, 0.09f, 0, indC, 1); }
            else if (b->lamp == 1) { /* okrągłe */
                float xr = sgn * (hw - 0.20f);
                for (int i = 0; i < 8; i++) {
                    float a0 = TAU_F * i / 8, a1 = TAU_F * (i + 1) / 8;
                    add_tri(&cm->lights, v3(xr, ly, zf - 0.03f), v3(xr + cosf(a0) * 0.12f, ly + sinf(a0) * 0.12f, zf - 0.03f), v3(xr + cosf(a1) * 0.12f, ly + sinf(a1) * 0.12f, zf - 0.03f), headC, 1, v3(xr, ly, 9));
                }
                box(&cm->lights, xr, ly - 0.16f, zf - 0.04f, 0.05f, 0.03f, 0.02f, 0, indC, 1);
            } else { box(&cm->lights, x, ly, zf - 0.30f, 0.27f, 0.055f, 0.09f, sgn * 0.45f, headC, 1); box(&cm->lights, sgn * (hw - 0.10f), ly - 0.07f, zf - 0.22f, 0.06f, 0.03f, 0.05f, 0, indC, 1); }
            float tx = sgn * (hw - 0.22f);
            box(&cm->lights, tx, b->yDeck - 0.17f, zr + 0.08f, 0.20f, 0.07f, 0.05f, 0, tailC, 1);
            box(&cm->lights, sgn * (hw - 0.50f), b->yBot + 0.30f, zr + 0.02f, 0.05f, 0.03f, 0.03f, 0, revC, 1);
        }
        /* poświata hamulcowa (rysowana addytywnie, gdy hamujemy) */
        for (int sgn = -1; sgn <= 1; sgn += 2)
            box(&cm->tailglow, sgn * (hw - 0.22f), b->yDeck - 0.17f, zr + 0.06f, 0.21f, 0.075f, 0.05f, 0, RGBA(255, 40, 40, 255), 1);
    } else {
        seat_details(cm, b, bs, 8, paint, cs->lip);
    }

    /* wnętrze */
    {
        uint32_t seat = RGBA(52, 52, 58, 255), seatHi = RGBA(64, 64, 70, 255), dash = RGBA(36, 36, 40, 255), floor_ = RGBA(40, 40, 44, 255);
        float zdash = b->zWsBase - 0.10f, zs1 = zdash - 0.75f, zs2 = zB2 - 0.55f;
        box(&cm->interior, 0, b->yBot + 0.28f, (b->zWsBase + b->zRearEnd) * 0.5f, hw - 0.1f, 0.01f, (b->zWsBase - b->zRearEnd) * 0.5f, 0, floor_, 0);
        box(&cm->interior, 0, yb - 0.10f, zdash, hw - 0.12f, 0.12f, 0.12f, 0, dash, 0);
        box(&cm->interior, 0.0f, yb - 0.17f, zdash - 0.24f, 0.10f, 0.12f, 0.30f, 0, RGBA(30, 30, 34, 255), 0);    /* konsola środkowa */
        box(&cm->interior, 0.36f, yb + 0.0f, zdash - 0.04f, 0.16f, 0.06f, 0.05f, 0, RGBA(14, 14, 17, 255), 0);       /* zegary */
        for (int sgn = -1; sgn <= 1; sgn += 2) {
            box(&cm->interior, sgn * 0.38f, b->yBot + 0.42f, zs1, 0.22f, 0.07f, 0.24f, 0, seat, 0);
            box(&cm->interior, sgn * 0.38f, yb + 0.02f, zs1 - 0.22f, 0.22f, 0.26f, 0.05f, 0, seat, 0);
            box(&cm->interior, sgn * 0.38f, yb + 0.31f, zs1 - 0.24f, 0.13f, 0.07f, 0.04f, 0, seatHi, 0);          /* zagłówek */
            box(&cm->interior, sgn * (hw - 0.07f), yb - 0.06f, (zdash + zs2) * 0.5f, 0.015f, 0.12f, (zdash - zs2) * 0.5f, 0, RGBA(46, 46, 52, 255), 0);   /* boczki drzwi */
        }
        box(&cm->interior, 0, b->yBot + 0.42f, zs2, hw - 0.15f, 0.07f, 0.20f, 0, seat, 0);
        box(&cm->interior, 0, yb + 0.00f, zs2 - 0.2f, hw - 0.15f, 0.24f, 0.05f, 0, seat, 0);
        for (int k = -1; k <= 1; k++) box(&cm->interior, k * 0.42f, yb + 0.27f, zs2 - 0.2f, 0.11f, 0.06f, 0.04f, 0, seatHi, 0);
        /* kierownica: obręcz z 8 odcinków + kolumna (lewa strona to +x) */
        {
            float kx = 0.38f, ky = yb - 0.08f, kz = zdash - 0.22f;
            for (int i = 0; i < 8; i++) {
                float a = TAU_F * i / 8 + 0.2f;
                box(&cm->interior, kx + cosf(a) * 0.14f, ky + sinf(a) * 0.06f, kz + sinf(a) * 0.045f, 0.035f, 0.016f, 0.016f, a, RGBA(15, 15, 18, 255), 0);
            }
            box(&cm->interior, kx, ky - 0.01f, kz - 0.02f, 0.03f, 0.03f, 0.03f, 0, RGBA(20, 20, 24, 255), 0);
            box(&cm->interior, kx, ky - 0.07f, kz + 0.12f, 0.035f, 0.035f, 0.14f, 0, RGBA(20, 20, 24, 255), 0);
        }
        box(&cm->interior, 0.0f, b->yBot + 0.40f, zs1 - 0.10f, 0.025f, 0.12f, 0.025f, 0, RGBA(20, 20, 24, 255), 0);       /* drążek zmiany biegów */
    }
    /* koła */
    build_wheel(&cm->wheel[0], d, cs);
    build_wheel(&cm->wheel[1], d, cs);
    for (int i = 0; i < cm->body.n; i++) { cm->body.base[i] = v3(cm->body.v[i].x, cm->body.v[i].y, cm->body.v[i].z); }
}

void model_apply_damage_visual(float bodyHealth, int seed) {
    CarModel *cm = &g_model;
    const BodyParams *b = &g_cars[cm->carIdx].body;
    uint32_t s = (uint32_t)seed * 2654435761u + 17u;
    int n = (int)((100.f - bodyHealth) / 9.f);
    for (int i = 0; i < n; i++) {
        float side = rng_f(&s);
        float x, z, dx = 0, dz = 0, y = rng_range(&s, b->yBot + 0.3f, b->yBelt);
        if (side < 0.35f) { x = rng_range(&s, -b->hw, b->hw); z = b->zf; dz = -1; }
        else if (side < 0.55f) { x = rng_range(&s, -b->hw, b->hw); z = b->zr; dz = 1; }
        else { float sg = rng_f(&s) < 0.5f ? -1.f : 1.f; x = sg * b->hw; z = rng_range(&s, b->zr + 0.4f, b->zf - 0.4f); dx = -sg; }
        mesh_dent(&cm->body, x, y, z, dx, dz, 0.55f, 0.06f + 0.05f * rng_f(&s));
    }
}

/* ---------------------------------------------------------------- świat */
static void window_strip(Mesh *m, float cx, float cz, float hx, float hz, float a, float y0, float y1, int n, uint32_t col) {
    /* rząd okien na ścianie +z (lokalnie) i -z */
    float s = sinf(a), c = cosf(a);
    for (int side = 0; side < 2; side++) {
        float sz = side ? -hz : hz;
        float step = (2 * hx - 3.f) / n;
        for (int i = 0; i < n; i++) {
            float lx = -hx + 1.5f + step * (i + 0.5f);
            float wx = lx * c + (sz * (side ? 1 : 1)) * s, wz = -lx * s + sz * c;
            float off = side ? -0.06f : 0.06f;
            float ox = cx + wx + s * off, oz = cz + wz + c * off;
            box(m, ox, (y0 + y1) * 0.5f, oz, step * 0.34f, (y1 - y0) * 0.5f, 0.03f, a, col, 1);
        }
    }
}

static void build_building(Mesh *m, const Obb *o) {
    uint32_t wall = o->col;
    box(m, o->x, o->h * 0.5f, o->z, o->hx, o->h * 0.5f, o->hz, o->a, wall, 0);
    box(m, o->x, o->h + 0.15f, o->z, o->hx + 0.25f, 0.15f, o->hz + 0.25f, o->a, col_scale(wall, 0.65f), 0);
    uint32_t glass = RGBA(40, 62, 84, 255);
    int n = (int)(o->hx / 3.0f); if (n < 2) n = 2;
    window_strip(m, o->x, o->z, o->hx, o->hz, o->a, o->h * 0.62f, o->h * 0.86f, n, glass);
    /* wrota rolowane */
    float s = sinf(o->a), c = cosf(o->a);
    for (int i = -1; i <= 1; i += 2) {
        float lx = i * o->hx * 0.45f, lz = o->hz + 0.07f;
        box(m, o->x + lx * c + lz * s, 2.2f, o->z - lx * s + lz * c, 2.4f, 2.2f, 0.05f, o->a, RGBA(70, 80, 90, 255), 0);
        for (int k = 0; k < 3; k++)
            box(m, o->x + lx * c + (lz + 0.03f) * s, 1.0f + k * 1.1f, o->z - lx * s + (lz + 0.03f) * c, 2.3f, 0.03f, 0.03f, o->a, RGBA(50, 56, 64, 255), 0);
    }
    /* wentylatory na dachu */
    for (int i = 0; i < 3; i++) {
        float lx = (i - 1) * o->hx * 0.5f;
        box(m, o->x + lx * c, o->h + 0.9f, o->z - lx * s, 0.9f, 0.6f, 0.9f, o->a, RGBA(130, 134, 140, 255), 0);
    }
}

static void build_container(Mesh *m, const Obb *o) {
    int stack2 = o->h > 4.f;
    for (int lvl = 0; lvl < (stack2 ? 2 : 1); lvl++) {
        float y0 = lvl * 2.6f;
        uint32_t col = lvl ? col_scale(o->col, 0.85f) : o->col;
        box(m, o->x, y0 + 1.3f, o->z, o->hx, 1.3f, o->hz, o->a, col, 0);
        float s = sinf(o->a), c = cosf(o->a);
        /* żebrowanie boków */
        for (int i = -5; i <= 5; i++) for (int sg = -1; sg <= 1; sg += 2) {
            float lx = sg * (o->hx + 0.03f), lz = i * o->hz * 0.17f;
            box(m, o->x + lx * c + lz * s, y0 + 1.3f, o->z - lx * s + lz * c, 0.04f, 1.15f, 0.09f, o->a, col_scale(col, 0.72f), 0);
        }
        /* drzwi na końcu */
        box(m, o->x + (o->hz + 0.04f) * s, y0 + 1.3f, o->z + (o->hz + 0.04f) * c, o->hx * 0.95f, 1.2f, 0.04f, o->a, col_scale(col, 0.8f), 0);
        box(m, o->x + (o->hz + 0.09f) * s, y0 + 1.3f, o->z + (o->hz + 0.09f) * c, 0.05f, 1.1f, 0.03f, o->a, RGBA(60, 60, 64, 255), 0);
    }
}

static void build_obb(Mesh *m, const Obb *o) {
    switch (o->kind) {
    case OB_BUILDING: build_building(m, o); break;
    case OB_CONTAINER: build_container(m, o); break;
    case OB_BARRIER: {
        box(m, o->x, 0.25f, o->z, o->hx, 0.25f, o->hz * 1.45f, o->a, o->col, 0);
        box(m, o->x, 0.65f, o->z, o->hx, 0.25f, o->hz * 0.9f, o->a, col_scale(o->col, 1.05f), 0);
        box(m, o->x, 0.88f, o->z, o->hx * 0.98f, 0.02f, o->hz * 0.6f, o->a, RGBA(230, 120, 30, 255), 0);
    } break;
    case OB_WALL: {
        box(m, o->x, o->h * 0.5f - 0.2f, o->z, o->hx, o->h * 0.5f - 0.2f, o->hz, o->a, o->col, 0);
        box(m, o->x, o->h - 0.1f, o->z, o->hx, 0.1f, o->hz + 0.12f, o->a, col_scale(o->col, 1.1f), 0);
    } break;
    case OB_CRATE: {
        box(m, o->x, o->h * 0.5f, o->z, o->hx, o->h * 0.5f, o->hz, o->a, o->col, 0);
        box(m, o->x, o->h * 0.5f, o->z, o->hx + 0.02f, 0.06f, o->hz + 0.02f, o->a, col_scale(o->col, 0.6f), 0);
        box(m, o->x, o->h * 0.5f, o->z, o->hx + 0.02f, o->h * 0.5f, 0.07f, o->a, col_scale(o->col, 0.65f), 0);
    } break;
    case OB_STACK: {
        float hh = o->h;
        box(m, o->x, 0.1f, o->z, o->hx, 0.1f, o->hz, o->a, RGBA(140, 100, 60, 255), 0);
        box(m, o->x, 0.2f + (hh - 0.2f) * 0.5f, o->z, o->hx * 0.95f, (hh - 0.2f) * 0.5f, o->hz * 0.95f, o->a, o->col, 0);
        box(m, o->x, hh * 0.6f, o->z, o->hx * 0.97f, 0.03f, o->hz * 0.97f, o->a, RGBA(220, 220, 225, 255), 0);
    } break;
    case OB_BOOTH: {
        box(m, o->x, o->h * 0.5f, o->z, o->hx, o->h * 0.5f, o->hz, o->a, o->col, 0);
        box(m, o->x, o->h + 0.1f, o->z, o->hx + 0.3f, 0.1f, o->hz + 0.3f, o->a, RGBA(70, 70, 76, 255), 0);
        box(m, o->x, o->h * 0.65f, o->z, o->hx + 0.03f, 0.55f, o->hz + 0.03f, o->a, RGBA(60, 90, 120, 255), 1);
    } break;
    default: box(m, o->x, o->h * 0.5f, o->z, o->hx, o->h * 0.5f, o->hz, o->a, o->col, 0);
    }
}

static void build_circ(Mesh *m, const Circ *k) {
    switch (k->kind) {
    case OB_TANK: {
        cyl_y(m, k->x, k->z, 0, k->h, k->r, k->r, 14, k->col, 0);
        cyl_y(m, k->x, k->z, k->h, k->h + 1.6f, k->r, k->r * 0.15f, 14, col_scale(k->col, 0.8f), 1);
        cyl_y(m, k->x, k->z, 1.2f, 1.5f, k->r + 0.05f, k->r + 0.05f, 14, RGBA(200, 60, 40, 255), 0);
        box(m, k->x + k->r + 0.2f, k->h * 0.5f, k->z, 0.12f, k->h * 0.5f, 0.12f, 0, RGBA(90, 94, 100, 255), 0);
    } break;
    case OB_SMOKESTACK: {
        int bands = 7; float bh = k->h / bands;
        for (int i = 0; i < bands; i++) {
            float r0 = lerpf(k->r, k->r * 0.6f, (float)i / bands), r1 = lerpf(k->r, k->r * 0.6f, (float)(i + 1) / bands);
            cyl_y(m, k->x, k->z, i * bh, (i + 1) * bh, r0, r1, 10, (i & 1) ? RGBA(235, 235, 235, 255) : RGBA(200, 50, 40, 255), 0);
        }
    } break;
    case OB_TIRES: {
        int st = 1 + (int)(fabsf(k->x * 7.3f + k->z * 3.1f)) % 3;
        for (int i = 0; i < st; i++) {
            cyl_y(m, k->x, k->z, i * 0.42f, i * 0.42f + 0.38f, k->r, k->r, 10, (i & 1) ? RGBA(36, 36, 38, 255) : RGBA(24, 24, 26, 255), 0);
            cyl_y(m, k->x, k->z, i * 0.42f + 0.381f, i * 0.42f + 0.385f, k->r * 0.42f, k->r * 0.42f, 8, RGBA(70, 70, 74, 255), 1);
        }
        if (k->h > 1.2f) { cyl_y(m, k->x, k->z, 0, 0.01f, 0.0f, 0.0f, 3, k->col, 0); }
        if (k->r > 0.99f && st == 1) { /* biała linia na oponie */ cyl_y(m, k->x, k->z, 0.2f, 0.24f, k->r + 0.01f, k->r + 0.01f, 10, RGBA(230, 230, 230, 255), 0); }
    } break;
    case OB_BARREL: {
        cyl_y(m, k->x, k->z, 0, 0.95f, k->r, k->r, 8, k->col, 1);
        cyl_y(m, k->x, k->z, 0.3f, 0.36f, k->r + 0.015f, k->r + 0.015f, 8, col_scale(k->col, 0.6f), 0);
        cyl_y(m, k->x, k->z, 0.62f, 0.68f, k->r + 0.015f, k->r + 0.015f, 8, col_scale(k->col, 0.6f), 0);
    } break;
    case OB_LAMP: {
        cyl_y(m, k->x, k->z, 0, 9.0f, 0.22f, 0.12f, 8, RGBA(86, 90, 96, 255), 0);
        box(m, k->x, 9.05f, k->z + 0.9f, 0.1f, 0.08f, 1.0f, 0, RGBA(86, 90, 96, 255), 0);
        box(m, k->x, 8.92f, k->z + 1.8f, 0.28f, 0.07f, 0.55f, 0, RGBA(240, 230, 190, 255), 1);
        box(m, k->x, 9.0f, k->z + 1.8f, 0.34f, 0.05f, 0.6f, 0, RGBA(50, 52, 56, 255), 0);
    } break;
    default: cyl_y(m, k->x, k->z, 0, k->h, k->r, k->r, 8, k->col, 1);
    }
}

#define WCELL 40.f
static void chunk_close(Mesh *m, int start) {
    if (m->n <= start || g_nWchunk >= MAX_WCHUNK) return;
    float mn[3] = { 1e9f, 1e9f, 1e9f }, mx[3] = { -1e9f, -1e9f, -1e9f };
    for (int i = start; i < m->n; i++) {
        float p[3] = { m->v[i].x, m->v[i].y, m->v[i].z };
        for (int k = 0; k < 3; k++) { if (p[k] < mn[k]) mn[k] = p[k]; if (p[k] > mx[k]) mx[k] = p[k]; }
    }
    WChunk *c = &g_wchunk[g_nWchunk++];
    c->start = start; c->count = m->n - start;
    c->cx = (mn[0] + mx[0]) * 0.5f; c->cy = (mn[1] + mx[1]) * 0.5f; c->cz = (mn[2] + mx[2]) * 0.5f;
    float dx = mx[0] - c->cx, dy = mx[1] - c->cy, dz = mx[2] - c->cz;
    c->r = sqrtf(dx * dx + dy * dy + dz * dz);
    float me = 0;
    for (int i = start; i + 2 < m->n; i += 3) {
        for (int k = 0; k < 3; k++) {
            const VC *a = &m->v[i + k], *b = &m->v[i + (k + 1) % 3];
            float ex = a->x - b->x, ey = a->y - b->y, ez = a->z - b->z;
            float l = ex * ex + ey * ey + ez * ez; if (l > me) me = l;
        }
    }
    c->maxEdge = sqrtf(me);
}

void model_build_world(const World *w) {
    Mesh *m = &g_worldMesh; mesh_clear(m);
    g_nWchunk = 0;
    int nx = (int)ceilf((w->maxX - w->minX) / WCELL) + 1, nz = (int)ceilf((w->maxZ - w->minZ) / WCELL) + 1;
    nx = nx < 1 ? 1 : (nx > 14 ? 14 : nx);
    nz = nz < 1 ? 1 : (nz > 14 ? 14 : nz);
    /* obiekty trafiają do komórek siatki - każda komórka to osobny, ciągły fragment siatki */
    for (int cz = 0; cz < nz; cz++) for (int cx = 0; cx < nx; cx++) {
        int start = m->n;
#define IN_CELL(px, pz) ((int)clampf(floorf(((px) - w->minX) / WCELL), 0, (float)(nx - 1)) == cx && (int)clampf(floorf(((pz) - w->minZ) / WCELL), 0, (float)(nz - 1)) == cz)
        for (int i = 0; i < w->nObb; i++) if (IN_CELL(w->obb[i].x, w->obb[i].z)) build_obb(m, &w->obb[i]);
        for (int i = 0; i < w->nCirc; i++) if (IN_CELL(w->circ[i].x, w->circ[i].z)) build_circ(m, &w->circ[i]);
        /* słupki ogrodzenia */
        for (float x = w->minX; x <= w->maxX; x += 12.f) {
            if (IN_CELL(x, w->minZ - 1.2f)) box(m, x, 3.3f, w->minZ - 1.2f, 0.07f, 0.7f, 0.07f, 0, RGBA(90, 94, 100, 255), 0);
            if (IN_CELL(x, w->maxZ + 1.2f)) box(m, x, 3.3f, w->maxZ + 1.2f, 0.07f, 0.7f, 0.07f, 0, RGBA(90, 94, 100, 255), 0);
        }
#undef IN_CELL
        chunk_close(m, start);
    }
    /* ---- podłoże (rysowane bez głębi) ---- */
    Mesh *g = &g_groundMesh; mesh_clear(g);
    V3 up = v3(0, 5, 0);
    float X0 = -400, X1 = 400, Z0 = -330, Z1 = 330;
    add_quad(g, v3(X0, -0.02f, Z0), v3(X1, -0.02f, Z0), v3(X1, -0.02f, Z1), v3(X0, -0.02f, Z1), RGBA(78, 96, 62, 255), 1, up);   /* trawa za ogrodzeniem */
    add_quad(g, v3(w->minX - 2, 0, w->minZ - 2), v3(w->maxX + 2, 0, w->minZ - 2), v3(w->maxX + 2, 0, w->maxZ + 2), v3(w->minX - 2, 0, w->maxZ + 2), RGBA(88, 90, 96, 255), 1, up);
    /* plamy asfaltu o innym odcieniu – kafelkowanie dla poczucia prędkości */
    for (int ix = 0; ix < 14; ix++) for (int iz = 0; iz < 11; iz++) {
        if (((ix + iz) & 1) == 0) continue;
        float x0 = w->minX + ix * 24.3f, z0 = w->minZ + iz * 23.8f;
        float x1 = fminf(x0 + 24.3f, w->maxX), z1 = fminf(z0 + 23.8f, w->maxZ);
        if (x0 >= x1 || z0 >= z1) continue;
        add_quad(g, v3(x0, 0.002f, z0), v3(x1, 0.002f, z0), v3(x1, 0.002f, z1), v3(x0, 0.002f, z1), RGBA(82, 84, 90, 255), 1, up);
    }
    for (int i = 0; i < w->nSurf; i++) {
        const SurfRect *s = &w->surf[i];
        uint32_t col = s->type == SURF_GRAVEL ? RGBA(150, 138, 112, 255) : (s->type == SURF_WET ? RGBA(54, 62, 78, 255) : RGBA(86, 112, 64, 255));
        add_quad(g, v3(s->x0, 0.004f, s->z0), v3(s->x1, 0.004f, s->z0), v3(s->x1, 0.004f, s->z1), v3(s->x0, 0.004f, s->z1), col, 1, up);
        if (s->type == SURF_WET) {           /* odbicie nieba */
            float cx = (s->x0 + s->x1) * 0.5f, cz = (s->z0 + s->z1) * 0.5f, hx = (s->x1 - s->x0) * 0.35f, hz = (s->z1 - s->z0) * 0.35f;
            add_quad(g, v3(cx - hx, 0.006f, cz - hz), v3(cx + hx, 0.006f, cz - hz), v3(cx + hx, 0.006f, cz + hz), v3(cx - hx, 0.006f, cz + hz), RGBA(86, 100, 124, 255), 1, up);
        }
    }
    for (int i = 0; i < w->nDecal; i++) {
        const Decal *d = &w->decal[i]; float s = sinf(d->a), c = cosf(d->a);
        V3 p[4]; float sx[4] = { -1, 1, 1, -1 }, sz[4] = { -1, -1, 1, 1 };
        for (int k = 0; k < 4; k++) { float lx = sx[k] * d->hx, lz = sz[k] * d->hz; p[k] = v3(d->x + lx * c + lz * s, 0.010f, d->z - lx * s + lz * c); }
        add_quad(g, p[0], p[1], p[2], p[3], d->col, 1, up);
    }
    for (int i = 0; i < w->nRing; i++) {
        const Ring *r = &w->ring[i];
        int seg = 56;
        for (int k = 0; k < seg; k++) {
            if (i == 0 && (k % 8) >= 6) continue;           /* przerywany okrąg */
            float a0 = TAU_F * k / seg, a1 = TAU_F * (k + 1) / seg;
            add_quad(g, v3(r->x + cosf(a0) * r->r0, 0.012f, r->z + sinf(a0) * r->r0), v3(r->x + cosf(a0) * r->r1, 0.012f, r->z + sinf(a0) * r->r1),
                     v3(r->x + cosf(a1) * r->r1, 0.012f, r->z + sinf(a1) * r->r1), v3(r->x + cosf(a1) * r->r0, 0.012f, r->z + sinf(a1) * r->r0), r->col, 1, up);
        }
    }
    /* ---- panorama horyzontu: wzgórza i sylwety fabryk (rysowana bez głębi, bez translacji kamery) ---- */
    Mesh *s = &g_skyMesh; mesh_clear(s);
    uint32_t seed = 777;
    float R = 380.f;
    for (int layer = 0; layer < 2; layer++) {
        int n = 36;
        uint32_t col = layer ? RGBA(70, 84, 104, 255) : RGBA(92, 106, 128, 255);
        float rad = layer ? R * 0.92f : R;
        for (int i = 0; i < n; i++) {
            float a0 = TAU_F * i / n, a1 = TAU_F * (i + 1) / n;
            float h0 = 14.f + rng_f(&seed) * 38.f * (layer ? 0.6f : 1.f), h1 = 14.f + rng_f(&seed) * 38.f * (layer ? 0.6f : 1.f);
            V3 b0 = v3(cosf(a0) * rad, -8, sinf(a0) * rad), b1 = v3(cosf(a1) * rad, -8, sinf(a1) * rad);
            V3 t0 = v3(cosf(a0) * rad, h0, sinf(a0) * rad), t1 = v3(cosf(a1) * rad, h1, sinf(a1) * rad);
            add_quad(s, b0, b1, t1, t0, col, 1, v3(0, 0, 0));
        }
    }
    for (int i = 0; i < 22; i++) {           /* sylwety kominów i budynków */
        float a = TAU_F * i / 22 + rng_f(&seed) * 0.2f, r = R * 0.88f;
        float hh = 20 + rng_f(&seed) * 30, ww = 5 + rng_f(&seed) * 9;
        float cx = cosf(a) * r, cz = sinf(a) * r;
        float sx = -sinf(a), sz = cosf(a);
        V3 b0 = v3(cx - sx * ww, -8, cz - sz * ww), b1 = v3(cx + sx * ww, -8, cz + sz * ww);
        add_quad(s, b0, b1, v3(b1.x, hh, b1.z), v3(b0.x, hh, b0.z), RGBA(58, 66, 84, 255), 1, v3(0, 0, 0));
        if (i % 4 == 0) add_quad(s, v3(cx - sx * 1.2f, hh, cz - sz * 1.2f), v3(cx + sx * 1.2f, hh, cz + sz * 1.2f), v3(cx + sx * 1.2f, hh + 22, cz + sz * 1.2f), v3(cx - sx * 1.2f, hh + 22, cz - sz * 1.2f), RGBA(58, 66, 84, 255), 1, v3(0, 0, 0));
    }
    /* ---- stożek drogowy ---- */
    Mesh *c = &g_coneMesh; mesh_clear(c);
    box(c, 0, 0.02f, 0, 0.24f, 0.02f, 0.24f, 0, RGBA(40, 40, 44, 255), 0);
    cyl_y(c, 0, 0, 0.04f, 0.62f, 0.19f, 0.04f, 8, RGBA(255, 110, 20, 255), 1);
    cyl_y(c, 0, 0, 0.30f, 0.40f, 0.135f, 0.115f, 8, RGBA(240, 240, 240, 255), 0);
}
