#include "force.h"
#include "config.h"
#include <Arduino.h>

void force_begin() {
    analogReadResolution(12);
    pinMode(WAND_FORCE_PIN, INPUT);
    analogSetPinAttenuation(WAND_FORCE_PIN, ADC_11db);
}

uint16_t force_read() {
    uint32_t total = 0;
    for (unsigned i = 0; i < 4; ++i) total += analogRead(WAND_FORCE_PIN);
    return total / 4u;
}

void force_init(force_t *force)
{
    *force = {};
    /* A held input at boot must first be released before it can score. */
    force->detected = true;
    force->candidate = true;
    force->pressed = true;
}

bool force_update(force_t *force, uint16_t raw, uint32_t now)
{
    if (raw >= FORCE_PRESS_ADC) force->detected = true;
    else if (raw <= FORCE_RELEASE_ADC) force->detected = false;

    if (!force->sampled || force->candidate != force->detected) {
        force->sampled = true;
        force->candidate = force->detected;
        force->candidate_since_ms = now;
    }
    if (force->pressed == force->candidate ||
        (uint32_t)(now - force->candidate_since_ms) < FORCE_STABLE_MS) {
        return false;
    }

    force->pressed = force->candidate;
    if (!force->pressed) {
        force->armed = true;
        return false;
    }
    const bool event = force->armed;
    force->armed = false;
    return event;
}
