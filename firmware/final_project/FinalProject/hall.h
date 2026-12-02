#ifndef BOPIT_HALL_H
#define BOPIT_HALL_H

#include <stdint.h>
#include "game.h"

struct hall_t {
    bool detected[2];
    page_t candidate;
    page_t page;
    uint32_t candidate_since_ms;
    bool sampled;
};

void hall_begin();
void hall_read_raw(uint16_t *first, uint16_t *second);
page_t hall_read(hall_t *hall, uint32_t now);
void hall_init(hall_t *hall, uint32_t now);
/* ADC counts are compared with each sensor's no-magnet baseline. */
page_t hall_update(hall_t *hall, uint16_t raw1, uint16_t raw2, uint32_t now);

#endif
