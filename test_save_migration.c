/* Zapis w starym formacie (v3, bez ustawień audio) musi się wczytać bez utraty postępów. */
#include <stddef.h>
#include "../src/save.h"
static int fails = 0;
#define CHECK(c, m) do { if (!(c)) { fails++; printf("FAIL: %s\n", m); } } while (0)
int main(void) {
    save_set_path(NULL);
    SaveData d; save_defaults(&d);
    d.credits = 12345; d.selected = 0; d.set.musicVol = 3; d.set.sfxVol = 5; d.set.music = 2; d.st.totalScore = 777; d.ach = 0x15; d.bestScoreCar[1] = 4242;
    d.cars[0].tune[0] = 2;
    size_t off = offsetof(SaveData, aud);
    uint8_t raw[sizeof(SaveData)]; memset(raw, 0, sizeof raw);
    memcpy(raw, &d, off);
    uint32_t ver = 3; memcpy(raw + 4, &ver, 4);
    uint32_t h = 2166136261u; for (size_t i = 0; i < off; i++) { h ^= raw[i]; h *= 16777619u; }
    memcpy(raw + off, &h, 4);
    FILE *f = fopen("save.dat", "wb"); fwrite(raw, 1, off + 4, f); fclose(f);
    printf("plik v3: %zu bajtów (nowy rozmiar struktury %zu)\n", off + 4, sizeof(SaveData));
    SaveData l; save_defaults(&l);
    int ok = save_load(&l);
    CHECK(ok, "nie wczytano zapisu v3");
    CHECK(l.credits == 12345, "kredyty"); CHECK(l.st.totalScore == 777, "statystyki"); CHECK(l.ach == 0x15, "osiągnięcia");
    CHECK(l.bestScoreCar[1] == 4242, "rekord"); CHECK(l.cars[0].tune[0] == 2, "tuning");
    CHECK(l.set.musicVol == 3 && l.set.sfxVol == 5, "głośności zachowane");
    CHECK(l.set.music == 4, "playlista włączona po migracji");
    CHECK(l.aud.engineVol == 8 && l.aud.carSpeaker == 1 && l.aud.engineType == 0, "domyślne ustawienia audio");
    /* zapis nowej wersji i ponowny odczyt */
    l.aud.engineVol = 3; l.aud.engineType = 1;
    CHECK(save_write(&l), "zapis v4"); SaveData l2; save_defaults(&l2);
    CHECK(save_load(&l2) && l2.aud.engineVol == 3 && l2.aud.engineType == 1 && l2.credits == 12345, "odczyt v4");
    /* uszkodzony plik v3 (zła suma) nie może zostać przyjęty */
    raw[100] ^= 0xFF; f = fopen("save.dat", "wb"); fwrite(raw, 1, off + 4, f); fclose(f);
    SaveData l3; save_defaults(&l3); CHECK(!save_load(&l3), "uszkodzony zapis przyjęty");
    /* wartości spoza zakresu są ograniczane */
    l.aud.engineVol = 99; l.set.music = 9; save_write(&l); SaveData l4; save_defaults(&l4); save_load(&l4);
    CHECK(l4.aud.engineVol == 10 && l4.set.music == 4, "sanityzacja");
    remove("save.dat");
    puts(fails ? "SAVE FAIL" : "SAVE OK"); return fails ? 1 : 0;
}
