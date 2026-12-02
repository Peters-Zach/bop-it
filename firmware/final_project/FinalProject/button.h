#ifndef BOPIT_BUTTON_H
#define BOPIT_BUTTON_H

#include <stdint.h>

struct button_t {
    bool candidate;
    bool pressed;
    bool armed;
    bool sampled;
    uint32_t candidate_since_ms;
};

void button_begin();
bool button_pressed();
void button_init(button_t *button);
/* Pass true for a pressed button, independent of the electrical polarity. */
bool button_update(button_t *button, bool pressed, uint32_t now);

#endif
