#include "stream.h"

static const int8_t k_idxTab[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };
static const int16_t k_stepTab[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
    130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166,
    1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845,
    8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767 };

#define BARRIER() __asm__ volatile("" ::: "memory")

/* standardowy IMA ADPCM (blok WAV, stereo): 2x4 B nagłówka (predyktor int16, indeks u8, 0), potem grupy 4 B lewy + 4 B prawy */
static void decode_block(const uint8_t *b, int16_t *out, int spb) {
    int pred[2], idx[2];
    for (int ch = 0; ch < 2; ch++) {
        pred[ch] = (int16_t)(b[ch * 4] | (b[ch * 4 + 1] << 8));
        idx[ch] = b[ch * 4 + 2]; if (idx[ch] > 88) idx[ch] = 88;
        out[ch] = (int16_t)pred[ch];
    }
    int frame = 1;
    for (int pos = 8; pos + 8 <= SB_ALIGN && frame + 8 <= spb + 0; pos += 8, frame += 8) {
        for (int ch = 0; ch < 2; ch++) {
            for (int i = 0; i < 4; i++) {
                uint8_t byte = b[pos + ch * 4 + i];
                for (int h = 0; h < 2; h++) {
                    int n = h ? (byte >> 4) : (byte & 15);
                    int step = k_stepTab[idx[ch]];
                    int diff = ((2 * (n & 7) + 1) * step) >> 3;      /* ten sam wzór co enkoder ffmpeg */
                    if (n & 8) diff = -diff;
                    pred[ch] += diff;
                    if (pred[ch] > 32767) pred[ch] = 32767; else if (pred[ch] < -32768) pred[ch] = -32768;
                    idx[ch] += k_idxTab[n & 7];
                    if (idx[ch] < 0) idx[ch] = 0; else if (idx[ch] > 88) idx[ch] = 88;
                    out[(frame + i * 2 + h) * 2 + ch] = (int16_t)pred[ch];
                }
            }
        }
    }
}

void stream_init(Stream *s) {
    memset(s, 0, sizeof *s);
    s->ring = (uint8_t *)malloc((size_t)SB_RING * SB_ALIGN);
}
void stream_free(Stream *s) {
    if (s->f) { fclose(s->f); s->f = NULL; }
    free(s->ring); s->ring = NULL;
}

void stream_request(Stream *s, const char *path) {
    if (path) { strncpy(s->path, path, sizeof s->path - 1); s->path[sizeof s->path - 1] = 0; } else s->path[0] = 0;
    s->active = path != NULL; s->ended = 0; s->cnt = 0; s->pos = 0; s->frac = 0;
    s->decoded = 0; s->playedFrames = 0;
    s->ready = 0;
    BARRIER();
    s->gen++;
}

int stream_ready(const Stream *s) { return s->ready && s->doneGen == s->gen; }

/* ------------------------------------------------------------------ wątek wczytujący */
void stream_pump(Stream *s) {
    if (!s->ring) return;
    int g = s->gen;
    if (g != s->doneGen) {
        s->ready = 0;
        if (s->f) { fclose(s->f); s->f = NULL; }
        s->wr = 0; s->rd = 0; s->eof = 0; s->failed = 0; s->readBlocks = 0;
        if (s->path[0]) {
            s->f = fopen(s->path, "rb");
            uint8_t h[SB_HDR];
            if (s->f && fread(h, 1, SB_HDR, s->f) == SB_HDR && memcmp(h, "SFRM", 4) == 0) {
                s->rate = h[4] | (h[5] << 8) | (h[6] << 16) | ((uint32_t)h[7] << 24);
                unsigned ch = h[8] | (h[9] << 8), blk = h[10] | (h[11] << 8);
                s->spb = h[12] | (h[13] << 8) | (h[14] << 16) | ((uint32_t)h[15] << 24);
                s->frames = h[16] | (h[17] << 8) | (h[18] << 16) | ((uint32_t)h[19] << 24);
                s->nblocks = h[20] | (h[21] << 8) | (h[22] << 16) | ((uint32_t)h[23] << 24);
                if (ch != 2 || blk != SB_ALIGN || s->spb < 9 || s->spb > SB_MAXFR || s->rate < 8000 || s->rate > 96000 || s->nblocks == 0) s->failed = 1;
            } else s->failed = 1;
            if (s->failed) { if (s->f) { fclose(s->f); s->f = NULL; } s->eof = 1; }
        } else { s->eof = 1; }
        if (s->f) {                                           /* pierwsze bloki jeszcze przed "ready", żeby start nie zaczynał od ciszy */
            uint32_t n = s->nblocks < 8 ? s->nblocks : 8;
            size_t r = fread(s->ring, SB_ALIGN, n, s->f);
            s->wr = (uint32_t)r; s->readBlocks = (uint32_t)r;
            if (r < n || s->readBlocks >= s->nblocks) { s->eof = 1; fclose(s->f); s->f = NULL; }
        }
        BARRIER();
        s->doneGen = g;
        s->ready = 1;               /* gotowe: dane dojdą zaraz (lub błąd => eof i brak bloków) */
        return;
    }
    if (s->f && !s->eof) {
        uint32_t used = s->wr - s->rd;
        if (used <= SB_RING - 4) {
            uint32_t slot = s->wr % SB_RING, room = SB_RING - used, n = 8;
            if (n > room) n = room;
            if (n > SB_RING - slot) n = SB_RING - slot;
            if (n > s->nblocks - s->readBlocks) n = s->nblocks - s->readBlocks;
            if (n == 0) { s->eof = 1; return; }
            size_t r = fread(s->ring + (size_t)slot * SB_ALIGN, SB_ALIGN, n, s->f);
            if (g != s->gen) return;                       /* w międzyczasie nowe żądanie – porzuć */
            BARRIER();
            s->wr += (uint32_t)r; s->readBlocks += (uint32_t)r;
            if (r < n || s->readBlocks >= s->nblocks) { s->eof = 1; fclose(s->f); s->f = NULL; }
        }
    }
}

/* ------------------------------------------------------------------ wątek audio */
static int next_block(Stream *s) {
    if (s->rd == s->wr) {
        if (s->eof) s->ended = 1; else s->underruns++;
        return 0;
    }
    const uint8_t *blk = s->ring + (size_t)(s->rd % SB_RING) * SB_ALIGN;
    int first = (s->cnt == 0);
    int spb = (int)s->spb;
    if (!first) {
        s->pcm[0] = s->pcm[(s->cnt - 1) * 2]; s->pcm[1] = s->pcm[(s->cnt - 1) * 2 + 1];
        s->pos -= (s->cnt - 1);
        if (s->pos < 0) s->pos = 0;
    }
    decode_block(blk, s->pcm + 2, spb);
    if (first) { s->pcm[0] = s->pcm[2]; s->pcm[1] = s->pcm[3]; s->pos = 1; }
    int valid = spb;
    if (s->decoded + 1 >= s->nblocks) { valid = (int)s->frames - (int)((s->nblocks - 1) * s->spb); if (valid < 1) valid = 1; if (valid > spb) valid = spb; }
    s->cnt = 1 + valid;
    s->decoded++;
    BARRIER();
    s->rd++;
    return 1;
}

int stream_read(Stream *s, float *L, float *R, int n, int outRate) {
    if (!s->active || s->ended || !stream_ready(s)) {
        for (int i = 0; i < n; i++) L[i] = R[i] = 0;
        return 0;
    }
    const float step = (float)s->rate / (float)outRate, k = 1.f / 32768.f;
    int i = 0;
    for (; i < n; i++) {
        while (s->pos + 1 >= s->cnt) { if (!next_block(s)) goto starve; }
        const int16_t *a = &s->pcm[s->pos * 2], *b = a + 2;
        float f = s->frac;
        L[i] = ((float)a[0] + ((float)b[0] - (float)a[0]) * f) * k;
        R[i] = ((float)a[1] + ((float)b[1] - (float)a[1]) * f) * k;
        s->frac += step;
        while (s->frac >= 1.f) { s->frac -= 1.f; s->pos++; s->playedFrames++; }
    }
    return n;
starve:
    for (int j = i; j < n; j++) L[j] = R[j] = 0;
    return i;
}

float stream_remaining(const Stream *s) {
    if (!s->active || s->rate == 0) return 0;
    if (s->playedFrames >= s->frames) return 0;
    return (float)(s->frames - s->playedFrames) / (float)s->rate;
}
