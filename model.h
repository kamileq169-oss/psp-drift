#ifndef MODEL_H
#define MODEL_H
#include "cars.h"
#include "world.h"

/* wierzchołek: kolor + pozycja (GU_COLOR_8888 | GU_VERTEX_32BITF) */
typedef struct { uint32_t c; float x, y, z; } VC;

typedef struct {
    VC *v; int n, cap;
    V3 *base;            /* tylko meshe deformowalne */
    uint32_t *tcol;      /* kolor trójkąta przed cieniowaniem */
    uint8_t *tflag;      /* 1 = bez cieniowania (światła), 2 = połysk lakieru */
} Mesh;

typedef struct {
    Mesh body, glass, interior, wheel[2], lights, tailglow;   /* wheel[0] lewe, [1] prawe */
    int carIdx; CarState cs;
    float cgZ, wheelR, wheelW, trackHalf, zAxF, zAxR;
    float rideDrop;
} CarModel;

/* fragment statycznego świata: do odrzucania niewidocznych części i wyboru bezpiecznej ścieżki rysowania */
typedef struct { int start, count; float cx, cy, cz, r, maxEdge; } WChunk;
#define MAX_WCHUNK 200
extern WChunk g_wchunk[MAX_WCHUNK];
extern int g_nWchunk;

extern CarModel g_model;
extern Mesh g_worldMesh, g_groundMesh, g_skyMesh, g_coneMesh, g_lampGlowPos;

void mesh_init(Mesh *m, int cap, int deformable);
void mesh_clear(Mesh *m);
void mesh_reshade(Mesh *m);
void mesh_dent(Mesh *m, float lx, float ly, float lz, float dirx, float dirz, float radius, float depth);

void model_init(void);                                   /* alokuje bufory */
void model_build_car(int carIdx, const CarState *cs);    /* odbudowuje g_model */
void model_apply_damage_visual(float bodyHealth, int seed);
void model_build_world(const World *w);

#endif
