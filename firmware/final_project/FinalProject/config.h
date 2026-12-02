#ifndef BOPIT_CONFIG_H
#define BOPIT_CONFIG_H

/* Build the same sketch for each MCU: 0 = DevKitC book, 1 = XIAO wand. */
#ifndef BOPIT_ROLE_WAND
#define BOPIT_ROLE_WAND 0
#endif
#ifndef BOPIT_USE_SH1106
#define BOPIT_USE_SH1106 0
#endif

#define GAME_INITIAL_WINDOW_MS 5000u
// Each 10 points removes one second, down to the floor at 40 points.
#define GAME_WINDOW_STEP_MS 100u
#define GAME_MIN_WINDOW_MS 1000u
#define GAME_START_REMINDER_MS 15000u
#define GAME_OVER_AUDIO_DELAY_MS 1000u
#define GAME_OVER_CLIP_MS 1512u // Duration of the supplied /mp3/0005.mp3.
#define GAME_SUCCESS_MS 250u
#define GAME_INVALID_PAGE_MS 1000u // Allow a full second between valid page readings.

/* Provisional baselines from the latest book reading; recheck with magnets away
   and the final sensor supply voltage before treating these as calibrated. */
#define HALL1_BASELINE_ADC 3005u
#define HALL2_BASELINE_ADC 3230u
/* More sensitive starting thresholds, with hysteresis to resist flicker. */
#define HALL_DETECT_DELTA_ADC 150u
#define HALL_RELEASE_DELTA_ADC 75u
#define HALL_STABLE_MS 60u
/* Wand calibration starting points, NOT measured values. */
#define FORCE_PRESS_ADC 1800u
#define FORCE_RELEASE_ADC 1200u
#define FORCE_STABLE_MS 30u
#define CAST_TRIGGER_RAD_S 4.0f
#define CAST_RELEASE_RAD_S 1.0f
#define CAST_NEUTRAL_MS 120u
#define SENSOR_SAMPLE_MS 10u

#define BOOK_HALL1_PIN 1
#define BOOK_HALL2_PIN 2
#define BOOK_OLED_SCK_PIN 13
#define BOOK_OLED_MOSI_PIN 12
#define BOOK_OLED_RESET_PIN 11
#define BOOK_OLED_DC_PIN 10
#define BOOK_OLED_CS_PIN 9
#define BOOK_AUDIO_RX_PIN 18
#define BOOK_AUDIO_TX_PIN 17
#define BOOK_AUDIO_VOLUME 30u
#define BOOK_LED_PIN 4
/* Set an unused GPIO for an active-low button to GND; -1 uses Serial 's'. */
#define BOOK_START_PIN (-1)
#define BUTTON_STABLE_MS 30u
#define WAND_SDA_PIN 5
#define WAND_SCL_PIN 6
#define WAND_FORCE_PIN 1
#define WAND_LED_PIN 2
/* The wand uses one GRB NeoPixel on D1. The book LED is opt-in. */
#ifndef BOPIT_LED_ENABLED
#define BOPIT_LED_ENABLED BOPIT_ROLE_WAND
#endif
#define HAPTIC_STRENGTH 100u
#define HAPTIC_SUCCESS_MS 100u
#define HAPTIC_FAILURE_MS 350u
#define HAPTIC_CLAMP_CODE 138u

/* Both boards must use the same channel and game ID. No Wi-Fi router needed. */
#define RADIO_CHANNEL 1u
#define RADIO_GAME_ID 0xB0171895u
#define RADIO_SEND_MS 30u
#define RADIO_TIMEOUT_MS 1000u
#define OLED_FRAME_MS 50u

#if BOPIT_ROLE_WAND != 0 && BOPIT_ROLE_WAND != 1
#error "BOPIT_ROLE_WAND must be 0 (book) or 1 (wand)"
#endif
#if GAME_MIN_WINDOW_MS == 0 || GAME_INITIAL_WINDOW_MS < GAME_MIN_WINDOW_MS
#error "Invalid game response windows"
#endif
#if HALL_RELEASE_DELTA_ADC >= HALL_DETECT_DELTA_ADC
#error "Hall release threshold must be below detection threshold"
#endif
#if FORCE_RELEASE_ADC >= FORCE_PRESS_ADC
#error "Force release threshold must be below press threshold"
#endif
#endif
