#include "../src/drift.h"
static World W; static SaveData SD;
int main(void) {
    world_build(&W); save_defaults(&SD);
    Drift d; drift_init(&d);
    Car c; car_init(&c, 3, &SD.cars[0], -60, -100, 0);
    World big = W; big.nObb = 0; big.nCirc = 0; big.minX=-9999;big.maxX=9999;big.minZ=-9999;big.maxZ=9999;
    c.vf = 20; c.gear = 3; c.rpm = 4000;
    CarInput in = { 0, 1, 0, 0, 0, 0, 0, 1, 0, 1.0f };
    int credits0 = SD.credits;
    for (float t = 0; t < 14; t += 1.f/60.f) {
        in.handbrake = 0; in.throttle = 1;
        if (t < 1.0f) in.steer = 0; else if (t < 1.4f) { in.steer = 1; in.handbrake = (t > 1.15f && t < 1.35f); }
        else { float b = c.slip; float dcmd = b + 0.8f * (b - 0.5f); float lk = lerpf(lerpf(1, 0.3f, clampf(c.speed / 34, 0, 1)), 1.25f, smooth01((fabsf(b) - 0.1f) / 0.4f)); in.steer = clampf(-dcmd / (c.p.steerMax * lk), -1, 1); in.throttle = 0.85f; }
        car_update(&c, &in, &big, 1.f/60.f);
        drift_update(&d, &c, &big, 1.f/60.f, &SD);
        static int k = 0; if ((k++ % 30) == 0) printf("t=%4.1f drifting=%d active=%d combo=%.0f mult=%.0f slip=%.0f\n", t, d.drifting, d.active, d.comboScore, d.mult, c.slip*57.3f);
    }
    printf("banked: %u  credits +%d  bestCombo %u popups: %s | %s\n", d.sessionScore, SD.credits - credits0, d.bestCombo, d.pop[0].text, d.pop[1].text);
    /* zapis / odczyt */
    save_set_path("./test_save_dir/EBOOT.PBP");
    system("mkdir -p test_save_dir");
    SD.credits = 12345; SD.cars[1].owned = 1; SD.cars[1].tune[0] = 2;
    printf("write=%d\n", save_write(&SD));
    SaveData L; int ok = save_load(&L);
    printf("load=%d credits=%d car1 owned=%d tune=%d ach=0x%x\n", ok, L.credits, L.cars[1].owned, L.cars[1].tune[0], L.ach);
    /* korupcja */
    FILE *f = fopen("./test_save_dir/save.dat", "r+b"); fseek(f, 20, SEEK_SET); fputc(0x77, f); fclose(f);
    printf("corrupt load=%d (expect 0)\n", save_load(&L));
    puts("DRIFT/SAVE OK");
    return 0;
}
