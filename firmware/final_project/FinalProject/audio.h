#ifndef BOPIT_AUDIO_H
#define BOPIT_AUDIO_H
#include "game.h"
bool audio_init();
bool audio_prompt(action_t action);
bool audio_start_reminder();
bool audio_game_over();
bool audio_ready();
void audio_update();
void audio_stop();
#endif
