#ifndef GAME_H
#define GAME_H
#include "common.h"

void game_init(const char *argv0);
int  game_frame(const Pad *pad, float dt);     /* zwraca 0 gdy gra ma się zakończyć */
void game_shutdown(void);

#endif
