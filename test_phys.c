#include "../src/physics.h"
#include <assert.h>
static World W;
static CarState CS[NUM_CARS];

static void run(Car *c, CarInput in, float t, void (*cb)(Car*,CarInput*,float)) {
    float dt = 1.f / 60.f;
    for (float tt = 0; tt < t; tt += dt) { if (cb) cb(c, &in, tt); car_update(c, &in, &W, dt); CarInput z = in; (void)z; in.shiftUp = in.shiftDown = 0; }
}
static int nanchk(Car *c) { return !(isfinite(c->x) && isfinite(c->z) && isfinite(c->vf) && isfinite(c->vl) && isfinite(c->w) && isfinite(c->rpm)); }

int main(void) {
    world_build(&W);
    for (int i = 0; i < NUM_CARS; i++) carstate_default(&CS[i], i);
    printf("obb=%d circ=%d cones=%d\n", W.nObb, W.nCirc, W.nCone);
    /* 1) przyspieszanie – każdy samochód, auto */
    for (int i = 0; i < NUM_CARS; i++) {
        Car c; car_init(&c, i, &CS[i], 0, -100, 0);
        /* długa prosta: wyłącz ściany przez przesunięcie granic */
        World big = W; big.minZ = -5000; big.maxZ = 5000; big.nObb = 0; big.nCirc = 0;
        CarInput in = { 0, 1, 0, 0, 0, 0, 0, 0, 0, 1.0f };
        float t100 = -1, tt = 0, top = 0; int g = 0;
        for (tt = 0; tt < 60; tt += 1.f/60.f) {
            car_update(&c, &in, &big, 1.f/60.f);
            if (t100 < 0 && c.vf * 3.6f >= 100.f) t100 = tt;
            top = maxf_(top, c.vf * 3.6f); g = c.gear;
            if (nanchk(&c)) { printf("NaN!\n"); return 1; }
        }
        printf("%-22s 0-100: %5.1fs  vmax(60s): %5.1f km/h gear %d rpm %.0f temp %.0f\n", g_cars[i].name, t100, top, g, c.rpm, c.temp);
    }
    /* 2) ustalone koło – Toledo, prędkość 15 m/s */
    {
        Car c; car_init(&c, 0, &CS[0], 0, 0, 0);
        World big = W; big.nObb = 0; big.nCirc = 0; big.minX=-9999;big.maxX=9999;big.minZ=-9999;big.maxZ=9999;
        c.vf = 15; c.gear = 3; c.rpm = 3500;
        CarInput in = { 0.6f, 0.25f, 0, 0, 0, 0, 0, 1, 1, 1.0f };
        float x0 = 0;
        for (float t = 0; t < 8; t += 1.f/60.f) car_update(&c, &in, &big, 1.f/60.f);
        printf("circle: speed %.1f m/s, yaw rate %.2f rad/s -> R=%.1f m, slip %.1f deg, ay=%.2f g\n", c.speed, c.w, c.speed / absf_(c.w), c.slip * 57.3f, c.ay / 9.81f);
        (void)x0;
    }
    /* 3) drift: kierowca-P utrzymuje kat poslizgu */
    for (int assist = 0; assist <= 1; assist++)
    for (int ci = 0; ci < NUM_CARS; ci++) {
        Car c; car_init(&c, ci, &CS[ci], 0, 0, 0);
        World big = W; big.nObb = 0; big.nCirc = 0; big.minX=-9999;big.maxX=9999;big.minZ=-9999;big.maxZ=9999;
        c.vf = 20; c.gear = 3; c.rpm = 4000;
        CarInput in = { 0, 1, 0, 0, 0, 0, 0, 1, assist ? 2 : 0, 1.0f };
        float maxSlip = 0, sumSlip = 0; int n = 0; float tdr = 0; float target = 0.5f;
        for (float t = 0; t < 12; t += 1.f/60.f) {
            in.handbrake = 0; in.throttle = 1;
            if (t < 1.0f) { in.steer = 0; }
            else if (t < 1.5f) { in.steer = 1.0f; in.handbrake = (t > 1.15f) ? 1.f : 0.f; }
            else {
                float beta = c.slip;
                in.steer = clampf(-2.2f * beta + (assist ? 0.f : 0.f), -1.f, 1.f);
                if (assist) in.steer = 0.4f;   /* tylko wskazuje kierunek skretu */
                in.throttle = clampf(0.75f + (target - beta) * 1.5f, 0.f, 1.f);
            }
            car_update(&c, &in, &big, 1.f/60.f);
            if (nanchk(&c)) { printf("NaN drift!\n"); return 1; }
            if (t > 2.f) { maxSlip = maxf_(maxSlip, absf_(c.slip)); sumSlip += absf_(c.slip); n++; if (c.drifting) tdr += 1.f/60.f; }
        }
        printf("assist=%d %-20s drift: max slip %3.0f deg avg %3.0f deg  drifting %4.1fs of 10  speed %.1f m/s yaw %.2f\n", assist, g_cars[ci].name, maxSlip * 57.3f, sumSlip / n * 57.3f, tdr, c.speed, c.w);
    }
    /* 4) zderzenie ze ścianą */
    {
        Car c; car_init(&c, 0, &CS[0], 0, 0, 0);
        World wl = W; wl.nObb = 0; wl.nCirc = 0; wl.maxZ = 40; wl.minX=-99;wl.maxX=99;wl.minZ=-99;
        wl.nCone=0;
        c.vf = 22; c.gear = 4; c.rpm = 4000;
        CarInput in = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 1.0f };
        unsigned hits = 0; float maxz = -1e9f;
        for (float t = 0; t < 4; t += 1.f/60.f) { car_update(&c, &in, &wl, 1.f/60.f); maxz = maxf_(maxz, c.z); }
        printf("crash: hits=%u sev=%.1f maxz=%.2f (wall at 40, hull front %.2f) health body %.0f eng %.0f susp %.0f vf %.2f\n", c.evHit, c.hitSev, maxz, c.p.hullFront + c.p.hullR, c.health[0], c.health[1], c.health[3], c.vf);
        (void)hits;
    }
    /* 5) hamowanie 100->0 */
    {
        Car c; car_init(&c, 0, &CS[0], 0, 0, 0);
        World big = W; big.nObb = 0; big.nCirc = 0; big.minX=-9999;big.maxX=9999;big.minZ=-9999;big.maxZ=99999;
        c.vf = 27.8f; c.gear = 4; c.rpm = 4500;
        CarInput in = { 0, 0, 1, 0, 0, 0, 0, 0, 0, 1.0f };
        float t = 0; while (c.vf > 0.5f && t < 20) { car_update(&c, &in, &big, 1.f/60.f); t += 1.f/60.f; }
        printf("brake 100->0: %.1fs, dist %.1f m\n", t, c.z);
    }
    /* 6) stabilność przy staniu w miejscu i małym gazie / wsteczny */
    {
        Car c; car_init(&c, 0, &CS[0], 0, 0, 0);
        World big = W; big.nObb = 0; big.nCirc = 0; big.minX=-9999;big.maxX=9999;big.minZ=-9999;big.maxZ=9999;
        CarInput in = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1.0f };
        for (float t = 0; t < 5; t += 1.f/60.f) car_update(&c, &in, &big, 1.f/60.f);
        printf("idle: v=%.3f w=%.3f rpm=%.0f\n", c.vf, c.w, c.rpm);
        in.shiftDown = 1; car_update(&c, &in, &big, 1.f/60.f); in.shiftDown = 0; in.throttle = 1;
        for (float t = 0; t < 3; t += 1.f/60.f) car_update(&c, &in, &big, 1.f/60.f);
        printf("reverse: gear=%d vf=%.2f\n", c.gear, c.vf);
    }
    /* 7) pełny manual z sprzęgłem – ruszanie */
    {
        Car c; car_init(&c, 0, &CS[0], 0, 0, 0);
        World big = W; big.nObb = 0; big.nCirc = 0; big.minX=-9999;big.maxX=9999;big.minZ=-9999;big.maxZ=9999;
        CarInput in = { 0, 0, 0, 1, 0, 0, 0, 2, 0, 1.0f };
        c.gear = 0;
        for (int i = 0; i < 10; i++) car_update(&c, &in, &big, 1.f/60.f);
        in.shiftUp = 1; car_update(&c, &in, &big, 1.f/60.f); in.shiftUp = 0;
        for (float t = 0; t < 3; t += 1.f/60.f) { in.throttle = 0.5f; in.clutch = clampf(1.f - t * 0.5f, 0, 1); car_update(&c, &in, &big, 1.f/60.f); }
        printf("manual launch: gear=%d vf=%.2f rpm=%.0f stalled=%d\n", c.gear, c.vf, c.rpm, c.stalled);
        /* zgaszenie */
        Car d; car_init(&d, 0, &CS[0], 0, 0, 0); CarInput i2 = { 0, 0, 0, 0, 0, 0, 0, 2, 0, 1.0f };
        d.gear = 1; d.rpmFree = 900;
        for (float t = 0; t < 2; t += 1.f/60.f) car_update(&d, &i2, &big, 1.f/60.f);
        printf("stall test: stalled=%d evStall=%u\n", d.stalled, d.evStall);
    }
    puts("PHYS OK");
    return 0;
}
