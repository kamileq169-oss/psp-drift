#include "physics.h"

static const float k_surfGrip[4] = { 1.00f, 0.72f, 0.64f, 0.58f };

float car_torque_at(const CarParams *p, float rpm) {
    float r = clampf(rpm, 0, 8000.f) / 1000.f;
    int i = (int)r; if (i > 7) i = 7;
    float f = r - i;
    return p->torque * lerpf(p->curve[i], p->curve[i + 1], f);
}

float car_gear_ratio(const Car *c) {
    if (c->gear > 0) return c->p.gear[c->gear - 1] * c->p.fd;
    if (c->gear < 0) return -3.6f * c->p.fd;
    return 0;
}

void car_params_build(const CarDef *d, const CarState *cs, CarParams *p) {
    memset(p, 0, sizeof *p);
    int e = cs->tune[T_ENGINE], cl = cs->tune[T_CLUTCH], gb = cs->tune[T_GEARBOX], df = cs->tune[T_DIFF];
    int su = cs->tune[T_SUSP], br = cs->tune[T_BRAKES], ti = cs->tune[T_TIRES], co = cs->tune[T_COOLING];
    p->mass = d->mass;
    p->a = d->cgFront; p->L = d->wheelbase; p->b = p->L - p->a;
    p->hcg = d->cgHeight * (1.f - 0.045f * su) * (1.f - 0.03f * cs->lowered);
    p->iz = d->iz;
    p->mu = d->mu * (1.f + 0.05f * ti + 0.02f * su);
    p->torque = d->torque * (1.f + 0.08f * e);
    memcpy(p->curve, d->curve, sizeof p->curve);
    p->idle = d->idle; p->redline = d->redline + 150.f * e;
    p->ngears = d->ngears; memcpy(p->gear, d->gear, sizeof p->gear);
    p->fd = d->finalDrive * (1.f + 0.04f * gb);
    p->rw = d->wheelR; p->cdA = d->cdA;
    p->brake = d->brake * (1.f + 0.12f * br);
    p->hbForce = 7500.f * (1.f + 0.06f * br);
    p->steerMax = d->steerMax;
    p->eInertia = d->engineInertia;
    p->drive = d->drive;
    p->shiftTime = 0.30f * (1.f - 0.18f * cl);
    p->kick = 1.0f + 0.12f * cl;
    p->driveGrip = 1.f + 0.05f * df;
    p->coolMul = 1.f + 0.30f * co;
    static const float dn[4] = { 0, 0.20f, 0.65f, 0.35f };
    p->downF = dn[cs->spoiler & 3];
    p->cgZ = d->body.zAxF - d->cgFront;
    p->hullR = d->body.hw * 0.97f;
    p->hullFront = d->body.zf - p->cgZ - p->hullR;
    p->hullRear = d->body.zr - p->cgZ + p->hullR;
}

void car_init(Car *c, int idx, const CarState *cs, float x, float z, float h) {
    memset(c, 0, sizeof *c);
    c->idx = idx;
    car_params_build(&g_cars[idx], cs, &c->p);
    c->x = x; c->z = z; c->h = h;
    c->gear = 1; c->rpm = c->p.idle; c->rpmFree = c->p.idle;
    c->temp = 70.f;
    for (int i = 0; i < NUM_PARTS; i++) c->health[i] = cs->health[i];
    c->surfGrip = 1;
}

void car_wheel_pos(const Car *c, int wheel, float *x, float *z) {
    float lat = g_cars[c->idx].track * 0.5f * ((wheel & 1) ? -1.f : 1.f);
    float fwd = (wheel < 2) ? c->p.a : -c->p.b;
    float s = sinf(c->h), co = cosf(c->h);
    *x = c->x + fwd * s + lat * co;
    *z = c->z + fwd * co - lat * s;
}

/* kształt siły bocznej: szczyt, potem lekki spadek (ślizg) */
static inline float tire_shape(float alpha, float B) {
    const float C = 1.4f;
    return sinf(C * atanf(B * alpha));
}

static void do_shift(Car *c, const CarInput *in, int dir, float clutchPedal) {
    const CarParams *p = &c->p;
    int ng = c->gear + dir;
    if (ng < -1 || ng > p->ngears) return;
    if (ng == -1 && absf_(c->vf) > 2.5f) return;
    if (c->gear == 0 && ng == 1 && c->vf < -2.5f) { }
    /* pełny manual bez sprzęgła na biegach – zgrzyt */
    if (in->mode == 2 && c->gear != 0 && ng != 0 && clutchPedal < 0.35f && c->time > 0.5f) {
        c->evGrind++;
        c->health[2] = maxf_(0.f, c->health[2] - 0.8f);
        c->shiftTimer = 0.12f;
        return;
    }
    /* uszkodzona skrzynia czasem nie wchodzi */
    if (c->health[2] < 45.f) {
        uint32_t s = (uint32_t)(c->time * 1000.f) + (uint32_t)c->gear * 77u;
        if (rng_f(&s) < (45.f - c->health[2]) / 90.f) { c->evGrind++; c->shiftTimer = 0.2f; return; }
    }
    c->gear = ng;
    c->shiftTimer = p->shiftTime * (c->health[2] < 70.f ? 1.4f : 1.f);
    c->evShift++;
}

static void collide_car(Car *c, World *w, float dt) {
    const CarParams *p = &c->p;
    float s = sinf(c->h), co = cosf(c->h);
    float offs[3] = { p->hullFront, 0.5f * (p->hullFront + p->hullRear), p->hullRear };
    float cm = p->mass, iz = p->iz;
    for (int iter = 0; iter < 3; iter++) {
        int any = 0;
        for (int k = 0; k < 3; k++) {
            float cx = c->x + offs[k] * s, cz = c->z + offs[k] * co;
            float nx, nz, pen, px, pz; int kind;
            if (!world_collide_circle(w, cx, cz, p->hullR, &nx, &nz, &pen, &px, &pz, &kind)) continue;
            any = 1;
            c->x += nx * pen; c->z += nz * pen;
            cx += nx * pen; cz += nz * pen;
            /* prędkość środka w układzie świata */
            float vx = c->vf * s + c->vl * co, vz = c->vf * co - c->vl * s;
            float rx = px - c->x, rz = pz - c->z;
            float vpx = vx + c->w * rz, vpz = vz - c->w * rx;
            float vn = vpx * nx + vpz * nz;
            if (vn < 0) {
                float rcn = rz * nx - rx * nz;            /* cross2(r,n) */
                float den = 1.f / cm + rcn * rcn / iz;
                float e = 0.20f;
                float jn = -(1.f + e) * vn / den;
                vx += jn * nx / cm; vz += jn * nz / cm;
                c->w += rcn * jn / iz * 1.0f;
                /* tarcie styczne */
                float tx = -nz, tz = nx;
                float vt = vpx * tx + vpz * tz;
                float rct = rz * tx - rx * tz;
                float dent = 1.f / cm + rct * rct / iz;
                float jt = clampf(-vt / dent, -0.40f * jn, 0.40f * jn);
                vx += jt * tx / cm; vz += jt * tz / cm;
                c->w += rct * jt / iz;
                c->vf = vx * s + vz * co; c->vl = vx * co - vz * s;
                float sev = -vn;
                if (sev > 1.0f && c->time - c->lastHitTime > 0.12f) {
                    c->lastHitTime = c->time;
                    c->evHit++; c->hitSev = sev; c->hitKind = kind;
                    float fo = rx * s + rz * co, la = rx * co - rz * s;
                    c->hitFwd = fo; c->hitLat = la;
                    float dmg = powf(maxf_(sev - 1.2f, 0.f), 1.25f) * 1.7f;
                    if (kind == OB_LAMP || kind == OB_BARREL) dmg *= 0.5f;
                    c->health[0] = maxf_(0.f, c->health[0] - dmg);
                    float hl = (p->hullFront - p->hullRear) * 0.5f;
                    if (fo > hl * 0.55f) c->health[1] = maxf_(0.f, c->health[1] - dmg * 0.55f);
                    else if (fo < -hl * 0.55f) c->health[2] = maxf_(0.f, c->health[2] - dmg * 0.18f);
                    if (absf_(la) > 0.6f || sev > 8.f) c->health[3] = maxf_(0.f, c->health[3] - dmg * 0.40f);
                    if (sev > 7.f) c->health[4] = maxf_(0.f, c->health[4] - dmg * 0.15f);
                }
            } else {
                c->vf = vx * s + vz * co; c->vl = vx * co - vz * s;
            }
            /* stożki */
            (void)cx; (void)cz;
        }
        if (!any) break;
    }
    /* stożki – 3 koła */
    {
        float vx = c->vf * s + c->vl * co, vz = c->vf * co - c->vl * s;
        for (int k = 0; k < 3; k++) {
            float cx = c->x + offs[k] * s, cz = c->z + offs[k] * co;
            int n = world_hit_cones(w, cx, cz, p->hullR, vx, vz);
            if (n) { c->evCone += n; c->vf *= (1.f - 0.012f * n); }
        }
    }
    (void)dt;
}

static void substep(Car *c, const CarInput *in, World *w, float dt) {
    const CarParams *p = &c->p;
    c->time += dt;
    float spd = sqrtf(c->vf * c->vf + c->vl * c->vl);
    c->speed = spd;
    float vsign = c->vf >= 0 ? 1.f : -1.f;
    float rw = p->rw;

    /* ---------- nawierzchnia ---------- */
    c->surf = world_surface(w, c->x, c->z);
    c->surfGrip = k_surfGrip[c->surf] * in->weather;
    float hSus = c->health[3] / 100.f, hBrk = c->health[4] / 100.f, hEng = c->health[1] / 100.f;
    float mu = p->mu * c->surfGrip * (0.84f + 0.16f * hSus);

    /* ---------- kierownica ---------- */
    float target = in->steer;
    float rate = (fabsf(target) < fabsf(c->steerSm) || target * c->steerSm < 0) ? 9.f : 5.5f;
    c->steerSm = approach(c->steerSm, target, rate, dt);
    float beta = atan2f(c->vl, maxf_(absf_(c->vf), 0.3f)) * (c->vf >= 0 ? 1.f : 0.f);
    float lockK = lerpf(1.f, 0.30f, clampf(spd / 34.f, 0, 1));
    /* w poślizgu pozwól na pełny skręt (kontra) */
    lockK = lerpf(lockK, 1.25f, smooth01((absf_(beta) - 0.10f) / 0.40f));
    float delta = -c->steerSm * p->steerMax * lockK;
    if (in->assist > 0 && c->vf > 3.f) {
        float wgt = smooth01((absf_(beta) - 0.07f) / 0.18f) * smooth01((spd - 3.5f) / 5.f);
        float g = in->assist == 1 ? 0.75f : 1.0f;
        float auto_ = clampf(beta * g, -0.62f, 0.62f);
        delta = delta * (1.f - 0.55f * wgt) + auto_ * wgt;
    }
    /* krzywe zawieszenie: ściąganie */
    if (c->health[3] < 60.f) delta += (60.f - c->health[3]) / 60.f * 0.035f;
    delta = clampf(delta, -0.80f, 0.80f);
    c->steerAng = delta;

    /* ---------- skrzynia i silnik ---------- */
    float thr = clampf(in->throttle, 0, 1), brk = clampf(in->brake, 0, 1);
    float clutchPedal = clampf(in->clutch, 0, 1);

    if (in->mode == 0) {
        if (in->shiftDown && absf_(c->vf) < 2.0f) { c->autoRev = !c->autoRev; c->evShift++; c->shiftTimer = 0.2f; }
        if (c->autoRev) c->gear = -1;
        else if (c->gear < 1) c->gear = 1;
    } else {
        if (in->shiftUp) do_shift(c, in, +1, clutchPedal);
        if (in->shiftDown) do_shift(c, in, -1, clutchPedal);
    }
    if (c->shiftTimer > 0) c->shiftTimer -= dt;

    float ratio = car_gear_ratio(c);
    float wheelOmega = c->vf / rw;
    float omegaDriven = wheelOmega + c->spin;
    float rpmKin = absf_(omegaDriven * ratio) * 30.f / PI_F;
    float rpmGround = absf_(wheelOmega * ratio) * 30.f / PI_F;

    /* automat */
    if (in->mode == 0 && !c->autoRev) {
        c->autoTimer -= dt;
        if (c->autoTimer <= 0 && c->shiftTimer <= 0) {
            float up = lerpf(0.60f, 0.93f, thr) * p->redline;
            float dn = lerpf(0.26f, 0.50f, thr) * p->redline;
            if (rpmGround > up && c->gear < p->ngears) { c->gear++; c->shiftTimer = p->shiftTime; c->autoTimer = 0.6f; c->evShift++; }
            else if (rpmGround < dn && c->gear > 1) { c->gear--; c->shiftTimer = p->shiftTime * 0.7f; c->autoTimer = 0.5f; c->evShift++; }
            else if (thr > 0.92f && c->gear > 1 && rpmGround < 0.52f * p->redline && c->gear > 1) {
                c->gear--; c->shiftTimer = p->shiftTime * 0.7f; c->autoTimer = 0.5f; c->evShift++;
            }
        }
        ratio = car_gear_ratio(c);
    }
    ratio = car_gear_ratio(c);
    rpmKin = absf_(omegaDriven * ratio) * 30.f / PI_F;

    int inGear = (c->gear != 0);
    float engage;
    int manualClutch = (in->mode == 2) || (clutchPedal > 0.05f);
    if (manualClutch) engage = 1.f - clutchPedal; else engage = 1.f;
    if (!inGear || c->shiftTimer > 0) engage = 0.f;
    if (c->stalled) engage = 0.f;

    float tgtFree = p->idle + thr * (p->redline * 1.02f - p->idle);
    float rateFree = tgtFree > c->rpmFree ? 7.5f : 5.0f;
    if (c->shiftTimer > 0 && inGear) { tgtFree = rpmKin; rateFree = 12.f; }
    c->rpmFree = approach(c->rpmFree, tgtFree, rateFree, dt);

    float rpm;
    if (!manualClutch && inGear && engage > 0.99f) {
        /* auto-sprzęgło: poślizg przy ruszaniu */
        float launch = p->idle + thr * (0.50f * p->redline - p->idle) * 1.0f;
        rpm = maxf_(rpmKin, launch);
        if (rpmKin > launch) rpm = rpmKin;
        c->rpmFree = rpm;
    } else {
        rpm = lerpf(c->rpmFree, rpmKin, engage);
        if (engage > 0.98f) c->rpmFree = rpm;
    }
    if (c->stalled) { rpm = 0; }
    else rpm = maxf_(rpm, p->idle * 0.7f);

    /* zgaśnięcie (tylko pełny manual) */
    if (in->mode == 2 && !c->stalled && engage > 0.85f && inGear && rpmKin < 420.f && spd < 3.f) {
        c->stalled = 1; c->evStall++; c->stallTimer = 0.f;
    }
    if (c->stalled) {
        c->stallTimer += dt;
        if ((clutchPedal > 0.6f || c->gear == 0) && thr > 0.02f) { c->stalled = 0; c->rpmFree = p->idle; rpm = p->idle; }
    }

    /* ogranicznik */
    if (rpm > p->redline) c->limiter = 0.06f;
    if (c->limiter > 0) c->limiter -= dt;
    int cut = c->limiter > 0;

    /* temperatura */
    {
        float r = rpm / p->redline;
        float heat = 1.1f + 2.2f * r * r * thr;
        float cool = (c->temp - 30.f) * (0.020f + 0.0016f * spd) * p->coolMul;
        c->temp += (heat - cool) * dt;
        c->overheat = c->temp > 118.f;
        if (c->temp > 132.f) c->health[1] = maxf_(0.f, c->health[1] - 0.25f * dt);
    }
    float tempF = c->temp > 112.f ? clampf(1.f - (c->temp - 112.f) * 0.022f, 0.45f, 1.f) : 1.f;

    float Te = 0;
    if (!c->stalled) {
        float tq = car_torque_at(p, rpm) * (0.55f + 0.45f * hEng) * tempF;
        /* hamowanie silnikiem tylko gdy koła kręcą silnik powyżej biegu jałowego */
        float ebScale = clampf((rpmKin - p->idle * 1.15f) / 1200.f, 0, 1);
        float eb = (0.10f + 0.16f * clampf(rpm / p->redline, 0, 1)) * p->torque * ebScale;
        Te = tq * thr - eb * (1.f - thr);
        /* pełzanie automatu */
        if (in->mode == 0 && !manualClutch && absf_(c->vf) < 2.2f && brk < 0.05f)
            Te += (1.f - thr) * 0.16f * p->torque * (1.f - absf_(c->vf) / 2.2f);
        if (cut && Te > 0) Te = 0;
        if (c->gear < 0 && c->vf < -8.5f && Te > 0) Te = 0;
    }
    float kick = 1.f;
    if (manualClutch && engage > 0.02f && engage < 0.99f && c->rpmFree > rpmKin)
        kick = 1.f + 0.9f * p->kick * clampf((c->rpmFree - rpmKin) / 3500.f, 0, 1);
    float Tw = Te * ratio * 0.90f * engage * kick;
    float Fdrive = Tw / rw;
    c->engineLoad = thr * engage;
    c->throttleOut = thr;

    /* pop z wydechu po zdjęciu gazu na wysokich obrotach */
    if (c->throttleOut < 0.05f && rpm > 4800.f && engage > 0.9f && (c->evPop & 0xFFFF0000u) == 0) {
        static float lastPop = 0;
        if (c->time - lastPop > 0.45f) { lastPop = c->time; c->evPop++; }
    }

    /* ---------- siły na osiach ---------- */
    float ax = c->ax;
    float v2 = spd * spd;
    float dfR = p->downF * v2, dfF = p->downF * 0.15f * v2;
    float Fzf = p->mass * GRAV * p->b / p->L - p->mass * ax * p->hcg / p->L + dfF;
    float Fzr = p->mass * GRAV * p->a / p->L + p->mass * ax * p->hcg / p->L + dfR;
    Fzf = maxf_(Fzf, 0.12f * p->mass * GRAV * p->b / p->L);
    Fzr = maxf_(Fzr, 0.12f * p->mass * GRAV * p->a / p->L);

    float muF = mu, muR = mu;
    if (in->handbrake > 0.5f) muR *= 0.88f;
    float capF = 0.96f * muF * Fzf, capR = 0.96f * muR * Fzr;

    float shareF = (p->drive == DRV_FWD) ? 1.f : (p->drive == DRV_AWD ? 0.4f : 0.f);
    float shareR = 1.f - shareF;
    float lowv = clampf(absf_(c->vf) / 0.7f, 0, 1);

    /* hamowanie */
    float brkF = -vsign * p->brake * brk * (0.5f + 0.5f * hBrk) * 0.62f * lowv;
    float brkR = -vsign * p->brake * brk * (0.5f + 0.5f * hBrk) * 0.38f * lowv;
    float hbR  = -vsign * p->hbForce * in->handbrake * lowv;
    c->hb = in->handbrake > 0.5f;

    float driveF = Fdrive * shareF, driveR = Fdrive * shareR;
    float FxF, FxR;
    float spinAdd = 0;
    /* oś napędowa: model poślizgu kół napędowych */
    float capDrv = (p->drive == DRV_FWD ? capF : (p->drive == DRV_RWD ? capR : (capF + capR))) * p->driveGrip;
    float FdrvAxle = Fdrive;
    float brakeOnDrive = (p->drive == DRV_FWD ? brkF : (p->drive == DRV_RWD ? (brkR + hbR) : brkF + brkR + hbR));
    float driveActual;
    float brakeCap = capDrv;
    if (absf_(c->spin) > 0.3f || absf_(FdrvAxle) > capDrv) {
        float dirSpin = absf_(c->spin) > 0.3f ? signf_(c->spin) : signf_(FdrvAxle);
        float Fslide = capDrv * dirSpin;
        float Iw = 2.8f + p->eInertia * ratio * ratio * (engage > 0.5f ? 1.f : 0.f);
        float dsp = (FdrvAxle - Fslide) * rw / Iw * dt;
        float ns = c->spin + dsp;
        if ((c->spin > 0 && ns < 0) || (c->spin < 0 && ns > 0)) ns = 0;
        if (absf_(ns) < 0.3f && absf_(FdrvAxle) <= capDrv) ns = 0;
        c->spin = clampf(ns, -260.f, 260.f);
        driveActual = (c->spin == 0.f) ? FdrvAxle : Fslide;
    } else {
        c->spin = 0;
        driveActual = FdrvAxle;
    }
    (void)spinAdd; (void)brakeCap;
    float totalDrvAxleF = driveActual + brakeOnDrive;
    totalDrvAxleF = clampf(totalDrvAxleF, -capDrv, capDrv);
    /* rozdział na osie */
    float nonDrvBrake;
    if (p->drive == DRV_FWD) {
        FxF = totalDrvAxleF; FxR = clampf(brkR + hbR, -capR, capR);
    } else if (p->drive == DRV_RWD) {
        FxR = totalDrvAxleF; FxF = clampf(brkF, -capF, capF);
    } else {
        float tF = shareF * totalDrvAxleF, tR = shareR * totalDrvAxleF;
        FxF = clampf(tF, -capF, capF); FxR = clampf(tR, -capR, capR);
    }
    (void)nonDrvBrake; (void)driveF; (void)driveR;
    float lockF = (absf_(brkF) > capF * 0.98f) ? 1.f : 0.f;
    float lockR = (absf_(brkR + hbR) > capR * 0.98f) ? 1.f : 0.f;
    c->lockAmt = lockF * 0.6f + lockR;
    c->spinV = absf_(c->spin) * rw;

    /* siły boczne (okrąg tarcia) */
    float aF = c->vl + p->a * c->w, aR = c->vl - p->b * c->w;
    float den = maxf_(absf_(c->vf), 0.8f);
    float alphaF = atan2f(aF, den) - vsign * delta;
    float alphaR = atan2f(aR, den);
    float fmF = muF * Fzf, fmR = muR * Fzr;
    float latF = sqrtf(maxf_(fmF * fmF - FxF * FxF, 0.f)); latF = maxf_(latF, 0.32f * fmF);
    float latR = sqrtf(maxf_(fmR * fmR - FxR * FxR, 0.f)); latR = maxf_(latR, 0.30f * fmR);
    /* "power oversteer": gaz na tylnej osi osłabia boczną przyczepność w poślizgu */
    {
        float dk = (p->drive == DRV_RWD) ? 0.50f : (p->drive == DRV_AWD ? 0.28f : 0.16f);
        float al = (in->assist == 0) ? 0.85f : (in->assist == 1 ? 1.0f : 1.15f);
        float slideW = smooth01((absf_(alphaR) - 0.05f) / 0.12f) * (1.f - smooth01((absf_(alphaR) - 0.42f) / 0.40f));
        float useThr = clampf(absf_(Fdrive) / maxf_(capR, 1.f), 0, 1.4f);
        if (c->vf > 0 && Fdrive > 0) latR *= 1.f - clampf(dk * al * (0.35f + 0.65f * thr) * (0.5f + 0.5f * useThr) * slideW, 0, 0.62f);
    }
    float lowFac = clampf(absf_(c->vf) / 1.5f, 0, 1);
    float FywF = -latF * tire_shape(alphaF, 10.0f) * lowFac;
    float FywR = -latR * tire_shape(alphaR, 11.5f) * lowFac;
    c->skidF = clampf((absf_(alphaF) - 0.14f) / 0.18f, 0, 1) * lowFac;
    c->skidR = clampf((absf_(alphaR) - 0.12f) / 0.16f, 0, 1) * lowFac;
    if (c->spinV > 1.5f) { if (p->drive != DRV_FWD) c->skidR = maxf_(c->skidR, clampf(c->spinV / 8.f, 0, 1)); if (p->drive != DRV_RWD) c->skidF = maxf_(c->skidF, clampf(c->spinV / 8.f, 0, 1)); }
    if (c->lockAmt > 0.5f && spd > 2.f) { c->skidR = maxf_(c->skidR, 0.8f); if (lockF > 0) c->skidF = maxf_(c->skidF, 0.8f); }

    float cd = cosf(delta), sd = sinf(delta);
    float FxFb = FxF * cd - FywF * sd, FyFb = FxF * sd + FywF * cd;
    float FxB = FxFb + FxR, FyB = FyFb + FywR;
    /* opory */
    float aero = 0.6125f * p->cdA;
    FxB -= aero * spd * c->vf;
    FyB -= aero * spd * c->vl * 1.5f;
    float rr = 0.013f * p->mass * GRAV * (c->surf == SURF_GRAVEL ? 3.0f : (c->surf == SURF_GRASS ? 4.0f : 1.f));
    FxB -= rr * clampf(c->vf / 0.6f, -1, 1);

    float torque = p->a * FyFb - p->b * FywR;
    float ax_new = FxB / p->mass, ay_new = FyB / p->mass;
    c->vf += (ax_new + c->w * c->vl) * dt;
    c->vl += (ay_new - c->w * c->vf) * dt;
    c->w  += (torque / p->iz) * dt;
    c->w  -= c->w * 0.35f * dt;
    c->ax = approach(c->ax, ax_new, 14.f, dt);
    c->ay = approach(c->ay, ay_new, 14.f, dt);

    /* niska prędkość – stabilizacja */
    if (spd < 3.2f) {
        float k = 1.f - spd / 3.2f;
        c->vl -= c->vl * clampf(k * 9.f * dt, 0, 1);
        c->w  -= c->w * clampf(k * 6.f * dt, 0, 1);
    }
    if (absf_(c->vf) < 0.12f && thr < 0.03f && brk + in->handbrake > 0.02f) { c->vf = 0; c->w *= 0.9f; }
    if (absf_(c->vf) < 0.06f && absf_(Fdrive) < 50.f) c->vf *= 0.9f;

    /* integracja pozycji */
    float s = sinf(c->h), co = cosf(c->h);
    c->x += (c->vf * s + c->vl * co) * dt;
    c->z += (c->vf * co - c->vl * s) * dt;
    c->h += c->w * dt;
    if (c->h > 100.f || c->h < -100.f) c->h = wrap_pi(c->h);

    collide_car(c, w, dt);

    /* wyjścia dla gry */
    c->rpm = rpm;
    c->brakeLight = brk;
    spd = sqrtf(c->vf * c->vf + c->vl * c->vl);
    c->speed = spd;
    c->slip = (c->vf > 1.0f) ? atan2f(c->vl, c->vf) : 0.f;
    c->drifting = (c->vf > 4.5f && absf_(c->slip) > 0.21f);
    c->inZone = world_in_zone(w, c->x, c->z);
    c->odo += spd * dt;
    /* obroty kół */
    float rollRot = c->vf / rw * dt;
    c->wheelRot[0] += rollRot; c->wheelRot[1] += rollRot;
    float rear = rollRot;
    if (in->handbrake > 0.5f && absf_(c->vf) > 0.3f) rear = 0;
    if (p->drive != DRV_FWD) rear += c->spin * dt;
    c->wheelRot[2] += rear; c->wheelRot[3] += rear;
    if (p->drive != DRV_RWD) { c->wheelRot[0] += c->spin * dt; c->wheelRot[1] += c->spin * dt; }
    /* przechył / nurkowanie */
    float tp = clampf(-c->ax * 0.0045f, -0.07f, 0.07f), tr = clampf(c->ay * 0.0050f, -0.09f, 0.09f);
    c->pitchV += ((tp - c->pitch) * 90.f - c->pitchV * 9.f) * dt; c->pitch += c->pitchV * dt;
    c->rollV  += ((tr - c->roll) * 90.f - c->rollV * 9.f) * dt;   c->roll  += c->rollV * dt;
}

void car_update(Car *c, const CarInput *in, World *w, float dt) {
    /* zdarzenia zboczowe obsługujemy tylko w pierwszym podkroku */
    CarInput local = *in;
    int steps = (int)ceilf(dt / (1.f / 180.f));
    if (steps < 1) steps = 1;
    if (steps > 12) steps = 12;
    float h = dt / steps;
    for (int i = 0; i < steps; i++) {
        substep(c, &local, w, h);
        local.shiftUp = local.shiftDown = 0;
    }
    world_update_cones(w, dt);
}
