#include "../src/game.h"
#include "../src/audio.h"
#include <time.h>
int main(int argc, char **argv) {
    system("rm -rf gsave && mkdir -p gsave");
    if (!getenv("SFR_AUDIO_DIR")) setenv("SFR_AUDIO_DIR", "audio", 1);      /* prawdziwe pliki audio z korzenia projektu */
    static int16_t abuf[AU_FRAMES * 2]; long clipped = 0, audioFrames = 0; double peakA = 0; unsigned titles = 0, lastSer = 0;
    game_init("./gsave/EBOOT.PBP");
    uint32_t s = 7; unsigned prev = 0; int frames = 0;
    unsigned all[] = { B_CROSS, B_CIRCLE, B_SQUARE, B_TRIANGLE, B_L, B_R, B_START, B_SELECT, B_UP, B_DOWN, B_LEFT, B_RIGHT };
    int total = argc > 1 ? atoi(argv[1]) : 40000;
    unsigned held = 0;
    int mode = 0;
    for (frames = 0; frames < total; frames++) {
        /* faza 1: losowe klikanie po menu; faza 2: jazda z gazem i driftem */
        if (frames % 900 == 0) mode = (frames / 900) % 3;
        if (frames % 6 == 0) {
            held = 0;
            if (mode == 0) { for (int i = 0; i < 12; i++) if (rng_f(&s) < 0.12f) held |= all[i]; }
            else { held = B_CROSS; if (rng_f(&s) < 0.5f) held |= (rng_f(&s) < 0.5f ? B_LEFT : B_RIGHT); if (rng_f(&s) < 0.25f) held |= B_TRIANGLE; if (rng_f(&s) < 0.1f) held |= B_CIRCLE; if (rng_f(&s) < 0.1f) held |= B_R; if (rng_f(&s) < 0.06f) held |= B_L; if (rng_f(&s) < 0.02f) held |= B_SELECT; if (rng_f(&s) < 0.3f) held |= B_SQUARE; if (mode == 2 && rng_f(&s) < 0.004f) held |= B_START; }
            if (mode == 1 && frames % 900 < 30) held = B_CROSS | B_CROSS; 
        }
        Pad p; p.held = held; p.pressed = held & ~prev; prev = held;
        p.stickX = (mode != 0) ? sinf(frames * 0.02f) : 0; p.stickY = 0;
        float dt = (frames % 50 == 0) ? 0.05f : 1.f / 30.f;
        game_frame(&p, dt);
        /* audio w tym samym tempie co gra: ~dt sekund dźwięku na klatkę */
        int nb = (int)(dt * AU_RATE / AU_FRAMES + 0.5f); if (nb < 1) nb = 1;
        for (int k = 0; k < nb; k++) {
            audio_mix(abuf, AU_FRAMES); audioFrames += AU_FRAMES;
            for (int i = 0; i < AU_FRAMES * 2; i++) { double v = abuf[i] / 32768.0; if (fabs(v) > peakA) peakA = fabs(v); if (abuf[i] >= 32700 || abuf[i] <= -32700) clipped++; }
        }
        if (music_serial() != lastSer) { lastSer = music_serial(); titles++; }
    }
    int plc = music_playlist_count(), bank = audio_have_bank(); unsigned und = audio_underruns();
    game_shutdown();
    printf("audio: %.0f s zmiksowane, peak %.2f, próbek blisko przesterowania %ld, zmian utworu %u, niedobory strumienia %u, playlista %d, bank V8 %d\n", audioFrames / (double)AU_RATE, peakA, clipped, titles, und, plc, bank);
    if (clipped > audioFrames / 2000) { puts("ZA DUZO PRZESTEROWAN"); return 1; }
    printf("OK %d frames\n", frames);
    return 0;
}
