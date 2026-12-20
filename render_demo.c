/* Renderuje pliki demo (WAV) z prawdziwego silnika audio gry – do odsłuchu bez PSP.
   gcc -O2 -std=gnu99 -Isrc -o render_demo tools/render_demo.c src/audio.c src/stream.c -lm && SFR_AUDIO_DIR=audio ./render_demo demo/ */
#include "../src/audio.h"
static int16_t *g_out; static long g_n, g_cap;
static void wavout(const char *fn) {
    FILE *f = fopen(fn, "wb"); uint32_t dl = (uint32_t)g_n * 4, sr = AU_RATE, br = sr * 4; uint16_t ch = 2, bits = 16, fmt = 1, ba = 4; uint32_t sz = 36 + dl, sixteen = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&sz, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&sixteen, 4, 1, f); fwrite(&fmt, 2, 1, f); fwrite(&ch, 2, 1, f);
    fwrite(&sr, 4, 1, f); fwrite(&br, 4, 1, f); fwrite(&ba, 2, 1, f); fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&dl, 4, 1, f); fwrite(g_out, 4, (size_t)g_n, f); fclose(f);
}
static float g_t = 0;
static void step(float sec) {            /* renderuje sec sekund przy bieżących parametrach */
    int nb = (int)(sec * AU_RATE / AU_FRAMES);
    for (int b = 0; b < nb; b++) { if (g_n + AU_FRAMES > g_cap) return; audio_mix(g_out + g_n * 2, AU_FRAMES); g_n += AU_FRAMES; g_t += (float)AU_FRAMES / AU_RATE; }
}
/* płynna zmiana rpm/speed/load w czasie */
static void ramp(float sec, float r0, float r1, float s0, float s1, float l0, float l1) {
    int nb = (int)(sec * AU_RATE / AU_FRAMES);
    for (int b = 0; b < nb; b++) { float k = (float)b / nb; g_au.rpm = r0 + (r1 - r0) * k; g_au.speed = s0 + (s1 - s0) * k; g_au.load = l0 + (l1 - l0) * k; step(AU_FRAMES / (float)AU_RATE); }
}
static void shift(float to) { g_au.shiftCut = 1; sfx_play(SFX_SHIFT, 0.6f); ramp(0.16f, g_au.rpm, to, g_au.speed, g_au.speed, 0.05f, 0.05f); g_au.shiftCut = 0; }
int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : "demo/";
    char fn[300]; audio_set_dir(NULL); audio_init();
    g_cap = AU_RATE * 70L; g_out = malloc((size_t)g_cap * 4);
    /* ---------- 1. przejazd ---------- */
    g_au.mode = AM_PLAY; g_au.station = 4; g_au.volMusic = 0.7f; g_au.volEngine = 0.8f; g_au.volCar = 0.8f; g_au.volAmb = 0.6f; g_au.volUi = 0.7f;
    g_au.carSpeaker = 1; g_au.engineType = 0; g_au.camMode = CAM_CHASE; g_au.tod = 0; g_au.cyl = 4; g_au.carId = 3; g_au.surf = 0; g_au.rx = 1;
    g_au.engineOn = 0; g_au.rpm = 0; step(1.2f);
    g_au.engineOn = 1; sfx_play(SFX_START, 0.8f); ramp(0.9f, 400, 900, 0, 0, 0.05f, 0.05f);
    ramp(2.0f, 900, 920, 0, 0, 0.05f, 0.05f);                                  /* bieg jałowy */
    ramp(1.4f, 920, 6200, 0, 14, 1.f, 1.f); shift(3900);                       /* 1 bieg */
    sfx_play(SFX_POP, 0.5f); ramp(1.7f, 3900, 6300, 14, 26, 1.f, 1.f); shift(4200);   /* 2 bieg */
    ramp(1.9f, 4200, 6400, 26, 38, 1.f, 1.f); shift(4600);                       /* 3 bieg */
    ramp(1.6f, 4600, 6500, 38, 48, 1.f, 1.f);
    g_au.limiter = 1; step(0.6f); g_au.limiter = 0;                             /* ogranicznik obrotów */
    ramp(0.3f, 6500, 5000, 48, 48, 0.f, 0.f);
    for (int i = 0; i < 4; i++) { sfx_play(SFX_POP, 0.5f); ramp(0.3f, 5000 - i * 700, 4300 - i * 700, 46 - i * 3, 44 - i * 3, 0.f, 0.f); }
    g_au.lock = 1; ramp(1.6f, 2000, 1400, 36, 6, 0.f, 0.f); g_au.lock = 0;      /* hamowanie z pisk */
    ramp(0.6f, 1400, 1800, 6, 14, 0.8f, 0.8f);
    sfx_play(SFX_HB, 0.75f); step(0.4f); g_au.skid = 0.9f; ramp(2.2f, 4500, 5600, 24, 18, 1.f, 1.f);   /* poślizg z ręcznym */
    g_au.skid = 0; sfx_play(SFX_HB_OFF, 0.7f); ramp(0.8f, 4000, 3000, 18, 20, 0.4f, 0.4f);
    sfx_play(SFX_SUSP, 0.8f); ramp(0.6f, 3000, 3200, 20, 20, 0.5f, 0.5f);
    g_au.surf = 1; ramp(2.0f, 3200, 4200, 20, 24, 0.7f, 0.7f); g_au.surf = 0;   /* żwir */
    sfx_play(SFX_CRASH_S, 0.7f); g_au.shake = 0.8f; ramp(0.8f, 3000, 2000, 24, 6, 0.f, 0.f); g_au.shake = 0;
    music_next(); ramp(2.5f, 2000, 1200, 6, 0, 0.f, 0.f);                       /* zmiana utworu w radiu */
    g_au.engineOn = 0; g_au.speed = 0; step(3.0f);                              /* zgaszenie silnika: wybieg */
    snprintf(fn, sizeof fn, "%sdemo_przejazd.wav", dir); wavout(fn); printf("%s: %.1f s\n", fn, g_n / (double)AU_RATE);
    audio_shutdown();
    /* ---------- 2. cztery samochody: ten sam przebieg obrotów ---------- */
    audio_set_dir(NULL); audio_init(); g_n = 0;
    static const int cyl[4] = { 4, 4, 2, 6 }; static const float pit[4] = { 1.f, 1.07f, 1.55f, 0.82f }; static const float tim[4] = { 0.4f, 0.4f, 0.85f, 0.1f };
    for (int c = 0; c < 4; c++) {
        g_au.mode = AM_PLAY; g_au.station = 0; g_au.volMusic = 0; g_au.volEngine = 1; g_au.volCar = 0.8f; g_au.volAmb = 0; g_au.camMode = CAM_HOOD;
        g_au.carId = c; g_au.cyl = cyl[c]; g_au.pitch = pit[c]; g_au.timbre = tim[c]; g_au.engineOn = 1; g_au.engineType = 0;
        ramp(1.0f, 900, 900, 0, 0, 0.05f, 0.05f); ramp(2.2f, 900, 6200, 0, 30, 1.f, 1.f); ramp(0.8f, 6200, 6200, 30, 30, 1.f, 1.f);
        ramp(1.0f, 6200, 1500, 30, 10, 0.f, 0.f); g_au.engineOn = 0; step(0.9f);
    }
    snprintf(fn, sizeof fn, "%sdemo_cztery_auta.wav", dir); wavout(fn); printf("%s: %.1f s\n", fn, g_n / (double)AU_RATE);
    audio_shutdown(); return 0;
}
