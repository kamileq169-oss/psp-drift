#ifndef SAVE_H
#define SAVE_H
#include "cars.h"

typedef struct {
    int   gearMode;      /* 0 auto 1 manual 2 pełny manual */
    int   assist;        /* 0..2 */
    int   timeOfDay;     /* 0 dzień 1 zachód 2 noc */
    int   weather;       /* 0 słonecznie 1 deszcz */
    int   music;         /* 0 wył, 1..3 utwory syntezowane, 4 playlista z plików (losowo) */
    int   musicVol, sfxVol;   /* sfxVol = efekty auta */
    int   mph;
    int   showFps;
    int   camDefault;
    int   steerSens;     /* 1..5 */
    int   skid;          /* ślady opon 0/1 */
    int   particles;     /* 0 mało 1 normalnie */
} Settings;

/* ustawienia dźwięku dodane w wersji 4 zapisu (osobna struktura, żeby stare zapisy dało się wczytać) */
typedef struct {
    int engineVol, ambVol, uiVol;   /* 0..10 */
    int engineType;                 /* 0 silnik V8 z nagrań, 1 syntezator (oryginał) */
    int carSpeaker;                 /* efekt głośników samochodu na muzyce 0/1 */
    int reserved[3];
} AudioSet;

typedef struct {
    double distance;     /* m */
    double playTime;     /* s */
    uint32_t totalScore;
    uint32_t bestCombo;
    float bestDriftTime;
    uint32_t cones, crashes, nearMisses, drifts;
    uint32_t maxMult, lifetimeCredits;
} Stats;

typedef struct {
    uint32_t magic, version;
    int      credits;
    int      selected;
    uint32_t ach;
    Stats    st;
    Settings set;
    CarState cars[NUM_CARS];
    uint32_t bestScoreCar[NUM_CARS];
    AudioSet aud;
    uint32_t checksum;
} SaveData;

void save_set_path(const char *argv0);
void save_defaults(SaveData *s);
int  save_load(SaveData *s);   /* 1 = wczytano */
int  save_write(const SaveData *s);
uint32_t save_checksum(const SaveData *s);

#endif
