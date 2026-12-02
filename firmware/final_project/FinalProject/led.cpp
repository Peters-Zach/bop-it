#include "led.h"
#include "config.h"
#include <Arduino.h>

static void write_color(uint8_t red, uint8_t green, uint8_t blue) {
#if BOPIT_LED_ENABLED
    const uint8_t pin = BOPIT_ROLE_WAND ? WAND_LED_PIN : BOOK_LED_PIN;
    rgbLedWrite(pin, red, green, blue);
#else
    (void)red;
    (void)green;
    (void)blue;
#endif
}

static uint8_t previous_red;
static uint8_t previous_green;
static uint8_t previous_blue;

void led_init(void)
{
    previous_red = 0;
    previous_green = 0;
    previous_blue = 0;
    write_color(0, 0, 0);
}

void led_update(game_state_t state, uint32_t phase_ms)
{
    uint8_t red = 0, green = 0, blue = 0;
    switch (state) {
        case GAME_IDLE:
            red = 4; green = 4; blue = 4;
            break;
        case GAME_PROMPT:
        case GAME_WAIT_ACTION:
            blue = 32;
            break;
        case GAME_SUCCESS:
            green = 32;
#if BOPIT_ROLE_WAND
            // Brief gold sparkle between the two green beats of a scored point.
            if (phase_ms >= GAME_SUCCESS_MS / 3u && phase_ms < 2u * GAME_SUCCESS_MS / 3u) {
                red = 48;
                green = 22;
            }
#endif
            break;
        case GAME_OVER:
            if ((phase_ms / 250u) % 2u == 0u) red = 32;
            break;
        default:
            break;
    }

    /* Avoid resending a WS2812 frame on every trip through the main loop. */
    if (red != previous_red || green != previous_green || blue != previous_blue) {
        write_color(red, green, blue);
        previous_red = red;
        previous_green = green;
        previous_blue = blue;
    }
}
