#include "../src/audio.h"
/* v1.4: klakson, zmiana biegu, hamulce, uszkodzenia (stopniowanie), piasek/trawa, radio, silnik do wysokich obrotów. */
static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { g_fail++; printf("  FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)
static void wav(const char *fn, int16_t *d, int frames) {
    FILE *f = fopen(fn, "wb"); uint32_t dl = frames * 4, sr = AU_RATE, br = sr * 4, sz = 36 + dl, sx = 16; uint16_t ch = 2, bits = 16, fmt = 1, ba = 4;
    fwrite("RIFF", 1, 4, f); fwrite(&sz, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&sx, 4, 1, f); fwrite(&fmt, 2, 1, f); fwrite(&ch, 2, 1, f);
    fwrite(&sr, 4, 1, f); fwrite(&br, 4, 1, f); fwrite(&ba, 2, 1, f); fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&dl, 4, 1, f); fwrite(d, 4, frames, f); fclose(f);
}
static int16_t *g_out; static int g_n;
static void run(double sec) { int b = (int)(sec * AU_RATE) / AU_FRAMES; for (int i = 0; i < b; i++) { audio_mix(g_out + g_n * 2, AU_FRAMES); g_n += AU_FRAMES; } }
static double seg_rms(int a, int n) { double s = 0; for (int i = a * 2; i < (a + n) * 2; i++) { double v = g_out[i] / 32768.0; s += v * v; } return sqrt(s / (2.0 * n)); }
static int clips(int a, int n) { int c = 0; for (int i = a * 2; i < (a + n) * 2; i++) if (g_out[i] >= 32700 || g_out[i] <= -32700) c++; return c; }
static double sec(double s) { return s; }
int main(int argc, char **argv) {
    const char *outdir = argc > 1 ? argv[1] : "/tmp";
    audio_set_dir(NULL); audio_init();
    g_out = malloc((size_t)AU_RATE * 4 * 200); char fn[300];
    g_au.mode = AM_PLAY; g_au.engineOn = 1; g_au.cyl = 4; g_au.volMusic = 0; g_au.volEngine = 0.8f; g_au.volCar = 0.8f; g_au.volAmb = 0.6f; g_au.volUi = 0.7f;
    g_au.pitch = 1; g_au.station = 0; g_au.camMode = CAM_CHASE; g_au.rx = 1; g_au.carSpeaker = 1; g_au.tod = 0; g_au.engineType = 0;
    g_au.cx = 0; g_au.cz = 3; g_au.lx = 0; g_au.lz = 0;
    int a;

    puts("== silnik: rozbieg 900 -> 7000 obr/min pod gazem ==");
    g_n = 0; a = 0;
    for (int i = 0; i < 400; i++) { float r = 900 + (7000 - 900) * i / 399.f; g_au.rpm = r; g_au.load = 0.9f; g_au.speed = r / 150; if (r > 6800) g_au.limiter = 1; run(0.02); }
    g_au.limiter = 0; for (int i = 0; i < 100; i++) { float r = 7000 - 5500 * i / 99.f; g_au.rpm = r; g_au.load = 0.05f; run(0.02); }
    printf("  rms %.3f clip %d\n", seg_rms(0, g_n), clips(0, g_n)); CHECK(clips(0, g_n) == 0, "clipping silnika");
    snprintf(fn, sizeof fn, "%s/v14_engine_sweep.wav", outdir); wav(fn, g_out, g_n);

    puts("== klakson ==");
    g_n = 0; g_au.rpm = 900; g_au.load = 0.1f; g_au.speed = 0; run(0.5);
    int h0 = g_n; g_au.horn = 1; run(1.5); int h1 = g_n; g_au.horn = 0; run(1.0);
    double hr = seg_rms(h0 + AU_RATE / 2, AU_RATE / 2), er = seg_rms(0, AU_RATE / 2), tail = seg_rms(h1 + AU_RATE * 8 / 10, AU_RATE / 5);
    printf("  silnik %.3f, klakson %.3f, po puszczeniu (0.8-1.0s) %.3f, clip %d\n", er, hr, tail, clips(0, g_n));
    CHECK(hr > er * 1.5 && hr < 0.5, "poziom klaksonu"); CHECK(tail < er * 1.4, "klakson nie wycicha po puszczeniu"); CHECK(clips(0, g_n) == 0, "clipping klaksonu");
    snprintf(fn, sizeof fn, "%s/v14_horn.wav", outdir); wav(fn, g_out, g_n);
    g_n = 0; run(0.3); g_au.horn = 1; run(0.12); g_au.horn = 0; run(0.8);                       /* krótkie stuknięcie */
    CHECK(clips(0, g_n) == 0, "clipping krótkiego klaksonu");
    snprintf(fn, sizeof fn, "%s/v14_horn_tap.wav", outdir); wav(fn, g_out, g_n);

    puts("== zmiana biegu: stuk dopiero przy wejściu biegu ==");
    g_n = 0; g_au.rpm = 4000; g_au.load = 0.8f; g_au.speed = 25; g_au.shiftCut = 0; run(1.0);
    int s0 = g_n; g_au.shiftSerial++; g_au.shiftCut = 1; run(0.28);
    int s1 = g_n; g_au.shiftCut = 0; run(0.5);
    double pre = seg_rms(s0 + 2000, AU_RATE * 2 / 10), post = seg_rms(s1, AU_RATE / 10);
    printf("  w trakcie przerwy %.3f, w chwili wejścia %.3f\n", pre, post);
    snprintf(fn, sizeof fn, "%s/v14_shift.wav", outdir); wav(fn, g_out, g_n);

    puts("== hamulce: delikatne muśnięcie nie gra, mocne hamowanie tak ==");
    g_n = 0; g_au.rpm = 2500; g_au.load = 0.1f; g_au.speed = 25; g_au.brake = 0.3f; run(1.0);
    double soft = seg_rms(0, g_n);
    int b0 = g_n; g_au.brake = 0.9f; run(0.3); int b1 = g_n; g_au.brake = 0; run(0.6);
    printf("  muśnięcie rms %.3f, mocne hamowanie (pierwsze 0.3s) %.3f\n", soft, seg_rms(b0, b1 - b0));
    snprintf(fn, sizeof fn, "%s/v14_brake.wav", outdir); wav(fn, g_out, g_n);

    puts("== uszkodzenia: 100% / 55% / 15% zdrowia ==");
    double lv[3]; float dm[3] = { 0.f, 0.45f, 0.85f };
    g_au.brake = 0;
    for (int k = 0; k < 3; k++) {
        g_n = 0; g_au.dmgBody = g_au.dmgEngine = g_au.dmgGear = g_au.dmgSusp = g_au.dmgBrake = g_au.dmgAll = dm[k];
        g_au.rpm = 3000; g_au.load = 0.5f; g_au.speed = 22; g_au.engineOn = 1;
        for (int i = 0; i < 160; i++) { if (i % 12 == 5) { g_au.bump = 0.7f; g_au.bumpSerial++; } run(0.05); }
        g_au.brake = 0.8f; run(0.4); g_au.brake = 0; run(0.4);
        lv[k] = seg_rms(0, g_n); printf("  uszkodzenie %.0f%%: rms %.4f clip %d\n", dm[k] * 100, lv[k], clips(0, g_n));
        snprintf(fn, sizeof fn, "%s/v14_damage_%d.wav", outdir, k); wav(fn, g_out, g_n);
        CHECK(clips(0, g_n) == 0, "clipping przy uszkodzeniu");
    }
    CHECK(lv[1] > lv[0] * 1.01 && lv[2] > lv[1] * 1.01, "dźwięk uszkodzeń nie narasta ze stanem auta (%.4f %.4f %.4f)", lv[0], lv[1], lv[2]);
    g_au.dmgBody = g_au.dmgEngine = g_au.dmgGear = g_au.dmgSusp = g_au.dmgBrake = g_au.dmgAll = 0;

    puts("== piasek i trawa ==");
    for (int k = 0; k < 2; k++) {
        g_n = 0; g_au.surf = k == 0 ? 1 : 3; g_au.gravel = 1; g_au.rpm = 3000; g_au.load = 0.5f; g_au.volEngine = 0;
        g_au.speed = 5; run(1.5); int x0 = g_n; g_au.speed = 30; run(1.5);
        double lo = seg_rms(0, x0), hi = seg_rms(x0 + AU_RATE / 4, g_n - x0 - AU_RATE / 4);
        printf("  %s: wolno %.4f, szybko %.4f\n", k ? "trawa" : "piasek", lo, hi); CHECK(hi > lo * 1.3, "głośność nawierzchni nie rośnie z prędkością");
        snprintf(fn, sizeof fn, "%s/v14_%s.wav", outdir, k ? "grass" : "sand"); wav(fn, g_out, g_n);
    }
    g_au.surf = 0; g_au.gravel = 0; g_au.volEngine = 0.8f;

    puts("== radio: szum tylko przy przełączeniu ==");
    g_au.mode = AM_PLAY; g_au.volMusic = 0.7f; g_au.station = 4; g_au.speed = 0; g_au.rpm = 900; run(1.0); g_n = 0;
    run(1.0); int r0 = g_n; music_next(); run(1.2);
    printf("  przed %.3f, po przełączeniu %.3f, clip %d\n", seg_rms(0, r0), seg_rms(r0, AU_RATE), clips(0, g_n));
    snprintf(fn, sizeof fn, "%s/v14_radio.wav", outdir); wav(fn, g_out, g_n);

    puts("== tło: dzień / noc / deszcz ==");
    g_au.volMusic = 0; g_au.volEngine = 0; g_au.volCar = 0; g_au.volAmb = 0.6f; g_au.engineOn = 0;
    for (int k = 0; k < 3; k++) {
        g_au.tod = k == 1 ? 2 : 0; g_au.rain = k == 2 ? 1.f : 0.f; g_n = 0; run(12.0);
        printf("  %s: rms %.4f\n", k == 0 ? "dzień" : (k == 1 ? "noc" : "deszcz"), seg_rms(AU_RATE * 6, AU_RATE * 5));
    }
    printf("ambience:%d rain:%d bank:%d\n", audio_have_ambience(), audio_have_rain(), audio_have_bank());
    (void)sec; (void)a;
    puts(g_fail ? "V14 FAIL" : "V14 OK"); return g_fail != 0;
}
