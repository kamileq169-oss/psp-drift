#include "drift.h"

const AchDef g_ach[NUM_ACH] = {
    { "Pierwszy poślizg", "Zbankuj swój pierwszy drift", 100 },
    { "Długi sznur", "Jeden drift trwający 8 s", 250 },
    { "Maraton", "Jeden drift trwający 15 s", 600 },
    { "Combo 5 000", "Zdobądź combo za 5 000 pkt", 300 },
    { "Combo 25 000", "Zdobądź combo za 25 000 pkt", 900 },
    { "Pod ostrym kątem", "Drift pod kątem 55 stopni", 300 },
    { "Przejechane 10 km", "Łącznie 10 km w grze", 500 },
    { "Zbieracz stożków", "Przewróć 25 stożków", 250 },
    { "Żelazne nerwy", "20 przejazdów tuż obok przeszkód", 400 },
    { "Mnożnik x8", "Osiągnij mnożnik x8", 500 },
    { "Nowy nabytek", "Kup drugi samochód", 400 },
    { "Tuner", "Kup pierwsze ulepszenie", 200 },
    { "Kolekcjoner", "Posiadaj wszystkie 4 auta", 1500 },
    { "Betonowy", "Rozbij się 10 razy", 150 },
};

void drift_init(Drift *d) { memset(d, 0, sizeof *d); d->mult = 1; d->lastSign = 0; }

static void push_pop(Drift *d, const char *txt, int pts, uint32_t col) {
    for (int i = 5; i > 0; i--) d->pop[i] = d->pop[i - 1];
    memset(&d->pop[0], 0, sizeof d->pop[0]);
    snprintf(d->pop[0].text, sizeof d->pop[0].text, "%s", txt);
    d->pop[0].pts = pts; d->pop[0].t = 2.4f; d->pop[0].col = col;
    d->evBonus++;
}

int ach_unlock(Drift *d, SaveData *sd, int id) {
    if (id < 0 || id >= NUM_ACH) return 0;
    if (sd->ach & (1u << id)) return 0;
    sd->ach |= (1u << id);
    sd->credits += g_ach[id].reward;
    sd->st.lifetimeCredits += (uint32_t)g_ach[id].reward;
    if (d->nAchQ < 8) d->achQueue[d->nAchQ++] = id;
    d->evAch++;
    return 1;
}

static void bank(Drift *d, SaveData *sd, const Car *c) {
    uint32_t sc = (uint32_t)d->comboScore;
    if (sc > 0) {
        uint32_t cr = sc / 10u;
        d->sessionScore += sc; d->sessionCredits += cr;
        sd->credits += (int)cr;
        sd->st.lifetimeCredits += cr;
        sd->st.totalScore += sc; sd->st.drifts++;
        if (sc > d->bestCombo) d->bestCombo = sc;
        if (sc > sd->st.bestCombo) sd->st.bestCombo = sc;
        if (sc > sd->bestScoreCar[c->idx]) sd->bestScoreCar[c->idx] = sc;
        d->lastBank = (int)sc; d->evBank++; d->sessionDrifts++;
        ach_unlock(d, sd, 0);
        if (sc >= 5000) ach_unlock(d, sd, 3);
        if (sc >= 25000) ach_unlock(d, sd, 4);
    }
    d->active = 0; d->comboScore = 0; d->mult = 1; d->driftTime = 0; d->grace = 0;
    d->longDone = d->marathonDone = d->perfectDone = d->highDone = 0;
    d->highAngT = d->perfectT = 0; d->lastSign = 0; d->curSteadyT = 0;
}

void drift_cancel(Drift *d, int lose) {
    if (lose && d->comboScore > 50) { d->evLost++; push_pop(d, "KOMBO STRACONE", 0, RGBA(255, 70, 60, 255)); }
    d->active = 0; d->comboScore = 0; d->mult = 1; d->driftTime = 0; d->grace = 0; d->drifting = 0;
    d->longDone = d->marathonDone = d->perfectDone = d->highDone = 0;
    d->highAngT = d->perfectT = 0; d->lastSign = 0;
}

void drift_check_ach(Drift *d, SaveData *sd) {
    if (sd->st.distance >= 10000.0) ach_unlock(d, sd, 6);
    if (sd->st.cones >= 25) ach_unlock(d, sd, 7);
    if (sd->st.nearMisses >= 20) ach_unlock(d, sd, 8);
    if (sd->st.maxMult >= 8) ach_unlock(d, sd, 9);
    int owned = 0, upg = 0;
    for (int i = 0; i < NUM_CARS; i++) { owned += sd->cars[i].owned; for (int k = 0; k < NUM_TUNE; k++) upg += sd->cars[i].tune[k]; }
    if (owned >= 2) ach_unlock(d, sd, 10);
    if (upg >= 1) ach_unlock(d, sd, 11);
    if (owned >= NUM_CARS) ach_unlock(d, sd, 12);
    if (sd->st.crashes >= 10) ach_unlock(d, sd, 13);
}

void drift_update(Drift *d, const Car *c, const World *w, float dt, SaveData *sd) {
    for (int i = 0; i < 6; i++) if (d->pop[i].t > 0) d->pop[i].t -= dt;
    if (d->comboFlash > 0) d->comboFlash -= dt;
    sd->st.distance += c->speed * dt;
    sd->st.playTime += dt;

    /* kolizje */
    if (c->evHit != d->lastHit) {
        d->lastHit = c->evHit;
        sd->st.crashes++;
        if (c->hitSev > 3.0f && d->active) { drift_cancel(d, 1); }
        else if (c->hitSev > 1.8f && d->active) { d->comboScore *= 0.8f; push_pop(d, "UDERZENIE -20%", 0, RGBA(255, 150, 60, 255)); }
    }
    if (c->evCone != d->lastCone) {
        int n = (int)(c->evCone - d->lastCone);
        d->lastCone = c->evCone;
        sd->st.cones += (uint32_t)n; d->sessionCones += n;
        if (d->active) { d->comboScore += 60.f * n * d->mult; push_pop(d, "STOŻEK!", 60 * n, RGBA(255, 160, 40, 255)); }
    }

    float spdKmh = c->speed * 3.6f;
    int isDrift = c->drifting && c->speed > 5.5f;
    int inZ = c->inZone > 0;
    d->inZone = inZ;

    if (isDrift) {
        if (!d->active) { d->active = 1; d->comboScore = 0; d->mult = 1; d->driftTime = 0; }
        d->drifting = 1; d->grace = 1.1f;
        d->driftTime += dt;
        float ang = absf_(c->slip) * 57.2958f;
        int sign = c->slip > 0 ? 1 : -1;
        float base = spdKmh * ang * 0.18f;
        float zoneMul = inZ ? 2.0f : 1.0f;
        float rate = base * d->mult * zoneMul;
        d->comboScore += rate * dt;
        /* mnożnik rośnie z czasem */
        float target = 1.f + floorf(d->driftTime / 2.4f);
        if (target > d->mult) d->mult = minf_(target, 10.f);
        /* kierunek – przejście */
        if (d->lastSign != 0 && sign != d->lastSign) {
            d->comboScore += 600.f * d->mult;
            d->mult = minf_(d->mult + 1.f, 10.f);
            push_pop(d, "PRZEJŚCIE", (int)(600 * d->mult), RGBA(90, 220, 255, 255));
            d->driftTime = maxf_(d->driftTime, 2.4f);
        }
        d->lastSign = sign;
        /* kąt */
        if (ang > 55.f) { d->highAngT += dt; if (d->highAngT > 0.4f) ach_unlock(d, sd, 5); }
        else d->highAngT = maxf_(0.f, d->highAngT - dt);
        if (ang > 42.f && d->highAngT > 1.0f && !d->highDone) {
            d->highDone = 1; d->comboScore += 500.f * d->mult; push_pop(d, "DUŻY KĄT", 500, RGBA(255, 120, 200, 255));
        }
        /* idealna linia – stabilny kąt 22-50 */
        float dv = ang - d->angEma;
        d->angEma += dv * 3.f * dt;
        d->angVar += (dv * dv - d->angVar) * 2.f * dt;
        if (ang > 22.f && ang < 52.f && d->angVar < 30.f) d->perfectT += dt; else d->perfectT = maxf_(0.f, d->perfectT - dt * 2.f);
        if (d->perfectT > 2.5f && !d->perfectDone) {
            d->perfectDone = 1; d->comboScore += 800.f * d->mult; push_pop(d, "IDEALNA LINIA", 800, RGBA(120, 255, 140, 255));
        }
        /* długie */
        if (d->driftTime > 5.f && !d->longDone) { d->longDone = 1; d->comboScore += 500.f * d->mult; push_pop(d, "DŁUGI DRIFT", 500, RGBA(255, 220, 80, 255)); }
        if (d->driftTime > 10.f && !d->marathonDone) { d->marathonDone = 1; d->comboScore += 1500.f * d->mult; push_pop(d, "MARATON", 1500, RGBA(255, 170, 50, 255)); }
        if (d->driftTime > 8.f) ach_unlock(d, sd, 1);
        if (d->driftTime > 15.f) ach_unlock(d, sd, 2);
        if (d->driftTime > sd->st.bestDriftTime) sd->st.bestDriftTime = d->driftTime;
        if ((uint32_t)d->mult > sd->st.maxMult) sd->st.maxMult = (uint32_t)d->mult;
        /* near miss */
        d->nearCool -= dt;
        if (spdKmh > 28.f) {
            int id; float gap = world_nearest_gap(w, c->x, c->z, &id);
            float gap2 = world_nearest_gap(w, c->x + sinf(c->h) * c->p.hullFront, c->z + cosf(c->h) * c->p.hullFront, NULL);
            float g = minf_(gap, gap2) - c->p.hullR;
            if (g < 1.1f && g > -0.2f && (id != d->nearId || d->nearCool <= 0)) {
                if (d->nearCool <= 0 || id != d->nearId) {
                    d->nearId = id; d->nearCool = 1.6f;
                    int pts = (int)(250.f + spdKmh * 2.f);
                    d->comboScore += pts * d->mult; sd->st.nearMisses++;
                    push_pop(d, "TUŻ OBOK", pts, RGBA(255, 255, 120, 255));
                }
            }
        }
    } else {
        d->drifting = 0;
        if (d->active) {
            d->grace -= dt;
            if (d->grace <= 0 || c->speed < 3.0f) bank(d, sd, c);
            else d->driftTime += 0; /* trzyma combo */
        }
    }
    if (d->comboScore > 0 && (uint32_t)d->comboScore > d->bestCombo * 4u + 100000u) d->comboScore = (float)(d->bestCombo * 4u + 100000u);
    drift_check_ach(d, sd);
}
