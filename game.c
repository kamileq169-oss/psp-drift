#include "game.h"
#include "render.h"
#include "audio.h"
#include "drift.h"

/* ============================================================ stan globalny */
typedef enum { S_SPLASH, S_MENU, S_GARAGE, S_DEALER, S_TUNE, S_VISUAL, S_STATS, S_SETTINGS, S_ACH, S_PLAY, S_PAUSE, S_SUMMARY, S_AUDIO } State;

static SaveData g_sd;
static World g_w;
static Car g_car;
static Drift g_dr;
static Fx g_fx;
static SkidBuf g_sk;
static State g_state = S_SPLASH;
static float g_time = 0, g_stateTime = 0;
static int g_cur[12];
static float g_selHold = 0; static int g_selFired = 0;      /* SELECT: krótko = kamera, długo = radio */
static float g_npT = 0; static unsigned g_npSerial = 0;      /* "teraz gra" */
static int g_hbPrev = 0; static float g_suspCd = 0, g_lastPV = 0, g_lastRV = 0;
static int g_browse = 0;                 /* przeglądany samochód (garaż/salon) */
static CarState g_prevVis;               /* podgląd zmian wizualnych */
static CarInput g_in;
static float g_thrIn, g_brkIn, g_cluIn, g_steerKey;
static int g_cam = 0;
static float g_camAng = 0, g_camShake = 0, g_flash = 0, g_fovS = 62.f;
static Cam g_camData;
static int g_headlights = 1;
static float g_resetHold = 0;
static char g_msg[64]; static float g_msgT = 0; static uint32_t g_msgCol;
static float g_navRep[4];
static float g_fpsAcc = 0; static int g_fpsN = 0; static float g_fps = 60;
static float g_showAng = 0, g_showDrop = 0;
static int g_modelDirty = 1;
static float g_saveTimer = 0;
static int g_playing = 0;
static int g_startCredits = 0;
static unsigned g_lastShift, g_lastGrind, g_lastPop, g_lastStall, g_lastBank, g_lastLost, g_lastBonus, g_lastAch;
static float g_exhaustT = 0, g_horn = 0;
static float g_toastT = 0; static int g_toastId = -1;
static uint32_t g_rngS = 99;
static const char *g_err = NULL; static float g_errT = 0;

#define TXT RGBA(235, 238, 245, 255)
#define DIM RGBA(150, 158, 175, 255)
#define ACC RGBA(255, 196, 40, 255)
#define GRN RGBA(90, 230, 130, 255)
#define RED RGBA(255, 80, 70, 255)

static void toast_err(const char *m) { g_err = m; g_errT = 2.2f; sfx_play(SFX_ERROR, 0.8f); }
static void set_msg(const char *m, uint32_t c, float t) { snprintf(g_msg, sizeof g_msg, "%s", m); g_msgT = t; g_msgCol = c; }
static void do_save(void) { save_write(&g_sd); }

static void goto_state(State s) { g_state = s; g_stateTime = 0; }

/* ============================================================ statystyki samochodu */
typedef struct { float kw, ps, vmax, accel, grip, brake, cond; } CStats;
static void car_stats(int ci, const CarState *cs, CStats *o) {
    CarParams p; car_params_build(&g_cars[ci], cs, &p);
    float best = 0;
    for (int r = 1000; r <= 8000; r += 250) best = maxf_(best, car_torque_at(&p, (float)r) * r / 9549.f);
    o->kw = best; o->ps = best * 1.36f;
    float vP = cbrtf(best * 0.9f * 1000.f / (0.6125f * p.cdA));
    float topGear = p.gear[p.ngears - 1] * p.fd;
    float vG = p.redline * TAU_F / 60.f * p.rw / topGear;
    o->vmax = minf_(vP, vG) * 3.6f;
    o->accel = best / (p.mass / 1000.f);
    o->grip = p.mu; o->brake = p.brake / p.mass; o->cond = cs_condition(cs);
}
static void draw_bar(float x, float y, float w, float v, uint32_t col) {
    r_rect(x, y, w, 6, RGBA(30, 34, 46, 230));
    r_rect(x, y, w * clampf(v, 0, 1), 6, col);
}
static void draw_stats_panel(float x, float y, int ci, const CarState *cs) {
    CStats s; car_stats(ci, cs, &s);
    char b[48];
    r_rect(x - 6, y - 6, 216, 150, RGBA(8, 10, 20, 190));
    snprintf(b, sizeof b, "%.0f KM", s.ps); r_text(x, y, "Moc", 1, DIM); r_text(x + 120, y, b, 1, TXT); draw_bar(x, y + 14, 200, s.ps / 320.f, ACC);
    snprintf(b, sizeof b, "%.0f km/h", s.vmax); r_text(x, y + 26, "V-max", 1, DIM); r_text(x + 120, y + 26, b, 1, TXT); draw_bar(x, y + 40, 200, (s.vmax - 90.f) / 170.f, ACC);
    snprintf(b, sizeof b, "%.0f kW/t", s.accel); r_text(x, y + 52, "Przyspieszenie", 1, DIM); r_text(x + 120, y + 52, b, 1, TXT); draw_bar(x, y + 66, 200, (s.accel - 30.f) / 90.f, ACC);
    snprintf(b, sizeof b, "%.2f", s.grip); r_text(x, y + 78, "Przyczepność", 1, DIM); r_text(x + 120, y + 78, b, 1, TXT); draw_bar(x, y + 92, 200, (s.grip - 0.9f) / 0.6f, ACC);
    snprintf(b, sizeof b, "%.0f%%", s.cond); r_text(x, y + 104, "Stan techniczny", 1, DIM); r_text(x + 120, y + 104, b, 1, TXT); draw_bar(x, y + 118, 200, s.cond / 100.f, s.cond > 60 ? GRN : (s.cond > 30 ? ACC : RED));
    const char *dr = g_cars[ci].drive == DRV_FWD ? "FWD (przód)" : (g_cars[ci].drive == DRV_RWD ? "RWD (tył)" : "AWD");
    r_text(x, y + 130, dr, 1, ACC);
}

/* ============================================================ pomocnicze */
static void rebuild_model(void) {
    model_build_car(g_browse, &g_sd.cars[g_browse]);
    model_apply_damage_visual(g_sd.cars[g_browse].health[0], g_browse + 3);
    g_modelDirty = 0;
}
static void select_browse(int ci) { g_browse = ci; g_modelDirty = 1; }
__attribute__((unused)) static int next_owned(int from, int dir) {
    for (int i = 1; i <= NUM_CARS; i++) { int c = (from + dir * i + NUM_CARS * 4) % NUM_CARS; if (g_sd.cars[c].owned) return c; }
    return from;
}

typedef struct { int up, down, left, right, ok, back; } Nav;
static Nav get_nav(const Pad *pad, float dt) {
    Nav n = { 0, 0, 0, 0, 0, 0 };
    unsigned bits[4] = { B_UP, B_DOWN, B_LEFT, B_RIGHT };
    int *dst[4] = { &n.up, &n.down, &n.left, &n.right };
    for (int i = 0; i < 4; i++) {
        if (pad->pressed & bits[i]) { *dst[i] = 1; g_navRep[i] = -0.38f; }
        else if (pad->held & bits[i]) { g_navRep[i] += dt; if (g_navRep[i] > 0.08f) { *dst[i] = 1; g_navRep[i] = 0; } }
        else g_navRep[i] = 0;
    }
    if (pad->pressed & (B_CROSS)) n.ok = 1;
    if (pad->pressed & (B_CIRCLE)) n.back = 1;
    if (pad->stickY < -0.7f && g_navRep[0] == 0) { }
    return n;
}

/* ============================================================ menu – rysowanie */
static void menu_title(const char *t, const char *sub) {
    r_rect_grad(0, 0, 480, 40, RGBA(6, 8, 18, 230), RGBA(6, 8, 18, 0));
    r_text_shadow(14, 10, t, 1.5f, ACC);
    if (sub) r_text(16 + r_text_width(t, 1.5f) + 8, 14, sub, 1, DIM);
}
static void menu_footer(const char *s) {
    r_rect_grad(0, 240, 480, 32, RGBA(6, 8, 18, 0), RGBA(6, 8, 18, 230));
    r_text(14, 254, s, 1, DIM);
    char b[40]; snprintf(b, sizeof b, "Cr %d", g_sd.credits);
    r_text_shadow(480 - 14 - r_text_width(b, 1) * 1.0f, 254, b, 1, ACC);
}
static void menu_list(int n, const char **labels, const char **vals, const int *en, int cur, float y0, float x0, float w) {
    for (int i = 0; i < n; i++) {
        float y = y0 + i * 22;
        int sel = (i == cur);
        if (sel) { r_rect(x0 - 6, y - 3, w, 20, RGBA(255, 196, 40, 60)); r_rect(x0 - 6, y - 3, 3, 20, ACC); }
        uint32_t c = (en && !en[i]) ? RGBA(100, 104, 116, 255) : (sel ? RGBA(255, 255, 255, 255) : TXT);
        r_text_shadow(x0 + 4, y, labels[i], 1.5f > 1 ? 1.5f : 1, c);
        if (vals && vals[i] && vals[i][0]) r_text_shadow(x0 + w - 14 - r_text_width(vals[i], 1), y + 1, vals[i], 1, sel ? ACC : DIM);
    }
}

/* ============================================================ start jazdy */
static void start_play(void) {
    int ci = g_sd.selected;
    world_reset_cones(&g_w);
    g_browse = ci; rebuild_model();
    car_init(&g_car, ci, &g_sd.cars[ci], g_w.spawnX, g_w.spawnZ, g_w.spawnH);
    g_car.autoRev = 0;
    drift_init(&g_dr); fx_clear(&g_fx); skid_clear(&g_sk);
    g_dr.lastHit = g_car.evHit; g_dr.lastCone = g_car.evCone;
    g_lastShift = g_lastGrind = g_lastPop = g_lastStall = 0; g_lastBank = g_lastLost = g_lastBonus = g_lastAch = 0;
    g_startCredits = g_sd.credits;
    g_cam = g_sd.set.camDefault; g_camAng = g_car.h;
    g_headlights = g_sd.set.timeOfDay > 0;
    g_thrIn = g_brkIn = g_cluIn = 0;
    g_msgT = 0; g_playing = 1;
    g_au.engineOn = 1; g_au.cyl = g_cars[ci].cyl; g_au.pitch = g_cars[ci].audioPitch;
    g_au.timbre = (ci == 3) ? 0.1f : (ci == 2 ? 0.85f : 0.4f);
    g_au.carId = ci; g_au.mode = 1; g_au.track = g_sd.set.music; g_hbPrev = 0; g_suspCd = 0; g_au.shake = 0; g_au.lock = 0;
    sfx_play(SFX_START, 0.8f);
    goto_state(S_PLAY);
}
static void end_play(void) {
    for (int i = 0; i < NUM_PARTS; i++) g_sd.cars[g_sd.selected].health[i] = g_car.health[i];
    drift_cancel(&g_dr, 0);
    g_playing = 0; g_au.engineOn = 0; g_au.skid = 0; g_au.mode = 0; g_au.horn = 0; g_au.rain = 0;
    do_save();
}

static void setup_audio_world(void);

/* ============================================================ init */
void game_init(const char *argv0) {
    save_set_path(argv0);
    save_defaults(&g_sd);
    save_load(&g_sd);
    world_build(&g_w);
    model_init();
    model_build_world(&g_w);
    drift_init(&g_dr); fx_clear(&g_fx); skid_clear(&g_sk);
    audio_set_dir(argv0);
    audio_init();
    setup_audio_world();
    g_browse = g_sd.selected; g_modelDirty = 1;
    g_au.mode = 0; g_au.track = 0;
    goto_state(S_SPLASH);
}
void game_shutdown(void) { if (g_state == S_VISUAL) g_sd.cars[g_browse] = g_prevVis; if (g_playing) end_play(); else do_save(); audio_shutdown(); }

/* hale i lampy jako źródła dźwięku otoczenia (szum maszyn, brzęczenie lamp) */
static void setup_audio_world(void) {
    float x[24], z[24]; int k[24]; int n = 0;
    for (int i = 0; i < g_w.nObb && n < 14; i++) {
        const Obb *o = &g_w.obb[i];
        if ((o->kind == OB_BUILDING && o->hx * o->hz > 30.f) || o->kind == OB_SMOKESTACK) { x[n] = o->x; z[n] = o->z; k[n] = 0; n++; }
    }
    for (int i = 0; i < g_w.nLamps && n < 24; i++) { x[n] = g_w.lampX[i]; z[n] = g_w.lampZ[i]; k[n] = 1; n++; }
    audio_set_world_sources(x, z, k, n);
}

static void apply_audio_settings(void) {
    g_au.volMusic = g_sd.set.musicVol / 10.f; g_au.volCar = g_sd.set.sfxVol / 10.f;
    g_au.volEngine = g_sd.aud.engineVol / 10.f; g_au.volAmb = g_sd.aud.ambVol / 10.f; g_au.volUi = g_sd.aud.uiVol / 10.f;
    g_au.engineType = g_sd.aud.engineType; g_au.carSpeaker = g_sd.aud.carSpeaker;
    g_au.station = g_sd.set.music;
    g_au.track = (g_state == S_PLAY || g_state == S_PAUSE) ? g_sd.set.music : 0;
    g_au.camMode = g_cam; g_au.tod = g_sd.set.timeOfDay;
}

/* radio: następny utwór z playlisty albo następna stacja (utwory syntezowane -> playlista) */
static void radio_next(void) {
    if (g_sd.set.music != 0 && music_playlist_count() > 0) music_next();     /* tylko prawdziwe utwory; szum radia gra audio przy faktycznej zmianie */
    g_npT = 4.5f; g_npSerial = music_serial();
}

/* ============================================================ SCENA SALONU */
static void showroom_scene(Scene *sc) {
    memset(sc, 0, sizeof *sc);
    sc->showroom = 1; sc->showAng = g_showAng; sc->showDrop = g_showDrop; sc->time = g_time;
    sc->bgCustom = 1; sc->bgTop = RGBA(8, 10, 22, 255); sc->bgHor = RGBA(36, 42, 72, 255);
    float ex = -1.9f;
    sc->cam.eye = (V3){ ex, 1.7f, 7.6f }; sc->cam.target = (V3){ ex - 0.2f, 0.75f, 0 }; sc->cam.fov = 44;
    sc->neon = g_sd.cars[g_browse].neon ? 0.8f : 0;
    sc->drawCar = 0;
}

/* ============================================================ MENU: logika i rysowanie */
static const char *k_mainItems[3] = { "Graj", "Garaż", "Ustawienia" };

static void ui_main(const Pad *pad, float dt, Nav nv) {
    int n = 3;
    if (nv.up) { g_cur[0] = (g_cur[0] + n - 1) % n; sfx_play(SFX_UI_MOVE, 0.7f); }
    if (nv.down) { g_cur[0] = (g_cur[0] + 1) % n; sfx_play(SFX_UI_MOVE, 0.7f); }
    if (nv.ok) {
        sfx_play(SFX_UI_OK, 0.9f);
        switch (g_cur[0]) {
        case 0: start_play(); return;
        case 1: select_browse(g_sd.selected); goto_state(S_GARAGE); break;
        case 2: goto_state(S_SETTINGS); break;
        }
    }
    (void)pad; (void)dt;
    r_text_shadow(26, 34, "SEAT TOLEDO II", 2, ACC);
    r_text(28, 58, "FREE RIDE", 1, DIM);
    for (int i = 0; i < n; i++) {
        float y = 104 + i * 36; int sel = i == g_cur[0];
        if (sel) { r_rect(18, y - 8, 190, 30, RGBA(255, 196, 40, 55)); r_rect(18, y - 8, 3, 30, ACC); }
        r_text_shadow(32, y, k_mainItems[i], 2, sel ? RGBA(255, 255, 255, 255) : TXT);
    }
    r_text(26, 244, g_cars[g_sd.selected].name, 1, DIM);
}

static void ui_garage(const Pad *pad, float dt, Nav nv) {
    (void)pad; (void)dt;
    int n = NUM_CARS;
    if (nv.up) { select_browse((g_browse + n - 1) % n); sfx_play(SFX_UI_MOVE, 0.7f); }
    if (nv.down) { select_browse((g_browse + 1) % n); sfx_play(SFX_UI_MOVE, 0.7f); }
    CarState *cs = &g_sd.cars[g_browse];
    const CarDef *d = &g_cars[g_browse];
    if (nv.ok) {
        if (cs->owned) { g_sd.selected = g_browse; do_save(); sfx_play(SFX_UI_OK, 0.9f); g_cur[4] = 0; goto_state(S_TUNE); }
        else if (g_sd.credits < d->price) toast_err("Za mało Credits");
        else {
            g_sd.credits -= d->price; cs->owned = 1; g_sd.selected = g_browse; sfx_play(SFX_BUY, 1.f);
            drift_check_ach(&g_dr, &g_sd); do_save();
        }
    }
    if (nv.back) { select_browse(g_sd.selected); do_save(); goto_state(S_MENU); sfx_play(SFX_UI_BACK, 0.8f); }
    menu_title("GARAŻ", NULL);
    r_rect(8, 44, 250, n * 22 + 8, RGBA(6, 8, 18, 175));
    for (int i = 0; i < n; i++) {
        float y = 50 + i * 22; int sel = i == g_browse; const CarState *ci = &g_sd.cars[i];
        if (sel) { r_rect(10, y - 3, 246, 20, RGBA(255, 196, 40, 60)); r_rect(10, y - 3, 3, 20, ACC); }
        r_text_shadow(18, y, g_cars[i].name, 1, ci->owned ? (sel ? RGBA(255, 255, 255, 255) : TXT) : RGBA(130, 134, 148, 255));
        char v[24]; uint32_t vc = DIM;
        if (ci->owned) { snprintf(v, sizeof v, i == g_sd.selected ? "wybrany" : "twój"); vc = i == g_sd.selected ? GRN : DIM; }
        else { snprintf(v, sizeof v, "%d Cr", g_cars[i].price); vc = g_sd.credits >= g_cars[i].price ? ACC : RED; }
        r_text_shadow(252 - r_text_width(v, 1), y + 11 - 10, v, 1, vc);
    }
    r_text(14, 148, d->info, 1, DIM);
    if (cs->owned) for (int i = 0; i < NUM_PARTS; i++) {
        r_text(14, 168 + i * 13, g_partNames[i], 1, DIM);
        draw_bar(100, 171 + i * 13, 120, cs->health[i] / 100.f, cs->health[i] > 60 ? GRN : (cs->health[i] > 30 ? ACC : RED));
    }
    CarState tmp; carstate_default(&tmp, g_browse); draw_stats_panel(262, 52, g_browse, cs->owned ? cs : &tmp);
    menu_footer(cs->owned ? "X ulepszaj   Góra/Dół auto   O wróć" : "X kup   Góra/Dół auto   O wróć");
}

static void ui_dealer(const Pad *pad, float dt, Nav nv) { (void)pad; (void)dt; (void)nv; goto_state(S_GARAGE); }

static int mech_price(int cat) {
    CarState *cs = &g_sd.cars[g_browse];
    if (cs->tune[cat] >= MAX_TUNE_LVL) return 0;
    return tune_price(g_browse, cat, cs->tune[cat] + 1);
}

static void ui_tune(const Pad *pad, float dt, Nav nv) {
    (void)pad; (void)dt;
    CarState *cs = &g_sd.cars[g_browse];
    int n = NUM_TUNE + 2;
    int rc = repair_price(g_browse, cs);
    if (nv.up) { g_cur[4] = (g_cur[4] + n - 1) % n; sfx_play(SFX_UI_MOVE, 0.7f); }
    if (nv.down) { g_cur[4] = (g_cur[4] + 1) % n; sfx_play(SFX_UI_MOVE, 0.7f); }
    if (nv.ok) {
        int c = g_cur[4];
        if (c == NUM_TUNE) { g_prevVis = *cs; goto_state(S_VISUAL); g_cur[5] = 0; sfx_play(SFX_UI_OK, 0.9f); }
        else if (c == NUM_TUNE + 1) {
            if (rc <= 0) toast_err("Samochód jest w pełni sprawny");
            else if (g_sd.credits < rc) toast_err("Za mało Credits");
            else { g_sd.credits -= rc; for (int i = 0; i < NUM_PARTS; i++) cs->health[i] = 100; g_modelDirty = 1; sfx_play(SFX_REPAIR, 1.f); do_save(); }
        }
        else if (cs->tune[c] >= MAX_TUNE_LVL) toast_err("Maksymalny poziom");
        else if (g_sd.credits < mech_price(c)) toast_err("Za mało Credits");
        else { g_sd.credits -= mech_price(c); cs->tune[c]++; sfx_play(SFX_BUY, 1.f); drift_check_ach(&g_dr, &g_sd); do_save(); }
    }
    if (nv.back) { do_save(); goto_state(S_GARAGE); sfx_play(SFX_UI_BACK, 0.8f); }
    menu_title(g_cars[g_browse].name, NULL);
    char vb[NUM_TUNE + 2][40]; const char *labels[NUM_TUNE + 2], *vals[NUM_TUNE + 2];
    for (int i = 0; i < NUM_TUNE; i++) {
        labels[i] = g_tuneNames[i];
        int lv = cs->tune[i]; char pips[8] = "";
        for (int k = 0; k < MAX_TUNE_LVL; k++) strcat(pips, k < lv ? "#" : "-");
        if (lv >= MAX_TUNE_LVL) snprintf(vb[i], sizeof vb[i], "[%s] MAX", pips);
        else snprintf(vb[i], sizeof vb[i], "[%s] %d Cr", pips, mech_price(i));
        vals[i] = vb[i];
    }
    labels[NUM_TUNE] = "Wygląd >"; vals[NUM_TUNE] = "";
    labels[NUM_TUNE + 1] = "Naprawa";
    if (rc > 0) snprintf(vb[NUM_TUNE + 1], 40, "%d Cr", rc); else snprintf(vb[NUM_TUNE + 1], 40, "sprawny");
    vals[NUM_TUNE + 1] = vb[NUM_TUNE + 1];
    r_rect(8, 40, 252, n * 17 + 8, RGBA(6, 8, 18, 175));
    for (int i = 0; i < n; i++) {
        float y = 45 + i * 17; int sel = i == g_cur[4];
        if (sel) { r_rect(4, y - 3, 252, 16, RGBA(255, 196, 40, 60)); r_rect(4, y - 3, 3, 16, ACC); }
        r_text_shadow(14, y, labels[i], 1, sel ? RGBA(255, 255, 255, 255) : TXT);
        if (vals[i][0]) r_text_shadow(250 - r_text_width(vals[i], 1), y, vals[i], 1, sel ? ACC : DIM);
    }
    if (g_cur[4] < NUM_TUNE) r_text(8, 226, g_tuneInfo[g_cur[4]], 1, ACC);
    draw_stats_panel(268, 52, g_browse, cs);
    menu_footer("X kup / zatwierdź   O wróć");
}

/* ----- tuning wizualny ----- */
enum { V_COLOR, V_RIMSTYLE, V_RIMCOL, V_SPOILER, V_LOW, V_STRIPES, V_NEON, V_LIP, V_TINT, V_APPLY, V_COUNT };
static const int k_visPrice[9] = { 80, 140, 60, 320, 160, 120, 260, 140, 90 };
static uint8_t *vis_field(CarState *cs, int i) {
    switch (i) { case V_COLOR: return &cs->color; case V_RIMSTYLE: return &cs->rimStyle; case V_RIMCOL: return &cs->rimColor; case V_SPOILER: return &cs->spoiler;
    case V_LOW: return &cs->lowered; case V_STRIPES: return &cs->stripes; case V_NEON: return &cs->neon; case V_LIP: return &cs->lip; default: return &cs->tint; }
}
static int vis_max(int i) { static const int m[9] = { NUM_PAINTS, 4, NUM_RIMCOL, 4, 3, 4, 5, 2, 2 }; return m[i]; }
static int vis_cost(void) {
    CarState *cs = &g_sd.cars[g_browse]; int c = 0;
    for (int i = 0; i < 9; i++) if (*vis_field(cs, i) != *vis_field(&g_prevVis, i)) c += k_visPrice[i];
    return c;
}
static void ui_visual(const Pad *pad, float dt, Nav nv) {
    (void)pad; (void)dt;
    CarState *cs = &g_sd.cars[g_browse];
    int n = V_COUNT;
    if (nv.up) { g_cur[5] = (g_cur[5] + n - 1) % n; sfx_play(SFX_UI_MOVE, 0.7f); }
    if (nv.down) { g_cur[5] = (g_cur[5] + 1) % n; sfx_play(SFX_UI_MOVE, 0.7f); }
    int c = g_cur[5];
    if (c < 9 && (nv.left || nv.right)) {
        uint8_t *f = vis_field(cs, c); int m = vis_max(c);
        *f = (uint8_t)((*f + (nv.right ? 1 : m - 1)) % m); g_modelDirty = 1; sfx_play(SFX_UI_MOVE, 0.7f);
    }
    int cost = vis_cost();
    if (nv.ok && c == V_APPLY) {
        if (cost == 0) toast_err("Brak zmian");
        else if (g_sd.credits < cost) toast_err("Za mało Credits");
        else { g_sd.credits -= cost; g_prevVis = *cs; sfx_play(SFX_BUY, 1.f); do_save(); }
    }
    if (nv.back) { *cs = g_prevVis; g_modelDirty = 1; goto_state(S_TUNE); sfx_play(SFX_UI_BACK, 0.8f); }
    menu_title("TUNING WIZUALNY", g_cars[g_browse].name);
    static const char *names[V_COUNT] = { "Lakier", "Felgi - model", "Felgi - kolor", "Spoiler", "Obniżenie", "Pasy", "Neon", "Przedni lip", "Przyciemniane szyby", "Zastosuj zmiany" };
    char vb[V_COUNT][40]; const char *vals[V_COUNT];
    const char *lowN[3] = { "Seria", "Niskie", "Bardzo niskie" }, *yn[2] = { "Nie", "Tak" };
    for (int i = 0; i < 9; i++) {
        int v = *vis_field(cs, i); const char *s = "";
        switch (i) { case V_COLOR: s = g_paintNames[v]; break; case V_RIMSTYLE: s = g_rimStyleNames[v]; break; case V_RIMCOL: s = g_rimColorNames[v]; break;
        case V_SPOILER: s = g_spoilerNames[v]; break; case V_LOW: s = lowN[v]; break; case V_STRIPES: s = g_stripeNames[v]; break; case V_NEON: s = g_neonNames[v]; break;
        default: s = yn[v]; }
        snprintf(vb[i], sizeof vb[i], "< %s >", s); vals[i] = vb[i];
    }
    snprintf(vb[V_APPLY], sizeof vb[V_APPLY], cost ? "%d Cr" : "-", cost); vals[V_APPLY] = vb[V_APPLY];
    r_rect(8, 44, 290, n * 19 + 10, RGBA(6, 8, 18, 175));
    for (int i = 0; i < n; i++) {
        float y = 50 + i * 19; int sel = i == c;
        if (sel) { r_rect(4, y - 3, 294, 17, RGBA(255, 196, 40, 60)); r_rect(4, y - 3, 3, 17, ACC); }
        r_text_shadow(14, y, names[i], 1, sel ? RGBA(255, 255, 255, 255) : TXT);
        r_text_shadow(292 - r_text_width(vals[i], 1), y, vals[i], 1, sel ? ACC : DIM);
    }
    if (c < 9) { char b[40]; snprintf(b, sizeof b, "Zmiana: %d Cr", k_visPrice[c]); r_text(8, 240 - 12, b, 1, DIM); }
    menu_footer("Lewo/Prawo zmień   X zastosuj   O anuluj");
}

static void fmt_time(double s, char *o, int n) { int h = (int)(s / 3600), m = (int)(s / 60) % 60; snprintf(o, n, "%dh %02dm", h, m); }
static void ui_stats(const Pad *pad, float dt, Nav nv) {
    (void)pad; (void)dt;
    if (nv.back || nv.ok) { goto_state(S_SETTINGS); sfx_play(SFX_UI_BACK, 0.8f); }
    menu_title("STATYSTYKI", NULL);
    Stats *s = &g_sd.st; char b[64], t[32];
    r_rect(10, 48, 300, 178, RGBA(6, 8, 18, 180));
    fmt_time(s->playTime, t, sizeof t);
    const char *rows[9]; char vb[9][32];
    rows[0] = "Czas gry"; snprintf(vb[0], 32, "%s", t);
    rows[1] = "Przejechany dystans"; snprintf(vb[1], 32, "%.1f km", s->distance / 1000.0);
    rows[2] = "Łączny Drift Score"; snprintf(vb[2], 32, "%u", s->totalScore);
    rows[3] = "Najlepsze combo"; snprintf(vb[3], 32, "%u", s->bestCombo);
    rows[4] = "Najdłuższy drift"; snprintf(vb[4], 32, "%.1f s", s->bestDriftTime);
    rows[5] = "Zbite stożki"; snprintf(vb[5], 32, "%u", s->cones);
    rows[6] = "Kolizje"; snprintf(vb[6], 32, "%u", s->crashes);
    rows[7] = "Wyczyny Near Miss"; snprintf(vb[7], 32, "%u", s->nearMisses);
    rows[8] = "Najwyższy mnożnik"; snprintf(vb[8], 32, "x%u", s->maxMult);
    for (int i = 0; i < 9; i++) { r_text(20, 56 + i * 18, rows[i], 1, DIM); r_text(300 - r_text_width(vb[i], 1), 56 + i * 18, vb[i], 1, TXT); }
    (void)b;
    menu_footer("O wróć");
}

static void ui_ach(const Pad *pad, float dt, Nav nv) {
    (void)pad; (void)dt;
    int n = NUM_ACH;
    if (nv.up) g_cur[6] = (g_cur[6] + n - 1) % n;
    if (nv.down) g_cur[6] = (g_cur[6] + 1) % n;
    if (nv.back) { goto_state(S_SETTINGS); sfx_play(SFX_UI_BACK, 0.8f); }
    menu_title("OSIĄGNIĘCIA", NULL);
    int first = g_cur[6] - 5; if (first < 0) first = 0; if (first > n - 10) first = n - 10;
    r_rect(8, 44, 464, 192, RGBA(6, 8, 18, 180));
    int got = 0; for (int i = 0; i < n; i++) if (g_sd.ach & (1u << i)) got++;
    char b[40]; snprintf(b, sizeof b, "%d / %d", got, n); r_text(400, 12, b, 1, ACC);
    for (int k = 0; k < 10; k++) {
        int i = first + k; float y = 50 + k * 18.f; int has = (g_sd.ach >> i) & 1;
        if (i == g_cur[6]) r_rect(10, y - 2, 460, 17, RGBA(255, 196, 40, 50));
        r_text(18, y, has ? "[x]" : "[ ]", 1, has ? GRN : DIM);
        r_text(52, y, g_ach[i].name, 1, has ? TXT : DIM);
        r_text(200, y, g_ach[i].desc, 1, DIM);
        snprintf(b, sizeof b, "+%d", g_ach[i].reward); r_text(460 - r_text_width(b, 1), y, b, 1, has ? GRN : ACC);
    }
    menu_footer("Góra/Dół przewijaj   O wróć");
}

static const char *k_gearModes[3] = { "Automat", "Manual (auto-sprzęgło)", "Manual + sprzęgło" };
static const char *k_assist[3] = { "Brak", "Lekka", "Mocna" };
static const char *k_tod[3] = { "Dzień", "Zachód", "Noc" };
static const char *k_music[5] = { "Wyłączona", "Playlista (losowo)", "Playlista (losowo)", "Playlista (losowo)", "Playlista (losowo)" };
static void ui_settings(const Pad *pad, float dt, Nav nv) {
    (void)pad; (void)dt;
    Settings *s = &g_sd.set;
    const int n = 15;
    if (nv.up) { g_cur[7] = (g_cur[7] + n - 1) % n; sfx_play(SFX_UI_MOVE, 0.7f); }
    if (nv.down) { g_cur[7] = (g_cur[7] + 1) % n; sfx_play(SFX_UI_MOVE, 0.7f); }
    int d = nv.right ? 1 : (nv.left ? -1 : 0);
    if (nv.ok && g_cur[7] == 12) { goto_state(S_STATS); sfx_play(SFX_UI_OK, 0.8f); return; }
    if (nv.ok && g_cur[7] == 13) { goto_state(S_ACH); sfx_play(SFX_UI_OK, 0.8f); return; }
    if (nv.ok && g_cur[7] == 14) { goto_state(S_AUDIO); g_cur[9] = 0; sfx_play(SFX_UI_OK, 0.8f); return; }
    if (nv.ok && g_cur[7] <= 11) d = 1;
    if (d) {
        sfx_play(SFX_UI_MOVE, 0.7f);
        switch (g_cur[7]) {
        case 0: s->gearMode = (s->gearMode + d + 3) % 3; break;
        case 1: s->assist = (s->assist + d + 3) % 3; break;
        case 2: s->timeOfDay = (s->timeOfDay + d + 3) % 3; break;
        case 3: s->weather = !s->weather; break;
        case 4: s->music = s->music ? 0 : 4; break;                 /* Wyłączona / Playlista (utwory syntezowane usunięto) */
        case 5: s->musicVol = (int)clampf((float)(s->musicVol + d), 0, 10); break;
        case 6: s->sfxVol = (int)clampf((float)(s->sfxVol + d), 0, 10); break;
        case 7: s->mph = !s->mph; break;
        case 8: s->steerSens = (int)clampf((float)(s->steerSens + d), 1, 5); break;
        case 9: s->camDefault = (s->camDefault + d + 5) % 5; break;
        case 10: s->skid = !s->skid; s->particles = s->skid; break;
        case 11: s->showFps = !s->showFps; break;
        }
        apply_audio_settings();
    }
    if (nv.back) { do_save(); goto_state(S_MENU); sfx_play(SFX_UI_BACK, 0.8f); }
    menu_title("USTAWIENIA", NULL);
    static const char *camN[5] = { "Za autem", "Daleko", "Maska", "Z góry", "Filmowa" };
    const char *labels[15] = { "Skrzynia biegów", "Pomoc w kontrze", "Pora dnia", "Pogoda", "Muzyka", "Głośność muzyki", "Głośność efektów auta", "Jednostki", "Czułość kierownicy", "Kamera startowa", "Efekty (ślady, dym)", "Licznik FPS", "Statystyki >", "Osiągnięcia >", "Dźwięk (miks, silnik) >" };
    char vb[15][32]; const char *vals[15];
    snprintf(vb[0], 32, "< %s >", k_gearModes[s->gearMode]); snprintf(vb[1], 32, "< %s >", k_assist[s->assist]); snprintf(vb[2], 32, "< %s >", k_tod[s->timeOfDay]);
    snprintf(vb[3], 32, "< %s >", s->weather ? "Deszcz" : "Słonecznie"); snprintf(vb[4], 32, "< %s >", k_music[s->music]); snprintf(vb[5], 32, "< %d >", s->musicVol);
    snprintf(vb[6], 32, "< %d >", s->sfxVol); snprintf(vb[7], 32, "< %s >", s->mph ? "mph" : "km/h"); snprintf(vb[8], 32, "< %d >", s->steerSens);
    snprintf(vb[9], 32, "< %s >", camN[s->camDefault]); snprintf(vb[10], 32, "< %s >", s->skid ? "Tak" : "Nie"); snprintf(vb[11], 32, "< %s >", s->showFps ? "Tak" : "Nie");
    vb[12][0] = vb[13][0] = vb[14][0] = 0;
    for (int i = 0; i < 15; i++) vals[i] = vb[i];
    int first = g_cur[7] - 6; if (first < 0) first = 0; if (first > n - 10) first = n - 10;
    r_rect(8, 44, 464, 196, RGBA(6, 8, 18, 185));
    for (int k = 0; k < 10; k++) {
        int i = first + k; float y = 50 + k * 19.f; int sel = i == g_cur[7];
        if (sel) { r_rect(10, y - 3, 460, 18, RGBA(255, 196, 40, 60)); r_rect(10, y - 3, 3, 18, ACC); }
        r_text_shadow(20, y, labels[i], 1, sel ? RGBA(255, 255, 255, 255) : TXT);
        r_text_shadow(462 - r_text_width(vals[i], 1), y, vals[i], 1, sel ? ACC : DIM);
    }
    menu_footer("Lewo/Prawo zmień   O wróć");
}

static const char *k_engType[2] = { "Nagrania (V8 + Porsche 911)", "Syntezator (brak plików)" };
static void ui_audio(const Pad *pad, float dt, Nav nv) {
    (void)pad; (void)dt;
    AudioSet *a = &g_sd.aud;
    const int n = 5;
    if (nv.up) { g_cur[9] = (g_cur[9] + n - 1) % n; sfx_play(SFX_UI_MOVE, 0.7f); }
    if (nv.down) { g_cur[9] = (g_cur[9] + 1) % n; sfx_play(SFX_UI_MOVE, 0.7f); }
    int d = nv.right ? 1 : (nv.left ? -1 : 0);
    if (nv.ok) d = 1;
    if (d) {
        sfx_play(SFX_UI_MOVE, 0.7f);
        switch (g_cur[9]) {
        case 0: a->engineVol = (int)clampf((float)(a->engineVol + d), 0, 10); break;
        case 1: a->ambVol = (int)clampf((float)(a->ambVol + d), 0, 10); break;
        case 2: a->uiVol = (int)clampf((float)(a->uiVol + d), 0, 10); break;
        case 3: a->engineType = audio_have_bank() ? 0 : 1; break;      /* syntezator tylko gdy brak plików audio/ */
        case 4: a->carSpeaker = !a->carSpeaker; break;
        }
        apply_audio_settings();
    }
    if (nv.back) { do_save(); goto_state(S_SETTINGS); sfx_play(SFX_UI_BACK, 0.8f); }
    menu_title("DŹWIĘK", NULL);
    const char *labels[5] = { "Głośność silnika", "Głośność otoczenia", "Głośność interfejsu", "Brzmienie silnika", "Głośniki auta (efekt muzyki)" };
    char vb[5][32]; const char *vals[5];
    snprintf(vb[0], 32, "< %d >", a->engineVol); snprintf(vb[1], 32, "< %d >", a->ambVol); snprintf(vb[2], 32, "< %d >", a->uiVol);
    snprintf(vb[3], 32, "< %s >", k_engType[a->engineType]); snprintf(vb[4], 32, "< %s >", a->carSpeaker ? "Tak" : "Nie");
    for (int i = 0; i < 5; i++) vals[i] = vb[i];
    r_rect(8, 44, 464, 122, RGBA(6, 8, 18, 185));
    menu_list(5, labels, vals, NULL, g_cur[9], 52, 20, 440);
    char info[96];
    if (audio_have_bank()) snprintf(info, sizeof info, "Silnik: nagrania   Tło: %s   Playlista: %d utw.", audio_have_ambience() ? "tak" : "brak", music_playlist_count());
    else snprintf(info, sizeof info, "Brak plików audio/ obok EBOOT.PBP - działa syntezator");
    r_text_center(240, 178, info, 1, audio_have_bank() ? GRN : RED);
    r_text_center(240, 194, "Muzykę, efekty auta i głośność radia ustawisz w USTAWIENIACH", 1, DIM);
    r_text_center(240, 208, "W jeździe: przytrzymaj SELECT - następny utwór (radio)", 1, DIM);
    menu_footer("Lewo/Prawo zmień   O wróć");
}

/* ============================================================ rozgrywka */
static void emit_wheel_fx(int w, float dt, const Car *c, float intensity, int gravel, int wet) {
    float x, z; car_wheel_pos(c, w, &x, &z);
    if (intensity < 0.06f) { return; }
    float vx = c->vf * sinf(c->h) + c->vl * cosf(c->h), vz = c->vf * cosf(c->h) - c->vl * sinf(c->h);
    uint32_t col = gravel ? RGBA(176, 154, 120, 150) : (wet ? RGBA(200, 215, 235, 130) : RGBA(225, 225, 230, 150));
    float rate = (g_sd.set.particles ? 1.f : 0.35f) * (0.35f + intensity) * 70.f * dt;
    g_rngS = g_rngS * 1664525u + 1013904223u;
    static float acc[4]; acc[w] += rate;
    while (acc[w] >= 1.f) {
        acc[w] -= 1.f;
        float rx = (rng_f(&g_rngS) - 0.5f) * 0.5f, rz = (rng_f(&g_rngS) - 0.5f) * 0.5f;
        fx_emit(&g_fx, x + rx * 0.2f, 0.10f, z + rz * 0.2f, vx * 0.5f + rx, 0.5f + rng_f(&g_rngS) * 0.6f, vz * 0.5f + rz,
                0.8f + rng_f(&g_rngS) * 0.4f, 0.45f, 2.0f + intensity, col, 0, 2.8f, wet ? 2.f : -0.2f);
    }
}

static void update_camera(float dt) {
    const Car *c = &g_car;
    float s = sinf(c->h), co = cosf(c->h);
    float vx = c->vf * s + c->vl * co, vz = c->vf * co - c->vl * s;
    float tgt = c->h;
    if (c->speed > 4.f && c->vf > 0) {
        float va = atan2f(vx, vz);
        tgt = c->h + wrap_pi(va - c->h) * 0.55f;
    }
    g_camAng += wrap_pi(tgt - g_camAng) * (1.f - expf(-4.2f * dt));
    float ca = g_camAng, sa = sinf(ca), cb = cosf(ca);
    float spdK = clampf(c->speed / 40.f, 0, 1);
    V3 eye, target; float fov;
    switch (g_cam) {
    default:
    case 0: { float dist = 6.0f + spdK * 1.2f, hh = 2.0f + spdK * 0.3f;
        eye = (V3){ c->x - sa * dist, hh, c->z - cb * dist }; target = (V3){ c->x + sa * 2.0f, 1.0f, c->z + cb * 2.0f }; fov = 60.f + spdK * 14.f; } break;
    case 1: { float dist = 10.5f + spdK * 1.5f, hh = 3.8f + spdK * 0.5f;
        eye = (V3){ c->x - sa * dist, hh, c->z - cb * dist }; target = (V3){ c->x + sa * 2.5f, 1.0f, c->z + cb * 2.5f }; fov = 58.f + spdK * 12.f; } break;
    case 2: { float fz = c->p.hullFront + c->p.hullR * 0.3f;
        eye = (V3){ c->x + s * (fz - 0.2f), 1.05f, c->z + co * (fz - 0.2f) }; target = (V3){ eye.x + sa * 6.f, 0.95f, eye.z + cb * 6.f }; fov = 72.f + spdK * 12.f; } break;
    case 3: eye = (V3){ c->x - sa * 3.0f, 44.f + spdK * 12.f, c->z - cb * 3.0f }; target = (V3){ c->x + sa * 6.f, 0, c->z + cb * 6.f }; fov = 55.f; break;
    case 4: { float a = g_time * 0.25f + 1.2f; eye = (V3){ c->x + cosf(a) * 9.5f, 2.4f + sinf(g_time * 0.4f) * 0.6f, c->z + sinf(a) * 9.5f }; target = (V3){ c->x, 0.9f, c->z }; fov = 50.f; } break;
    }
    g_fovS += (fov - g_fovS) * (1.f - expf(-5.f * dt));
    g_camShake = maxf_(0.f, g_camShake - dt * 2.8f);
    float sh = g_camShake * 0.28f + (g_cam != 3 ? spdK * spdK * 0.03f : 0.f);
    eye.x += sinf(g_time * 53.f) * sh; eye.y += sinf(g_time * 61.f) * sh * 0.7f; eye.z += cosf(g_time * 47.f) * sh;
    g_camData.eye = eye; g_camData.target = target; g_camData.fov = g_fovS;
}

static void read_input(const Pad *pad, float dt) {
    CarInput *in = &g_in;
    float sx = pad->stickX; float dz = 0.14f;
    float steer = 0;
    if (fabsf(sx) > dz) { float m = (fabsf(sx) - dz) / (1.f - dz); steer = signf_(sx) * powf(m, 1.7f - 0.18f * g_sd.set.steerSens) ; steer *= 1.05f; }
    int dl = (pad->held & B_LEFT) != 0, dr = (pad->held & B_RIGHT) != 0;
    float keyT = dr ? 1.f : (dl ? -1.f : 0.f);
    g_steerKey = approach(g_steerKey, keyT, keyT == 0 ? 12.f : 6.f, dt);
    if (fabsf(steer) < 0.01f) steer = g_steerKey;
    in->steer = clampf(steer, -1, 1);
    g_thrIn = approach(g_thrIn, (pad->held & B_CROSS) ? 1.f : 0.f, (pad->held & B_CROSS) ? 9.f : 16.f, dt);
    if ((pad->held & B_CROSS) && g_thrIn > 0.97f) g_thrIn = 1;
    if (!(pad->held & B_CROSS) && g_thrIn < 0.03f) g_thrIn = 0;
    g_brkIn = approach(g_brkIn, (pad->held & B_CIRCLE) ? 1.f : 0.f, 11.f, dt);
    g_cluIn = approach(g_cluIn, (pad->held & B_SQUARE) ? 1.f : 0.f, 18.f, dt);
    in->throttle = g_thrIn; in->brake = g_brkIn;
    in->clutch = (pad->held & B_SQUARE) ? 1.f : (g_cluIn > 0.04f ? g_cluIn : 0.f);
    in->handbrake = (pad->held & B_TRIANGLE) ? 1.f : 0.f;
    in->shiftUp = (pad->pressed & B_R) != 0; in->shiftDown = (pad->pressed & B_L) != 0;
    in->mode = g_sd.set.gearMode; in->assist = g_sd.set.assist;
    in->weather = g_sd.set.weather ? 0.80f : 1.0f;
    g_horn = (pad->held & B_UP) ? 1.f : 0.f;
}

static void play_effects(float dt) {
    Car *c = &g_car;
    float s = sinf(c->h), co = cosf(c->h);
    int gravel = c->surf == SURF_GRAVEL || c->surf == SURF_GRASS, wet = c->surf == SURF_WET || g_sd.set.weather;
    /* dym i ślady */
    float skF = c->skidF, skR = c->skidR;
    for (int w = 0; w < 4; w++) {
        float inten = (w < 2) ? skF : skR;
        if (c->spinV > 2.f && ((c->p.drive != DRV_FWD && w >= 2) || (c->p.drive != DRV_RWD && w < 2))) inten = maxf_(inten, clampf(c->spinV / 9.f, 0, 1));
        float x, z; car_wheel_pos(c, w, &x, &z);
        skid_wheel(&g_sk, w, (g_sd.set.skid && inten > 0.35f && !gravel) ? 1 : 0, x, z, 0.24f, dt);
        emit_wheel_fx(w, dt, c, inten, gravel, wet && !gravel);
    }
    /* kurz i woda przy jeździe po nawierzchni */
    if ((gravel || c->surf == SURF_WET) && c->speed > 5.f) {
        static float acc; acc += dt * c->speed * 1.2f;
        while (acc > 1.f) { acc -= 1.f; int w = (int)(rng_next(&g_rngS) & 3); float x, z; car_wheel_pos(c, w, &x, &z);
            uint32_t col = c->surf == SURF_WET ? RGBA(190, 205, 230, 110) : RGBA(170, 150, 118, 120);
            fx_emit(&g_fx, x, 0.1f, z, (rng_f(&g_rngS) - 0.5f) * 2.f, 1.0f + rng_f(&g_rngS), (rng_f(&g_rngS) - 0.5f) * 2.f - c->vf * 0.1f * co, 0.7f, 0.4f, 1.8f, col, 0, 1.5f, 1.f); }
    }
    /* spaliny */
    g_exhaustT += dt;
    if (g_exhaustT > 0.08f && c->throttleOut > 0.4f) {
        g_exhaustT = 0; float zr = c->p.hullRear;
        fx_emit(&g_fx, c->x + zr * s, 0.35f, c->z + zr * co, -s * 1.5f, 0.3f, -co * 1.5f, 0.7f, 0.25f, 0.9f, RGBA(200, 200, 205, 60), 0, 1.2f, -0.2f);
    }
    /* para i dym z maski */
    if (c->health[1] < 35.f || c->overheat) {
        static float t; t += dt;
        if (t > 0.06f) { t = 0; float zf = c->p.hullFront - 0.6f;
            uint32_t col = c->overheat ? RGBA(240, 240, 245, 150) : RGBA(50, 50, 52, 150);
            fx_emit(&g_fx, c->x + zf * s, 1.0f, c->z + zf * co, (rng_f(&g_rngS) - 0.5f) * 0.6f, 1.6f, (rng_f(&g_rngS) - 0.5f) * 0.6f, 1.3f, 0.5f, 2.2f, col, 0, 0.8f, -0.9f); }
    }
    /* uderzenie */
    if (c->evHit != g_dr.lastHit || (c->evHit != g_lastBonus && 0)) { /* obsłużone w play_events */ }
}

static void play_events(float dt) {
    Car *c = &g_car;
    static unsigned lastHit = 0, lastCone = 0;
    if (g_stateTime < 0.05f) { lastHit = c->evHit; lastCone = c->evCone; }
    if (c->evShift != g_lastShift) { g_lastShift = c->evShift; g_au.shiftSerial++; }   /* stuk skrzyni gra silnik audio w chwili wejścia biegu */
    if (c->evGrind != g_lastGrind) { g_lastGrind = c->evGrind; sfx_play(SFX_GRIND, 0.9f); set_msg("ZGRZYT! Użyj sprzęgła (kwadrat)", RED, 1.5f); }
    if (c->evStall != g_lastStall) { g_lastStall = c->evStall; sfx_play(SFX_STALL, 1.f); set_msg("SILNIK ZGASŁ  -  sprzęgło + gaz", RED, 2.5f); }
    if (c->evPop != g_lastPop) { g_lastPop = c->evPop; if (g_sd.cars[c->idx].tune[T_ENGINE] >= 1 || c->idx == 3) sfx_play(SFX_POP, 0.5f);
        float s = sinf(c->h), co = cosf(c->h); float zr = c->p.hullRear;
        fx_emit(&g_fx, c->x + zr * s, 0.4f, c->z + zr * co, -s * 2.f, 0.2f, -co * 2.f, 0.18f, 0.5f, 1.2f, RGBA(255, 170, 60, 255), 1, 4.f, 0); }
    if (c->evHit != lastHit) {
        lastHit = c->evHit;
        float sev = c->hitSev;
        sfx_play(sev > 7.f ? SFX_CRASH_L : SFX_CRASH_S, clampf(0.45f + sev * 0.07f, 0.5f, 1.f));
        g_camShake = clampf(sev * 0.12f, 0.1f, 1.2f); g_flash = clampf(sev * 0.03f, 0.f, 0.45f);
        /* iskry */
        float s = sinf(c->h), co = cosf(c->h);
        float wx = c->x + c->hitLat * co + c->hitFwd * s, wz = c->z - c->hitLat * s + c->hitFwd * co;
        int ns = (int)(sev * 1.5f); if (ns > 26) ns = 26;
        for (int i = 0; i < ns; i++) fx_emit(&g_fx, wx, 0.6f, wz, (rng_f(&g_rngS) - 0.5f) * 8.f, 1.f + rng_f(&g_rngS) * 4.f, (rng_f(&g_rngS) - 0.5f) * 8.f, 0.5f, 0.28f, 0.1f, RGBA(255, 190, 70, 255), 1, 0.5f, 12.f);
        for (int i = 0; i < 5; i++) fx_emit(&g_fx, wx, 0.5f, wz, (rng_f(&g_rngS) - 0.5f) * 2.f, 0.6f, (rng_f(&g_rngS) - 0.5f) * 2.f, 1.2f, 0.7f, 2.6f, RGBA(80, 80, 84, 150), 0, 1.f, -0.4f);
        /* wgniecenie modelu */
        float dx = -((c->hitLat > 0) ? 1.f : -1.f), dz = 0;
        if (fabsf(c->hitFwd) > fabsf(c->hitLat) * 1.2f) { dx = 0; dz = c->hitFwd > 0 ? -1.f : 1.f; }
        const BodyParams *b = &g_cars[c->idx].body;
        float lz = c->hitFwd + g_model.cgZ;
        mesh_dent(&g_model.body, clampf(c->hitLat, -b->hw, b->hw), 0.55f, lz, dx, dz, 0.9f, clampf(sev * 0.012f, 0.03f, 0.16f));
        if (c->health[0] < 20.f && g_msgT <= 0) set_msg("MOCNO USZKODZONY - napraw w garażu", RED, 2.f);
    }
    if (c->evCone != lastCone) {
        lastCone = c->evCone; sfx_play(SFX_CONE, 0.7f);
        g_camShake = maxf_(g_camShake, 0.05f);
    }
    /* drift */
    if (g_dr.evBank != (int)g_lastBank) { g_lastBank = (unsigned)g_dr.evBank; sfx_play(SFX_BANK, 0.8f);
        char b[48]; snprintf(b, sizeof b, "+%d  DRIFT", g_dr.lastBank); set_msg(b, GRN, 2.2f); }
    if (g_dr.evLost != (int)g_lastLost) { g_lastLost = (unsigned)g_dr.evLost; sfx_play(SFX_LOST, 0.8f); }
    if (g_dr.evBonus != (int)g_lastBonus) { g_lastBonus = (unsigned)g_dr.evBonus; sfx_play(SFX_BONUS, 0.5f); }
    if (g_dr.evAch != (int)g_lastAch) { g_lastAch = (unsigned)g_dr.evAch; }
    if (g_dr.nAchQ > 0 && g_toastT <= 0) {
        g_toastId = g_dr.achQueue[0]; for (int i = 1; i < g_dr.nAchQ; i++) g_dr.achQueue[i - 1] = g_dr.achQueue[i]; g_dr.nAchQ--;
        g_toastT = 3.6f; sfx_play(SFX_ACH, 0.9f); do_save();
    }
    (void)dt;
}

/* uderzenia zawieszenia: nagłe zmiany prędkości przechyłu/pochylenia (najazd na krawężnik, lądowanie, mocne hamowanie) */
static void suspension_sound(float dt) {
    const Car *c = &g_car;
    if (g_suspCd > 0) g_suspCd -= dt;
    float dP = fabsf(c->pitchV - g_lastPV), dR = fabsf(c->rollV - g_lastRV);
    g_lastPV = c->pitchV; g_lastRV = c->rollV;
    float k = dP + dR;
    if (k > 0.35f && g_suspCd <= 0.f && c->speed > 2.f && g_stateTime > 0.3f) {
        sfx_play(SFX_SUSP, clampf(0.35f + k * 0.5f, 0.4f, 1.f));
        g_au.bump = k; g_au.bumpSerial++;                           /* dla dźwięków uszkodzonego zawieszenia / nadwozia */
        g_suspCd = 0.22f;
    }
}

static void update_audio_play(void) {
    Car *c = &g_car;
    g_au.rpm = c->rpm; g_au.load = c->engineLoad; g_au.speed = c->speed; g_au.limiter = c->limiter > 0 ? 1.f : 0.f;
    float sk = maxf_(c->skidF, c->skidR); if (c->spinV > 2.f) sk = maxf_(sk, clampf(c->spinV / 10.f, 0, 1));
    if (c->speed < 1.5f && c->spinV < 2.f) sk = 0;
    g_au.skid = sk; g_au.gravel = (c->surf == SURF_GRAVEL || c->surf == SURF_GRASS) ? 1.f : 0.f;
    g_au.rain = g_sd.set.weather ? 1.f : 0.f; g_au.horn = g_horn > 0.5f; g_au.overheat = c->overheat;
    if (c->stalled) g_au.engineOn = 0; else g_au.engineOn = 1;
    /* nowe: charakter auta, nawierzchnia, hamowanie, zmiana biegu, drżenie i perspektywa kamery */
    g_au.carId = c->idx; g_au.surf = c->surf; g_au.lock = c->lockAmt;
    g_au.shiftCut = c->shiftTimer > 0.f ? 1.f : 0.f;
    g_au.shake = clampf(g_camShake, 0.f, 1.f);
    g_au.brake = (c->vf > 0.5f) ? clampf(g_in.brake, 0.f, 1.f) : 0.f;
    g_au.dmgBody = 1.f - c->health[0] / 100.f; g_au.dmgEngine = 1.f - c->health[1] / 100.f; g_au.dmgGear = 1.f - c->health[2] / 100.f;
    g_au.dmgSusp = 1.f - c->health[3] / 100.f; g_au.dmgBrake = 1.f - c->health[4] / 100.f;
    g_au.dmgAll = 1.f - (c->health[0] + c->health[1] + c->health[2] + c->health[3] + c->health[4]) / (5.f * 100.f);
    g_au.cx = c->x; g_au.cz = c->z;
    float fx = g_camData.target.x - g_camData.eye.x, fz = g_camData.target.z - g_camData.eye.z;
    float fl = sqrtf(fx * fx + fz * fz);
    g_au.lx = g_camData.eye.x; g_au.lz = g_camData.eye.z;
    if (fl > 1e-4f) { g_au.rx = -fz / fl; g_au.rz = fx / fl; }     /* wektor "w prawo" kamery (jak w renderze) */
    /* tytuł nowego utworu */
    if (music_serial() != g_npSerial) { g_npSerial = music_serial(); if (music_title()[0] && g_sd.set.music == 4) g_npT = 4.5f; }
}

/* ============================================================ HUD */
static void draw_nowplaying(void) {
    if (g_npT <= 0.f || g_sd.set.music == 0) return;
    const char *t = (g_sd.set.music == 4) ? music_title() : k_music[g_sd.set.music];
    if (!t[0]) return;
    char b[120]; snprintf(b, sizeof b, "RADIO  %s", t);
    int len = (int)strlen(b);
    while (len > 8 && r_text_width(b, 1) > 270.f) { len--; while (len > 8 && (b[len] & 0xC0) == 0x80) len--; b[len] = 0; }   /* przytnij (UTF-8 bezpiecznie) */
    float a = clampf(g_npT / 0.5f, 0.f, 1.f) * (g_npT > 4.2f ? clampf((4.5f - g_npT) / 0.3f, 0.f, 1.f) : 1.f);
    float w = r_text_width(b, 1);
    r_rect(240 - w * 0.5f - 8, 242, w + 16, 16, RGBA(8, 10, 22, (int)(170 * a)));
    r_rect(240 - w * 0.5f - 8, 242, 3, 16, col_alpha(ACC, a));
    r_text_center(240, 246, b, 1, col_alpha(TXT, a));
}

static void hud_gauge(float cx, float cy, float frac, int redFrom, uint32_t base) {
    const float a0 = 2.36f, a1 = 7.07f;
    r_arc(cx, cy, 40, 47, a0, a1, RGBA(10, 12, 22, 190));
    float f = clampf(frac, 0, 1);
    float rf = (float)redFrom / 100.f;
    float e1 = minf_(f, rf);
    if (e1 > 0) r_arc(cx, cy, 41, 46, a0, a0 + (a1 - a0) * e1, base);
    if (f > rf) r_arc(cx, cy, 41, 46, a0 + (a1 - a0) * rf, a0 + (a1 - a0) * f, RGBA(255, 60, 50, 255));
    /* podziałka */
    for (int i = 0; i <= 8; i++) { float a = a0 + (a1 - a0) * i / 8.f; r_line(cx + cosf(a) * 36, cy + sinf(a) * 36, cx + cosf(a) * 40, cy + sinf(a) * 40, 1.5f, i * 100 / 8 >= redFrom ? RED : DIM); }
    /* wskazówka */
    float a = a0 + (a1 - a0) * f;
    r_line(cx, cy, cx + cosf(a) * 36, cy + sinf(a) * 36, 2.0f, RGBA(255, 255, 255, 230));
    r_rect(cx - 2, cy - 2, 4, 4, RGBA(255, 255, 255, 255));
}

static void draw_hud(void) {
    Car *c = &g_car; char b[64];
    int mph = g_sd.set.mph;
    float spd = c->speed * (mph ? 2.23694f : 3.6f);
    /* winieta i linie prędkości */
    r_rect_grad(0, 0, 480, 26, RGBA(0, 0, 0, 90), RGBA(0, 0, 0, 0));
    r_rect_grad(0, 220, 480, 52, RGBA(0, 0, 0, 0), RGBA(0, 0, 0, 130));
    /* obrotomierz */
    hud_gauge(58, 216, c->rpm / (c->p.redline * 1.1f), (int)(c->p.redline / (c->p.redline * 1.1f) * 100.f * 0.93f), RGBA(90, 200, 255, 255));
    const char *gs; char gb[4];
    if (c->gear == -1) gs = "R"; else if (c->gear == 0) gs = "N"; else { snprintf(gb, sizeof gb, "%d", c->gear); gs = gb; }
    r_text_center(58, 205, gs, 2, c->gear == 0 ? DIM : RGBA(255, 255, 255, 255));
    snprintf(b, sizeof b, "%d", (int)(c->rpm / 10) * 10); r_text_center(58, 236, b, 1, DIM);
        /* prędkościomierz */
    hud_gauge(422, 216, spd / (mph ? 150.f : 240.f), 85, RGBA(255, 196, 40, 255));
    snprintf(b, sizeof b, "%d", (int)spd); r_text_center(422, 206, b, 1.5f, RGBA(255, 255, 255, 255));
    r_text_center(422, 225, mph ? "mph" : "km/h", 1, DIM);
    /* stan, temperatura */
    float cond = cs_condition(&(CarState){ .health = { c->health[0], c->health[1], c->health[2], c->health[3], c->health[4] } });
    r_text(8, 8, "STAN", 1, DIM); draw_bar(44, 11, 60, cond / 100.f, cond > 60 ? GRN : (cond > 30 ? ACC : RED));
    snprintf(b, sizeof b, "Cr %d", g_sd.credits); r_text_shadow(8, 24, b, 1, ACC);
    snprintf(b, sizeof b, "Sesja %u", g_dr.sessionScore); r_text_shadow(8, 38, b, 1, DIM);
    if (g_sd.set.showFps) { snprintf(b, sizeof b, "%.0f fps", g_fps); r_text(8, 52, b, 1, GRN); }
    /* wynik driftu */
    if (g_dr.active) {
        snprintf(b, sizeof b, "%d", (int)g_dr.comboScore);
        uint32_t col = g_dr.drifting ? RGBA(255, 255, 255, 255) : RGBA(255, 220, 120, 255);
        r_text_center(240, 8, b, 2, col);
        snprintf(b, sizeof b, "x%d", (int)g_dr.mult);
        r_text_shadow(240 + r_text_width("00000", 2) * 0.5f + 8, 10, b, 1.5f, RGBA(255, 120 + (int)(g_dr.mult * 12), 50, 255));
        if (!g_dr.drifting) r_rect(190, 40, 100.f * clampf(g_dr.grace / 1.1f, 0, 1), 4, GRN);
        else if (g_dr.inZone) r_text_center(240, 38 + 0, "STREFA x2", 1, ACC);
        if (g_dr.drifting && g_dr.inZone) r_text_center(240, 50, "STREFA x2", 1, ACC);
    } else if (c->inZone) r_text_center(240, 10, "STREFA DRIFTU x2", 1, ACC);
    /* bonusy */
    for (int i = 0; i < 6; i++) if (g_dr.pop[i].t > 0) {
        float a = clampf(g_dr.pop[i].t / 0.6f, 0, 1); uint32_t col = col_alpha(g_dr.pop[i].col, a);
        if (g_dr.pop[i].pts) snprintf(b, sizeof b, "%s +%d", g_dr.pop[i].text, g_dr.pop[i].pts); else snprintf(b, sizeof b, "%s", g_dr.pop[i].text);
        r_text_shadow(240 - r_text_width(b, 1) * 0.5f, 62 + i * 14, b, 1, col);
    }
    if (g_msgT > 0) { float a = clampf(g_msgT / 0.5f, 0, 1); r_text_center(240, 148, g_msg, 1.5f - (r_text_width(g_msg, 1.5f) > 440 ? 0.5f : 0.f), col_alpha(g_msgCol, a)); }
    if (g_toastT > 0 && g_toastId >= 0) {
        float k = g_toastT > 3.2f ? (3.6f - g_toastT) / 0.4f : (g_toastT < 0.4f ? g_toastT / 0.4f : 1.f);
        float y = -34 + 40 * k;
        r_rect(120, y, 240, 30, RGBA(10, 14, 30, 230)); r_rect(120, y, 3, 30, ACC);
        r_text(130, y + 3, "OSIĄGNIĘCIE", 1, ACC); r_text(130, y + 16, g_ach[g_toastId].name, 1, TXT);
        snprintf(b, sizeof b, "+%d", g_ach[g_toastId].reward); r_text(350 - r_text_width(b, 1), y + 10, b, 1, GRN);
    }
    draw_nowplaying();
    if (g_resetHold > 0.05f) { r_rect(190, 120, 100, 6, RGBA(0, 0, 0, 160)); r_rect(190, 120, 100 * clampf(g_resetHold / 0.8f, 0, 1), 6, ACC); r_text_center(240, 106, "Reset pojazdu...", 1, TXT); }
}

static void play_scene(Scene *sc) {
    memset(sc, 0, sizeof *sc);
    sc->w = &g_w; sc->car = &g_car; sc->fx = &g_fx; sc->sk = &g_sk; sc->cam = g_camData;
    sc->drawWorld = 1; sc->drawCar = 1; sc->hideCarBody = (g_cam == 2);
    sc->tod = g_sd.set.timeOfDay; sc->rain = g_sd.set.weather; sc->time = g_time;
    sc->headlights = g_headlights; sc->brake = g_in.brake > 0.1f ? g_in.brake : (g_car.gear == -1 && g_in.throttle > 0.1f ? 0.3f : 0.f);
    sc->neon = g_sd.cars[g_car.idx].neon ? (g_sd.set.timeOfDay > 0 ? 1.f : 0.5f) : 0;
    sc->flash = g_flash;
}

static const char *k_pause[7] = { "Wznów", "Reset pojazdu", "Reflektory", "Pora dnia", "Pogoda", "Radio: następny utwór", "Zakończ jazdę" };
static void ui_pause(const Pad *pad, float dt, Nav nv) {
    (void)dt;
    const int n = 7;
    if (nv.up) { g_cur[8] = (g_cur[8] + n - 1) % n; sfx_play(SFX_UI_MOVE, 0.7f); }
    if (nv.down) { g_cur[8] = (g_cur[8] + 1) % n; sfx_play(SFX_UI_MOVE, 0.7f); }
    int d = nv.right ? 1 : (nv.left ? -1 : 0);
    if (g_cur[8] == 2 && (d || nv.ok)) { g_headlights = !g_headlights; sfx_play(SFX_SWITCH, 0.9f); }
    if (g_cur[8] == 3 && (d || nv.ok)) { g_sd.set.timeOfDay = (g_sd.set.timeOfDay + (d ? d : 1) + 3) % 3; g_headlights = g_sd.set.timeOfDay > 0; sfx_play(SFX_SWITCH, 0.8f); }
    if (g_cur[8] == 4 && (d || nv.ok)) { g_sd.set.weather = !g_sd.set.weather; sfx_play(SFX_UI_MOVE, 0.7f); }
    if (nv.ok) {
        if (g_cur[8] == 0) { goto_state(S_PLAY); g_au.mode = 1; }
        else if (g_cur[8] == 1) {
            float h = g_w.spawnH;
            for (int i = 0; i < NUM_PARTS; i++) g_sd.cars[g_sd.selected].health[i] = g_car.health[i];   /* reset nie naprawia */
            car_init(&g_car, g_sd.selected, &g_sd.cars[g_sd.selected], g_w.spawnX, g_w.spawnZ, h);
            for (int i = 0; i < NUM_PARTS; i++) g_car.health[i] = g_sd.cars[g_sd.selected].health[i];
            drift_cancel(&g_dr, 0); skid_clear(&g_sk); world_reset_cones(&g_w); g_camAng = h; goto_state(S_PLAY); g_au.mode = 1;
            g_car.autoRev = 0; g_dr.lastHit = g_car.evHit; g_dr.lastCone = g_car.evCone;
            g_lastShift = g_lastGrind = g_lastPop = g_lastStall = 0;
        } else if (g_cur[8] == 5) { radio_next(); }
        else if (g_cur[8] == 6) { end_play(); goto_state(S_SUMMARY); }
    }
    if ((pad->pressed & B_START) || nv.back) { goto_state(S_PLAY); g_au.mode = 1; }
    Scene sc; play_scene(&sc); sc.hideCarBody = 0;
    /* menu */
    r_rect(0, 0, 480, 272, RGBA(0, 0, 0, 120));
    r_rect(130, 50, 220, 192, RGBA(8, 10, 22, 230));
    r_text_center(240, 58, "PAUZA", 2, ACC);
    char vb[7][32]; const char *vals[7] = { "", "", "", "", "", "", "" };
    snprintf(vb[2], 32, "< %s >", g_headlights ? "włączone" : "wyłączone"); vals[2] = vb[2];
    snprintf(vb[3], 32, "< %s >", k_tod[g_sd.set.timeOfDay]); vals[3] = vb[3];
    snprintf(vb[4], 32, "< %s >", g_sd.set.weather ? "Deszcz" : "Słonecznie"); vals[4] = vb[4];
    menu_list(7, k_pause, vals, NULL, g_cur[8], 84, 142, 200);
    draw_nowplaying();
    r_text_center(240, 226, "START wznów", 1, DIM);
}

static void ui_summary(const Pad *pad, float dt, Nav nv) {
    (void)pad; (void)dt;
    if (nv.ok || nv.back) { sfx_play(SFX_UI_OK, 0.9f); goto_state(S_MENU); }
    menu_title("PODSUMOWANIE JAZDY", NULL);
    r_rect(100, 56, 280, 160, RGBA(8, 10, 22, 220));
    char b[64];
    snprintf(b, sizeof b, "Drift Score: %u", g_dr.sessionScore); r_text_shadow(120, 70, b, 1, TXT);
    snprintf(b, sizeof b, "Najlepsze combo: %u", g_dr.bestCombo); r_text_shadow(120, 90, b, 1, TXT);
    snprintf(b, sizeof b, "Zarobione: %+d Cr", g_sd.credits - g_startCredits); r_text_shadow(120, 110, b, 1, GRN);
    snprintf(b, sizeof b, "Zbite stożki: %d", g_dr.sessionCones); r_text_shadow(120, 130, b, 1, TXT);
    snprintf(b, sizeof b, "Driftów zbankowanych: %d", g_dr.sessionDrifts); r_text_shadow(120, 150, b, 1, TXT);
    snprintf(b, sizeof b, "Stan auta: %.0f%%", cs_condition(&g_sd.cars[g_sd.selected])); r_text_shadow(120, 170, b, 1, cs_condition(&g_sd.cars[g_sd.selected]) > 60 ? GRN : RED);
    r_text_center(240, 196, "X - kontynuuj", 1, DIM);
}

/* ============================================================ główna klatka */
int game_frame(const Pad *pad, float dt) {
    if (dt > 0.05f) dt = 0.05f;
    if (dt < 0.0005f) dt = 0.0005f;
    g_time += dt; g_stateTime += dt;
    g_fpsAcc += dt; g_fpsN++;
    if (g_fpsAcc > 0.5f) { g_fps = g_fpsN / g_fpsAcc; g_fpsAcc = 0; g_fpsN = 0; }
    if (g_errT > 0) g_errT -= dt;
    if (g_msgT > 0) g_msgT -= dt;
    if (g_toastT > 0) g_toastT -= dt;
    if (g_npT > 0) g_npT -= dt;
    g_flash = maxf_(0.f, g_flash - dt * 2.5f);
    g_showAng += dt * 0.55f;
    apply_audio_settings();
    Nav nv = get_nav(pad, dt);
    if (g_modelDirty && g_state != S_PLAY && g_state != S_PAUSE && g_state != S_SPLASH && g_state != S_SUMMARY) rebuild_model();

    Scene sc; memset(&sc, 0, sizeof sc); r_begin();
    int menuScene = 1;
    switch (g_state) {
    case S_SPLASH: {
        if (g_modelDirty) rebuild_model();
        g_au.mode = 0; g_au.track = 0;
        r_rect_grad(0, 0, 480, 272, RGBA(0, 0, 0, 0), RGBA(0, 0, 0, 150));
        float k = smooth01(g_stateTime / 0.8f);
        r_text_center(240, 56, "SEAT TOLEDO II", 4, col_alpha(ACC, k));
        r_text_center(240, 106, "F R E E   R I D E", 2, col_alpha(TXT, k));
        if (fmodf(g_time, 1.2f) < 0.8f) r_text_center(240, 220, "Naciśnij X lub START", 1, TXT);
        r_text_center(240, 250, "Drift  |  Tuning  |  Garaż", 1, DIM);
        if ((pad->pressed & (B_CROSS | B_START)) && g_stateTime > 0.4f) { sfx_play(SFX_UI_OK, 1.f); goto_state(S_MENU); }
        if (g_stateTime > 20.f) goto_state(S_MENU);
    } break;
    case S_MENU: ui_main(pad, dt, nv); break;
    case S_GARAGE: ui_garage(pad, dt, nv); break;
    case S_DEALER: ui_dealer(pad, dt, nv); break;
    case S_TUNE: ui_tune(pad, dt, nv); break;
    case S_VISUAL: ui_visual(pad, dt, nv); break;
    case S_STATS: ui_stats(pad, dt, nv); break;
    case S_ACH: ui_ach(pad, dt, nv); break;
    case S_SETTINGS: ui_settings(pad, dt, nv); break;
    case S_AUDIO: ui_audio(pad, dt, nv); break;
    case S_SUMMARY: ui_summary(pad, dt, nv); break;
    case S_PAUSE: menuScene = 0; ui_pause(pad, dt, nv); break;
    case S_PLAY: {
        menuScene = 0;
        if (pad->pressed & B_START) { goto_state(S_PAUSE); g_au.mode = 2; g_cur[8] = 0; sfx_play(SFX_UI_OK, 0.7f); break; }
        /* SELECT: krótkie naciśnięcie = kamera, przytrzymanie = następny utwór w radiu */
        if (pad->held & B_SELECT) {
            g_selHold += dt;
            if (!g_selFired && g_selHold > 0.5f) { g_selFired = 1; radio_next(); }
        } else {
            if (g_selHold > 0.f && !g_selFired) {
                g_cam = (g_cam + 1) % 5; sfx_play(SFX_UI_MOVE, 0.7f);
                static const char *cn[5] = { "KAMERA: za autem", "KAMERA: daleko", "KAMERA: maska", "KAMERA: z góry", "KAMERA: filmowa" }; set_msg(cn[g_cam], TXT, 1.2f);
            }
            g_selHold = 0; g_selFired = 0;
        }
        if (pad->held & B_DOWN) g_resetHold += dt; else g_resetHold = 0;
        if (g_resetHold > 0.8f) {
            g_resetHold = 0; float h = g_car.h; g_car.vf = g_car.vl = g_car.w = 0; g_car.x = g_car.x; g_car.pitch = g_car.roll = 0; g_car.gear = 1; g_car.stalled = 0;
            g_car.h = h; drift_cancel(&g_dr, 0); set_msg("Auto ustawione", TXT, 1.f);
        }
        read_input(pad, dt);
        { int hbNow = (pad->held & B_TRIANGLE) != 0;        /* hamulec ręczny: zapadka przy zaciąganiu, stuk przy zwolnieniu */
          if (hbNow && !g_hbPrev) sfx_play(SFX_HB, 0.75f);
          if (!hbNow && g_hbPrev) sfx_play(SFX_HB_OFF, 0.7f);
          g_hbPrev = hbNow; g_au.hb = hbNow; }
        /* kamery filmowe zmieniają kierunek – brak wpływu na sterowanie */
        car_update(&g_car, &g_in, &g_w, dt);
        if (g_car.h > 1000.f || g_car.h < -1000.f) g_car.h = wrap_pi(g_car.h);
        drift_update(&g_dr, &g_car, &g_w, dt, &g_sd);
        play_effects(dt);
        play_events(dt);
        suspension_sound(dt);
        fx_update(&g_fx, dt);
        update_audio_play();
        update_camera(dt);
        g_saveTimer += dt;
        if (g_saveTimer > 60.f) { g_saveTimer = 0; for (int i = 0; i < NUM_PARTS; i++) g_sd.cars[g_sd.selected].health[i] = g_car.health[i]; do_save(); }
        play_scene(&sc);
        draw_hud();
    } break;
    }
    /* scena musi byc zawsze wypelniona, takze w klatce zmiany stanu */
    if (!menuScene && (g_state == S_PLAY || g_state == S_PAUSE)) { play_scene(&sc); if (g_state == S_PAUSE) sc.hideCarBody = 0; }
    else showroom_scene(&sc);
    if (g_errT > 0 && g_err) { r_rect(110, 120, 260, 28, RGBA(60, 10, 14, 240)); r_text_center(240, 128, g_err, 1, RGBA(255, 220, 220, 255)); }
    if (g_state == S_PLAY || g_state == S_PAUSE) { if (g_state == S_PAUSE) { /* FX zamrożone */ } }
    r_render(&sc);
    return 1;
}
