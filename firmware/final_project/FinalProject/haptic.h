#ifndef BOPIT_HAPTIC_H
#define BOPIT_HAPTIC_H

#include <stdint.h>

bool haptic_init();
/* Starts/restarts a timed vibration. Zero requests an immediate stop.
   Failed stop writes are retried by haptic_update until acknowledged. */
void haptic_play(uint32_t now, uint32_t duration_ms);
void haptic_update(uint32_t now);

#endif
