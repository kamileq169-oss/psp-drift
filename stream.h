#ifndef STREAM_H
#define STREAM_H
#include "common.h"

/* Strumieniowe odtwarzanie muzyki z plików .sfr (IMA ADPCM stereo, patrz tools/build_music.py).
   Pliki czyta osobny wątek niskiego priorytetu (na PSP) albo funkcja stream_pump() wołana z wątku audio
   (na komputerze, w testach) – dzięki temu wątek audio nigdy nie czeka na kartę pamięci. */

#define SB_ALIGN   2048              /* bajtów na blok ADPCM */
#define SB_RING    64                /* bloków w buforze (~3 s) */
#define SB_MAXFR   2041              /* próbek na blok (stereo) */
#define SB_HDR     32

typedef struct {
    /* --- własność wątku wczytującego --- */
    FILE *f;
    uint8_t *ring;                         /* SB_RING * SB_ALIGN */
    volatile uint32_t wr;                  /* liczniki bloków (rosną bez końca) */
    volatile int doneGen, ready, eof, failed;
    uint32_t rate, spb, frames, nblocks, readBlocks;
    /* --- wspólne: żądanie otwarcia --- */
    volatile int gen;                      /* zwiększane przy każdym żądaniu */
    char path[256];
    /* --- własność wątku audio --- */
    volatile uint32_t rd;
    int16_t pcm[(SB_MAXFR + 2) * 2];       /* bieżący blok + próbka z poprzedniego (do interpolacji) */
    int cnt, pos;                          /* liczba klatek w pcm, bieżący indeks */
    float frac;                            /* ułamek pozycji między pos a pos+1 */
    uint32_t decoded;                      /* ile bloków zdekodowano */
    uint32_t playedFrames;
    int active, ended;
    volatile uint32_t underruns;           /* ile razy zabrakło danych (diagnostyka) */
} Stream;

void stream_init(Stream *s);
void stream_free(Stream *s);
/* żąda otwarcia pliku (path==NULL zamyka). Wątek audio po tym wywołaniu traktuje strumień jako "nieprzygotowany". */
void stream_request(Stream *s, const char *path);
int  stream_ready(const Stream *s);            /* 1 gdy plik otwarty i dane dostępne (lub błąd – wtedy ended=1) */
/* wypełnia n klatek (L,R jako float -1..1) próbkowaniem do outRate. Zwraca liczbę klatek faktycznie wypełnionych
   (reszta to cisza, gdy brak danych / koniec utworu). */
int  stream_read(Stream *s, float *L, float *R, int n, int outRate);
float stream_remaining(const Stream *s);       /* sekundy do końca utworu */
/* pompa wczytywania: wątek wczytujący (PSP) lub wątek audio (host) */
void stream_pump(Stream *s);

#endif
