#include "world.h"

static void add_obb(World *w, float x, float z, float hx, float hz, float a, float h, int kind, uint32_t col) {
    if (w->nObb >= MAX_OBB) return;
    Obb *o = &w->obb[w->nObb++];
    o->rad = sqrtf(hx * hx + hz * hz); o->sn = sinf(a); o->cs = cosf(a);
    o->x = x; o->z = z; o->hx = hx; o->hz = hz; o->a = a; o->h = h; o->kind = kind; o->col = col;
}
static void add_circ(World *w, float x, float z, float r, float h, int kind, uint32_t col) {
    if (w->nCirc >= MAX_CIRC) return;
    Circ *c = &w->circ[w->nCirc++];
    c->x = x; c->z = z; c->r = r; c->h = h; c->kind = kind; c->col = col;
}
static void add_surf(World *w, float x0, float z0, float x1, float z1, int type) {
    if (w->nSurf >= MAX_SURF) return;
    SurfRect *s = &w->surf[w->nSurf++];
    s->x0 = x0; s->z0 = z0; s->x1 = x1; s->z1 = z1; s->type = type;
}
static void add_decal(World *w, float x, float z, float hx, float hz, float a, uint32_t col) {
    if (w->nDecal >= MAX_DECAL) return;
    Decal *d = &w->decal[w->nDecal++];
    d->x = x; d->z = z; d->hx = hx; d->hz = hz; d->a = a; d->col = col;
}
static void add_cone(World *w, float x, float z) {
    if (w->nCone >= MAX_CONES) return;
    Cone *c = &w->cone[w->nCone++];
    memset(c, 0, sizeof *c);
    c->x = c->hx = x; c->z = c->hz = z;
}
static void add_lamp(World *w, float x, float z) {
    add_circ(w, x, z, 0.28f, 9.0f, OB_LAMP, RGBA(70, 72, 78, 255));
    if (w->nLamps < 24) { w->lampX[w->nLamps] = x; w->lampZ[w->nLamps] = z; w->nLamps++; }
}
/* rząd kontenerów */
static void container_row(World *w, float x, float z, float dx, float dz, int n, float ang, uint32_t *seed, int stack) {
    static const uint32_t pal[6] = { RGBA(176, 52, 40, 255), RGBA(42, 92, 150, 255), RGBA(70, 120, 70, 255),
                                     RGBA(200, 150, 40, 255), RGBA(120, 120, 124, 255), RGBA(150, 80, 40, 255) };
    for (int i = 0; i < n; i++) {
        uint32_t c = pal[rng_next(seed) % 6];
        float px = x + dx * i, pz = z + dz * i;
        add_obb(w, px, pz, 1.25f, 6.05f, ang, stack > 1 && (rng_next(seed) & 1) ? 5.2f : 2.6f, OB_CONTAINER, c);
    }
}

void world_build(World *w) {
    memset(w, 0, sizeof *w);
    uint32_t seed = 12345u;
    w->minX = -170; w->maxX = 170; w->minZ = -130; w->maxZ = 130;
    w->spawnX = 10; w->spawnZ = -20; w->spawnH = 0;

    /* ---------------- nawierzchnie ---------------- */
    add_surf(w, -165, -125, -105, -25, SURF_GRAVEL);   /* żwirowisko zach. */
    add_surf(w, 25, -105, 75, -70, SURF_WET);          /* kałuża pd. */
    add_surf(w, -60, 70, -20, 95, SURF_WET);           /* mokry plac */
    add_surf(w, 100, 60, 165, 125, SURF_GRAVEL);       /* żwir pn-wsch. */
    add_surf(w, -170, 100, -120, 130, SURF_GRASS);     /* trawnik */
    add_surf(w, 130, -130, 170, -95, SURF_GRASS);

    /* ---------------- ogrodzenie (ściany niewidoczne dla kolizji obsługuje granica) -------------- */
    for (float x = w->minX; x <= w->maxX; x += 12.f) {
        add_obb(w, x, w->minZ - 0.6f, 6.1f, 0.5f, 0, 2.6f, OB_WALL, RGBA(130, 130, 135, 255));
        add_obb(w, x, w->maxZ + 0.6f, 6.1f, 0.5f, 0, 2.6f, OB_WALL, RGBA(130, 130, 135, 255));
    }
    for (float z = w->minZ; z <= w->maxZ; z += 12.f) {
        add_obb(w, w->minX - 0.6f, z, 0.5f, 6.1f, 0, 2.6f, OB_WALL, RGBA(130, 130, 135, 255));
        add_obb(w, w->maxX + 0.6f, z, 0.5f, 6.1f, 0, 2.6f, OB_WALL, RGBA(130, 130, 135, 255));
    }

    /* ---------------- hale (północ) ---------------- */
    add_obb(w, -110, 112, 30, 14, 0, 12, OB_BUILDING, RGBA(150, 154, 160, 255));
    add_obb(w, -40, 114, 24, 12, 0, 10, OB_BUILDING, RGBA(176, 120, 90, 255));
    add_obb(w, 30, 112, 30, 15, 0, 13, OB_BUILDING, RGBA(110, 130, 150, 255));
    add_obb(w, 110, 114, 26, 13, 0, 11, OB_BUILDING, RGBA(160, 160, 150, 255));
    /* biurowiec + budka wartownika przy bramie */
    add_obb(w, -140, -112, 14, 9, 0, 8, OB_BUILDING, RGBA(190, 180, 160, 255));
    add_obb(w, 140, -60, 6, 4, 0, 3.2f, OB_BOOTH, RGBA(200, 200, 205, 255));

    /* ---------------- silosy i komin ---------------- */
    add_circ(w, 148, 20, 7.5f, 16, OB_TANK, RGBA(170, 175, 180, 255));
    add_circ(w, 148, 38, 7.5f, 16, OB_TANK, RGBA(170, 175, 180, 255));
    add_circ(w, 148, 56, 7.5f, 18, OB_TANK, RGBA(150, 160, 170, 255));
    add_circ(w, -150, 60, 3.2f, 42, OB_SMOKESTACK, RGBA(150, 90, 70, 255));

    /* ---------------- labirynt kontenerów (wschód) ---------------- */
    container_row(w, 95, -95, 0, 13.5f, 5, 0, &seed, 2);
    container_row(w, 100, -10, 0, 13.5f, 4, 0, &seed, 2);
    container_row(w, 115, -85, 0, 13.5f, 6, 0, &seed, 1);
    container_row(w, 118, 10, 0, 13.5f, 3, 0, &seed, 2);
    container_row(w, 60, 85, 13.5f, 0, 3, 1.5708f, &seed, 1);
    /* kontenery w tle koło hal */
    container_row(w, -150, 90, 0, 13.5f, 1, 0, &seed, 1);

    /* ---------------- bariery betonowe: szykana ---------------- */
    for (int i = 0; i < 8; i++) add_obb(w, -70 + i * 3.1f, -60, 1.5f, 0.35f, 0.0f, 0.9f, OB_BARRIER, RGBA(176, 176, 170, 255));
    for (int i = 0; i < 8; i++) add_obb(w, -58 + i * 3.1f, -76, 1.5f, 0.35f, 0.0f, 0.9f, OB_BARRIER, RGBA(176, 176, 170, 255));
    for (int i = 0; i < 6; i++) add_obb(w, -35, -100 + i * 3.1f, 0.35f, 1.5f, 0, 0.9f, OB_BARRIER, RGBA(176, 176, 170, 255));
    /* okrąg driftowy – wokół ścianka z opon */
    for (int i = 0; i < 16; i++) {
        float a = i * (TAU_F / 16) + 0.2f;
        if (i % 4 == 1) continue; /* przerwy na wjazd */
        add_circ(w, -10 + cosf(a) * 46.f, 15 + sinf(a) * 46.f, 1.0f, 1.3f, OB_TIRES, RGBA(28, 28, 30, 255));
    }

    /* ---------------- żwirowisko: opony, beczki, skrzynie ---------------- */
    for (int i = 0; i < 10; i++)
        add_circ(w, -150 + rng_range(&seed, 0, 40), -110 + rng_range(&seed, 0, 80), 1.0f, 1.2f, OB_TIRES, RGBA(30, 30, 32, 255));
    for (int i = 0; i < 10; i++)
        add_circ(w, -160 + rng_range(&seed, 0, 55), -100 + rng_range(&seed, 0, 70), 0.55f, 1.0f, OB_BARREL, RGBA(170 + (i % 3) * 20, 60, 40, 255));
    for (int i = 0; i < 5; i++)
        add_obb(w, -130 + rng_range(&seed, 0, 20), -60 + rng_range(&seed, 0, 30), 1.1f, 1.1f, rng_range(&seed, 0, 3.0f), 2.0f, OB_CRATE, RGBA(150, 110, 60, 255));

    /* ---------------- palety / stosy na placu ---------------- */
    for (int i = 0; i < 6; i++)
        add_obb(w, 50 + (i % 3) * 3.0f, 50 + (i / 3) * 3.0f, 1.2f, 1.2f, 0.3f * i, 1.6f + (i % 2), OB_STACK, RGBA(160, 130, 90, 255));

    /* ---------------- latarnie ---------------- */
    for (int i = 0; i < 4; i++) {
        add_lamp(w, -120 + i * 80, 88);
        add_lamp(w, -120 + i * 80, -112);
    }
    add_lamp(w, -10, 15 + 34); add_lamp(w, -10, 15 - 34);
    add_lamp(w, 45, -10); add_lamp(w, 45, 25);
    add_lamp(w, 60, -50);

    /* ---------------- strefy driftu ---------------- */
    w->zones[0] = (Zone){ -10, 15, 24 };
    w->zones[1] = (Zone){ 45, -45, 11 };
    w->nZones = 2;

    /* ---------------- malowanie na asfalcie ---------------- */
    /* pole parkingowe (południe) */
    for (int i = 0; i < 14; i++) add_decal(w, -100 + i * 4.5f, -115, 0.08f, 3.2f, 0, RGBA(230, 230, 230, 255));
    add_decal(w, -72, -112, 31.5f, 0.08f, 0, RGBA(230, 230, 230, 255));
    /* strzałki / pasy */
    for (int i = 0; i < 9; i++) add_decal(w, 0 + i * 9.0f, -15, 2.0f, 0.12f, 0, RGBA(235, 205, 60, 255));
    for (int i = 0; i < 9; i++) add_decal(w, -90 + i * 9.0f, 30, 2.0f, 0.12f, 0, RGBA(235, 235, 235, 255));
    /* ósemka */
    w->ring[0] = (Ring){ -10, 15, 23.2f, 24.0f, RGBA(255, 210, 40, 255) };
    w->ring[1] = (Ring){ -10, 15, 3.0f, 3.6f, RGBA(255, 210, 40, 255) };
    w->ring[2] = (Ring){ 45, -45, 10.2f, 11.0f, RGBA(255, 120, 40, 255) };
    w->ring[3] = (Ring){ 100, 110, 14.0f, 14.6f, RGBA(220, 220, 220, 255) };
    w->nRing = 4;
    add_decal(w, -10, 15, 0.12f, 24.f, 0, RGBA(255, 210, 40, 120));
    add_decal(w, -10, 15, 24.f, 0.12f, 0, RGBA(255, 210, 40, 120));
    /* pasy startowe */
    for (int i = 0; i < 5; i++) add_decal(w, 10 + i * 2.4f, -20, 0.5f, 4.0f, 0, RGBA(230, 230, 230, 255));
    /* pasy ostrzegawcze przy kontenerach */
    for (int i = 0; i < 10; i++) add_decal(w, 88 + (i % 2) * 0.1f, -100 + i * 8.0f, 0.2f, 2.6f, 0.0f, RGBA(240, 200, 30, 255));

    /* ---------------- stożki: slalom i rozrzucone ---------------- */
    for (int i = 0; i < 18; i++) add_cone(w, 12 + i * 8.0f, 60 + ((i & 1) ? 2.4f : -2.4f) * 0.0f);
    for (int i = 0; i < 14; i++) add_cone(w, -85 + i * 5.0f, -25 + sinf(i * 0.7f) * 6.0f);
    for (int i = 0; i < 12; i++) add_cone(w, 20 + cosf(i * 0.5236f) * 14.0f, -90 + sinf(i * 0.5236f) * 14.0f);
    /* przedłużenie stożków zaczyna jako stojące */
    world_reset_cones(w);
}

void world_reset_cones(World *w) {
    for (int i = 0; i < w->nCone; i++) {
        Cone *c = &w->cone[i];
        c->x = c->hx; c->z = c->hz; c->vx = c->vz = 0; c->y = 0; c->vy = 0;
        c->rot = 0; c->rotV = 0; c->state = 0; c->tiltAxis = 0;
    }
}

int world_surface(const World *w, float x, float z) {
    for (int i = 0; i < w->nSurf; i++) {
        const SurfRect *s = &w->surf[i];
        if (x >= s->x0 && x <= s->x1 && z >= s->z0 && z <= s->z1) return s->type;
    }
    return SURF_ASPHALT;
}

int world_in_zone(const World *w, float x, float z) {
    for (int i = 0; i < w->nZones; i++) {
        float dx = x - w->zones[i].x, dz = z - w->zones[i].z;
        if (dx * dx + dz * dz < w->zones[i].r * w->zones[i].r) return i + 1;
    }
    return 0;
}

int world_collide_circle(const World *w, float cx, float cz, float r,
                         float *nx, float *nz, float *pen, float *px, float *pz, int *kind) {
    float best = 0; int hit = 0;
    for (int i = 0; i < w->nObb; i++) {
        const Obb *o = &w->obb[i];
        float dx = cx - o->x, dz = cz - o->z;
        float rad = o->rad + r;
        if (dx * dx + dz * dz > rad * rad) continue;
        float s = o->sn, c = o->cs;
        /* do układu lokalnego prostopadłościanu */
        float lx = dx * c - dz * s, lz = dx * s + dz * c;
        float qx = clampf(lx, -o->hx, o->hx), qz = clampf(lz, -o->hz, o->hz);
        float ex = lx - qx, ez = lz - qz;
        float d2 = ex * ex + ez * ez;
        float lnx, lnz, depth;
        if (d2 > 1e-8f) {
            if (d2 >= r * r) continue;
            float d = sqrtf(d2);
            lnx = ex / d; lnz = ez / d; depth = r - d;
        } else {
            /* środek koła wewnątrz – wypchnij najkrótszą drogą */
            float px_ = o->hx - absf_(lx), pz_ = o->hz - absf_(lz);
            if (px_ < pz_) { lnx = signf_(lx); lnz = 0; depth = px_ + r; }
            else           { lnx = 0; lnz = signf_(lz); depth = pz_ + r; }
        }
        if (depth > best) {
            best = depth; hit = 1;
            /* z powrotem do świata */
            *nx = lnx * c + lnz * s; *nz = -lnx * s + lnz * c;
            float cqx = qx * c + qz * s, cqz = -qx * s + qz * c;
            *px = o->x + cqx; *pz = o->z + cqz;
            *kind = o->kind;
        }
    }
    for (int i = 0; i < w->nCirc; i++) {
        const Circ *k = &w->circ[i];
        float dx = cx - k->x, dz = cz - k->z, rr = k->r + r;
        float d2 = dx * dx + dz * dz;
        if (d2 >= rr * rr) continue;
        float d = sqrtf(d2); if (d < 1e-4f) { dx = 1; dz = 0; d = 1; }
        float depth = rr - d;
        if (depth > best) {
            best = depth; hit = 1;
            *nx = dx / d; *nz = dz / d;
            *px = k->x + *nx * k->r; *pz = k->z + *nz * k->r;
            *kind = k->kind;
        }
    }
    /* granice mapy */
    if (cx - r < w->minX) { float d = w->minX - (cx - r); if (d > best) { best = d; hit = 1; *nx = 1; *nz = 0; *px = w->minX; *pz = cz; *kind = OB_WALL; } }
    if (cx + r > w->maxX) { float d = (cx + r) - w->maxX; if (d > best) { best = d; hit = 1; *nx = -1; *nz = 0; *px = w->maxX; *pz = cz; *kind = OB_WALL; } }
    if (cz - r < w->minZ) { float d = w->minZ - (cz - r); if (d > best) { best = d; hit = 1; *nx = 0; *nz = 1; *px = cx; *pz = w->minZ; *kind = OB_WALL; } }
    if (cz + r > w->maxZ) { float d = (cz + r) - w->maxZ; if (d > best) { best = d; hit = 1; *nx = 0; *nz = -1; *px = cx; *pz = w->maxZ; *kind = OB_WALL; } }
    *pen = best;
    return hit;
}

float world_nearest_gap(const World *w, float cx, float cz, int *idOut) {
    float best = 1e9f; int id = -1;
    for (int i = 0; i < w->nObb; i++) {
        const Obb *o = &w->obb[i];
        if (o->kind == OB_WALL) continue;
        float dx = cx - o->x, dz = cz - o->z;
        float rad = o->rad + 6.f;
        if (dx * dx + dz * dz > rad * rad) continue;
        float s = o->sn, c = o->cs;
        float lx = dx * c - dz * s, lz = dx * s + dz * c;
        float ex = lx - clampf(lx, -o->hx, o->hx), ez = lz - clampf(lz, -o->hz, o->hz);
        float d = sqrtf(ex * ex + ez * ez);
        if (d < best) { best = d; id = i; }
    }
    for (int i = 0; i < w->nCirc; i++) {
        const Circ *k = &w->circ[i];
        float dx = cx - k->x, dz = cz - k->z;
        float d = sqrtf(dx * dx + dz * dz) - k->r;
        if (d < best) { best = d; id = 1000 + i; }
    }
    if (idOut) *idOut = id;
    return best;
}

int world_hit_cones(World *w, float cx, float cz, float r, float vx, float vz) {
    int n = 0;
    for (int i = 0; i < w->nCone; i++) {
        Cone *c = &w->cone[i];
        float dx = c->x - cx, dz = c->z - cz;
        float rr = r + 0.22f;
        if (dx * dx + dz * dz > rr * rr) continue;
        float sp = sqrtf(vx * vx + vz * vz);
        if (sp < 1.0f) continue;
        float d = sqrtf(dx * dx + dz * dz) + 1e-4f;
        if (c->state == 0) n++;
        c->state = 1;
        c->vx = vx * 0.9f + dx / d * 2.0f;
        c->vz = vz * 0.9f + dz / d * 2.0f;
        c->vy = 2.0f + sp * 0.25f;
        c->rotV = ((i & 1) ? 1.f : -1.f) * (6.f + sp * 0.4f);
        c->tiltAxis = atan2f(c->vx, c->vz);
    }
    return n;
}

void world_update_cones(World *w, float dt) {
    for (int i = 0; i < w->nCone; i++) {
        Cone *c = &w->cone[i];
        if (c->state != 1) continue;
        c->vy -= GRAV * dt;
        c->y += c->vy * dt;
        c->x += c->vx * dt; c->z += c->vz * dt;
        c->rot += c->rotV * dt;
        if (c->y < 0) {
            c->y = 0;
            if (c->vy < -1.5f) { c->vy = -c->vy * 0.35f; c->vx *= 0.7f; c->vz *= 0.7f; c->rotV *= 0.6f; }
            else { c->vy = 0; c->vx *= (1.f - 2.5f * dt); c->vz *= (1.f - 2.5f * dt); c->rotV *= (1.f - 3.f * dt);
                   if (c->vx * c->vx + c->vz * c->vz < 0.15f) { c->state = 2; c->vx = c->vz = 0; c->rotV = 0; } }
        }
        /* nie wylatuj poza mapę */
        if (c->x < w->minX + 1) { c->x = w->minX + 1; c->vx = -c->vx * 0.4f; }
        if (c->x > w->maxX - 1) { c->x = w->maxX - 1; c->vx = -c->vx * 0.4f; }
        if (c->z < w->minZ + 1) { c->z = w->minZ + 1; c->vz = -c->vz * 0.4f; }
        if (c->z > w->maxZ - 1) { c->z = w->maxZ - 1; c->vz = -c->vz * 0.4f; }
    }
}
