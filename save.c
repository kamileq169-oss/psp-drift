#include "save.h"
#include <stddef.h>
#ifdef SFR_PSP
#include <pspiofilemgr.h>
#endif

#define SAVE_MAGIC 0x53465232u
#define SAVE_VER 4u
#define SAVE_VER_V3 3u     /* poprzednia wersja: bez AudioSet – wczytujemy i uzupełniamy domyślnymi */

static char g_path[300] = "save.dat";
static char g_alt[300] = "";

void save_set_path(const char *argv0) {
    if (!argv0) return;
    const char *slash = strrchr(argv0, '/');
    if (slash) {
        size_t n = (size_t)(slash - argv0 + 1);
        if (n < sizeof g_path - 16) { memcpy(g_path, argv0, n); strcpy(g_path + n, "save.dat"); }
    }
#ifdef SFR_PSP
    strcpy(g_alt, "ms0:/PSP/SAVEDATA/SFRIDE00/save.dat");
#endif
}

void save_defaults(SaveData *s) {
    memset(s, 0, sizeof *s);
    s->magic = SAVE_MAGIC; s->version = SAVE_VER;
    s->credits = 600;
    s->selected = 0;
    for (int i = 0; i < NUM_CARS; i++) carstate_default(&s->cars[i], i);
    s->set.gearMode = 1; s->set.assist = 1; s->set.timeOfDay = 1; s->set.weather = 0;
    s->set.music = 4; s->set.musicVol = 7; s->set.sfxVol = 8; s->set.mph = 0; s->set.showFps = 0;
    s->set.camDefault = 0; s->set.steerSens = 3; s->set.skid = 1; s->set.particles = 1;
    s->aud.engineVol = 8; s->aud.ambVol = 6; s->aud.uiVol = 7; s->aud.engineType = 0; s->aud.carSpeaker = 1;
}

/* zabezpieczenie przed uszkodzonymi lub nietypowymi wartościami */
static void sanitize(SaveData *s) {
    Settings *t = &s->set; AudioSet *a = &s->aud;
    if (t->music < 0 || t->music > 4) t->music = 4;
    if (t->music >= 1 && t->music <= 3) t->music = 4;           /* dawne stacje syntezowane usunięto */
    t->musicVol = t->musicVol < 0 ? 0 : (t->musicVol > 10 ? 10 : t->musicVol);
    t->sfxVol = t->sfxVol < 0 ? 0 : (t->sfxVol > 10 ? 10 : t->sfxVol);
    a->engineVol = a->engineVol < 0 ? 0 : (a->engineVol > 10 ? 10 : a->engineVol);
    a->ambVol = a->ambVol < 0 ? 0 : (a->ambVol > 10 ? 10 : a->ambVol);
    a->uiVol = a->uiVol < 0 ? 0 : (a->uiVol > 10 ? 10 : a->uiVol);
    a->engineType = a->engineType ? 1 : 0; a->carSpeaker = a->carSpeaker ? 1 : 0;
}

uint32_t save_checksum(const SaveData *s) {
    const uint8_t *p = (const uint8_t *)s;
    size_t n = sizeof *s - sizeof s->checksum;
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}

static int try_read(const char *path, SaveData *out) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    SaveData tmp; memset(&tmp, 0, sizeof tmp);
    /* wersja 3 nie miała AudioSet: rozmiar pliku = offset(aud) + 4 (suma kontrolna), początek struktury jest identyczny */
    const size_t v3size = offsetof(SaveData, aud) + sizeof(uint32_t);
    uint8_t raw[sizeof(SaveData)];
    size_t r = fread(raw, 1, sizeof raw, f);
    fclose(f);
    if (r == sizeof tmp) {
        memcpy(&tmp, raw, sizeof tmp);
        if (tmp.magic != SAVE_MAGIC || tmp.version != SAVE_VER) return 0;
        if (tmp.checksum != save_checksum(&tmp)) return 0;
    } else if (r == v3size) {
        uint32_t sum, h = 2166136261u;
        size_t n = offsetof(SaveData, aud);
        for (size_t i = 0; i < n; i++) { h ^= raw[i]; h *= 16777619u; }
        memcpy(&sum, raw + n, 4);
        memcpy(&tmp, raw, n);
        if (tmp.magic != SAVE_MAGIC || tmp.version != SAVE_VER_V3 || sum != h) return 0;
        SaveData def; save_defaults(&def);
        tmp.aud = def.aud; tmp.version = SAVE_VER;
        tmp.set.music = 4;                      /* nowa funkcja: playlista – gracz może wrócić do utworów syntezowanych w Ustawieniach */
    } else return 0;
    if (tmp.selected < 0 || tmp.selected >= NUM_CARS || !tmp.cars[tmp.selected].owned) return 0;
    sanitize(&tmp);
    *out = tmp;
    return 1;
}

int save_load(SaveData *s) {
    if (try_read(g_path, s)) return 1;
    if (g_alt[0] && try_read(g_alt, s)) return 1;
    return 0;
}

static int try_write(const char *path, const SaveData *s) {
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    size_t w = fwrite(s, 1, sizeof *s, f);
    fclose(f);
    return w == sizeof *s;
}

int save_write(const SaveData *s) {
    SaveData t = *s;
    t.magic = SAVE_MAGIC; t.version = SAVE_VER;
    t.checksum = save_checksum(&t);
    if (try_write(g_path, &t)) return 1;
#ifdef SFR_PSP
    sceIoMkdir("ms0:/PSP/SAVEDATA/SFRIDE00", 0777);
    if (g_alt[0] && try_write(g_alt, &t)) return 1;
#endif
    return 0;
}
