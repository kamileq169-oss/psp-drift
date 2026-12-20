#ifndef PHYSICS_H
#define PHYSICS_H
#include "cars.h"
#include "world.h"

typedef struct {
    float steer;          /* -1 (lewo) .. 1 (prawo) */
    float throttle, brake, clutch, handbrake;
    int   shiftUp, shiftDown;   /* zbocza */
    int   mode;           /* 0 auto, 1 manual (auto-sprzęgło), 2 manual + sprzęgło */
    int   assist;         /* 0 brak, 1 lekka, 2 mocna pomoc w kontrze */
    float weather;        /* mnożnik przyczepności (1 sucho) */
} CarInput;

typedef struct {
    float mass, a, b, L, hcg, iz, mu;
    float torque, curve[9], idle, redline;
    int   ngears; float gear[6], fd, rw;
    float cdA, brake, steerMax, eInertia;
    int   drive;
    float shiftTime, kick, driveGrip, coolMul, downF, hbForce;
    float cgZ;                    /* przesunięcie środka ciężkości względem środka modelu */
    float hullFront, hullRear, hullR;
} CarParams;

typedef struct {
    int   idx;
    CarParams p;
    float x, z, h;                /* pozycja środka ciężkości, kurs (rośnie w lewo) */
    float vf, vl, w;              /* prędkości w układzie nadwozia */
    float ax, ay;
    float rpm, rpmFree; int gear; float shiftTimer; int autoRev; float autoTimer;
    float limiter, spin, temp, steerSm, steerAng;
    float wheelRot[4], pitch, roll, pitchV, rollV;
    float health[NUM_PARTS];
    int   stalled; float stallTimer;
    /* wyjścia */
    float speed, slip; int drifting;
    float skidF, skidR, spinV, lockAmt, throttleOut, brakeLight;
    int   surf; float surfGrip;
    float odo;
    float engineLoad;
    int   inZone;
    /* zdarzenia (liczniki) */
    unsigned evShift, evGrind, evPop, evStall, evHit, evCone;
    float hitSev, hitLat, hitFwd; int hitKind;
    float lastHitTime;
    float time;
    int   overheat;
    int   hb;
} Car;

void car_params_build(const CarDef *d, const CarState *cs, CarParams *p);
void car_init(Car *c, int idx, const CarState *cs, float x, float z, float h);
void car_update(Car *c, const CarInput *in, World *w, float dt);
void car_wheel_pos(const Car *c, int wheel, float *x, float *z);   /* 0 PL 1 PP 2 TL 3 TP */
float car_torque_at(const CarParams *p, float rpm);
float car_gear_ratio(const Car *c);

#endif
