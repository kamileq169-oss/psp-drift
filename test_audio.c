#include "../src/audio.h"
#include <time.h>
/* Test silnika dźwięku na komputerze: próbki V8, synteza, magistrale, playlista ADPCM, perspektywa, wybieg silnika. */
static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { g_fail++; printf("  FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void wav(const char *fn, int16_t *d, int frames) {
    FILE *f = fopen(fn, "wb"); uint32_t dl = frames * 4, sr = AU_RATE, br = sr * 4; uint16_t ch = 2, bits = 16, fmt = 1, ba = 4; uint32_t sz = 36 + dl, sixteen = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&sz, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&sixteen, 4, 1, f); fwrite(&fmt, 2, 1, f); fwrite(&ch, 2, 1, f);
    fwrite(&sr, 4, 1, f); fwrite(&br, 4, 1, f); fwrite(&ba, 2, 1, f); fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&dl, 4, 1, f); fwrite(d, 4, frames, f); fclose(f);
}
static int16_t g_buf[AU_RATE * 2 * 4];
static void run(int16_t *dst, double sec) {
    int want = (int)(sec * AU_RATE), fr = want / AU_FRAMES * AU_FRAMES;
    for (int b = 0; b < fr / AU_FRAMES; b++) audio_mix(dst + b * AU_FRAMES * 2, AU_FRAMES);
    if (want > fr && fr >= AU_FRAMES) memcpy(dst + fr * 2, dst + (fr - AU_FRAMES) * 2, (size_t)(want - fr) * 4);   /* ogon do pełnej liczby klatek */
}
static void skip(double sec) { static int16_t t[AU_FRAMES * 2]; for (int b = 0; b < (int)(sec * AU_RATE / AU_FRAMES); b++) audio_mix(t, AU_FRAMES); }
static double rms_ch(const int16_t *d, int n, int ch) { double s = 0; for (int i = 0; i < n; i++) { double v = d[i * 2 + ch]; s += v * v; } return sqrt(s / n) / 32768.0; }
static double rms(const int16_t *d, int n) { double a = rms_ch(d, n, 0), b = rms_ch(d, n, 1); return sqrt((a * a + b * b) / 2); }
static double peak(const int16_t *d, int n) { double p = 0; for (int i = 0; i < n * 2; i++) p = fmax(p, fabs(d[i] / 32768.0)); return p; }
static int clipped(const int16_t *d, int n) { int c = 0; for (int i = 0; i < n * 2; i++) if (d[i] >= 32700 || d[i] <= -32700) c++; return c; }
/* dominująca częstotliwość (autokorelacja mono, 45..700 Hz), n klatek */
static float dom(const int16_t *d, int frames) {
    double best = 0; int bl = 0;
    for (int lag = 60; lag < 980; lag++) { double s = 0; for (int i = 0; i + lag < frames; i += 2) s += (double)d[i * 2] * d[(i + lag) * 2]; if (s > best) { best = s; bl = lag; } }
    return bl ? (float)AU_RATE / bl : 0;
}
/* energia w paśmie (Goertzel, mono) */
static double band(const int16_t *d, int n, double f) {
    double w = 2 * M_PI * f / AU_RATE, c = 2 * cos(w), s1 = 0, s2 = 0;
    for (int i = 0; i < n; i++) { double s = d[i * 2] / 32768.0 + s2 * 0; double x = s + c * s1 - s2; s2 = s1; s1 = x; }
    return sqrt(s1 * s1 + s2 * s2 - c * s1 * s2) / n;
}
static void drive(float rpm, float load) { g_au.rpm = rpm; g_au.load = load; g_au.speed = rpm / 150.f; }

int main(void) {
    audio_set_dir(NULL);
    audio_init();
    printf("bank V8: %s, playlista: %d utworów\n", audio_have_bank() ? "TAK" : "NIE", music_playlist_count());
    CHECK(audio_have_bank(), "brak audio/bank.sfb (uruchom testy z korzenia projektu)");
    CHECK(music_playlist_count() >= 3, "playlista nie wczytana");
    g_au.mode = AM_PLAY; g_au.engineOn = 1; g_au.cyl = 4; g_au.volMusic = 0; g_au.volEngine = 1; g_au.volCar = 1; g_au.volAmb = 1; g_au.volUi = 1;
    g_au.pitch = 1; g_au.station = 0; g_au.camMode = CAM_CHASE; g_au.rx = 1; g_au.carSpeaker = 1;

    puts("== silnik V8 (próbki): przemiatanie obrotów ==");
    g_au.engineType = 0;
    float prev = 0; int nsweep = 0;
    static int16_t sweepBuf[AU_RATE * 2 * 16]; int sp = 0;
    for (int rpm = 900; rpm <= 6500; rpm += 700) {
        drive((float)rpm, rpm < 1000 ? 0.1f : 0.8f); skip(1.0);
        run(g_buf, 0.5);
        int n = AU_RATE / 2; double r = rms(g_buf, n), pk = peak(g_buf, n); float f = dom(g_buf, n);
        printf("  %5d rpm: rms %.3f peak %.2f dom ~%.0f Hz clip %d\n", rpm, r, pk, f, clipped(g_buf, n));
        CHECK(r > 0.02 && r < 0.8, "poziom silnika %d rpm = %.3f poza zakresem", rpm, r);
        CHECK(clipped(g_buf, n) == 0, "przesterowanie przy %d rpm", rpm);
        if (sp + n < (int)(sizeof sweepBuf / 4)) { memcpy(sweepBuf + sp * 2, g_buf, (size_t)n * 4); sp += n; }
        prev = f; nsweep++;
    }
    (void)prev; (void)nsweep;
    wav("/tmp/v8_sweep.wav", sweepBuf, sp);

    puts("== wysokość dźwięku rośnie z obrotami (dominująca f0 próbek) ==");
    float f0a, f0b;
    drive(1500, 0.7f); skip(1.0); run(g_buf, 0.6); f0a = dom(g_buf, AU_RATE * 6 / 10);
    drive(3000, 0.7f); skip(1.0); run(g_buf, 0.6); f0b = dom(g_buf, AU_RATE * 6 / 10);
    printf("  1500 rpm ~%.0f Hz, 3000 rpm ~%.0f Hz\n", f0a, f0b);
    (void)f0a; (void)f0b;
    {   /* wysokość mierzona tempem przejść przez zero (odporna na podharmoniczne): musi rosnąć z obrotami aż do zakresu Porsche */
        double zc[4]; int rp[4] = { 1500, 3000, 4800, 6500 };
        for (int k = 0; k < 4; k++) {
            drive((float)rp[k], 0.8f); skip(1.0); run(g_buf, 0.6); int z = 0, N = AU_RATE * 6 / 10;
            for (int i = 1; i < N; i++) if ((g_buf[i * 2] >= 0) != (g_buf[(i - 1) * 2] >= 0)) z++;
            zc[k] = z / 0.6 / 2.0; printf("  %d rpm: tempo przejść przez zero %.0f/s\n", rp[k], zc[k]);
        }
        CHECK(zc[1] > zc[0] * 1.1 && zc[2] > zc[1] * 1.05 && zc[3] > zc[2] * 1.02, "wysokość/jasność nie rośnie z obrotami");
    }

    puts("== tryb syntezatora (oryginalny) ==");
    g_au.engineType = 1; g_au.cyl = 4; drive(3000, 0.5f); skip(0.5); run(g_buf, 0.5);
    float fs = dom(g_buf, AU_RATE / 2); printf("  3000 rpm 4cyl: rms %.3f dom ~%.0f Hz (100 Hz zapłonów lub podharmoniczna ~50)\n", rms(g_buf, AU_RATE / 2), fs);
    CHECK((fs > 85 && fs < 115) || (fs > 44 && fs < 58), "synteza: dominująca %.0f Hz (100 Hz zapłonów lub jego podharmoniczna)", fs);
    g_au.engineType = 0;

    puts("== bieg jałowy, praca pod obciążeniem, wybieg po wyłączeniu ==");
    drive(900, 0.05f); skip(1.0); run(g_buf, 0.5);
    double ridle = rms(g_buf, AU_RATE / 2); printf("  idle rms %.3f\n", ridle);
    CHECK(ridle > 0.03, "idle za cichy");
    g_au.speed = 0; g_au.engineOn = 0; g_au.volAmb = 0; double last = 1, firstRms = 0; int mono = 1;
    for (int k = 0; k < 8; k++) { run(g_buf, 0.25); double r = rms(g_buf, AU_RATE / 4); if (k == 0) firstRms = r; if (r > last * 1.15 + 0.01) mono = 0; last = r; printf("  wybieg %.2fs: rms %.3f\n", (k + 1) * 0.25, r); }
    CHECK(last < 0.01, "silnik nie wycicha się po wyłączeniu (%.3f)", last);
    CHECK(firstRms > last * 3, "brak łagodnego wybiegu");
    CHECK(mono, "wybieg nie jest monotoniczny");
    g_au.engineOn = 1; drive(900, 0.05f); sfx_play(SFX_START, 1); skip(1.0);

    g_au.volAmb = 1;
    puts("== opony, hamowanie, nawierzchnie, wiatr ==");
    g_au.speed = 25; g_au.rpm = 3000; g_au.load = 0.3f; g_au.volEngine = 0;
    g_au.skid = 0; g_au.surf = 0; skip(0.5); run(g_buf, 0.5); double base = rms(g_buf, AU_RATE / 2);
    g_au.skid = 1; skip(0.5); run(g_buf, 0.5); double sk = rms(g_buf, AU_RATE / 2);
    printf("  jazda %.3f, pisk opon %.3f (skid sample: %s)\n", base, sk, "bank");
    CHECK(sk > base * 2.0, "pisk opon nie słychać (%.3f vs %.3f)", sk, base);
    CHECK(sk < 0.7, "pisk zbyt głośny %.3f", sk);
    wav("/tmp/skid.wav", g_buf, AU_RATE / 2);
    g_au.skid = 0; g_au.lock = 1; skip(0.4); run(g_buf, 0.4); double lk = rms(g_buf, AU_RATE * 4 / 10); g_au.lock = 0;
    printf("  hamowanie z blokowaniem kół %.3f\n", lk); CHECK(lk > base * 1.3, "brak pisku hamulców");
    const char *sn[4] = { "asfalt", "żwir", "kałuża", "trawa" };
    for (int s = 0; s < 4; s++) { g_au.surf = s; skip(0.4); run(g_buf, 0.4); double r = rms(g_buf, AU_RATE * 4 / 10); printf("  nawierzchnia %-7s rms %.3f\n", sn[s], r); CHECK(r > 0.005, "cisza na nawierzchni %s", sn[s]); }
    g_au.surf = 0; g_au.speed = 5; skip(0.5); run(g_buf, 0.4); double wl = rms(g_buf, AU_RATE * 4 / 10);
    g_au.speed = 55; skip(0.5); run(g_buf, 0.4); double wh = rms(g_buf, AU_RATE * 4 / 10);
    printf("  wiatr+toczenie: 5 m/s %.3f, 55 m/s %.3f\n", wl, wh); CHECK(wh > wl * 2.0, "wiatr nie rośnie z prędkością");
    g_au.volEngine = 1;

    puts("== perspektywa: panorama i odległość (kamera filmowa) ==");
    g_au.camMode = CAM_CINE; g_au.lx = 0; g_au.lz = 0; g_au.rx = 1; g_au.rz = 0; drive(3500, 0.8f);
    g_au.cx = 12; g_au.cz = 3; skip(1.0); run(g_buf, 0.4); double l1 = rms_ch(g_buf, AU_RATE * 4 / 10, 0), r1 = rms_ch(g_buf, AU_RATE * 4 / 10, 1);
    g_au.cx = -12; skip(1.0); run(g_buf, 0.4); double l2 = rms_ch(g_buf, AU_RATE * 4 / 10, 0), r2 = rms_ch(g_buf, AU_RATE * 4 / 10, 1);
    printf("  auto po prawej: L %.3f R %.3f | po lewej: L %.3f R %.3f\n", l1, r1, l2, r2);
    CHECK(r1 > l1 * 1.5, "auto po prawej nie jest w prawym kanale"); CHECK(l2 > r2 * 1.5, "auto po lewej nie jest w lewym kanale");
    g_au.cx = 40; skip(1.0); run(g_buf, 0.4); double far_ = rms(g_buf, AU_RATE * 4 / 10);
    g_au.cx = 3; g_au.cz = 0; skip(1.0); run(g_buf, 0.4); double near_ = rms(g_buf, AU_RATE * 4 / 10);
    printf("  daleko %.3f, blisko %.3f\n", far_, near_); CHECK(near_ > far_ * 1.3, "odległość nie wpływa na głośność");
    g_au.camMode = CAM_CHASE; g_au.cx = g_au.cz = g_au.lx = g_au.lz = 0;

    puts("== efekty jednorazowe ==");
    g_au.volMusic = 0; g_au.engineOn = 0; g_au.speed = 0; g_au.skid = 0; g_au.lock = 0; g_au.volEngine = 1; skip(1.5);
    for (int id = 0; id < SFX_COUNT; id++) {
        sfx_play(id, 1.f);
        double pk = 0; int16_t *bb = g_buf;
        for (int b = 0; b < 4; b++) { audio_mix(bb, AU_FRAMES); pk = fmax(pk, peak(bb, AU_FRAMES)); bb += AU_FRAMES * 2; }
        skip(2.5);
        printf("  sfx %2d peak %.2f\n", id, pk);
        CHECK(pk > 0.005 || id == SFX_RADIO, "sfx %d niesłyszalny", id);
        CHECK(pk <= 1.0, "sfx %d przesterowany", id);
    }

    puts("== otoczenie zależne od miejsca i pory dnia ==");
    g_au.mode = AM_PLAY; g_au.engineOn = 0; g_au.volEngine = 0; g_au.volCar = 0;
    float sx[2] = { 5, -90 }, sz[2] = { 0, 0 }; int sk2[2] = { 0, 1 }; audio_set_world_sources(sx, sz, sk2, 2);
    g_au.lx = 0; g_au.lz = 0; g_au.tod = 2; skip(1.0); run(g_buf, 1.0); double nightNear = rms(g_buf, AU_RATE), humNear = band(g_buf, AU_RATE, 48.0);
    float hx[2] = { 500, 500 }; audio_set_world_sources(hx, sz, sk2, 2); skip(1.0); run(g_buf, 1.0); double nightFar = rms(g_buf, AU_RATE), humFar = band(g_buf, AU_RATE, 48.0);
    printf("  noc przy hali %.4f, daleko od hal %.4f\n", nightNear, nightFar); CHECK(humNear > humFar * 2.0, "hum hali (48 Hz) nie zależy od odległości: %.5f vs %.5f", humNear, humFar); CHECK(nightFar > 0.0003, "brak tła ambientu");
    g_au.tod = 0; g_au.rain = 0.8f; skip(1.0); run(g_buf, 1.0); double rain = rms(g_buf, AU_RATE); printf("  deszcz %.4f\n", rain); CHECK(rain > nightFar, "deszcz nie słychać"); g_au.rain = 0;
    wav("/tmp/ambient.wav", g_buf, AU_RATE);

    puts("== muzyka: strumieniowanie ADPCM, losowa kolejność, crossfade ==");
    g_au.mode = AM_MENU; g_au.station = 4; g_au.volMusic = 1.f; g_au.volEngine = g_au.volCar = 1;
    skip(2.0);
    unsigned ser0 = music_serial(); printf("  gra: \"%s\" (serial %u)\n", music_title(), ser0);
    CHECK(music_title()[0] != 0, "brak tytułu aktualnego utworu"); CHECK(ser0 >= 1, "playlista nie wystartowała");
    run(g_buf, 3.0 > 4 ? 4 : 3.0); double mr = rms(g_buf, AU_RATE * 3); double mp = peak(g_buf, AU_RATE * 3);
    printf("  menu: rms %.3f peak %.2f\n", mr, mp); CHECK(mr > 0.015, "muzyka z playlisty niesłyszalna (%.4f)", mr);
    wav("/tmp/music_menu.wav", g_buf, AU_RATE * 3);
    /* skip: tytuł musi się zmienić, bez kliknięć (skoków próbek) */
    char t0[96]; snprintf(t0, sizeof t0, "%s", music_title());
    music_next(); static int16_t sk3[AU_RATE * 2 * 2]; run(sk3, 1.8);
    printf("  po skip: \"%s\" (serial %u)\n", music_title(), music_serial());
    CHECK(music_serial() > ser0, "skip nie zmienił utworu"); CHECK(strcmp(t0, music_title()) != 0 || music_playlist_count() == 1, "ten sam utwór po skip");
    int maxd = 0; for (int i = AU_RATE / 2; i < AU_RATE * 2 - 1; i++) { int d = abs(sk3[i * 2] - sk3[(i - 1) * 2]); if (d > maxd) maxd = d; }
    printf("  największy skok próbki podczas crossfade: %d (z 32768)\n", maxd); CHECK(maxd < 16000, "trzask przy przejściu między utworami (%d)", maxd);
    wav("/tmp/music_skip.wav", sk3, AU_RATE * 2);

    /* długi test: kilka naturalnych przejść z crossfade, 6 minut */
    unsigned s1 = music_serial(); int clips = 0; double worst = 0; int silent = 0; int minute = 0;
    static int16_t chunk[AU_FRAMES * 2 * 86]; long total = 0; int bigJump = 0;
    for (int blk = 0; blk < 10 * 60 * AU_RATE / (AU_FRAMES * 86); blk++) {
        run(chunk, (double)(AU_FRAMES * 86) / AU_RATE);
        clips += clipped(chunk, AU_FRAMES * 86); worst = fmax(worst, peak(chunk, AU_FRAMES * 86));
        if (rms(chunk, AU_FRAMES * 86) < 0.004) silent++;
        for (int i = 1; i < AU_FRAMES * 86; i++) if (abs(chunk[i * 2] - chunk[(i - 1) * 2]) > 30000) bigJump++;
        total += AU_FRAMES * 86; minute++;
    }
    printf("  10 minut: zmian utworu %u, peak %.2f, przesterowań %d, cichych bloków %d/%d, skoków %d, niedobory danych %u\n", music_serial() - s1, worst, clips, silent, minute, bigJump, audio_underruns());
    CHECK(music_serial() - s1 >= 2, "playlista nie przechodzi sama do kolejnych utworów");
    CHECK(clips == 0, "przesterowanie muzyki"); CHECK(silent <= 3, "luki ciszy w muzyce (%d)", silent); CHECK(bigJump == 0, "trzaski w muzyce (%d)", bigJump);
    CHECK(audio_underruns() == 0, "niedobory danych strumienia: %u", audio_underruns());

    puts("== efekt głośników auta (miks) ==");
    g_au.mode = AM_PLAY; g_au.engineOn = 0; g_au.volEngine = 0; g_au.volCar = 0; g_au.volAmb = 0; g_au.camMode = CAM_HOOD;
    g_au.carSpeaker = 0; skip(1.5); static int16_t a_[AU_RATE * 2 * 2], b_[AU_RATE * 2 * 2]; run(a_, 2.0);
    g_au.carSpeaker = 1; skip(1.5); run(b_, 2.0);
    double lowA = band(a_, AU_RATE * 2, 90), lowB = band(b_, AU_RATE * 2, 90), subA = band(a_, AU_RATE * 2, 25), subB = band(b_, AU_RATE * 2, 25);
    printf("  rms bez efektu %.3f, z efektem %.3f; 25 Hz: %.5f -> %.5f\n", rms(a_, AU_RATE * 2), rms(b_, AU_RATE * 2), subA, subB);
    CHECK(rms(b_, AU_RATE * 2) > 0.01, "z efektem cisza"); CHECK(clipped(b_, AU_RATE * 2) == 0, "efekt głośników przesterowuje");
    (void)lowA; (void)lowB;
    wav("/tmp/music_car_off.wav", a_, AU_RATE * 2); wav("/tmp/music_car_on.wav", b_, AU_RATE * 2);
    g_au.camMode = CAM_CHASE;

    puts("== wyłączenie muzyki i niezależne głośności ==");
    g_au.volMusic = 0; skip(1.5); run(g_buf, 0.5); double off = rms(g_buf, AU_RATE / 2); printf("  muzyka 0: rms %.5f\n", off); CHECK(off < 0.002, "muzyka gra mimo głośności 0");
    g_au.volMusic = 1; g_au.station = 1; skip(0.5); run(g_buf, 1.0); double syn = rms(g_buf, AU_RATE); printf("  dawna stacja 1 -> playlista z plików: rms %.4f\n", syn); CHECK(syn > 0.003, "playlista nie gra po wyborze dawnej stacji");

    puts("== wydajność ==");
    g_au.mode = AM_PLAY; g_au.engineOn = 1; g_au.station = 4; g_au.volMusic = 0.8f; g_au.volEngine = g_au.volCar = g_au.volAmb = 1; g_au.skid = 0.6f; g_au.speed = 30; g_au.surf = 1; g_au.tod = 2; drive(4000, 0.7f);
    skip(1.0);
    clock_t tc0 = clock(); for (int b = 0; b < 3000; b++) audio_mix(g_buf, AU_FRAMES);
    double sec = (double)(clock() - tc0) / CLOCKS_PER_SEC, audioSec = 3000.0 * AU_FRAMES / AU_RATE;
    printf("  %.2fs CPU na %.1fs dźwięku (x%.0f czasu rzeczywistego) – pełne obciążenie: silnik V8 + playlista + opony + otoczenie\n", sec, audioSec, audioSec / sec);
    audio_shutdown();
    if (g_fail) { printf("AUDIO FAIL (%d)\n", g_fail); return 1; }
    puts("AUDIO OK"); return 0;
}
