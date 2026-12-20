#include "cars.h"

/* Charakterystyki momentu: 0,1000,...,8000 rpm */
const CarDef g_cars[NUM_CARS] = {
/* ------------------------------------------------------------ SEAT TOLEDO II */
{ "SEAT TOLEDO II 1.6", "Liftback FWD. Stabilny, ugodowy, idealny na start.",
  0, DRV_FWD,
  1150, 2.51f, 1.00f, 0.52f, 1.46f, 1900,
  150, { 0.0f, 0.62f, 0.80f, 0.92f, 1.00f, 0.97f, 0.84f, 0.60f, 0.0f },
  850, 6300, 5, { 3.45f, 1.95f, 1.28f, 0.95f, 0.76f, 0 }, 4.06f, 0.30f, 0.66f, 1.08f, 9000, 0.52f, 0.16f,
  4, 1.0f, RGBA(18, 30, 70, 255),
  { 2.12f, -2.16f, 0.87f, 1.255f, -1.255f, 0.21f, 0.80f, 0.97f, 0.99f, 1.41f,
    0.80f, -0.06f, -1.04f, -1.74f, 0.64f, 0.02f, 2, 0, 0.31f, 0.19f, 0, 0, 0.035f, 0.022f } },
/* ------------------------------------------------------------ PEUGEOT 206 */
{ "PEUGEOT 206 1.4", "Mały hatchback FWD. Zwinny i lekki, lubi się kręcić.",
  3500, DRV_FWD,
  960, 2.44f, 0.98f, 0.50f, 1.43f, 1450,
  120, { 0.0f, 0.66f, 0.84f, 0.95f, 1.00f, 0.98f, 0.86f, 0.62f, 0.0f },
  900, 6500, 5, { 3.58f, 1.93f, 1.28f, 0.93f, 0.74f, 0 }, 4.20f, 0.29f, 0.62f, 1.10f, 8200, 0.56f, 0.14f,
  4, 1.07f, RGBA(180, 20, 28, 255),
  { 1.90f, -1.93f, 0.85f, 1.20f, -1.24f, 0.28f, 0.84f, 0.95f, 0.99f, 1.43f,
    0.70f, -0.20f, -0.80f, -1.78f, 0.67f, 0.08f, 2, 0, 0.29f, 0.19f, 0, 0, 0.03f, 0.02f } },
/* ------------------------------------------------------------ FIAT 126p */
{ "FIAT 126p MALUCH", "Silnik z tyłu, napęd RWD. Lekki jak piórko - drift gwarantowany.",
  2200, DRV_RWD,
  620, 1.84f, 1.06f, 0.46f, 1.22f, 720,
  48, { 0.0f, 0.70f, 0.86f, 0.96f, 1.00f, 0.94f, 0.78f, 0.50f, 0.0f },
  900, 6000, 4, { 3.75f, 2.17f, 1.41f, 0.96f, 0, 0 }, 4.875f, 0.26f, 0.56f, 1.02f, 5200, 0.60f, 0.10f,
  2, 1.55f, RGBA(236, 190, 40, 255),
  { 1.48f, -1.57f, 0.70f, 0.92f, -0.92f, 0.26f, 0.80f, 0.92f, 0.93f, 1.38f,
    0.60f, -0.28f, -0.60f, -1.40f, 0.62f, 0.02f, 1, 0, 0.26f, 0.16f, 0, 1, 0.0f, 0.012f } },
/* ------------------------------------------------------------ BMW E36 */
{ "BMW E36 325i COUPE", "RWD, 6 cylindrów rzędowych. Prawdziwa maszyna do driftu.",
  9000, DRV_RWD,
  1320, 2.70f, 1.35f, 0.50f, 1.42f, 2350,
  245, { 0.0f, 0.60f, 0.78f, 0.90f, 0.97f, 1.00f, 0.98f, 0.86f, 0.0f },
  850, 6900, 5, { 3.83f, 2.20f, 1.40f, 1.00f, 0.81f, 0 }, 3.15f, 0.31f, 0.64f, 1.18f, 10500, 0.60f, 0.20f,
  6, 0.80f, RGBA(230, 230, 235, 255),
  { 2.20f, -2.23f, 0.88f, 1.35f, -1.35f, 0.31f, 0.80f, 0.93f, 0.96f, 1.30f,
    0.82f, 0.30f, -0.92f, -1.52f, 0.68f, 0.09f, 2, 1, 0.31f, 0.22f, 0, 0, 0.025f, 0.018f } },
};

const uint32_t g_paints[NUM_PAINTS] = {
    RGBA(18, 30, 70, 255),    /* granat metalik */
    RGBA(190, 22, 28, 255),   /* czerwony */
    RGBA(236, 236, 240, 255), /* biały */
    RGBA(18, 18, 22, 255),    /* czarny */
    RGBA(120, 125, 135, 255), /* srebrny */
    RGBA(236, 190, 40, 255),  /* żółty */
    RGBA(235, 110, 20, 255),  /* pomarańczowy */
    RGBA(30, 120, 50, 255),   /* zielony */
    RGBA(20, 150, 190, 255),  /* błękit */
    RGBA(120, 40, 160, 255),  /* fiolet */
    RGBA(230, 90, 150, 255),  /* róż */
    RGBA(80, 90, 60, 255),    /* oliwka */
    RGBA(120, 80, 45, 255),   /* brąz */
    RGBA(60, 70, 85, 255),    /* grafit */
};
const char *g_paintNames[NUM_PAINTS] = {
    "Granat metalik", "Czerwony", "Biały", "Czarny", "Srebrny", "Żółty", "Pomarańczowy",
    "Zielony", "Błękitny", "Fioletowy", "Różowy", "Oliwkowy", "Brązowy", "Grafitowy" };
const uint32_t g_rimColors[NUM_RIMCOL] = {
    RGBA(200, 200, 205, 255), RGBA(30, 30, 34, 255), RGBA(220, 180, 50, 255),
    RGBA(200, 30, 30, 255), RGBA(40, 110, 220, 255), RGBA(240, 240, 240, 255) };
const char *g_rimColorNames[NUM_RIMCOL] = { "Srebrne", "Czarne", "Złote", "Czerwone", "Niebieskie", "Białe" };
const char *g_rimStyleNames[4] = { "Stalowe", "5-ramienne", "Siatka", "Deep dish" };
const char *g_spoilerNames[4] = { "Brak", "Lotka", "Wing GT", "Kaczy kuper" };
const char *g_stripeNames[4] = { "Brak", "Pasy centralne", "Pasy boczne", "Podwójne" };
const char *g_neonNames[5] = { "Brak", "Niebieskie", "Zielone", "Fioletowe", "Czerwone" };
const uint32_t g_neonColors[5] = { 0, RGBA(40, 120, 255, 255), RGBA(40, 255, 120, 255), RGBA(190, 60, 255, 255), RGBA(255, 40, 50, 255) };
const char *g_tuneNames[NUM_TUNE] = { "Silnik", "Sprzęgło", "Skrzynia", "Dyferencjał", "Zawieszenie", "Hamulce", "Opony", "Chłodzenie" };
const char *g_tuneInfo[NUM_TUNE] = {
    "+8% momentu na poziom, wyższe obroty",
    "Szybsza zmiana biegów i mocniejszy kop sprzęgłem",
    "Krótsze przełożenia - lepsze przyspieszenie",
    "Lepsza trakcja przy mocnym gazie",
    "Niższy środek ciężkości, ostrzejsze skręty",
    "Mocniejsze hamulce i hamulec ręczny",
    "Więcej przyczepności (przód i tył)",
    "Silnik wolniej się przegrzewa" };
const char *g_partNames[NUM_PARTS] = { "Nadwozie", "Silnik", "Skrzynia", "Zawieszenie", "Hamulce" };

int tune_price(int car, int cat, int nextLevel) {
    static const int base[NUM_TUNE] = { 700, 350, 450, 500, 550, 400, 650, 300 };
    float carF = 0.7f + g_cars[car].price / 9000.f * 0.9f;
    float lv = (float)nextLevel;
    int p = (int)(base[cat] * lv * (0.6f + 0.4f * lv) * carF);
    return (p / 10) * 10;
}

int repair_price(int car, const CarState *cs) {
    static const float w[NUM_PARTS] = { 5.0f, 9.0f, 6.0f, 6.0f, 4.0f };
    float carF = 0.7f + g_cars[car].price / 9000.f * 0.9f;
    float sum = 0;
    for (int i = 0; i < NUM_PARTS; i++) sum += (100.f - cs->health[i]) * w[i];
    return (int)(sum * carF);
}

void carstate_default(CarState *cs, int carIndex) {
    memset(cs, 0, sizeof *cs);
    cs->owned = (carIndex == 0);
    for (int i = 0; i < NUM_PARTS; i++) cs->health[i] = 100.f;
    cs->color = 0;
    /* kolor startowy zgodny z fabrycznym */
    int bestD = 1 << 30;
    for (int i = 0; i < NUM_PAINTS; i++) {
        uint32_t a = g_paints[i], b = g_cars[carIndex].stockColor;
        int dr = (int)(a & 255) - (int)(b & 255), dg = (int)((a >> 8) & 255) - (int)((b >> 8) & 255), db = (int)((a >> 16) & 255) - (int)((b >> 16) & 255);
        int d = dr * dr + dg * dg + db * db;
        if (d < bestD) { bestD = d; cs->color = (uint8_t)i; }
    }
    cs->rimStyle = 0; cs->rimColor = 0;
}

float cs_condition(const CarState *cs) {
    float s = 0;
    for (int i = 0; i < NUM_PARTS; i++) s += cs->health[i];
    return s / NUM_PARTS;
}
