/* SEAT TOLEDO II – FREE RIDE: silnik dźwięku (v1.4).
   Magistrale: muzyka, silnik, efekty auta, otoczenie, interfejs (osobne głośności).
   Źródła: (1) próbki z audio/bank.sfb: silnik (V8 + Porsche 911 – warstwy RPM), strzały z wydechu, klakson, stuknięcia
               skrzyni, pisk opon i opcjonalne własne dźwięki (patrz tools/build_assets.py),
           (2) muzyka strumieniowana z audio/musicNN.sfr (IMA ADPCM) wg audio/playlist.txt – WYŁĄCZNIE utwory z plików,
           (3) tło strumieniowane z audio/ambNN.sfr (miasto) i audio/rain.sfr (deszcz, opcjonalnie),
           (4) syntezator – tylko jako zapas, gdy brakuje plików (nie ma już muzyki syntezowanej). */
#include "audio.h"
#include "stream.h"
#include "world.h"
#ifdef SFR_PSP
#include <pspkernel.h>
#include <pspaudio.h>
#include <pspfpu.h>
#endif

AudioShared g_au;

/* ------------------------------------------------------------------------- */
#define TBL 2048
#define SB 64                                          /* długość bloku miksera (klatki) */
static float s_sin[TBL + 1];
static float s_engLow[TBL + 1], s_engHigh[TBL + 1];
static int s_ready = 0;

static inline float sin_t(float ph) {                  /* ph w cyklach */
    ph -= floorf(ph);
    float x = ph * TBL; int i = (int)x; float f = x - i;
    return s_sin[i] + (s_sin[i + 1] - s_sin[i]) * f;
}
static inline float tbl_t(const float *t, float ph) {
    ph -= floorf(ph);
    float x = ph * TBL; int i = (int)x; float f = x - i;
    return t[i] + (t[i + 1] - t[i]) * f;
}
/* exp(-k/AU_RATE) bez wywołania expf: wystarczająco dokładne dla małych k */
static inline float dec(float k) { float x = k * (1.0f / AU_RATE); return 1.f - x + 0.5f * x * x; }

static uint32_t s_rng = 22222u;
static inline float noise(void) {
    s_rng = s_rng * 1664525u + 1013904223u;
    return ((int32_t)s_rng >> 8) * (1.0f / 8388608.0f);
}
static inline float rnd01(void) { return noise() * 0.5f + 0.5f; }

void audio_tables_init(void) {
    if (s_ready) return;
    for (int i = 0; i <= TBL; i++) s_sin[i] = sinf(TAU_F * i / TBL);
    for (int i = 0; i <= TBL; i++) {
        float ph = (float)i / TBL, lo = 0, hi = 0;
        for (int k = 1; k <= 6; k++) lo += sinf(TAU_F * k * ph + 0.7f * k) / powf((float)k, 1.5f);
        for (int k = 1; k <= 18; k++) hi += sinf(TAU_F * k * ph + 0.35f * k) / powf((float)k, 0.85f);
        s_engLow[i] = lo * 0.5f; s_engHigh[i] = hi * 0.28f;
    }
    float m1 = 0, m2 = 0;
    for (int i = 0; i < TBL; i++) { m1 = maxf_(m1, absf_(s_engLow[i])); m2 = maxf_(m2, absf_(s_engHigh[i])); }
    for (int i = 0; i <= TBL; i++) { s_engLow[i] /= m1; s_engHigh[i] /= m2; }
    s_ready = 1;
}

/* ------------------------------------------------------------------------- */
/* ścieżki i bank próbek */
static char s_dir[300] = "audio/";

void audio_set_dir(const char *argv0) {
    const char *env = getenv("SFR_AUDIO_DIR");
    if (env && env[0]) { snprintf(s_dir, sizeof s_dir, "%s%s", env, env[strlen(env) - 1] == '/' ? "" : "/"); return; }
    if (!argv0) return;
    const char *slash = strrchr(argv0, '/');
    if (slash) {
        size_t n = (size_t)(slash - argv0 + 1);
        if (n < sizeof s_dir - 16) { memcpy(s_dir, argv0, n); strcpy(s_dir + n, "audio/"); }
    }
}

typedef struct { const int16_t *d; int n; float f0, gain; int ls, le; } Smp;
#define MAXLAY 12
static Smp s_lay[MAXLAY]; static int s_nLay;      /* warstwy silnika rosnąco wg f0 */
static Smp s_pop[8]; static int s_nPop;
static Smp s_skid;
static Smp s_horn, s_hornR;                       /* klakson: atak+pętla (zakres pętli ls..le) i wybrzmienie */
/* zestawy efektów z nagrań – dowolna liczba wariantów (nazwa wpisu = prefiks + numer), wybór losowy */
enum { SS_SHIFT, SS_BRKON, SS_BRKOFF, SS_STATIC, SS_DTICK, SS_DRATTLE, SS_DSQUEAK, SS_DCLANK, SS_DCREAK, SS_COUNT };
static const char *k_ssName[SS_COUNT] = { "shift", "brkon", "brkoff", "static", "dtick", "drattle", "dsqueak", "dclank", "dcreak" };
#define SS_MAX 6
static struct { Smp s[SS_MAX]; int n; } s_ss[SS_COUNT];
static uint8_t *s_bankMem; static int s_haveBank;

static uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static float rdf(const uint8_t *p) { float v; memcpy(&v, p, 4); return v; }

static void bank_load(void) {
    char p[340]; snprintf(p, sizeof p, "%sbank.sfb", s_dir);
    FILE *f = fopen(p, "rb");
    if (!f) return;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    if (sz < 64 || sz > 8 * 1024 * 1024) { fclose(f); return; }
    uint8_t *m = (uint8_t *)malloc((size_t)sz + 16);
    if (!m) { fclose(f); return; }
    size_t r = fread(m, 1, (size_t)sz, f); fclose(f);
    if ((long)r != sz || memcmp(m, "SFB1", 4) != 0 || rd32(m + 4) != AU_RATE) { free(m); return; }
    uint32_t cnt = rd32(m + 8);
    if (cnt == 0 || cnt > 64 || 12 + cnt * 44 > (uint32_t)sz) { free(m); return; }
    for (uint32_t i = 0; i < cnt; i++) {
        const uint8_t *e = m + 12 + i * 44;
        char name[17]; memcpy(name, e, 16); name[16] = 0;
        uint32_t off = rd32(e + 16), fr = rd32(e + 20), ls = rd32(e + 24), le = rd32(e + 28);
        if ((uint64_t)off + (uint64_t)fr * 2 > (uint64_t)sz || fr < 64 || (off & 1)) continue;
        Smp sm = { (const int16_t *)(m + off), (int)fr, rdf(e + 36), rdf(e + 40), (int)ls, (int)le };
        if ((!strncmp(name, "idle", 4) || !strncmp(name, "rev", 3)) && sm.f0 > 20.f && s_nLay < MAXLAY) {
            int j = s_nLay++;
            while (j > 0 && s_lay[j - 1].f0 > sm.f0) { s_lay[j] = s_lay[j - 1]; j--; }
            s_lay[j] = sm;
        } else if (!strncmp(name, "pop", 3) && s_nPop < 8) s_pop[s_nPop++] = sm;
        else if (!strcmp(name, "skid")) s_skid = sm;
        else if (!strcmp(name, "horn")) { if (sm.le > sm.ls + 256 && sm.le <= sm.n) s_horn = sm; }
        else if (!strcmp(name, "horn_r")) s_hornR = sm;
        else for (int k = 0; k < SS_COUNT; k++)
            if (!strncmp(name, k_ssName[k], strlen(k_ssName[k])) && s_ss[k].n < SS_MAX) { s_ss[k].s[s_ss[k].n++] = sm; break; }
    }
    s_bankMem = m;
    s_haveBank = (s_nLay >= 2);
}
int audio_have_bank(void) { return s_haveBank; }

/* interpolacja Catmull-Rom z zapętleniem */
static inline float smp_read(const int16_t *d, int n, float pos) {
    int i = (int)pos; float f = pos - (float)i;
    int i0 = i - 1; if (i0 < 0) i0 += n;
    int i2 = i + 1; if (i2 >= n) i2 -= n;
    int i3 = i + 2; if (i3 >= n) i3 -= n;
    float y0 = d[i0], y1 = d[i], y2 = d[i2], y3 = d[i3];
    float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return (((c3 * f + c2) * f + c1) * f + y1) * (1.f / 32768.f);
}
static inline float smp_read_lin(const int16_t *d, int n, float pos) {      /* bez zapętlenia (strzały) */
    int i = (int)pos; if (i >= n - 1) return 0;
    float f = pos - (float)i; return ((float)d[i] + ((float)d[i + 1] - (float)d[i]) * f) * (1.f / 32768.f);
}

/* ------------------------------------------------------------------------- */
/* filtry dwukwadratowe (RBJ) – efekt "głośniki w aucie" */
typedef struct { float b0, b1, b2, a1, a2, z1[2], z2[2]; } Bq;
static inline float bq_run(Bq *q, int ch, float x) {
    float y = q->b0 * x + q->z1[ch];
    q->z1[ch] = q->b1 * x - q->a1 * y + q->z2[ch];
    q->z2[ch] = q->b2 * x - q->a2 * y;
    return y;
}
static void bq_norm(Bq *q, float b0, float b1, float b2, float a0, float a1, float a2) {
    q->b0 = b0 / a0; q->b1 = b1 / a0; q->b2 = b2 / a0; q->a1 = a1 / a0; q->a2 = a2 / a0;
}
static void bq_peak(Bq *q, float f, float dB, float Q) {
    float A = powf(10.f, dB / 40.f), w = TAU_F * f / AU_RATE, cw = cosf(w), al = sinf(w) / (2.f * Q);
    bq_norm(q, 1.f + al * A, -2.f * cw, 1.f - al * A, 1.f + al / A, -2.f * cw, 1.f - al / A);
}
static void bq_lshelf(Bq *q, float f, float dB) {
    float A = powf(10.f, dB / 40.f), w = TAU_F * f / AU_RATE, cw = cosf(w), sA = sqrtf(A), al = sinf(w) / 2.f * 1.41421356f;
    bq_norm(q, A * ((A + 1) - (A - 1) * cw + 2 * sA * al), 2 * A * ((A - 1) - (A + 1) * cw), A * ((A + 1) - (A - 1) * cw - 2 * sA * al),
            (A + 1) + (A - 1) * cw + 2 * sA * al, -2 * ((A - 1) + (A + 1) * cw), (A + 1) + (A - 1) * cw - 2 * sA * al);
}
static void bq_hshelf(Bq *q, float f, float dB) {
    float A = powf(10.f, dB / 40.f), w = TAU_F * f / AU_RATE, cw = cosf(w), sA = sqrtf(A), al = sinf(w) / 2.f * 1.41421356f;
    bq_norm(q, A * ((A + 1) + (A - 1) * cw + 2 * sA * al), -2 * A * ((A - 1) + (A + 1) * cw), A * ((A + 1) + (A - 1) * cw - 2 * sA * al),
            (A + 1) - (A - 1) * cw + 2 * sA * al, 2 * ((A - 1) - (A + 1) * cw), (A + 1) - (A - 1) * cw - 2 * sA * al);
}
static void bq_hpf(Bq *q, float f, float Q) {
    float w = TAU_F * f / AU_RATE, cw = cosf(w), al = sinf(w) / (2.f * Q);
    bq_norm(q, (1 + cw) / 2, -(1 + cw), (1 + cw) / 2, 1 + al, -2 * cw, 1 - al);
}
#define NCARBQ 5
static Bq s_carBq[NCARBQ];
static int s_bqInit = 0;
static void carspeaker_init(void) {
    if (s_bqInit) return;
    memset(s_carBq, 0, sizeof s_carBq);
    bq_hpf(&s_carBq[0], 52.f, 0.85f);          /* małe głośniki nie schodzą poniżej ~50 Hz */
    bq_lshelf(&s_carBq[1], 108.f, 6.5f);       /* "kopnięcie" basu w kabinie */
    bq_peak(&s_carBq[2], 380.f, -2.6f, 0.9f);  /* wycięcie "pudła" */
    bq_peak(&s_carBq[3], 2900.f, 2.4f, 0.9f);  /* obecność wokalu */
    bq_hshelf(&s_carBq[4], 8200.f, -3.5f);     /* górę przycina tapicerka i drzwi */
    s_bqInit = 1;
}

/* ------------------------------------------------------------------------- */
/* efekty jednorazowe */
enum { BUS_UI = 0, BUS_CAR = 1, BUS_MUSIC = 2 };
static const uint8_t s_voiceBus[SFX_COUNT] = {
    BUS_UI, BUS_UI, BUS_UI, BUS_UI, BUS_UI, BUS_UI, BUS_UI, BUS_UI,                       /* UI_MOVE .. BONUS */
    BUS_CAR, BUS_CAR, BUS_CAR, BUS_CAR, BUS_CAR, BUS_CAR, BUS_CAR, BUS_CAR,               /* CRASH_S .. STALL */
    BUS_CAR, BUS_CAR, BUS_UI, BUS_UI,                                                     /* START NEAR REPAIR ERROR */
    BUS_CAR, BUS_CAR, BUS_CAR, BUS_MUSIC,                                                 /* HB_OFF SWITCH SUSP RADIO */
    BUS_CAR, BUS_CAR,                                                                     /* BRAKE_ON BRAKE_OFF */
    BUS_CAR, BUS_CAR, BUS_CAR, BUS_CAR, BUS_CAR };                                        /* DMG_TICK RATTLE SQUEAK CLANK CREAK */
/* które efekty mają wersję z nagrania (zestaw próbek w banku) i z jaką głośnością bazową */
static const int8_t k_sfxSet[SFX_COUNT] = {
    -1, -1, -1, -1, -1, -1, -1, -1,                       /* UI */
    -1, -1, -1, SS_SHIFT, -1, -1, -1, -1,                 /* CRASH_S CRASH_L CONE SHIFT GRIND POP HB STALL */
    -1, -1, -1, -1,                                       /* START NEAR REPAIR ERROR */
    -1, -1, -1, SS_STATIC,                                /* HB_OFF SWITCH SUSP RADIO */
    SS_BRKON, SS_BRKOFF,
    SS_DTICK, SS_DRATTLE, SS_DSQUEAK, SS_DCLANK, SS_DCREAK };
static const float k_ssLevel[SS_COUNT] = { 0.55f, 0.8f, 0.7f, 0.6f, 0.7f, 0.8f, 0.7f, 0.9f, 0.8f };

typedef struct { int id; float t, vol, ph, f, pos, rate; int on, aux; } Voice;
#define NVOICE 20
static Voice s_voice[NVOICE];
#define QN 48
static volatile int s_qh = 0, s_qt = 0;
static struct { int id; float vol; } s_q[QN];

void sfx_play(int id, float vol) {
    if (id < 0 || id >= SFX_COUNT) return;
    int n = (s_qh + 1) % QN;
    if (n == s_qt) return;
    s_q[s_qh].id = id; s_q[s_qh].vol = vol;
    s_qh = n;
}
static void voice_start(int id, float vol) {
    int slot = -1; float oldest = -1;
    for (int i = 0; i < NVOICE; i++) {
        if (!s_voice[i].on) { slot = i; break; }
        if (s_voice[i].t > oldest) { oldest = s_voice[i].t; slot = i; }
    }
    Voice *v = &s_voice[slot];
    v->id = id; v->t = 0; v->vol = vol; v->ph = 0; v->f = 0; v->on = 1; v->pos = 0; v->rate = 1.f; v->aux = 0;
    if (id == SFX_POP && s_nPop > 0) { v->aux = 1 + (int)(rnd01() * s_nPop * 0.999f); v->rate = 0.86f + 0.32f * rnd01(); }
    else if (id == SFX_DMG_TICK || id == SFX_DMG_CLANK || id == SFX_DMG_SQUEAK) v->rate = 0.84f + 0.34f * rnd01();    /* każde uderzenie inna barwa */
    if (id != SFX_POP && k_sfxSet[id] >= 0 && s_ss[k_sfxSet[id]].n > 0) {        /* wariant z nagrania, losowy; lekka zmiana wysokości, by się nie powtarzał */
        int ss = k_sfxSet[id];
        v->aux = 1000 + (int)(rnd01() * s_ss[ss].n * 0.999f); v->rate = 0.95f + 0.10f * rnd01();
    }
}
static float voice_sample(Voice *v, float dt) {
    float t = v->t, o = 0;
    if (v->aux >= 1000) {                                                                           /* efekt z nagrania */
        int ss = k_sfxSet[v->id]; const Smp *p = &s_ss[ss].s[v->aux - 1000];
        o = smp_read_lin(p->d, p->n, v->pos) * p->gain * k_ssLevel[ss]; v->pos += v->rate;
        if (v->pos >= (float)p->n - 2.f) v->on = 0;
        v->t += dt;
        return o * v->vol;
    }
    switch (v->id) {
    case SFX_UI_MOVE: o = sin_t(1500.f * t) * expf(-t * 60.f) * 0.5f; if (t > 0.08f) v->on = 0; break;
    case SFX_UI_OK: { float f = t < 0.06f ? 700.f : 1050.f; o = sin_t(f * t) * expf(-t * 16.f) * 0.6f; if (t > 0.25f) v->on = 0; } break;
    case SFX_UI_BACK: o = sin_t((520.f - 200.f * t) * t) * expf(-t * 18.f) * 0.55f; if (t > 0.2f) v->on = 0; break;
    case SFX_ERROR: o = ((fmodf(t * 150.f, 1.f) < 0.5f) ? 1.f : -1.f) * 0.18f * expf(-t * 10.f); if (t > 0.3f) v->on = 0; break;
    case SFX_BUY: {
        float f1 = 1320.f, f2 = 1760.f; float e = expf(-t * 7.f);
        o = (sin_t(f1 * t) * (t < 0.12f ? 1.f : 0.f) + sin_t(f2 * t) * (t > 0.09f ? 1.f : 0.f)) * e * 0.5f;
        o += sin_t(3520.f * t) * expf(-t * 12.f) * 0.15f; if (t > 0.7f) v->on = 0; } break;
    case SFX_ACH: {
        static const float seq[5] = { 523.25f, 659.25f, 783.99f, 1046.5f, 1318.5f };
        int k = (int)(t / 0.09f); if (k > 4) k = 4;
        float tt = t - k * 0.09f; o = sin_t(seq[k] * t) * expf(-tt * 5.f) * 0.5f + sin_t(seq[k] * 2.f * t) * expf(-tt * 9.f) * 0.15f;
        if (t > 1.2f) v->on = 0; } break;
    case SFX_BANK: {
        static const float seq[3] = { 392.f, 523.25f, 659.25f };
        int k = (int)(t / 0.07f); if (k > 2) k = 2;
        float tt = t - k * 0.07f; o = sin_t(seq[k] * t) * expf(-tt * 6.f) * 0.45f;
        if (t > 0.6f) v->on = 0; } break;
    case SFX_LOST: o = (sin_t((200.f - 90.f * t) * t) * 0.4f + noise() * 0.12f) * expf(-t * 5.f); if (t > 0.6f) v->on = 0; break;
    case SFX_BONUS: o = sin_t((900.f + 600.f * t * 4.f) * t) * expf(-t * 14.f) * 0.35f; if (t > 0.25f) v->on = 0; break;
    case SFX_NEAR: o = noise() * expf(-t * 16.f) * 0.18f * sin_t(2.f * t * 3.f); o += sin_t((300.f + 900.f * t) * t) * expf(-t * 10.f) * 0.2f; if (t > 0.4f) v->on = 0; break;
    case SFX_CRASH_S: {
        float e = expf(-t * 14.f); v->f += (noise() - v->f) * 0.18f;
        o = (v->f * 1.8f + sin_t((120.f - 60.f * t) * t) * 0.9f) * e;
        o += (sin_t(430.f * t) + 0.6f * sin_t(1180.f * t)) * expf(-t * 22.f) * 0.10f;            /* metaliczny dźwięk blachy */
        if (t > 0.45f) v->on = 0; } break;
    case SFX_CRASH_L: {
        float e = expf(-t * 5.5f); v->f += (noise() - v->f) * 0.14f;
        o = (v->f * 2.4f + noise() * 0.5f * expf(-t * 20.f) + sin_t((90.f - 35.f * t) * t) * 1.2f) * e
          + sin_t(780.f * t) * 0.22f * expf(-t * 9.f) * (sin_t(11.f * t) * 0.5f + 0.5f);
        o += (sin_t(430.f * t) + 0.6f * sin_t(1180.f * t) + 0.3f * sin_t(2260.f * t)) * expf(-t * 9.f) * 0.14f;
        if (noise() > 0.9993f) v->ph = 1.f;                                                       /* odłamki i drobne brzęki */
        v->ph *= 0.9925f; o += v->ph * sin_t(2800.f * t + 3.f * noise()) * 0.22f * expf(-t * 2.5f);
        if (t > 1.5f) v->on = 0; } break;
    case SFX_CONE: o = (sin_t((280.f - 120.f * t) * t) + noise() * 0.5f) * expf(-t * 22.f) * 0.7f; if (t > 0.25f) v->on = 0; break;
    case SFX_SHIFT: v->f += (noise() - v->f) * 0.5f;
        o = (v->f * 0.9f + sin_t(160.f * t) * 0.6f) * expf(-t * 45.f) * 0.5f + sin_t(96.f * t) * expf(-t * 38.f) * 0.5f;   /* kliknięcie + stuk w skrzyni */
        if (t > 0.14f) { v->on = 0; }
        break;
    case SFX_GRIND: o = (((fmodf(t * 95.f, 1.f) < 0.5f) ? 1.f : -1.f) * 0.5f + noise() * 0.5f) * expf(-t * 7.f) * 0.5f; if (t > 0.45f) v->on = 0; break;
    case SFX_POP:
        if (v->aux > 0 && v->aux <= s_nPop) {                                                      /* prawdziwy strzał z wydechu */
            const Smp *p = &s_pop[v->aux - 1];
            o = smp_read_lin(p->d, p->n, v->pos) * 1.35f; v->pos += v->rate;
            if (v->pos >= (float)p->n - 2.f) v->on = 0;
        } else { v->f += (noise() - v->f) * 0.35f; o = v->f * 2.2f * expf(-t * 35.f); if (t > 0.18f) v->on = 0; }
        break;
    case SFX_HB: {                                                                                 /* zaciąganie: grzechotka zapadki */
        static const float tk[8] = { 0.f, 0.052f, 0.097f, 0.137f, 0.172f, 0.205f, 0.238f, 0.275f };
        float acc = 0;
        for (int j = 0; j < 8; j++) {
            float u = t - tk[j];
            if (u >= 0.f && u < 0.05f) {
                float e = expf(-u * 130.f);
                acc += (noise() * 0.7f + sin_t(1650.f * u) * 0.5f + sin_t(240.f * u) * 0.6f * expf(-u * 60.f)) * e * (j == 7 ? 1.5f : 1.f);
            }
        }
        o = acc * 0.5f; if (t > 0.34f) v->on = 0; } break;
    case SFX_HB_OFF: {                                                                             /* zwolnienie: stuk + sprężyna */
        o = (noise() * 0.5f + sin_t(190.f * t) * 0.8f * expf(-t * 40.f) + sin_t(2400.f * t) * 0.25f * expf(-t * 90.f)) * expf(-t * 70.f) * 0.6f;
        if (t > 0.05f) { float u = t - 0.05f; o += sin_t(780.f * u) * expf(-u * 45.f) * 0.10f; }
        if (t > 0.25f) v->on = 0; } break;
    case SFX_SWITCH:                                                                               /* przełącznik / przekaźnik */
        o = (noise() * expf(-t * 500.f) * 0.6f + sin_t(3100.f * t) * expf(-t * 180.f) * 0.35f + sin_t(310.f * t) * expf(-t * 120.f) * 0.45f) * 0.8f;
        if (t > 0.09f) { v->on = 0; }
        break;
    case SFX_SUSP: {                                                                               /* uderzenie zawieszenia + skrzypnięcie */
        float e = expf(-t * 9.f); v->f += (noise() - v->f) * 0.06f;
        o = (sin_t((68.f - 20.f * t) * t) + v->f * 1.5f) * e * 0.9f
          + sin_t((310.f - 60.f * t) * t + 0.4f * sin_t(14.f * t)) * 0.08f * expf(-t * 7.f);
        if (t > 0.5f) v->on = 0; } break;
    case SFX_RADIO: {                                                                              /* krótki szum między stacjami (zapas, gdy brak nagrania "static") */
        float e = (t < 0.012f ? t / 0.012f : 1.f) * expf(-t * 11.f);
        float n = noise(); v->f += (n - v->f) * 0.5f; v->ph += (v->f - v->ph) * 0.07f;             /* pasmo ~300 Hz - 3.5 kHz */
        if (rnd01() < 0.0025f) v->pos = 1.f;
        v->pos *= 0.88f;
        o = ((v->f - v->ph) * 1.1f + noise() * v->pos * 0.45f) * e * 0.26f;
        if (t > 0.22f) v->on = 0; } break;
    case SFX_BRAKE_ON: {                                                                           /* nacisk: miękki stuk tłoczka + cichy świst płynu */
        v->f += (noise() - v->f) * 0.22f;
        o = sin_t((74.f - 34.f * t) * t) * expf(-t * 26.f) * 0.55f + v->f * expf(-t * 24.f) * 0.30f
          + sin_t((210.f + 380.f * t) * t) * expf(-t * 16.f) * 0.05f;
        if (t > 0.18f) v->on = 0; } break;
    case SFX_BRAKE_OFF: {                                                                          /* zwolnienie: krótkie "psss" i sprężyna */
        float n = noise(); v->f += (n - v->f) * 0.5f;
        o = (n - v->f) * expf(-t * 22.f) * 0.20f + sin_t(96.f * t) * expf(-t * 45.f) * 0.14f;
        if (t > 0.2f) v->on = 0; } break;
    case SFX_DMG_TICK:                                                                             /* tykanie zaworu / luz na korbowodzie */
        o = (sin_t(2350.f * v->rate * t) * expf(-t * 380.f) * 0.28f + sin_t(780.f * v->rate * t) * expf(-t * 260.f) * 0.30f + noise() * expf(-t * 520.f) * 0.55f);
        if (t > 0.035f) v->on = 0;
        break;
    case SFX_DMG_RATTLE: {                                                                         /* luźna blacha: kilka nierównych dzwonków */
        static const float tk[7] = { 0.f, 0.031f, 0.058f, 0.101f, 0.127f, 0.172f, 0.231f };
        float acc = 0;
        for (int j = 0; j < 7; j++) {
            float u = t - tk[j];
            if (u >= 0.f && u < 0.06f) acc += (noise() * 0.35f + sin_t((1380.f + 210.f * j) * u) * 0.5f) * expf(-u * 95.f) * (1.f - j * 0.11f);
        }
        o = acc * 0.5f; if (t > 0.30f) v->on = 0; } break;
    case SFX_DMG_SQUEAK: {                                                                         /* pisk (pasek / łożysko / klocek) */
        float f = (2350.f + 420.f * sin_t(t * 7.f) + 500.f * t) * v->rate; v->ph += f * dt;
        float e = (t < 0.03f ? t / 0.03f : 1.f) * expf(-t * 7.f);
        o = (sin_t(v->ph) * 0.7f + sin_t(v->ph * 2.01f) * 0.18f + noise() * 0.04f) * e * 0.20f;
        if (t > 0.45f) v->on = 0; } break;
    case SFX_DMG_CLANK: {                                                                          /* metaliczny stuk: nieharmoniczne składowe */
        o = (sin_t(318.f * v->rate * t) * expf(-t * 12.f) * 0.55f + sin_t(781.f * v->rate * t) * expf(-t * 19.f) * 0.40f + sin_t(1334.f * v->rate * t) * expf(-t * 27.f) * 0.28f
           + sin_t(2071.f * v->rate * t) * expf(-t * 38.f) * 0.18f + noise() * expf(-t * 260.f) * 0.5f);
        if (t > 0.42f) v->on = 0; } break;
    case SFX_DMG_CREAK: {                                                                          /* skrzypienie: stick-slip sprężyny / tulei */
        float f = 430.f + 150.f * sin_t(t * 11.f) - 140.f * t; v->ph += f * dt;
        float stick = 0.55f + 0.45f * ((fmodf(t * 26.f, 1.f) < 0.5f) ? 1.f : 0.2f);
        v->f += (noise() - v->f) * 0.12f;
        float e = (t < 0.05f ? t / 0.05f : 1.f) * expf(-t * 5.f);
        o = (sin_t(v->ph) * 0.5f + sin_t(v->ph * 2.f + 0.7f) * 0.25f + v->f * 0.35f) * stick * e * 0.22f;
        if (t > 0.65f) v->on = 0; } break;
    case SFX_REPAIR: {
        int k = (int)(t / 0.11f); float tt = t - k * 0.11f;
        o = (noise() * 0.4f + sin_t((k & 1 ? 240.f : 180.f) * t) * 0.6f) * expf(-tt * 40.f) * 0.5f;
        if (k > 5) v->on = 0; } break;
    case SFX_STALL: o = (sin_t((80.f - 55.f * t) * t) * 0.8f + noise() * 0.2f) * expf(-t * 7.f); if (t > 0.6f) v->on = 0; break;
    case SFX_START: {
        /* rozrusznik: szybkie "ra-ta-ta" z narastającą wysokością, potem zapłon */
        float crank = t < 0.55f ? (sin_t(34.f * t) * 0.5f + 0.5f) : 0.f;
        float e = (t < 0.2f) ? t / 0.2f : expf(-(t - 0.2f) * 4.f);
        o = (sin_t(55.f * (1.f + t) * t) * 0.6f + sin_t(110.f * (1.f + t) * t) * 0.3f + noise() * 0.12f) * e;
        o += (sin_t(1250.f * t) * 0.07f + noise() * 0.05f) * crank * (1.f - t * 0.8f);
        if (t > 1.2f) v->on = 0; } break;
    default: v->on = 0;
    }
    v->t += dt;
    return o * v->vol;
}

/* ------------------------------------------------------------------------- */
/* playlista (strumienie ADPCM) */
#define MAXT 16
static struct {
    int count;
    char file[MAXT][320], title[MAXT][96];
    int order[MAXT], ordPos, lastPlayed;
    Stream st[2];
    int cur, curIdx[2];
    float gain[2], gainT[2], fadeRate[2];
    int xfading, fails;
    unsigned serial; int nowIdx;
    volatile int wantSkip; int wantSkipWas;
    float tune;                         /* licznik wyciszenia muzyki podczas "strojenia" */
    int inited;
} s_pl;

static void pl_reshuffle(void) {
    for (int i = 0; i < s_pl.count; i++) s_pl.order[i] = i;
    for (int i = s_pl.count - 1; i > 0; i--) { int j = (int)(rnd01() * (i + 1) * 0.9999f); int t = s_pl.order[i]; s_pl.order[i] = s_pl.order[j]; s_pl.order[j] = t; }
    /* ten sam utwór nie może zagrać dwa razy z rzędu na styku cykli */
    if (s_pl.count > 1 && s_pl.order[0] == s_pl.lastPlayed) { int t = s_pl.order[0]; s_pl.order[0] = s_pl.order[1]; s_pl.order[1] = t; }
    s_pl.ordPos = 0;
}
static int pl_next_track(void) {
    if (s_pl.ordPos >= s_pl.count) pl_reshuffle();
    int t = s_pl.order[s_pl.ordPos++];
    s_pl.lastPlayed = t;
    return t;
}
static void pl_load(void) {
    char p[340]; snprintf(p, sizeof p, "%splaylist.txt", s_dir);
    FILE *f = fopen(p, "rb");
    s_pl.lastPlayed = -1; s_pl.nowIdx = -1; s_pl.curIdx[0] = s_pl.curIdx[1] = -1;
    stream_init(&s_pl.st[0]); stream_init(&s_pl.st[1]);
    s_pl.inited = 1;
    if (!f) return;
    char line[256];
    while (s_pl.count < MAXT && fgets(line, sizeof line, f)) {
        size_t n = strlen(line);
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r' || line[n - 1] == ' ')) line[--n] = 0;
        char *bar = strchr(line, '|');
        if (!bar || bar == line) continue;
        *bar = 0;
        snprintf(s_pl.file[s_pl.count], sizeof s_pl.file[0], "%s%s", s_dir, line);
        snprintf(s_pl.title[s_pl.count], sizeof s_pl.title[0], "%s", bar + 1);
        s_pl.count++;
    }
    fclose(f);
    pl_reshuffle();
}
static void pl_start_on(int slot, int tr, float fade) {
    stream_request(&s_pl.st[slot], s_pl.file[tr]);
    s_pl.curIdx[slot] = tr; s_pl.gain[slot] = 0.f; s_pl.gainT[slot] = 1.f; s_pl.fadeRate[slot] = 1.f / fade;
}
static void pl_close(int slot) { stream_request(&s_pl.st[slot], NULL); s_pl.curIdx[slot] = -1; s_pl.gain[slot] = 0.f; s_pl.gainT[slot] = 0.f; }
static int pl_failed(int slot) { const Stream *s = &s_pl.st[slot]; return s->active && stream_ready(s) && s->ended && s->playedFrames == 0; }

/* wołane co SB klatek; want=1 gdy playlista ma grać */
static void pl_update(float dt, int want) {
    if (!s_pl.inited || s_pl.count == 0) return;
    int c = s_pl.cur, o = c ^ 1;
    if (!want) {
        for (int i = 0; i < 2; i++) {
            if (s_pl.st[i].active) {
                s_pl.gainT[i] = 0.f; s_pl.fadeRate[i] = 1.f / 0.5f;
                if (s_pl.gain[i] <= 0.002f) pl_close(i);
            }
        }
        s_pl.xfading = 0; s_pl.fails = 0; s_pl.wantSkip = 0;
        goto gains;
    }
    if (!s_pl.xfading && s_pl.st[c].active && s_pl.gainT[c] < 1.f) { s_pl.gainT[c] = 1.f; s_pl.fadeRate[c] = 1.f / 0.5f; }   /* wznowienie po wyciszeniu */
    if (s_pl.fails > s_pl.count + 1) goto gains;                  /* wszystkie pliki uszkodzone – nie męcz karty */
    if (!s_pl.st[c].active) {
        if (s_pl.st[o].active && s_pl.xfading) { c = s_pl.cur = o; o = c ^ 1; }
        else { int tr = pl_next_track(); pl_start_on(c, tr, 0.8f); s_pl.nowIdx = tr; s_pl.serial++; s_pl.xfading = 0; goto gains; }
    }
    if (!s_pl.xfading) {
        if (pl_failed(c)) { s_pl.fails++; pl_close(c); goto gains; }
        const Stream *p = &s_pl.st[c];
        float xf = 3.5f;
        int startNext = 0; float fade = xf;
        s_pl.wantSkipWas = s_pl.wantSkip;
        if (s_pl.wantSkip) { startNext = 1; fade = 0.6f; }
        else if (stream_ready(p) && p->frames > 0 && stream_remaining(p) < xf && p->playedFrames > 0) { startNext = 1; fade = xf; }
        else if (p->ended && stream_ready(p)) { startNext = 1; fade = 0.05f; }
        if (startNext && s_pl.count >= 1) {
            s_pl.wantSkip = 0;
            int tr = pl_next_track();
            if (s_pl.count == 1) tr = s_pl.curIdx[c];                 /* jeden utwór: zapętl */
            if (!s_pl.wantSkipWas) voice_start(SFX_RADIO, 0.4f);              /* utwór skończył się sam: bardzo cichy szum zmiany */
            pl_start_on(o, tr, fade);
            s_pl.gainT[c] = 0.f; s_pl.fadeRate[c] = 1.f / fade;
            s_pl.xfading = 1; s_pl.nowIdx = tr; s_pl.serial++;
        }
    } else {
        if (pl_failed(o)) { s_pl.fails++; pl_close(o); s_pl.xfading = 0; s_pl.gainT[c] = 1.f; s_pl.nowIdx = s_pl.curIdx[c]; goto gains; }
        if (s_pl.gain[o] >= 0.999f && s_pl.gain[c] <= 0.002f) { pl_close(c); s_pl.cur = o; s_pl.xfading = 0; s_pl.fails = 0; }
    }
gains:
    for (int i = 0; i < 2; i++) {
        float d = s_pl.fadeRate[i] * dt;
        if (s_pl.gain[i] < s_pl.gainT[i]) { s_pl.gain[i] += d; if (s_pl.gain[i] > s_pl.gainT[i]) s_pl.gain[i] = s_pl.gainT[i]; }
        else if (s_pl.gain[i] > s_pl.gainT[i]) { s_pl.gain[i] -= d; if (s_pl.gain[i] < s_pl.gainT[i]) s_pl.gain[i] = s_pl.gainT[i]; }
    }
}

void music_next(void) { if (s_pl.count > 0) { s_pl.wantSkip = 1; sfx_play(SFX_RADIO, 1.f); s_pl.tune = 0.26f; } }   /* szum tylko przy faktycznym przełączeniu */
const char *music_title(void) { return (s_pl.nowIdx >= 0 && s_pl.nowIdx < s_pl.count) ? s_pl.title[s_pl.nowIdx] : ""; }
unsigned music_serial(void) { return s_pl.serial; }
int music_playlist_count(void) { return s_pl.count; }
uint32_t audio_underruns(void) { return s_pl.st[0].underruns + s_pl.st[1].underruns; }


/* ------------------------------------------------------------------------- */
/* tło strumieniowane: miasto (audio/amb01.sfr ...) i deszcz (audio/rain.sfr lub rain01.sfr ...).
   Klipy grane w losowej kolejności (bez powtórzenia z rzędu) z crossfade, więc tło się nie zapętla w słyszalny sposób. */
#define MAXBED 8
typedef struct {
    int count, cur, curIdx[2], last, xfading, fails, inited;
    char file[MAXBED][340];
    Stream st[2];
    float gain[2], gainT[2], fadeRate[2];
} Bed;
static Bed s_city, s_rain;

static int bed_probe(const char *path) {
    FILE *f = fopen(path, "rb"); if (!f) return 0;
    uint8_t h[SB_HDR]; int ok = fread(h, 1, SB_HDR, f) == SB_HDR && memcmp(h, "SFRM", 4) == 0;
    fclose(f); return ok;
}
static void bed_add(Bed *b, const char *path) {
    if (b->count < MAXBED && bed_probe(path)) { snprintf(b->file[b->count], sizeof b->file[0], "%s", path); b->count++; }
}
static void bed_load(Bed *b, const char *single, const char *numbered) {
    char p[340]; memset(b, 0, sizeof *b); b->last = -1; b->curIdx[0] = b->curIdx[1] = -1;
    if (single) { snprintf(p, sizeof p, "%s%s", s_dir, single); bed_add(b, p); }
    if (!b->count) for (int i = 1; i <= MAXBED; i++) { char nm[40]; snprintf(nm, sizeof nm, numbered, i); snprintf(p, sizeof p, "%s%s", s_dir, nm); bed_add(b, p); }
    if (b->count) { stream_init(&b->st[0]); stream_init(&b->st[1]); b->inited = 1; }
}
static void bed_free(Bed *b) { if (b->inited) { stream_free(&b->st[0]); stream_free(&b->st[1]); } memset(b, 0, sizeof *b); }
static int bed_pick(Bed *b) {
    int t = 0;
    if (b->count > 1) { t = (int)(rnd01() * b->count * 0.9999f); if (t == b->last) t = (t + 1) % b->count; }
    b->last = t; return t;
}
static void bed_start(Bed *b, int slot, int tr, float fade) {
    stream_request(&b->st[slot], b->file[tr]);
    b->curIdx[slot] = tr; b->gain[slot] = 0.f; b->gainT[slot] = 1.f; b->fadeRate[slot] = 1.f / fade;
}
static void bed_close(Bed *b, int slot) { stream_request(&b->st[slot], NULL); b->curIdx[slot] = -1; b->gain[slot] = 0.f; b->gainT[slot] = 0.f; }
static int bed_failed(const Bed *b, int slot) { const Stream *s = &b->st[slot]; return s->active && stream_ready(s) && s->ended && s->playedFrames == 0; }

static void bed_update(Bed *b, float dt, int want) {
    if (!b->inited || b->count == 0) return;
    int c = b->cur, o = c ^ 1;
    if (!want) {                                                       /* wyciszenie i zamknięcie plików poza grą */
        for (int i = 0; i < 2; i++) if (b->st[i].active) {
            b->gainT[i] = 0.f; b->fadeRate[i] = 1.f / 1.5f;
            if (b->gain[i] <= 0.002f) bed_close(b, i);
        }
        b->xfading = 0; b->fails = 0;
        goto gains;
    }
    if (b->fails > b->count + 1) goto gains;                           /* wszystkie pliki uszkodzone – nie męcz karty */
    if (!b->st[c].active) {
        if (b->st[o].active && b->xfading) { c = b->cur = o; o = c ^ 1; }
        else { int tr = bed_pick(b); bed_start(b, c, tr, 2.5f); b->xfading = 0; goto gains; }
    }
    if (!b->xfading) {
        if (bed_failed(b, c)) { b->fails++; bed_close(b, c); goto gains; }
        const Stream *p = &b->st[c];
        if (b->gainT[c] < 1.f) { b->gainT[c] = 1.f; b->fadeRate[c] = 1.f / 1.5f; }   /* powrót po wyciszeniu */
        float xf = 4.5f; int next = 0;
        if (stream_ready(p) && p->frames > 0 && p->playedFrames > 0 && stream_remaining(p) < xf) next = 1;
        else if (p->ended && stream_ready(p)) { next = 1; xf = 0.05f; }
        if (next) {
            bed_start(b, o, bed_pick(b), xf);
            b->gainT[c] = 0.f; b->fadeRate[c] = 1.f / xf; b->xfading = 1;
        }
    } else {
        if (bed_failed(b, o)) { b->fails++; bed_close(b, o); b->xfading = 0; b->gainT[c] = 1.f; goto gains; }
        if (b->gain[o] >= 0.999f && b->gain[c] <= 0.002f) { bed_close(b, c); b->cur = o; b->xfading = 0; b->fails = 0; }
    }
gains:
    for (int i = 0; i < 2; i++) {
        float d = b->fadeRate[i] * dt;
        if (b->gain[i] < b->gainT[i]) { b->gain[i] += d; if (b->gain[i] > b->gainT[i]) b->gain[i] = b->gainT[i]; }
        else if (b->gain[i] > b->gainT[i]) { b->gain[i] -= d; if (b->gain[i] < b->gainT[i]) b->gain[i] = b->gainT[i]; }
    }
}
/* dodaje n klatek tła do L/R (równa moc crossfade); zwraca 1 gdy coś zagrało */
static int bed_mix(Bed *b, float *L, float *R, int n) {
    if (!b->inited || (!b->st[0].active && !b->st[1].active)) return 0;
    float aL[SB], aR[SB];
    for (int sl = 0; sl < 2; sl++) {
        if (!b->st[sl].active) continue;
        stream_read(&b->st[sl], aL, aR, n, AU_RATE);
        float g = sqrtf(maxf_(b->gain[sl], 0.f));
        for (int i = 0; i < n; i++) { L[i] += aL[i] * g; R[i] += aR[i] * g; }
    }
    return 1;
}
int audio_have_ambience(void) { return s_city.count > 0; }
int audio_have_rain(void) { return s_rain.count > 0; }

/* ------------------------------------------------------------------------- */
/* źródła dźwięku w świecie */
#define MAXSRC 24
static struct { float x, z; int kind; } s_src[MAXSRC]; static int s_nSrc;
void audio_set_world_sources(const float *x, const float *z, const int *kind, int n) {
    if (n > MAXSRC) n = MAXSRC;
    for (int i = 0; i < n; i++) { s_src[i].x = x[i]; s_src[i].z = z[i]; s_src[i].kind = kind[i]; }
    s_nSrc = n < 0 ? 0 : n;
}

/* ------------------------------------------------------------------------- */
/* stan miksera */
static float s_limGain = 1.f;

static struct {
    /* silnik: syntezator (warstwa dopełniająca / tryb oryginalny) */
    float phase, sub, lp1, lp2, intake;
    /* silnik: próbki */
    float pos[MAXLAY], lpS, limT, limG;
    float rpmS, loadS, rpmA, run, cutS;
    /* jazda */
    float skidS, speedS, lockS, shakeS, gateC;
    float skidPos[3];
    float tireBp[2], tireF, gravLp, windLp, windLp2, svfLow, svfBand, roadLp, grassLp, crk, rumLp, hornPh;
    float rainLast, rainLast2;
    /* otoczenie */
    float brz, ambT, humPh[4], humLp, lampLp, hallG[2], lampG[2], ambGate;
    /* v1.4: tło (miasto / deszcz ze strumieni), klakson, hamulce, uszkodzenia */
    float cityG, rainG, ambLp, bedLpL[2], bedLpR[2], gravA, gravB, grassA, grassB, slideA, slideB, presLp;
    int hornSt, hornPos, hornRel; float hornX;
    float brkT, brkFree, tickAcc, whinePh, brkGrind[2], dmgRattleT, dmgSqueakT, prevCut, shiftWait, brakePrev;
    int brkOn, shiftPending; unsigned lastShiftSerial, lastBumpSerial;
    /* magistrale */
    float vE, vC, vA, vU, vM, vMbase, tuneG, csMix, lpA, mlp[2], carG, carPan;
    float cabL[256], cabR[256]; int cabI;
    /* kamera */
    float spkReset;
} e;

static float synth_eng(float rpm, float ld, float cyl, float pitchMul, float timbre, float dt) {
    float fire = rpm / 60.f * cyl * 0.5f * pitchMul;
    e.phase += fire * dt; if (e.phase > 1e4f) e.phase -= 1e4f;
    float w = tbl_t(s_engLow, e.phase) * (1.f - ld * 0.8f - timbre * 0.2f) + tbl_t(s_engHigh, e.phase) * (ld * 0.8f + timbre * 0.2f);
    e.sub += fire * 0.5f * dt; if (e.sub > 1e4f) e.sub -= 1e4f;
    w += sin_t(e.sub) * (0.22f + 0.12f * (1.f - ld));                              /* nierówna praca – podharmoniczna */
    float n = noise();
    e.intake += (n - e.intake) * 0.12f;
    w += e.intake * (0.10f + 0.45f * ld * clampf(rpm / 6000.f, 0, 1));              /* szum ssania */
    float cutoff = 0.05f + clampf(rpm / 7000.f, 0, 1) * 0.22f + ld * 0.10f + timbre * 0.05f;
    e.lp1 += (w - e.lp1) * cutoff; e.lp2 += (e.lp1 - e.lp2) * cutoff;
    return e.lp2;
}

/* charakter brzmienia aut: mnożnik wysokości próbki V8, udział syntezatora (własny rytm i obroty cylindrów), głośność próbki */
static const struct { float pitch, bed, amp; } k_carChar[4] = {
    { 1.00f, 0.30f, 1.00f },     /* Toledo 1.6 – neutralne V8 z delikatną "czwórką" pod spodem */
    { 1.04f, 0.34f, 0.95f },     /* 206 – nieco wyżej, żwawiej */
    { 1.30f, 0.65f, 0.72f },     /* Fiat 126p – dwucylindrowy terkot dominuje, próbka tylko jako tło */
    { 0.88f, 0.26f, 1.05f }      /* BMW E36 – niżej, pełniej */
};

/* poziom uszkodzenia części (0 = brak dźwięku, 1 = maksimum): zaczyna się dopiero po przekroczeniu progu i narasta płynnie */
static inline float dlevel(float d, float th) { return smooth01((clampf(d, 0.f, 1.f) - th) / (1.f - th)); }

/* klakson z nagrania: atak, pętla na czas trzymania, wybrzmienie po puszczeniu; bez nagrania – dawny prosty sygnał */
static float horn_sample(int on, float dt) {
    if (!s_horn.d) {
        if (!on) return 0.f;
        e.hornPh += dt; float h = ((fmodf(e.hornPh * 415.f, 1.f) < 0.5f) ? 1.f : -1.f) + ((fmodf(e.hornPh * 523.f, 1.f) < 0.5f) ? 1.f : -1.f);
        return h * 0.07f;
    }
    const float k = (1.f / 32768.f) * s_horn.gain * 0.70f;
    if (on) { if (e.hornSt != 1) { e.hornSt = 1; e.hornPos = 0; e.hornX = 0.f; } }
    else if (e.hornSt == 1) { e.hornSt = 2; e.hornRel = 0; e.hornX = 0.f; }
    if (e.hornSt == 0) return 0.f;
    float o = (float)s_horn.d[e.hornPos] * k;
    if (++e.hornPos >= s_horn.le) e.hornPos = s_horn.ls;
    if (e.hornSt == 2) {
        if (!s_hornR.d || e.hornRel >= s_hornR.n) { e.hornSt = 0; return 0.f; }
        float r = (float)s_hornR.d[e.hornRel++] * (1.f / 32768.f) * s_hornR.gain * 0.70f;
        e.hornX += 1.f / 880.f; if (e.hornX > 1.f) e.hornX = 1.f;        /* 20 ms: płynne przejście z pętli w wybrzmienie */
        o = o * (1.f - e.hornX) + r * e.hornX;
        if (e.hornX >= 1.f) { e.hornPos = s_horn.ls; o = r; }
    }
    return o;
}

static void mix_block(int16_t *out, int n) {
    const float dt = 1.0f / AU_RATE, bdt = (float)n / AU_RATE;
#ifndef SFR_PSP
    if (s_pl.inited) { stream_pump(&s_pl.st[0]); stream_pump(&s_pl.st[1]); }
    if (s_city.inited) { stream_pump(&s_city.st[0]); stream_pump(&s_city.st[1]); }
    if (s_rain.inited) { stream_pump(&s_rain.st[0]); stream_pump(&s_rain.st[1]); }
#endif
    /* ---- parametry z gry ---- */
    const int mode = g_au.mode, camMode = g_au.camMode, surfG = g_au.surf, tod = g_au.tod, station = g_au.station;
    const int play = (mode == AM_PLAY), inGame = (mode != AM_MENU);
    int car = g_au.carId; if (car < 0 || car > 3) car = 0;
    int engineType = g_au.engineType; if (!s_haveBank) engineType = 1;
    float rpmT = g_au.rpm, loadT = clampf(g_au.load, 0, 1), spdT = g_au.speed, skidT = clampf(g_au.skid, 0, 1);
    float rainT = g_au.rain, lockT = clampf(g_au.lock, 0, 1);
    int surf = surfG; if (surf == 0 && g_au.gravel > 0.5f) surf = 1;
    float vm = g_au.volMusic;

    /* ---- muzyka: wybór źródła ---- */
    int usePl = (station != 0 && s_pl.count > 0);                  /* muzyka WYŁĄCZNIE z plików (playlista); stacje syntezowane usunięto */
    if (vm < 0.001f) usePl = 0;
    pl_update(bdt, usePl);
    float mg = usePl ? vm * (mode == AM_MENU ? 0.90f : (mode == AM_PLAY ? 0.95f : 0.55f)) : 0.f;
    e.vM += (mg - e.vM) * 0.08f;
    if (s_pl.tune > 0.f) s_pl.tune -= bdt;
    e.tuneG += ((s_pl.tune > 0.f ? 0.45f : 1.f) - e.tuneG) * 0.12f;      /* muzyka tylko lekko się przycisza pod szumem, bez dziury */
    e.vMbase += (vm - e.vMbase) * 0.1f;

    float mL[SB], mR[SB];
    for (int i = 0; i < n; i++) mL[i] = mR[i] = 0;
    if (s_pl.st[0].active || s_pl.st[1].active) {
        float aL[SB], aR[SB];
        for (int sl = 0; sl < 2; sl++) {
            if (!s_pl.st[sl].active) continue;
            stream_read(&s_pl.st[sl], aL, aR, n, AU_RATE);
            float g = sqrtf(maxf_(s_pl.gain[sl], 0.f));
            for (int i = 0; i < n; i++) { mL[i] += aL[i] * g; mR[i] += aR[i] * g; }
        }
    }
    /* ---- efekt "głośniki w aucie" + perspektywa kamery ---- */
    float csT = (g_au.carSpeaker && inGame) ? 1.f : 0.f;
    e.csMix += (csT - e.csMix) * 0.05f;
    float lpT = !inGame ? 1.f : (camMode == CAM_HOOD ? 1.f : (camMode == CAM_CHASE ? 0.80f : 0.55f));
    if (mode == AM_PAUSE) lpT = minf_(lpT, 0.32f);
    e.lpA += (lpT - e.lpA) * 0.08f;
    if (e.csMix > 0.003f) {
        for (int i = 0; i < n; i++) {
            float in[2] = { mL[i], mR[i] };
            for (int ch = 0; ch < 2; ch++) {
                float x = in[ch], y = x;
                for (int q = 0; q < NCARBQ; q++) y = bq_run(&s_carBq[q], ch, y);
                y = y * 1.18f / (1.f + 0.28f * absf_(y));                        /* delikatne nasycenie wzmacniacza */
                in[ch] = x + (y - x) * e.csMix;
            }
            /* kabina: wąska scena + wczesne odbicia od szyb i desek */
            float m = (in[0] + in[1]) * 0.5f, s = (in[0] - in[1]) * 0.5f * (1.f - 0.30f * e.csMix);
            float l = m + s, r = m - s;
            e.cabL[e.cabI & 255] = l; e.cabR[e.cabI & 255] = r;
            float dl = e.cabR[(e.cabI - 101) & 255], dr = e.cabL[(e.cabI - 137) & 255];
            e.cabI++;
            mL[i] = l + dl * 0.16f * e.csMix; mR[i] = r + dr * 0.16f * e.csMix;
        }
    } else {
        /* efekt wyłączony: zeruj stan filtrów, żeby po włączeniu nie było kliknięcia */
        for (int q = 0; q < NCARBQ; q++) { s_carBq[q].z1[0] = s_carBq[q].z1[1] = s_carBq[q].z2[0] = s_carBq[q].z2[1] = 0; }
    }
    if (e.lpA < 0.995f) {
        for (int i = 0; i < n; i++) { e.mlp[0] += (mL[i] - e.mlp[0]) * e.lpA; e.mlp[1] += (mR[i] - e.mlp[1]) * e.lpA; mL[i] = e.mlp[0]; mR[i] = e.mlp[1]; }
    } else { e.mlp[0] = mL[n - 1]; e.mlp[1] = mR[n - 1]; }
    float musG = e.vM * e.tuneG;

    /* ---- perspektywa samochodu względem kamery ---- */
    float cdx = g_au.cx - g_au.lx, cdz = g_au.cz - g_au.lz, cd = sqrtf(cdx * cdx + cdz * cdz);
    float carGT, panT;
    if (camMode == CAM_HOOD || !play) { carGT = 1.12f; panT = 0.f; }
    else {
        carGT = lerpf(1.f, 0.45f, smooth01(cd / 28.f));
        panT = cd > 0.5f ? clampf((cdx * g_au.rx + cdz * g_au.rz) / cd, -1.f, 1.f) * clampf(cd / 8.f, 0.f, 1.f) : 0.f;
    }
    e.carG += (carGT - e.carG) * 0.15f; e.carPan += (panT - e.carPan) * 0.15f;
    float pa = (e.carPan + 1.f) * 0.78539816f;
    float cgL = cosf(pa) * 1.41421356f * e.carG, cgR = sinf(pa) * 1.41421356f * e.carG;

    /* ---- bramka samochodu, wygładzanie parametrów ---- */
    e.gateC += ((play ? 1.f : 0.f) - e.gateC) * (play ? 0.06f : 0.30f);
    float kS = 1.f - expf(-bdt / 0.035f);
    e.rpmS += (rpmT - e.rpmS) * kS;
    e.loadS += (loadT - e.loadS) * (1.f - expf(-bdt / 0.06f));
    e.skidS += (skidT - e.skidS) * (1.f - expf(-bdt / 0.05f));
    e.lockS += (lockT - e.lockS) * (1.f - expf(-bdt / 0.06f));
    e.speedS += (spdT - e.speedS) * (1.f - expf(-bdt / 0.12f));
    e.shakeS += (clampf(g_au.shake, 0, 1) - e.shakeS) * (1.f - expf(-bdt / 0.05f));
    e.cutS += (clampf(g_au.shiftCut, 0, 1) - e.cutS) * (1.f - expf(-bdt / 0.02f));

    int onT = g_au.engineOn && play;
    if (onT) { e.run += bdt / 0.12f; if (e.run > 1.f) e.run = 1.f; e.rpmA += (e.rpmS - e.rpmA) * kS * 1.2f; }
    else {                                                                         /* wybieg po wyłączeniu: spadek obrotów i wyciszenie */
        e.rpmA *= expf(-bdt * (play ? 2.6f : 7.f));
        e.run -= bdt / (play ? 0.95f : 0.10f); if (e.run < 0) e.run = 0;
    }

    /* ---- silnik: parametry bloku ---- */
    float rpmN = clampf(e.rpmA / 6500.f, 0.f, 1.2f);
    float ld = clampf(e.loadS, 0, 1);
    float timbre = g_au.timbre, cyl = (float)(g_au.cyl > 0 ? g_au.cyl : 4);
    float pitchMul = g_au.pitch > 0 ? g_au.pitch : 1.f;
    int lim = g_au.limiter > 0.f;
    float idleness = clampf(1.f - (e.rpmA - 1000.f) / 700.f, 0.f, 1.f);
    int useSmp = (engineType == 0) && e.run > 0.001f;
    float w0 = 0, w1 = 0, r0 = 1, r1 = 1; int L0 = 0, L1 = -1;
    float lpA = 1.f, sampAmp = 0, satK = 0, presAmt = 0;
    if (useSmp) {
        float pitchS = k_carChar[car].pitch;
        float ft = s_lay[0].f0 * powf(maxf_(e.rpmA, 40.f) / 900.f, 0.88f) * pitchS;
        int j = 0; while (j < s_nLay - 1 && s_lay[j + 1].f0 <= ft) j++;
        if (ft <= s_lay[0].f0) { L0 = 0; w0 = 1.f; }
        else if (j >= s_nLay - 1) { L0 = s_nLay - 1; w0 = 1.f; }
        else {
            float tt = logf(ft / s_lay[j].f0) / logf(s_lay[j + 1].f0 / s_lay[j].f0);
            float a = clampf(tt, 0, 1) * 1.5707963f;
            L0 = j; L1 = j + 1; w0 = cosf(a); w1 = sinf(a);
        }
        r0 = clampf(ft / s_lay[L0].f0, 0.08f, 2.1f);
        if (L1 >= 0) r1 = clampf(ft / s_lay[L1].f0, 0.08f, 2.1f);
        w0 *= s_lay[L0].gain; w1 = L1 >= 0 ? w1 * s_lay[L1].gain : 0.f;
        float bright = clampf(0.22f + 0.78f * sqrtf(ld), 0.f, 1.f);
        lpA = maxf_(bright * (0.75f + 0.25f * clampf(rpmN, 0, 1)), 0.85f * idleness);
        float ampLoad = 0.40f + 0.60f * ld;
        float topK = smooth01((rpmN - 0.45f) / 0.50f);                  /* 0 poniżej ~3000 obr/min .. 1 przy ~5500+ */
        sampAmp = maxf_(ampLoad, 0.78f * idleness) * (0.70f + 0.45f * clampf(rpmN, 0, 1)) * 1.10f * k_carChar[car].amp;
        satK = 0.20f + 2.0f * topK * (0.35f + 0.65f * ld);              /* miękkie nasycenie: ostrzejszy, "agresywniejszy" dźwięk pod gazem na wysokich obrotach */
        presAmt = 0.50f * topK * (0.30f + 0.70f * ld);                  /* dodatkowa góra ("bite") rosnąca z obrotami i obciążeniem */
    }
    float eVol = g_au.volEngine, cVol = g_au.volCar, aVol = g_au.volAmb, uVol = g_au.volUi;
    e.vE += (eVol - e.vE) * 0.1f; e.vC += (cVol - e.vC) * 0.1f; e.vA += (aVol - e.vA) * 0.1f; e.vU += (uVol - e.vU) * 0.1f;

    /* ---- jazda: parametry bloku ---- */
    float speedN = clampf(e.speedS / 50.f, 0.f, 1.f);
    float skAmp = e.skidS * sqrtf(sqrtf(e.skidS));                                  /* ~skid^1.25 */
    float skRate = 0.78f + 0.38f * e.skidS + clampf(e.speedS / 60.f, 0, 1) * 0.22f;
    int gravelSurf = (surf == SURF_GRAVEL || surf == SURF_GRASS), wetSurf = (surf == SURF_WET);
    if (gravelSurf) skRate *= 0.85f;
    float skSurfK = 1.f - (gravelSurf ? 0.90f : 0.f) - (wetSurf ? 0.35f : 0.f);      /* na sypkim podłożu prawie bez pisku opon */
    int skSmp = s_skid.d != NULL;
    float lockAmp = e.lockS * sqrtf(e.lockS) * clampf(e.speedS / 12.f, 0.f, 1.f) * (gravelSurf ? 0.2f : 1.f);
    float windIn = (camMode == CAM_HOOD) ? 0.55f : 1.f;
    float wsp = clampf(e.speedS / 55.f, 0.f, 1.f);
    float wCut = 0.03f + 0.10f * wsp;
    float svfF = 0.26f + 0.12f * wsp;

    /* ---- otoczenie: odległość do hal/lamp, ptaki, świerszcze ---- */
    float rain = (inGame ? rainT : 0.f);
    e.ambGate += ((inGame ? 1.f : 0.f) - e.ambGate) * 0.05f;
    e.ambT += bdt;
    float hG[2] = { 0, 0 }, lG[2] = { 0, 0 };
    if (inGame) {
        for (int k = 0; k < s_nSrc; k++) {
            float dx = s_src[k].x - g_au.lx, dz = s_src[k].z - g_au.lz, d = sqrtf(dx * dx + dz * dz) + 0.01f;
            float R = s_src[k].kind == 0 ? 55.f : 16.f;
            if (d >= R) continue;
            float g = (1.f - d / R); g *= g;
            float pan = clampf((dx * g_au.rx + dz * g_au.rz) / d, -1.f, 1.f) * clampf(d / 6.f, 0.f, 1.f);
            float a = (pan + 1.f) * 0.78539816f;
            float *dst = s_src[k].kind == 0 ? hG : lG;
            dst[0] += g * cosf(a) * 1.4142f; dst[1] += g * sinf(a) * 1.4142f;
        }
    }
    for (int c = 0; c < 2; c++) { e.hallG[c] += (minf_(hG[c], 1.5f) - e.hallG[c]) * 0.1f; e.lampG[c] += (minf_(lG[c], 1.5f) - e.lampG[c]) * 0.1f; }
    float lampOn = tod >= 1 ? (tod == 2 ? 1.f : 0.5f) : 0.f;
    /* ---- tło ze strumieni: miasto zależne od pory dnia i pogody, deszcz z nagrania; w kabinie (maska) stłumione ---- */
    float amL[SB], amR[SB];
    for (int i = 0; i < n; i++) amL[i] = amR[i] = 0;
    {
        int wetNow = rain > 0.5f;
        bed_update(&s_city, bdt, inGame && s_city.count > 0 && g_au.volAmb > 0.001f);
        bed_update(&s_rain, bdt, inGame && wetNow && s_rain.count > 0 && g_au.volAmb > 0.001f);
        float cityT = !inGame ? 0.f : (tod == 0 ? 1.0f : (tod == 1 ? 0.80f : 0.62f)) * (wetNow ? 0.60f : 1.f);
        float rainT2 = (inGame && wetNow) ? 1.f : 0.f;
        e.cityG += (cityT - e.cityG) * 0.015f; e.rainG += (rainT2 - e.rainG) * 0.02f;
        float lpT2 = (camMode == CAM_HOOD) ? 0.30f : (camMode == CAM_CHASE ? 0.62f : 1.f);        /* kabina tłumi tło i deszcz */
        e.ambLp += (lpT2 - e.ambLp) * 0.05f;
        float cabG = (camMode == CAM_HOOD) ? 0.75f : 1.f;
        float cL[SB], cR[SB], rL[SB], rR[SB];
        for (int i = 0; i < n; i++) cL[i] = cR[i] = rL[i] = rR[i] = 0;
        int hc = bed_mix(&s_city, cL, cR, n), hr = bed_mix(&s_rain, rL, rR, n);
        for (int i = 0; i < n; i++) {
            float l = (hc ? cL[i] * e.cityG * 1.0f : 0.f) + (hr ? rL[i] * e.rainG * 1.10f : 0.f);
            float r = (hc ? cR[i] * e.cityG * 1.0f : 0.f) + (hr ? rR[i] * e.rainG * 1.10f : 0.f);
            e.bedLpL[0] += (l - e.bedLpL[0]) * e.ambLp; e.bedLpL[1] += (r - e.bedLpL[1]) * e.ambLp;
            amL[i] = e.bedLpL[0] * cabG; amR[i] = e.bedLpL[1] * cabG;
        }
    }

    /* ---- hamulce: nacisk / zwolnienie (nie przy każdym muśnięciu pedału) ---- */
    if (play) {
        float bp = clampf(g_au.brake, 0.f, 1.f);
        if (!e.brkOn) {
            e.brkFree += bdt;
            if (bp > 0.55f && e.brakePrev < 0.55f && e.brkFree > 0.45f && e.speedS > 2.5f) {
                voice_start(SFX_BRAKE_ON, 0.55f + 0.45f * bp * clampf(e.speedS / 20.f, 0.4f, 1.f)); e.brkOn = 1; e.brkT = 0.f;
                if (rnd01() < dlevel(g_au.dmgBrake, 0.15f) * 0.85f) voice_start(SFX_DMG_SQUEAK, 0.30f + 0.55f * dlevel(g_au.dmgBrake, 0.15f));   /* zużyte klocki piszczą */
            }
        } else {
            e.brkT += bdt;
            if (bp < 0.12f) {
                if (e.brkT > 0.35f && e.speedS > 2.0f) voice_start(SFX_BRAKE_OFF, 0.60f);
                e.brkOn = 0; e.brkFree = 0.f;
            }
        }
        e.brakePrev = bp;
    } else { e.brkOn = 0; e.brkFree = 0.f; e.brakePrev = 0.f; }

    /* ---- zmiana biegu: stuk skrzyni w chwili faktycznego wejścia biegu (koniec przerwy w momencie) ---- */
    {
        unsigned ss = g_au.shiftSerial;
        if (ss != e.lastShiftSerial) { e.lastShiftSerial = ss; if (play) { e.shiftPending = 1; e.shiftWait = 0.f; } }
        float cutNow = g_au.shiftCut;
        if (e.shiftPending) {
            e.shiftWait += bdt;
            if ((e.prevCut > 0.5f && cutNow < 0.5f) || e.shiftWait > 0.9f) { voice_start(SFX_SHIFT, 0.85f); e.shiftPending = 0; }
        }
        if (!play) e.shiftPending = 0;
        e.prevCut = cutNow;
    }

    /* ---- uszkodzenia: dźwięk zależy od stanu poszczególnych części; przy pełnym zdrowiu cisza ---- */
    float dEng = 0, dGear = 0, dSus = 0, dBod = 0, dBrk = 0, dAll = 0;
    if (play) {
        dEng = dlevel(g_au.dmgEngine, 0.15f); dGear = dlevel(g_au.dmgGear, 0.18f); dSus = dlevel(g_au.dmgSusp, 0.12f);
        dBod = dlevel(g_au.dmgBody, 0.12f); dBrk = dlevel(g_au.dmgBrake, 0.15f); dAll = dlevel(g_au.dmgAll, 0.10f);
        int moving = e.speedS > 2.5f;
        /* silnik: stuki zaworów / luz – zsynchronizowane z obrotami (raz na obrót wałka rozrządu), gęstniejące z uszkodzeniem */
        if (dEng > 0.01f && g_au.engineOn && e.run > 0.5f) {
            e.tickAcc += e.rpmA / 120.f * bdt * (0.05f + 0.95f * dEng * dEng);
            if (e.tickAcc >= 1.f) { e.tickAcc -= 1.f; if (e.tickAcc > 1.f) e.tickAcc = 0.f; voice_start(SFX_DMG_TICK, (0.20f + 0.55f * dEng) * (0.65f + 0.35f * ld)); }
        } else e.tickAcc = 0.f;
        /* zawieszenie i nadwozie reagują na faktyczne wyboje (uderzenia zawieszenia z gry) */
        if (g_au.bumpSerial != e.lastBumpSerial) {
            e.lastBumpSerial = g_au.bumpSerial;
            float bk = clampf(g_au.bump * 1.4f, 0.15f, 1.f);
            if (moving) {
                if (dSus > 0.02f && rnd01() < dSus * (0.35f + 0.65f * bk)) {
                    voice_start(SFX_DMG_CLANK, (0.25f + 0.75f * dSus) * (0.5f + 0.5f * bk));
                    if (dSus > 0.45f && rnd01() < dSus) voice_start(SFX_DMG_CREAK, 0.35f + 0.5f * dSus);
                }
                if (dBod > 0.02f && rnd01() < dBod * (0.4f + 0.6f * bk)) voice_start(SFX_DMG_RATTLE, (0.22f + 0.78f * dBod) * (0.5f + 0.5f * bk));
            }
        }
        /* luźne elementy nadwozia grzechoczą też w czasie jazdy (rzadziej przy lekkim, często przy ciężkim uszkodzeniu) */
        if (dBod > 0.05f && e.speedS > 8.f) {
            e.dmgRattleT -= bdt * (0.4f + clampf(e.speedS / 30.f, 0.f, 1.f));
            if (e.dmgRattleT <= 0.f) { voice_start(SFX_DMG_RATTLE, 0.18f + 0.55f * dBod); e.dmgRattleT = (6.f - 5.f * dBod) * (0.7f + 0.6f * rnd01()); }
        } else e.dmgRattleT = 2.f + 3.f * rnd01();
        /* piski: zużyty pasek / łożyska; im gorzej, tym częściej i głośniej */
        if (dAll > 0.12f && moving && g_au.engineOn) {
            e.dmgSqueakT -= bdt;
            if (e.dmgSqueakT <= 0.f) { voice_start(SFX_DMG_SQUEAK, 0.22f + 0.55f * dAll); e.dmgSqueakT = (14.f - 11.5f * dAll) * (0.7f + 0.6f * rnd01()); }
        } else e.dmgSqueakT = 4.f + 6.f * rnd01();
    } else { e.tickAcc = 0.f; }
    float whineA = dGear * 0.045f * smooth01(e.speedS / 7.f) * (0.35f + 0.65f * ld);     /* skrzynia: wycie rosnące z prędkością */
    float whineF = 175.f + 15.5f * e.speedS;
    float grindA = dBrk * clampf(g_au.brake, 0.f, 1.f) * smooth01(e.speedS / 6.f) * 0.55f; /* hamulce: zgrzyt tarczy pod pedałem */

    /* ---- pętla próbek ---- */
    float rainMul = rain > 0.01f ? rain : 0.f;
    float hornOn = g_au.horn ? 1.f : 0.f;
    for (int i = 0; i < n; i++) {
        /* silnik */
        float eng = 0.f;
        if (e.run > 0.001f) {
            if (useSmp) {
                float sm = smp_read(s_lay[L0].d, s_lay[L0].n, e.pos[L0]) * w0;
                e.pos[L0] += r0; if (e.pos[L0] >= (float)s_lay[L0].n) e.pos[L0] -= (float)s_lay[L0].n;
                if (L1 >= 0) {
                    sm += smp_read(s_lay[L1].d, s_lay[L1].n, e.pos[L1]) * w1;
                    e.pos[L1] += r1; if (e.pos[L1] >= (float)s_lay[L1].n) e.pos[L1] -= (float)s_lay[L1].n;
                }
                e.lpS += (sm - e.lpS) * lpA;
                float x = e.lpS * sampAmp;                                    /* wyłącznie nagrania – bez nakładki syntezatora */
                e.presLp += (x - e.presLp) * 0.17f;
                x += (x - e.presLp) * presAmt;
                eng = x / (1.f + satK * absf_(x)) * (1.f + satK * 0.30f);
            } else {
                float s = synth_eng(maxf_(e.rpmA, 300.f), ld, cyl, pitchMul, timbre, dt);
                eng = s * (0.42f + 0.30f * ld);
            }
            if (lim) { e.limT += dt; }
            float lt = lim ? ((fmodf(e.limT * 22.f, 1.f) < 0.5f) ? 1.f : 0.22f) : 1.f;
            e.limG += (lt - e.limG) * 0.02f;
            eng *= e.limG * (1.f - 0.55f * e.cutS) * e.run * e.run;
        }
        /* opony, nawierzchnia, wiatr */
        float car_ = 0.f;
        if (e.gateC > 0.001f) {
            float nz = noise();
            if (e.skidS > 0.01f) {
                float sq = 0.f;
                if (skSmp) {
                    float a0 = smp_read(s_skid.d, s_skid.n, e.skidPos[0]), a1 = smp_read(s_skid.d, s_skid.n, e.skidPos[1]);
                    e.skidPos[0] += skRate; if (e.skidPos[0] >= (float)s_skid.n) e.skidPos[0] -= (float)s_skid.n;
                    e.skidPos[1] += skRate * 1.043f; if (e.skidPos[1] >= (float)s_skid.n) e.skidPos[1] -= (float)s_skid.n;
                    sq += (a0 * 0.62f + a1 * 0.45f) * s_skid.gain * 2.6f;
                }
                float f = 0.12f + 0.16f * e.skidS + clampf(e.speedS / 60.f, 0, 1) * 0.05f;
                float q = 0.045f;
                float lp = e.tireBp[0] + f * e.tireBp[1];
                float hp = nz - lp - q * e.tireBp[1] * 8.f;
                e.tireBp[1] += f * hp; e.tireBp[0] = lp;
                float rub = e.tireBp[1] * 1.9f;                                   /* szum gumy – oryginalny model */
                e.tireF += 1100.f * dt * (1.f + 0.6f * e.skidS);
                float tone = gravelSurf ? 0.f : sin_t(e.tireF) * 0.12f * e.skidS;
                float synthSq = (rub * 0.9f + tone);
                car_ += (skSmp ? sq * 0.85f + synthSq * 0.22f : synthSq) * skAmp * 0.55f * skSurfK;
                if (gravelSurf) {                                               /* poślizg po piasku / trawie: ciemne "szuranie", bez wysokich tonów */
                    e.slideA += (nz - e.slideA) * 0.10f; e.slideB += (e.slideA - e.slideB) * 0.10f;
                    car_ += e.slideB * e.skidS * (surf == SURF_GRASS ? 1.0f : 1.5f) * smooth01(e.speedS / 3.f);
                }
            }
            if (lockAmp > 0.01f && skSmp) {                                     /* pisk hamulców przy blokowaniu kół */
                float a2 = smp_read(s_skid.d, s_skid.n, e.skidPos[2]);
                e.skidPos[2] += skRate * 1.38f + 0.2f; if (e.skidPos[2] >= (float)s_skid.n) e.skidPos[2] -= (float)s_skid.n;
                car_ += a2 * s_skid.gain * 1.6f * lockAmp * 0.5f;
            }
            /* szum toczenia zależny od nawierzchni */
            float sp15 = speedN * sqrtf(speedN);
            if (surf == SURF_ASPHALT || wetSurf) {
                e.roadLp += (nz - e.roadLp) * (0.10f + 0.20f * speedN);
                car_ += e.roadLp * sp15 * (wetSurf ? 0.20f : 0.16f);
                if (wetSurf) car_ += (nz - e.roadLp) * speedN * 0.15f;           /* syk rozbryzgiwanej wody */
            } else if (surf == SURF_GRAVEL) {                                   /* piasek / żwir: ziarna w nadkolach i pod podłogą, ciemne, bez syczenia */
                float sg = speedN * smooth01(e.speedS / 4.f);
                if (rnd01() < 0.0008f + 0.0050f * sg) e.crk = 0.6f + 0.4f * rnd01();
                e.crk *= 0.992f;
                e.gravA += (nz - e.gravA) * 0.16f; e.gravB += (e.gravA - e.gravB) * 0.16f;
                car_ += e.gravB * (e.crk * sg * 2.6f + sg * sqrtf(sg) * 0.85f);
            } else {                                                            /* trawa: miękkie szuranie, jeszcze ciemniejsze niż piasek */
                float sg = speedN * smooth01(e.speedS / 3.f);
                e.grassA += (nz - e.grassA) * 0.05f; e.grassB += (e.grassA - e.grassB) * 0.07f;
                car_ += e.grassB * sg * (0.7f + 1.0f * sg) * (0.85f + 0.15f * sin_t(e.ambT * (0.6f + 0.25f * e.speedS)));
            }
            /* wiatr */
            e.windLp += (nz - e.windLp) * wCut;
            float wnd = e.windLp * wsp * wsp * 1.0f;
            if (wsp > 0.55f) {                                                  /* gwizd na szybkości */
                float hp = nz - e.svfLow - 0.045f * e.svfBand;
                e.svfBand += svfF * hp; e.svfLow += svfF * e.svfBand;
                wnd += e.svfBand * wsp * wsp * wsp * wsp * 0.9f;
            }
            car_ += wnd * 0.55f * windIn;
            /* drżenie nadwozia po uderzeniu */
            if (e.shakeS > 0.01f) { e.rumLp += (nz - e.rumLp) * 0.02f; car_ += e.rumLp * e.shakeS * 5.5f; }
            if (g_au.overheat) car_ += nz * 0.03f;
            car_ += horn_sample(hornOn > 0.f, dt);
            if (whineA > 0.001f) {                                              /* wycie uszkodzonej skrzyni */
                e.whinePh += whineF * dt; if (e.whinePh > 1e4f) e.whinePh -= 1e4f;
                car_ += (sin_t(e.whinePh) * 0.7f + sin_t(e.whinePh * 2.f + 0.3f) * 0.3f) * whineA * (1.f + 0.12f * sin_t(e.ambT * 6.f));
            }
            if (grindA > 0.001f) {                                              /* zgrzyt tarczy: ciemny szum z modulacją prędkością koła */
                e.brkGrind[0] += (nz - e.brkGrind[0]) * 0.13f; e.brkGrind[1] += (e.brkGrind[0] - e.brkGrind[1]) * 0.13f;
                car_ += e.brkGrind[1] * grindA * 3.0f * (0.7f + 0.3f * sin_t(e.ambT * (3.f + e.speedS * 0.55f)));
            }
            car_ *= e.gateC;
        }
        /* otoczenie */
        float aL = 0, aR = 0;
        if (e.ambGate > 0.001f) {
            float nz2 = noise();
            e.brz += (nz2 - e.brz) * 0.004f;
            float bz = e.brz * (0.55f + 0.45f * sin_t(e.ambT * 0.07f)) * 2.2f;
            aL += bz * 0.05f; aR += bz * 0.05f;
            if (rainMul > 0.01f && s_rain.count == 0) {                         /* zapasowy deszcz syntezowany – tylko gdy brak audio/rain.sfr */
                float n1 = noise(), n2 = noise();
                float h1 = n1 - e.rainLast; e.rainLast = n1 * 0.5f + e.rainLast * 0.5f;
                float h2 = n2 - e.rainLast2; e.rainLast2 = n2 * 0.5f + e.rainLast2 * 0.5f;
                aL += h1 * rainMul * 0.07f; aR += h2 * rainMul * 0.07f;
            }
            if (e.hallG[0] + e.hallG[1] > 0.002f) {                            /* hale: niski szum maszyn */
                e.humPh[0] += 48.f * dt; e.humPh[1] += 96.5f * dt;
                e.humLp += (noise() - e.humLp) * 0.02f;
                float hm = sin_t(e.humPh[0]) * 0.55f + sin_t(e.humPh[1]) * 0.22f + e.humLp * 1.2f;
                hm *= 0.045f * (0.8f + 0.2f * sin_t(e.ambT * 0.31f));
                aL += hm * e.hallG[0]; aR += hm * e.hallG[1];
            }
            if (lampOn > 0.f && e.lampG[0] + e.lampG[1] > 0.002f) {            /* lampy sodowe/LED: brzęczenie 100 Hz */
                e.humPh[2] += 100.f * dt;
                float lm = (sin_t(e.humPh[2]) * 0.6f + sin_t(e.humPh[2] * 2.f) * 0.3f + sin_t(e.humPh[2] * 3.f) * 0.15f) * 0.018f * lampOn;
                aL += lm * e.lampG[0]; aR += lm * e.lampG[1];
            }
            aL *= e.ambGate; aR *= e.ambGate;
        }
        aL += amL[i]; aR += amR[i];                                              /* tło miasta i deszcz z nagrań */
        /* jednorazowe efekty */
        float vCar = 0, vUi = 0, vRad = 0;
        for (int v = 0; v < NVOICE; v++) if (s_voice[v].on) {
            int bus = s_voiceBus[s_voice[v].id];
            float s = voice_sample(&s_voice[v], dt);
            if (bus == BUS_CAR) vCar += s; else if (bus == BUS_UI) vUi += s; else vRad += s;
        }
        /* miks magistral */
        float cm = (car_ + vCar) * e.vC;
        float em = eng * e.vE * (camMode == CAM_HOOD ? 1.1f : 1.f);
        float L = mL[i] * musG + (em + cm) * cgL + aL * e.vA + vUi * e.vU + vRad * (0.4f + 0.6f * e.vMbase);
        float R = mR[i] * musG + (em + cm) * cgR + aR * e.vA + vUi * e.vU + vRad * (0.4f + 0.6f * e.vMbase);
        /* ogranicznik: unika przesterowania przy nakładaniu się dźwięków */
        float pk = maxf_(absf_(L), absf_(R));
        if (pk * s_limGain > 0.85f) s_limGain = 0.85f / pk;
        else s_limGain += (1.f - s_limGain) * 0.00025f;
        L *= s_limGain; R *= s_limGain;
        L = L / (1.f + absf_(L) * 0.35f) * 1.15f; R = R / (1.f + absf_(R) * 0.35f) * 1.15f;
        L = clampf(L, -1, 1); R = clampf(R, -1, 1);
        out[i * 2] = (int16_t)(L * 30000.f); out[i * 2 + 1] = (int16_t)(R * 30000.f);
    }
}

void audio_mix(int16_t *out, int frames) {
    if (!s_ready) audio_tables_init();
    carspeaker_init();
    while (s_qt != s_qh) { voice_start(s_q[s_qt].id, s_q[s_qt].vol); s_qt = (s_qt + 1) % QN; }
    int done = 0;
    while (done < frames) {
        int n = frames - done; if (n > SB) n = SB;
        mix_block(out + done * 2, n);
        done += n;
    }
}

/* ------------------------------------------------------------------------- */
static void defaults(void) {
    g_au.volMusic = 0.6f; g_au.volEngine = 0.8f; g_au.volCar = 0.8f; g_au.volAmb = 0.6f; g_au.volUi = 0.7f;
    g_au.pitch = 1.f; g_au.cyl = 4; g_au.carSpeaker = 1; g_au.engineType = 0; g_au.station = 4; g_au.rx = 1.f;
}
static void common_init(void) {
    audio_tables_init(); carspeaker_init();
    bank_load();
    pl_load();
    bed_load(&s_city, NULL, "amb%02d.sfr");
    bed_load(&s_rain, "rain.sfr", "rain%02d.sfr");
    defaults();
    e.limG = 1.f; s_limGain = 1.f; e.vE = e.vC = e.vA = e.vU = e.vM = 0.f;
}

#ifdef SFR_PSP
static volatile int s_run = 0;
static int s_thid = -1, s_pumpThid = -1;
static int16_t s_buf[2][AU_FRAMES * 2] __attribute__((aligned(64)));

static int audio_thread(SceSize args, void *argp) {
    (void)args; (void)argp;
    int ch = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, AU_FRAMES, PSP_AUDIO_FORMAT_STEREO);
    if (ch < 0) { s_run = 0; return 0; }
    pspFpuSetFCR31(pspFpuGetFCR31() & ~0x0F80u);
    int cur = 0;
    while (s_run) {
        audio_mix(s_buf[cur], AU_FRAMES);
        sceAudioOutputBlocking(ch, PSP_AUDIO_VOLUME_MAX, s_buf[cur]);
        cur ^= 1;
    }
    sceAudioChRelease(ch);
    return 0;
}
/* czyta pliki muzyki z karty pamięci – osobny wątek, żeby audio nigdy nie czekało na dysk */
static int pump_thread(SceSize args, void *argp) {
    (void)args; (void)argp;
    while (s_run) {
        stream_pump(&s_pl.st[0]); stream_pump(&s_pl.st[1]);
        if (s_city.inited) { stream_pump(&s_city.st[0]); stream_pump(&s_city.st[1]); }
        if (s_rain.inited) { stream_pump(&s_rain.st[0]); stream_pump(&s_rain.st[1]); }
        sceKernelDelayThread(6000);
    }
    return 0;
}
void audio_init(void) {
    common_init();
    s_run = 1;
    if (s_pl.count > 0 || s_city.count > 0 || s_rain.count > 0) {
        s_pumpThid = sceKernelCreateThread("sfr_pump", pump_thread, 0x1E, 0x8000, PSP_THREAD_ATTR_USER, NULL);
        if (s_pumpThid >= 0) sceKernelStartThread(s_pumpThid, 0, NULL);
    }
    s_thid = sceKernelCreateThread("sfr_audio", audio_thread, 0x12, 0x10000, PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU, NULL);
    if (s_thid >= 0) sceKernelStartThread(s_thid, 0, NULL);
}
void audio_shutdown(void) {
    s_run = 0;
    if (s_thid >= 0) { sceKernelWaitThreadEnd(s_thid, NULL); sceKernelDeleteThread(s_thid); s_thid = -1; }
    if (s_pumpThid >= 0) { sceKernelWaitThreadEnd(s_pumpThid, NULL); sceKernelDeleteThread(s_pumpThid); s_pumpThid = -1; }
}
#else
void audio_init(void) { common_init(); }
void audio_shutdown(void) {
    if (s_pl.inited) { stream_free(&s_pl.st[0]); stream_free(&s_pl.st[1]); s_pl.inited = 0; }
    bed_free(&s_city); bed_free(&s_rain);
    free(s_bankMem); s_bankMem = NULL; s_haveBank = 0; s_nLay = s_nPop = 0; memset(&s_skid, 0, sizeof s_skid);
    memset(&s_horn, 0, sizeof s_horn); memset(&s_hornR, 0, sizeof s_hornR); memset(s_ss, 0, sizeof s_ss);
    memset(&s_pl, 0, sizeof s_pl);
}
#endif
