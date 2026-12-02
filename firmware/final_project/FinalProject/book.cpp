#include "config.h"
#if !BOPIT_ROLE_WAND

#include <Arduino.h>
#include <esp_random.h>
#include "app.h"
#include "audio.h"
#include "button.h"
#include "game.h"
#include "hall.h"
#include "led.h"
#include "oled.h"
#include "radio.h"

// The book owns the score, prompts, deadline, and game state.
static game_t game;
static hall_t page_sensors;
static button_t start_button;
static page_t page;
static bool display_ready;
static bool radio_ready;
static bool peer_ready;
static bool game_over_audio_pending;
static uint32_t reminder_timer_ms;
static uint32_t reminder_delay_ms;
static uint32_t session_id;
static uint32_t last_sample_ms;
static uint32_t last_send_ms;
static game_state_t last_reported_state;

void app_init() {
    Serial0.begin(115200);
    hall_begin();
    button_begin();
    game_init(&game);
    hall_init(&page_sensors, millis());
    button_init(&start_button);
    led_init();
    display_ready = oled_init();
    if (!display_ready) Serial0.println("OLED initialization failed. Check display selection/wiring.");
    radio_ready = radio_init();
    if (!radio_ready) Serial0.println("Radio initialization failed; reset after checking setup.");
    if (!audio_init()) Serial0.println("Audio not ready. Check SD card, UART, and power; then reset.");
    session_id = esp_random();
    if (session_id == 0) session_id = 1;
    last_sample_ms = millis();
    last_send_ms = last_sample_ms - RADIO_SEND_MS;
    last_reported_state = GAME_IDLE;
    reminder_timer_ms = last_sample_ms;
    reminder_delay_ms = 0;
    game_over_audio_pending = false;
    Serial0.println("Book: squeeze wand or send s to start/restart; d = raw Hall readings. One life per game.");
}

void app_update() {
    uint32_t now = millis();
    audio_update();
    const bool start_allowed = game.state == GAME_IDLE || game.state == GAME_OVER;
    bool start = button_update(&start_button, button_pressed(), now);
    for (unsigned i = 0; i < 8 && Serial0.available(); ++i) {
        const int command = Serial0.read();
        if (command == 's' || command == 'S') start = true;
        else if (command == 'd' || command == 'D') {
            uint16_t first, second;
            hall_read_raw(&first, &second);
            Serial0.print("Hall 1 ADC: "); Serial0.print(first);
            Serial0.print(" | Hall 2 ADC: "); Serial0.println(second);
        }
    }

    radio_packet_t incoming;
    uint32_t received_ms;
    while (radio_receive(&incoming, &received_ms)) {
        now = millis();
        if ((uint32_t)(now - received_ms) >= RADIO_TIMEOUT_MS) continue;
        peer_ready = incoming.ready;
        if (start_allowed && (game.state == GAME_IDLE || game.state == GAME_OVER) &&
            incoming.ready && incoming.session_id == session_id &&
            incoming.round_id == game.round_id && incoming.state == game.state &&
            incoming.events == ACTION_CHARGE &&
            (uint32_t)(now - received_ms) <= (uint32_t)(now - game.state_started_ms)) {
            // This squeeze starts a game; it is never also a first-round action.
            start = true;
        }
        if (game.state == GAME_WAIT_ACTION && incoming.ready &&
            incoming.session_id == session_id && incoming.round_id == game.round_id &&
            incoming.state == GAME_WAIT_ACTION &&
            (uint32_t)(received_ms - game.state_started_ms) < game.window_ms) {
            // Use receipt time so a screen update cannot turn an on-time action into a timeout.
            if (display_ready && audio_ready() && radio_connected(now))
                game_receive_action(&game, received_ms, now, page, incoming.events);
        }
    }
    now = millis();
    if ((uint32_t)(now - last_sample_ms) >= SENSOR_SAMPLE_MS) {
        last_sample_ms = now;
        page = hall_read(&page_sensors, now);
    }
    const bool wand_ready = radio_ready && radio_connected(now) && peer_ready;
    const bool hardware_ready = display_ready && audio_ready() && wand_ready;
    if (start && start_allowed && (game.state == GAME_IDLE || game.state == GAME_OVER)) {
        if (!hardware_ready || page == PAGE_INVALID) {
            Serial0.println("Cannot start: need valid page, OLED, SD/audio, and connected healthy wand.");
        } else if (game_start(&game, page, now, esp_random())) {
            game_over_audio_pending = false;
            // New game ID prevents an old wireless action from earning a point.
            const uint32_t previous = session_id;
            session_id = esp_random();
            if (session_id == 0 || session_id == previous) session_id = previous + 1u;
            if (session_id == 0) session_id = 1;
        }
    }

    game_update(&game, now, page, 0, hardware_ready, esp_random());
    if (game.state == GAME_PROMPT) {
        if (audio_prompt(game.action)) {
            now = millis();
            game_prompt_started(&game, now);
            Serial0.println(game_action_name(game.action));
        } else {
            game_fail(&game, FAILURE_HARDWARE, now);
        }
    }

    const bool changed = game.state != last_reported_state;
    const bool waiting_to_start = game.state == GAME_IDLE || game.state == GAME_OVER;
    if (changed && game.state == GAME_OVER) {
        audio_stop();
        game_over_audio_pending = true;
        reminder_timer_ms = now;
        reminder_delay_ms = GAME_OVER_AUDIO_DELAY_MS;
        Serial0.println(game_failure_name(game.failure));
    } else if (game.state == GAME_OVER && game_over_audio_pending &&
               (uint32_t)(now - reminder_timer_ms) >= reminder_delay_ms) {
        const bool announced = audio_game_over();
        game_over_audio_pending = false;
        reminder_timer_ms = now;
        reminder_delay_ms = GAME_START_REMINDER_MS + (announced ? GAME_OVER_CLIP_MS : 0u);
    } else if (waiting_to_start && hardware_ready && page != PAGE_INVALID &&
               (uint32_t)(now - reminder_timer_ms) >= reminder_delay_ms) {
        audio_start_reminder();
        reminder_timer_ms = now;
        reminder_delay_ms = GAME_START_REMINDER_MS;
    }
    if (radio_ready && (changed || (uint32_t)(now - last_send_ms) >= RADIO_SEND_MS)) {
        radio_packet_t status = {};
        status.session_id = session_id;
        status.round_id = game.round_id;
        status.score = game.score;
        status.state = game.state;
        status.ready = display_ready && audio_ready() &&
                       (!waiting_to_start || page != PAGE_INVALID);
        if (radio_send(&status)) last_send_ms = now;
    }
    last_reported_state = game.state;
    led_update(game.state, now);
    oled_update(&game, page, wand_ready, audio_ready(), now);
}
#endif
