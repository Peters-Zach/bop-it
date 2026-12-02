#ifndef BOPIT_FORCE_H
#define BOPIT_FORCE_H

#include <stdint.h>

struct force_t {
    bool detected;
    bool candidate;
    bool pressed;
    bool armed;
    bool sampled;
    uint32_t candidate_since_ms;
};

void force_begin();
uint16_t force_read();
void force_init(force_t *force);
/* True once per debounced squeeze, after a debounced release. */
bool force_update(force_t *force, uint16_t raw, uint32_t now);

#endif
