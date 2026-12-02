/*
 * One cooperative main loop per board. See ../README.md before uploading.
 * config.h: BOPIT_ROLE_WAND=0 for the book, 1 for the wand.
 */
#include "app.h"
#include <Arduino.h>

void setup() { app_init(); }

void loop() {
    app_update();
    delay(1);  // Yield briefly; the game uses timers instead of long delays.
}
