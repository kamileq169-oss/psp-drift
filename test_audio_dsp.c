/* Test DSP: odpowiedź częstotliwościowa efektu "głośniki w aucie" na czystych sinusach (włączamy audio.c, by dosięgnąć filtrów). */
#include "../src/audio.c"
static int fails = 0;
static double gain_at(double f) {
    memset(s_carBq, 0, sizeof s_carBq); s_bqInit = 0; carspeaker_init();
    int n = AU_RATE; double ein = 0, eout = 0;
    for (int i = 0; i < n; i++) {
        float x = 0.05f * sinf(TAU_F * (float)f * i / AU_RATE), y = x;
        for (int q = 0; q < NCARBQ; q++) y = bq_run(&s_carBq[q], 0, y);
        if (i > n / 2) { ein += x * x; eout += y * y; }
    }
    return sqrt(eout / ein);
}
#define EXPECT(f, lo, hi, what) do { double g = gain_at(f); double db = 20 * log10(g); printf("  %6.0f Hz: %+5.1f dB  (%s)\n", (double)(f), db, what); if (db < (lo) || db > (hi)) { fails++; printf("    FAIL: oczekiwano %+.1f..%+.1f dB\n", (double)(lo), (double)(hi)); } } while (0)
int main(void) {
    puts("odpowiedź filtrów głośników auta:");
    EXPECT(25, -20, -5, "podbas obcięty – ok. 10 dB poniżej basu 90 Hz");
    EXPECT(90, 1.5, 7, "kopnięcie basu w kabinie");
    EXPECT(380, -4.5, 0.5, "wycięcie pudła");
    EXPECT(1000, -2, 2, "środek bez zmian");
    EXPECT(2900, 0.8, 4, "obecność wokalu");
    EXPECT(12000, -6, -1.5, "góra przycięta");
    puts(fails ? "DSP FAIL" : "DSP OK"); return fails ? 1 : 0;
}
