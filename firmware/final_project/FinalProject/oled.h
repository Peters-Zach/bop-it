#ifndef BOPIT_OLED_H
#define BOPIT_OLED_H
#include "game.h"
bool oled_init();
void oled_update(const game_t *game, page_t page, bool wand_ready,
                 bool sound_ready, uint32_t now);
#endif
