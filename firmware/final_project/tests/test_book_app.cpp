#include "app.h"
#include "config.h"
#include "game.h"
#include <Arduino.h>
#include "audio.h"
#include "oled.h"
#include "led.h"
#include "radio.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks;
#define CHECK(condition) do { \
    ++checks; \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #condition); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

static uint32_t &clock_ms = test_clock_ms;
static int &console_command = Serial0.next;
static bool incoming_available;
static radio_packet_t incoming;
static uint32_t incoming_received_ms;
static bool advance_clock_on_receive;
static radio_packet_t sent;
static unsigned sent_count;
static game_t displayed;
static bool audio_ok = true;
static bool link_up = true;

// Test the book coordination with components at their public interfaces.
bool oled_init(void) { return true; }
void oled_update(const game_t *game, page_t, bool, bool, uint32_t) { displayed = *game; }
static unsigned intros;
static unsigned game_overs;
bool audio_game_over() { ++game_overs; return true; }
bool audio_start_reminder() { ++intros; return true; }
bool audio_init(void) { return true; }
bool audio_prompt(action_t action) { CHECK(action == ACTION_CHARGE); return true; }
bool audio_ready(void) { return audio_ok; }
void audio_update(void) {}
void audio_stop(void) {}
void led_init(void) {}
void led_update(game_state_t, uint32_t) {}
bool radio_init(void) { return true; }
bool radio_send(const radio_packet_t *packet)
{
    sent = *packet;
    ++sent_count;
    return true;
}
bool radio_receive(radio_packet_t *packet, uint32_t *received_ms)
{
    if (!incoming_available) return false;
    if (advance_clock_on_receive) {
        clock_ms = incoming_received_ms;
        advance_clock_on_receive = false;
    }
    *packet = incoming;
    *received_ms = incoming_received_ms;
    incoming_available = false;
    return true;
}
bool radio_connected(uint32_t now) { (void)now; return link_up; }
uint32_t radio_last_seen_ms(void) { return clock_ms; }

static void tick(uint32_t now)
{
    clock_ms = now;
    app_update();
}

static void receive_processed_at(radio_packet_t packet, uint8_t events,
                                 uint32_t received_ms, uint32_t processed_ms,
                                 bool ready = true)
{
    packet.events = events;
    packet.ready = ready;
    incoming = packet;
    incoming_received_ms = received_ms;
    incoming_available = true;
    tick(processed_ms);
}

static void receive_at(radio_packet_t packet, uint8_t events, uint32_t now)
{
    receive_processed_at(packet, events, now, now);
}

int main(void)
{
    test_analog[BOOK_HALL1_PIN] = HALL1_BASELINE_ADC + HALL_DETECT_DELTA_ADC;
    test_analog[BOOK_HALL2_PIN] = HALL2_BASELINE_ADC + HALL_DETECT_DELTA_ADC;
    app_init();
    tick(10);  /* First Hall sample, not yet stable. */
    CHECK(sent_count > 0 && sent.state == GAME_IDLE);
    CHECK(!sent.ready);
    receive_at(sent, ACTION_CHARGE, 20);
    CHECK(displayed.state == GAME_IDLE); // No start before a valid page settles.
    receive_at(sent, ACTION_NONE, 10 + HALL_STABLE_MS);
    CHECK(sent.ready);
    CHECK(intros == 1);
    const radio_packet_t idle = sent;

    /* A start squeeze must echo the current stopped context and arrive from a
       healthy peer. Motion, old context, and unavailable hardware cannot start. */
    radio_packet_t wrong = idle;
    ++wrong.session_id;
    receive_at(wrong, ACTION_CHARGE, 71);
    CHECK(displayed.state == GAME_IDLE);
    wrong = idle;
    ++wrong.round_id;
    receive_at(wrong, ACTION_CHARGE, 72);
    CHECK(displayed.state == GAME_IDLE);
    wrong = idle;
    wrong.state = GAME_WAIT_ACTION;
    receive_at(wrong, ACTION_CHARGE, 73);
    CHECK(displayed.state == GAME_IDLE);
    receive_at(idle, ACTION_CAST, 74);
    CHECK(displayed.state == GAME_IDLE);
    receive_at(idle, ACTION_CHARGE | ACTION_CAST, 75);
    CHECK(displayed.state == GAME_IDLE);
    receive_processed_at(idle, ACTION_CHARGE, 76, 76, false);
    CHECK(displayed.state == GAME_IDLE);
    audio_ok = false;
    receive_at(idle, ACTION_CHARGE, 77);
    CHECK(displayed.state == GAME_IDLE);
    audio_ok = true;
    link_up = false;
    receive_at(idle, ACTION_CHARGE, 78);
    CHECK(displayed.state == GAME_IDLE);
    link_up = true;
    receive_processed_at(idle, ACTION_CHARGE, 79u - RADIO_TIMEOUT_MS, 79);
    CHECK(displayed.state == GAME_IDLE);
    receive_at(idle, ACTION_CHARGE, 80);
    CHECK(sent.state == GAME_WAIT_ACTION && sent.score == 0);
    CHECK(sent.session_id != 0 && sent.round_id != 0);
    CHECK(sent.session_id != idle.session_id);
    const radio_packet_t first_round = sent;

    receive_at(idle, ACTION_CHARGE, 85);
    CHECK(displayed.state == GAME_WAIT_ACTION && displayed.score == 0);
    wrong = first_round;
    wrong.state = GAME_IDLE;
    receive_at(wrong, ACTION_CHARGE, 86);
    CHECK(displayed.state == GAME_WAIT_ACTION && displayed.score == 0);
    CHECK(sent.session_id == first_round.session_id);

    receive_at(first_round, ACTION_CHARGE, 90);
    CHECK(sent.state == GAME_SUCCESS && sent.score == 1);
    CHECK(displayed.score == 1);
    receive_at(first_round, ACTION_CHARGE, 91);
    CHECK(sent.state == GAME_SUCCESS && sent.score == 1);

    tick(90 + GAME_SUCCESS_MS);
    CHECK(sent.state == GAME_WAIT_ACTION && sent.score == 1);
    CHECK(sent.round_id != first_round.round_id);
    const radio_packet_t second_round = sent;
    receive_at(first_round, ACTION_CHARGE, 91 + GAME_SUCCESS_MS);
    CHECK(displayed.action == ACTION_CHARGE);
    CHECK(displayed.score == 1);
    receive_at(second_round, ACTION_CAST, 92 + GAME_SUCCESS_MS);
    CHECK(sent.state == GAME_OVER && sent.score == 1);
    CHECK(displayed.failure == FAILURE_WRONG_ACTION);
    CHECK(intros == 1 && game_overs == 0);
    const radio_packet_t game_over = sent;
    receive_at(second_round, ACTION_CHARGE, 93 + GAME_SUCCESS_MS);
    CHECK(displayed.state == GAME_OVER && displayed.score == 1);
    receive_processed_at(game_over, ACTION_CHARGE,
                         91 + GAME_SUCCESS_MS, 94 + GAME_SUCCESS_MS);
    CHECK(displayed.state == GAME_OVER && displayed.score == 1);
    wrong = game_over;
    ++wrong.session_id;
    receive_at(wrong, ACTION_CHARGE, 95 + GAME_SUCCESS_MS);
    CHECK(displayed.state == GAME_OVER);
    wrong = game_over;
    ++wrong.round_id;
    receive_at(wrong, ACTION_CHARGE, 96 + GAME_SUCCESS_MS);
    CHECK(displayed.state == GAME_OVER);
    wrong = game_over;
    wrong.state = GAME_IDLE;
    receive_at(wrong, ACTION_CHARGE, 97 + GAME_SUCCESS_MS);
    CHECK(displayed.state == GAME_OVER);
    receive_at(game_over, ACTION_CAST, 98 + GAME_SUCCESS_MS);
    CHECK(displayed.state == GAME_OVER);
    receive_at(game_over, ACTION_CHARGE | ACTION_CAST, 99 + GAME_SUCCESS_MS);
    CHECK(displayed.state == GAME_OVER);
    receive_at(game_over, ACTION_CHARGE, 100 + GAME_SUCCESS_MS);
    CHECK(sent.state == GAME_WAIT_ACTION && sent.score == 0);
    CHECK(sent.session_id != first_round.session_id);
    CHECK(displayed.window_ms == GAME_INITIAL_WINDOW_MS);
    const radio_packet_t restarted_round = sent;
    receive_at(game_over, ACTION_CHARGE, 101 + GAME_SUCCESS_MS);
    CHECK(displayed.state == GAME_WAIT_ACTION && displayed.score == 0);
    receive_at(first_round, ACTION_CHARGE, 101 + GAME_SUCCESS_MS);
    CHECK(displayed.score == 0);
    receive_at(restarted_round, ACTION_CHARGE, 102 + GAME_SUCCESS_MS);
    CHECK(sent.state == GAME_SUCCESS && sent.score == 1);

    const uint32_t final_round_at = 102 + 2 * GAME_SUCCESS_MS;
    tick(final_round_at);
    CHECK(sent.state == GAME_WAIT_ACTION);
    const radio_packet_t final_round = sent;
    const uint32_t window = GAME_INITIAL_WINDOW_MS - GAME_WINDOW_STEP_MS;
    receive_at(final_round, ACTION_CHARGE, final_round_at + window);
    CHECK(sent.state == GAME_OVER && sent.score == 1);
    CHECK(displayed.failure == FAILURE_TIMEOUT);

    const uint32_t restart_at = final_round_at + window + 50;
    console_command = 's';
    tick(restart_at);
    CHECK(sent.state == GAME_WAIT_ACTION && sent.score == 0);
    const radio_packet_t delayed_round = sent;
    const uint32_t received_at = restart_at + GAME_INITIAL_WINDOW_MS - 1;
    const uint32_t processed_at = received_at + 21;
    receive_processed_at(delayed_round, ACTION_CHARGE, received_at, processed_at);
    CHECK(sent.state == GAME_SUCCESS && sent.score == 1);
    tick(processed_at + GAME_SUCCESS_MS - 1);
    CHECK(sent.state == GAME_SUCCESS);
    tick(processed_at + GAME_SUCCESS_MS);
    CHECK(sent.state == GAME_WAIT_ACTION);

    /* A radio callback can run after the loop reads millis(): its newer local
       receipt timestamp must not underflow the packet age and discard it. */
    advance_clock_on_receive = true;
    const radio_packet_t concurrent_round = sent;
    receive_processed_at(concurrent_round, ACTION_CHARGE,
                         processed_at + GAME_SUCCESS_MS + 11,
                         processed_at + GAME_SUCCESS_MS + 10);
    CHECK(sent.state == GAME_SUCCESS && sent.score == 2);
    /* A start pressed during play must not hide a failure in the same tick. */
    const uint32_t last_round_at = clock_ms + GAME_SUCCESS_MS;
    tick(last_round_at);
    CHECK(sent.state == GAME_WAIT_ACTION);
    console_command = 's';
    receive_at(sent, ACTION_CAST, last_round_at + 10);
    CHECK(sent.state == GAME_OVER && sent.score == 2);

    /* Invalid pages suppress the stopped ready signal and block squeeze starts.
       Becoming ready again must not itself restart; a new request is needed. */
    test_analog[BOOK_HALL1_PIN] = HALL1_BASELINE_ADC;
    tick(clock_ms + SENSOR_SAMPLE_MS);
    tick(clock_ms + HALL_STABLE_MS + RADIO_SEND_MS);
    CHECK(sent.state == GAME_OVER && !sent.ready);
    receive_at(sent, ACTION_CHARGE, clock_ms + 1u);
    CHECK(displayed.state == GAME_OVER && displayed.score == 2);
    test_analog[BOOK_HALL1_PIN] = HALL1_BASELINE_ADC + HALL_DETECT_DELTA_ADC;
    tick(clock_ms + SENSOR_SAMPLE_MS);
    tick(clock_ms + HALL_STABLE_MS + RADIO_SEND_MS);
    CHECK(sent.state == GAME_OVER && sent.ready);
    receive_at(sent, ACTION_CHARGE, clock_ms + 1u);
    CHECK(displayed.state == GAME_WAIT_ACTION && displayed.score == 0);
    CHECK(displayed.window_ms == GAME_INITIAL_WINDOW_MS);

    /* During gameplay, a brief invalid page still uses its normal grace period;
       it must not advertise hardware failure or discard the active round. */
    test_analog[BOOK_HALL1_PIN] = HALL1_BASELINE_ADC;
    tick(clock_ms + SENSOR_SAMPLE_MS);
    tick(clock_ms + HALL_STABLE_MS + RADIO_SEND_MS);
    CHECK(displayed.state == GAME_WAIT_ACTION && sent.ready);
    // A fresh boot announces readiness once, then only at 15-second intervals.
    intros = 0;
    game_overs = 0;
    test_analog[BOOK_HALL1_PIN] = HALL1_BASELINE_ADC + HALL_DETECT_DELTA_ADC;
    app_init();
    tick(clock_ms + SENSOR_SAMPLE_MS);
    receive_at(sent, ACTION_NONE, clock_ms + HALL_STABLE_MS);
    const uint32_t ready_at = clock_ms;
    CHECK(displayed.state == GAME_IDLE && intros == 1);
    tick(ready_at + 14999u);
    CHECK(intros == 1);
    tick(ready_at + 15000u);
    CHECK(intros == 2);
    tick(ready_at + 30000u);
    CHECK(intros == 3);
    receive_at(sent, ACTION_CHARGE, ready_at + 45000u);
    CHECK(displayed.state == GAME_WAIT_ACTION && intros == 3);
    tick(clock_ms + 15000u);
    CHECK(displayed.state == GAME_OVER && intros == 3 && game_overs == 0);
    const uint32_t loss_at = clock_ms;
    tick(loss_at + 999u);
    CHECK(game_overs == 0 && intros == 3);
    tick(loss_at + 1000u);
    CHECK(game_overs == 1 && intros == 3);
    const uint32_t clip_end = clock_ms + GAME_OVER_CLIP_MS;
    tick(clip_end + 14999u);
    CHECK(intros == 3 && game_overs == 1);
    tick(clip_end + 15000u);
    CHECK(intros == 4 && game_overs == 1);
    tick(clip_end + 30000u);
    CHECK(intros == 5 && game_overs == 1);
    receive_at(sent, ACTION_CHARGE, clip_end + 45000u);
    CHECK(displayed.state == GAME_WAIT_ACTION && displayed.score == 0 && intros == 5);
    receive_at(sent, ACTION_CAST, clock_ms + 1u);
    CHECK(displayed.state == GAME_OVER);
    receive_at(sent, ACTION_CHARGE, clock_ms + 500u);
    tick(clock_ms + 600u);
    CHECK(displayed.state == GAME_WAIT_ACTION && game_overs == 1);
    printf("PASS book app integration: squeeze start/restart, stale events, one life, async deadlines (%u checks).\n", checks);
    return EXIT_SUCCESS;
}

