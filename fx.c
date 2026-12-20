#include "fx.h"

void fx_clear(Fx *f) { memset(f, 0, sizeof *f); }

void fx_emit(Fx *f, float x, float y, float z, float vx, float vy, float vz, float life, float s0, float s1, uint32_t col, int additive, float drag, float grav) {
    Particle *p = &f->p[f->head]; f->head = (f->head + 1) % MAX_PART;
    p->x = x; p->y = y; p->z = z; p->vx = vx; p->vy = vy; p->vz = vz;
    p->life = p->maxLife = life; p->s0 = s0; p->s1 = s1; p->col = col; p->additive = (uint8_t)additive; p->alive = 1;
    p->drag = drag; p->grav = grav;
}

void fx_update(Fx *f, float dt) {
    for (int i = 0; i < MAX_PART; i++) {
        Particle *p = &f->p[i];
        if (!p->alive) continue;
        p->life -= dt;
        if (p->life <= 0) { p->alive = 0; continue; }
        float k = expf(-p->drag * dt);
        p->vx *= k; p->vz *= k; p->vy = p->vy * k - p->grav * dt;
        p->x += p->vx * dt; p->y += p->vy * dt; p->z += p->vz * dt;
        if (p->y < 0.03f) { p->y = 0.03f; if (p->grav > 1.f) { p->vy = -p->vy * 0.35f; p->vx *= 0.6f; p->vz *= 0.6f; } else p->vy = 0; }
    }
}

void skid_clear(SkidBuf *b) { memset(b, 0, sizeof *b); }

void skid_wheel(SkidBuf *b, int wheel, int on, float x, float z, float width, float dt) {
    if (wheel == 0) b->time += dt;
    if (!on) { b->lastOn[wheel] = 0; return; }
    if (b->lastOn[wheel]) {
        float dx = x - b->lastX[wheel], dz = z - b->lastZ[wheel];
        float d2 = dx * dx + dz * dz;
        if (d2 > 0.04f) {
            if (d2 < 25.f) {
                SkidSeg *s = &b->s[b->head]; b->head = (b->head + 1) % MAX_SKID; if (b->count < MAX_SKID) b->count++;
                s->x0 = b->lastX[wheel]; s->z0 = b->lastZ[wheel]; s->x1 = x; s->z1 = z; s->w = width; s->born = b->time;
            }
            b->lastX[wheel] = x; b->lastZ[wheel] = z;
        }
    } else { b->lastX[wheel] = x; b->lastZ[wheel] = z; b->lastOn[wheel] = 1; }
}
