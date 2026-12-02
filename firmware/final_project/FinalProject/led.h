#ifndef BOPIT_LED_H
#define BOPIT_LED_H

#include <stdint.h>
#include "game.h"

void led_init(void);
void led_update(game_state_t state, uint32_t phase_ms);

#endif
