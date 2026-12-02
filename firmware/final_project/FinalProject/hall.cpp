#include "hall.h"
#include "config.h"
#include <Arduino.h>

void hall_begin() {
    analogReadResolution(12);
    pinMode(BOOK_HALL1_PIN, INPUT);
    pinMode(BOOK_HALL2_PIN, INPUT);
    analogSetPinAttenuation(BOOK_HALL1_PIN, ADC_11db);
    analogSetPinAttenuation(BOOK_HALL2_PIN, ADC_11db);
}

void hall_read_raw(uint16_t *first, uint16_t *second) {
    uint32_t total1 = 0, total2 = 0;
    // Average four readings to reduce noise from the analog sensors.
    for (unsigned i = 0; i < 4; ++i) {
        total1 += analogRead(BOOK_HALL1_PIN);
        total2 += analogRead(BOOK_HALL2_PIN);
    }
    *first = total1 / 4u;
    *second = total2 / 4u;
}

page_t hall_read(hall_t *hall, uint32_t now) {
    uint16_t first, second;
    hall_read_raw(&first, &second);
    return hall_update(hall, first, second, now);
}

static bool detect_magnet(uint16_t raw, uint16_t baseline, bool detected)
{
    /* Either magnet pole can move the analog voltage away from its baseline. */
    const uint16_t delta = raw >= baseline ? raw - baseline : baseline - raw;
    if (delta >= HALL_DETECT_DELTA_ADC) return true;
    if (delta <= HALL_RELEASE_DELTA_ADC) return false;
    return detected;
}

static page_t decode_page(bool first, bool second)
{
    if (first) return second ? PAGE_1 : PAGE_2;
    return second ? PAGE_INVALID : PAGE_3;
}

void hall_init(hall_t *hall, uint32_t now)
{
    *hall = {};
    hall->candidate = PAGE_INVALID;
    hall->page = PAGE_INVALID;
    hall->candidate_since_ms = now;
}

page_t hall_update(hall_t *hall, uint16_t raw1, uint16_t raw2, uint32_t now)
{
    hall->detected[0] = detect_magnet(raw1, HALL1_BASELINE_ADC, hall->detected[0]);
    hall->detected[1] = detect_magnet(raw2, HALL2_BASELINE_ADC, hall->detected[1]);
    const page_t candidate = decode_page(hall->detected[0], hall->detected[1]);

    /* Debounce the pair, so two independently changing sensors do not create
       brief, artificial page changes while a page is moving. */
    if (!hall->sampled || candidate != hall->candidate) {
        hall->sampled = true;
        hall->candidate = candidate;
        hall->candidate_since_ms = now;
    }
    if ((uint32_t)(now - hall->candidate_since_ms) >= HALL_STABLE_MS) {
        hall->page = hall->candidate;
    }
    return hall->page;
}
