#ifndef FX_H
#define FX_H
#include "common.h"

#define MAX_PART 340
#define MAX_SKID 1100

typedef struct { float x, y, z, vx, vy, vz, life, maxLife, s0, s1; uint32_t col; uint8_t additive, alive; float drag, grav; } Particle;
typedef struct { Particle p[MAX_PART]; int head; } Fx;
typedef struct { float x0, z0, x1, z1, w; float born; } SkidSeg;
typedef struct { SkidSeg s[MAX_SKID]; int head, count; float lastX[4], lastZ[4]; int lastOn[4]; float time; } SkidBuf;

void fx_clear(Fx *f);
void fx_emit(Fx *f, float x, float y, float z, float vx, float vy, float vz, float life, float s0, float s1, uint32_t col, int additive, float drag, float grav);
void fx_update(Fx *f, float dt);
void skid_clear(SkidBuf *b);
void skid_wheel(SkidBuf *b, int wheel, int on, float x, float z, float width, float dt);

#endif
