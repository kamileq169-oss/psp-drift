#ifndef CARS_H
#define CARS_H
#include "common.h"

#define NUM_CARS 4
#define NUM_TUNE 8
#define MAX_TUNE_LVL 3
#define NUM_PARTS 5   /* 0 nadwozie 1 silnik 2 skrzynia 3 zawieszenie 4 hamulce */

enum { DRV_FWD = 0, DRV_RWD = 1, DRV_AWD = 2 };
enum { T_ENGINE, T_CLUTCH, T_GEARBOX, T_DIFF, T_SUSP, T_BRAKES, T_TIRES, T_COOLING };

/* parametry generatora nadwozia (patrz model.c) */
typedef struct {
    float zf, zr;            /* przód / tył (nadwozie) */
    float hw;                /* pół szerokości */
    float zAxF, zAxR;        /* osie */
    float yBot, yHood, yBelt, yDeck, yRoof;
    float zWsBase, zRoofF, zRoofR, zRearEnd;
    float cabW;              /* pół szerokości dachu */
    float noseDrop;          /* opadanie przodu */
    int   lamp;              /* 0 prostokątne 1 okrągłe 2 skośne */
    int   notch;             /* 1 = sedan/coupe z bagażnikiem */
    float wheelR, wheelW;
    float bonnetLen;         /* nieużywane */
    int   boxy;              /* 1 = pudełkowaty (126p) */
    float crown;             /* wypukłość dachu/maski/klapy (m) */
    float bulge;             /* wybrzuszenie boków (m) */
} BodyParams;

typedef struct {
    const char *name;
    const char *info;
    int price;
    int drive;
    float mass, wheelbase, cgFront, cgHeight, track;
    float iz;
    float torque;            /* Nm szczyt */
    float curve[9];          /* znormalizowana charakterystyka co 1000 rpm (0..8000) */
    float idle, redline;
    int   ngears;
    float gear[6];
    float finalDrive;
    float wheelR;
    float cdA;
    float mu;
    float brake;             /* N */
    float steerMax;          /* rad */
    float engineInertia;
    int   cyl;               /* liczba cylindrów (dźwięk) */
    float audioPitch;        /* mnożnik tonu silnika */
    uint32_t stockColor;
    BodyParams body;
} CarDef;

typedef struct {
    uint8_t owned;
    uint8_t tune[NUM_TUNE];
    uint8_t color, rimStyle, rimColor, spoiler, lowered, stripes, neon, lip, tint;
    float   health[NUM_PARTS];   /* 0..100 */
} CarState;

extern const CarDef g_cars[NUM_CARS];

#define NUM_PAINTS 14
extern const uint32_t g_paints[NUM_PAINTS];
extern const char *g_paintNames[NUM_PAINTS];
#define NUM_RIMCOL 6
extern const uint32_t g_rimColors[NUM_RIMCOL];
extern const char *g_rimColorNames[NUM_RIMCOL];
extern const char *g_rimStyleNames[4];
extern const char *g_spoilerNames[4];
extern const char *g_stripeNames[4];
extern const char *g_neonNames[5];
extern const uint32_t g_neonColors[5];
extern const char *g_tuneNames[NUM_TUNE];
extern const char *g_tuneInfo[NUM_TUNE];
extern const char *g_partNames[NUM_PARTS];

int  tune_price(int car, int cat, int nextLevel);   /* cena podniesienia na poziom nextLevel (1..3) */
int  repair_price(int car, const CarState *cs);
void carstate_default(CarState *cs, int carIndex);
float cs_condition(const CarState *cs);             /* średnia kondycja 0..100 */

#endif
