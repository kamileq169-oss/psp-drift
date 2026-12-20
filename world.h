#ifndef WORLD_H
#define WORLD_H
#include "common.h"

#define MAX_OBB   220
#define MAX_CIRC  120
#define MAX_SURF  24
#define MAX_CONES 72
#define MAX_DECAL 120
#define MAX_ZONES 4

enum { SURF_ASPHALT = 0, SURF_GRAVEL = 1, SURF_WET = 2, SURF_GRASS = 3 };
enum { OB_BUILDING, OB_CONTAINER, OB_BARRIER, OB_TIRES, OB_CRATE, OB_WALL, OB_TANK, OB_STACK, OB_BARREL, OB_LAMP, OB_SMOKESTACK, OB_FENCEPOST, OB_BOOTH };

typedef struct { float x, z, hx, hz, a, h; int kind; uint32_t col; float rad, sn, cs; } Obb;      /* prostopadłościan obrócony o a (rad, sn, cs - prekalkulowane) */
typedef struct { float x, z, r, h; int kind; uint32_t col; } Circ;                /* walec */
typedef struct { float x0, z0, x1, z1; int type; } SurfRect;
typedef struct { float x, z, r; } Zone;
typedef struct { float x, z, hx, hz, a; uint32_t col; } Decal;                   /* prostokąt malowany na asfalcie */
typedef struct { float x, z, r0, r1; uint32_t col; } Ring;

typedef struct {
    float x, z, vx, vz, y, vy, rot, rotV;
    float tiltAxis;          /* kierunek przewrócenia */
    int   state;             /* 0 stoi, 1 leci/toczy się, 2 leży */
    float hx, hz;            /* pozycja startowa */
} Cone;

typedef struct {
    Obb  obb[MAX_OBB];   int nObb;
    Circ circ[MAX_CIRC]; int nCirc;
    SurfRect surf[MAX_SURF]; int nSurf;
    Zone zones[MAX_ZONES];   int nZones;
    Decal decal[MAX_DECAL];  int nDecal;
    Ring  ring[8];           int nRing;
    Cone  cone[MAX_CONES];   int nCone;
    float minX, maxX, minZ, maxZ;     /* granice jazdy (ogrodzenie) */
    float spawnX, spawnZ, spawnH;
    float lampX[24], lampZ[24]; int nLamps;
} World;

void world_build(World *w);
int  world_surface(const World *w, float x, float z);
int  world_in_zone(const World *w, float x, float z);
void world_reset_cones(World *w);

/* kolizja koła o promieniu r z przeszkodami. Zwraca 1 jeśli jest penetracja:
   (nx,nz) normalna wypychająca z przeszkody, pen głębokość, (px,pz) punkt styku */
int  world_collide_circle(const World *w, float cx, float cz, float r,
                          float *nx, float *nz, float *pen, float *px, float *pz, int *kind);
/* odległość od brzegu najbliższej przeszkody (do near-miss) */
float world_nearest_gap(const World *w, float cx, float cz, int *idOut);
void  world_update_cones(World *w, float dt);
/* uderzenie w stożki przez koło samochodu; zwraca liczbę nowo przewróconych */
int   world_hit_cones(World *w, float cx, float cz, float r, float vx, float vz);

#endif
