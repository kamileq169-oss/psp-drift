#include "../src/game.c"
static unsigned prevh = 0;
static void step(unsigned held, float sx, int n) {
    for (int i = 0; i < n; i++) { Pad p; p.held = held; p.pressed = held & ~prevh; prevh = held; p.stickX = sx; p.stickY = 0; game_frame(&p, 1.f / 30.f); }
}
int main(void) {
    int r = system("rm -rf gsave2 && mkdir -p gsave2"); (void)r;
    game_init("./gsave2/EBOOT.PBP");
    printf("start state=%d credits=%d car=%s\n", g_state, g_sd.credits, g_cars[g_sd.selected].name);
    step(0, 0, 40); step(B_CROSS, 0, 1); step(0, 0, 5);             /* splash -> menu */
    printf("after splash state=%d (expect %d)\n", g_state, S_MENU);
    /* kup Fiata: salon */
    g_sd.credits = 3000;
    step(B_DOWN, 0, 1); step(0, 0, 3); step(B_DOWN, 0, 1); step(0, 0, 3);   /* Salon */
    step(B_CROSS, 0, 1); step(0, 0, 3);
    printf("state=%d (dealer=%d)\n", g_state, S_DEALER);
    step(B_RIGHT, 0, 1); step(0, 0, 3); step(B_RIGHT, 0, 1); step(0, 0, 3);        /* Fiat 126p */
    step(B_CROSS, 0, 1); step(0, 0, 5);
    printf("owned fiat=%d credits=%d selected=%d\n", g_sd.cars[2].owned, g_sd.credits, g_sd.selected);
    step(B_CIRCLE, 0, 1); step(0, 0, 3);
    /* Free Ride */
    g_cur[0] = 0; step(B_CROSS, 0, 1); step(0, 0, 3);
    printf("state=%d (play=%d) car=%d\n", g_state, S_PLAY, g_car.idx);
    float x0 = g_car.x, z0 = g_car.z;
    /* BMW na automacie */
    g_sd.set.gearMode = 0; g_sd.set.assist = 2;
    step(B_START, 0, 1); step(0,0,2); g_cur[8]=6; step(B_CROSS,0,1); step(0,0,2); step(B_CROSS,0,1); step(0,0,2);
    g_sd.cars[3].owned = 1; g_sd.selected = 3; g_cur[0] = 0; step(B_CROSS, 0, 1); step(0, 0, 3);
    printf("play state=%d car=%d\n", g_state, g_car.idx);
    step(B_CROSS, 0, 75);
    printf("speed after 5s: %.0f km/h gear %d\n", g_car.speed * 3.6f, g_car.gear);
    for (int rep = 0; rep < 12; rep++) { g_car.x = fminf(fmaxf(g_car.x, -100), 100);
        step(B_CROSS | B_TRIANGLE, (rep & 1) ? -1.f : 1.f, 9);
        for (int k = 0; k < 40; k++) { float b = g_car.slip; float steer = clampf(-(b * 1.8f), -1, 1); if (rep & 1) steer = clampf(-(b*1.8f), -1, 1); step(B_CROSS, steer, 1); }
        if (g_car.speed < 12) step(B_CROSS, 0, 40);
    }
    printf("drift: active=%d combo=%.0f session=%u banks=%d credits=%d best=%u slip=%.0f speed=%.0f pos(%.0f,%.0f) body=%.0f\n", g_dr.active, g_dr.comboScore, g_dr.sessionScore, g_dr.evBank, g_sd.credits, g_dr.bestCombo, g_car.slip * 57.3f, g_car.speed * 3.6f, g_car.x, g_car.z, g_car.health[0]);
    step(B_START, 0, 1); step(0, 0, 3);
    printf("pause state=%d\n", g_state);
    g_cur[8] = 6; step(B_CROSS, 0, 1); step(0, 0, 3);
    printf("summary state=%d credits=%d health body %.0f\n", g_state, g_sd.credits, g_sd.cars[g_sd.selected].health[0]);
    step(B_CROSS, 0, 1); step(0, 0, 3);
    int saved = g_sd.credits, sel = g_sd.selected;
    game_shutdown();
    SaveData L; save_set_path("./gsave2/EBOOT.PBP"); int ok = save_load(&L);
    printf("reload ok=%d credits %d==%d selected %d==%d fiat owned %d\n", ok, L.credits, saved, L.selected, sel, L.cars[2].owned);
    return 0;
}
