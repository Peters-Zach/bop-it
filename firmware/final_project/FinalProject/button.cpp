#include "button.h"
#include "config.h"
#include <Arduino.h>

void button_begin() {
#if BOOK_START_PIN >= 0
    pinMode(BOOK_START_PIN, INPUT_PULLUP);
#endif
}

bool button_pressed() {
#if BOOK_START_PIN >= 0
    return digitalRead(BOOK_START_PIN) == LOW;
#else
    return false;  // Serial 's' starts the game until a button pin is assigned.
#endif
}

void button_init(button_t *button)
{
    *button = {};
    /* Require release before the initial press, including a held boot button. */
    button->candidate = true;
    button->pressed = true;
}

bool button_update(button_t *button, bool pressed, uint32_t now)
{
    if (!button->sampled || button->candidate != pressed) {
        button->sampled = true;
        button->candidate = pressed;
        button->candidate_since_ms = now;
    }
    if (button->pressed == button->candidate ||
        (uint32_t)(now - button->candidate_since_ms) < BUTTON_STABLE_MS) {
        return false;
    }

    button->pressed = button->candidate;
    if (!button->pressed) {
        button->armed = true;
        return false;
    }
    const bool event = button->armed;
    button->armed = false;
    return event;
}
