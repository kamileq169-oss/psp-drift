#ifndef DRIFT_H
#define DRIFT_H
#include "physics.h"
#include "save.h"

#define NUM_ACH 14
typedef struct { const char *name, *desc; int reward; } AchDef;
extern const AchDef g_ach[NUM_ACH];

typedef struct { char text[32]; int pts; float t; uint32_t col; } Popup;

typedef struct {
    int    active;           /* combo trwa (drift lub okres łaski) */
    int    drifting;
    float  comboScore;       /* wynik trwającego combo */
    float  mult;             /* mnożnik */
    float  driftTime;        /* ciągły czas driftu */
    float  grace;
    float  angEma, angVar;
    int    lastSign;
    float  highAngT, perfectT, nearCool, zoneBonus, markT;
    int    longDone, marathonDone, perfectDone, highDone, anyDrift;
    float  curSteadyT;
    uint32_t lastHit, lastCone;
    uint32_t sessionScore;   /* suma zbankowanych */
    uint32_t sessionCredits;
    uint32_t bestCombo;
    int    sessionCones, sessionDrifts;
    Popup  pop[6];
    /* zdarzenia dla gry/UI/dźwięku */
    int    evBank, evLost, evAch, evBonus;
    int    lastBank;
    int    achQueue[8], nAchQ;
    float  comboFlash;
    int    inZone;
    int    nearId; float nearT;
} Drift;

void drift_init(Drift *d);
void drift_update(Drift *d, const Car *c, const World *w, float dt, SaveData *sd);
void drift_cancel(Drift *d, int lose);
void drift_check_ach(Drift *d, SaveData *sd);
int  ach_unlock(Drift *d, SaveData *sd, int id);

#endif
