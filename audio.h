#ifndef AUDIO_H
#define AUDIO_H
#include "common.h"

#define AU_RATE 44100
#define AU_FRAMES 512

/* Parametry przekazywane przez grę do wątku audio (zapis pojedynczych pól – wystarczy). */
typedef struct {
    /* silnik / jazda */
    volatile float rpm, load, speed, skid, gravel, rain, limiter, timbre, pitch;
    volatile float lock;                 /* blokowanie kół przy hamowaniu 0..1 */
    volatile float shiftCut;             /* 1 gdy trwa zmiana biegu (przerwa w momencie) */
    volatile float shake;                /* drżenie po uderzeniu 0..1 */
    /* głośności magistral 0..1 */
    volatile float volMusic, volEngine, volCar, volAmb, volUi;
    /* słuchacz (kamera) i samochód w świecie – do panoramy i odległości */
    volatile float lx, lz, rx, rz;       /* pozycja kamery, wektor "w prawo" (xz) */
    volatile float cx, cz;               /* pozycja samochodu */
    volatile int engineOn, cyl, mode, track, horn, overheat, wetSurface;
    volatile int station;                /* 0 wył, 4 playlista z plików (1..3 – dawne utwory syntezowane – usunięte, traktowane jak 4) */
    volatile int carId, surf, camMode, engineType, carSpeaker, tod, hb;
    /* v1.4: hamulce, zmiana biegu, uszkodzenia (0 = sprawne .. 1 = zniszczone) */
    volatile float brake;                /* pedał hamulca 0..1 */
    volatile float dmgBody, dmgEngine, dmgGear, dmgSusp, dmgBrake, dmgAll;
    volatile float bump;                 /* siła ostatniego uderzenia zawieszenia (0..~2), patrz bumpSerial */
    volatile unsigned bumpSerial, shiftSerial;   /* liczniki zdarzeń: uderzenie zawieszenia, faktyczna zmiana biegu */
} AudioShared;
extern AudioShared g_au;

/* tryby: 0 menu, 1 jazda, 2 pauza */
enum { AM_MENU = 0, AM_PLAY = 1, AM_PAUSE = 2 };
/* kamery (jak g_cam w game.c) */
enum { CAM_CHASE = 0, CAM_FAR, CAM_HOOD, CAM_TOP, CAM_CINE };

enum {
    SFX_UI_MOVE, SFX_UI_OK, SFX_UI_BACK, SFX_BUY, SFX_ACH, SFX_BANK, SFX_LOST, SFX_BONUS,
    SFX_CRASH_S, SFX_CRASH_L, SFX_CONE, SFX_SHIFT, SFX_GRIND, SFX_POP, SFX_HB, SFX_STALL,
    SFX_START, SFX_NEAR, SFX_REPAIR, SFX_ERROR,
    SFX_HB_OFF, SFX_SWITCH, SFX_SUSP, SFX_RADIO,
    SFX_BRAKE_ON, SFX_BRAKE_OFF,                                  /* układ hamulcowy: nacisk / zwolnienie */
    SFX_DMG_TICK, SFX_DMG_RATTLE, SFX_DMG_SQUEAK, SFX_DMG_CLANK, SFX_DMG_CREAK,   /* uszkodzenia (grane przez silnik audio wg stanu auta) */
    SFX_COUNT
};

void audio_set_dir(const char *argv0);          /* przed audio_init: folder audio/ leży obok EBOOT.PBP */
void audio_init(void);
void audio_shutdown(void);
void sfx_play(int id, float vol);
void audio_mix(int16_t *out, int frames);       /* stereo, przeplot */
void audio_tables_init(void);

/* źródła dźwięku w świecie (hale, lampy) – do dźwięku otoczenia zależnego od miejsca. kind: 0 hala/maszyny, 1 lampa */
void audio_set_world_sources(const float *x, const float *z, const int *kind, int n);

/* tło i pogoda: 1 gdy wczytano nagrania (audio/ambNN.sfr, audio/rain.sfr) */
int  audio_have_ambience(void);
int  audio_have_rain(void);

/* radio / playlista */
void music_next(void);                           /* następny utwór (z efektem strojenia) */
const char *music_title(void);                   /* tytuł aktualnie granego utworu lub "" */
unsigned music_serial(void);                     /* zwiększa się przy każdej zmianie utworu */
int  music_playlist_count(void);                 /* ile utworów wczytano z audio/playlist.txt */
int  audio_have_bank(void);                      /* 1 gdy wczytano próbki silnika (audio/bank.sfb) */
uint32_t audio_underruns(void);                  /* diagnostyka strumieniowania */

#endif
