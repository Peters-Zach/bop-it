/* Exercise the actual wand app against controlled sensors and radio snapshots. */
#include "app.h"
#include "config.h"
#include "game.h"
#include <Arduino.h>
#include "imu.h"
#include "haptic.h"
#include "led.h"
#include "radio.h"

#include <stdio.h>
#include <stdlib.h>

static unsigned checks;
#define CHECK(condition) do { \
    ++checks; \
    if (!(condition)) { \
        fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition); \
        exit(1); \
    } \
} while (0)

static uint32_t &clock_ms = test_clock_ms;
static uint16_t &force_raw = test_analog[WAND_FORCE_PIN];
static float gyro_speed;
static bool imu_read_ok = true;
static bool imu_init_ok = true;
static unsigned imu_init_calls;
static bool link_up = true;
static bool send_allowed = true;
static unsigned sends;
static radio_packet_t transmitted;
static bool queued;
static radio_packet_t queued_packet;
static uint32_t queued_time;
static uint32_t advance_during_receive;
static uint32_t last_haptic_duration;
static unsigned haptic_starts;

// Hardware components are mocked; the actual force and gesture logic is linked.
bool imu_begin(void) { ++imu_init_calls; return imu_init_ok; }
bool imu_read(float *gx, float *gy, float *gz) {
    *gx = gyro_speed;
    *gy = 0;
    *gz = 0;
    return imu_read_ok;
}
bool haptic_init(void) { last_haptic_duration = 0; return true; }
void haptic_play(uint32_t, uint32_t duration) {
    last_haptic_duration = duration;
    if (duration != 0) ++haptic_starts;
}
void haptic_update(uint32_t) {}
static uint32_t pixel_color;
void rgbLedWrite(int pin, uint8_t red, uint8_t green, uint8_t blue) {
    CHECK(pin == WAND_LED_PIN);
    pixel_color = (uint32_t(red) << 16) | (uint32_t(green) << 8) | blue;
}
bool radio_init(void) { return true; }
bool radio_send(const radio_packet_t *packet) {
    if (!send_allowed) return false;
    transmitted = *packet;
    ++sends;
    return true;
}
bool radio_receive(radio_packet_t *packet, uint32_t *received_ms) {
    if (!queued) return false;
    /* Models a callback arriving just after app_update captured its first now. */
    clock_ms += advance_during_receive;
    advance_during_receive = 0;
    *packet = queued_packet;
    *received_ms = queued_time;
    queued = false;
    return true;
}
bool radio_connected(uint32_t now) { (void)now; return link_up; }
uint32_t radio_last_seen_ms(void) { return queued_time; }

static void tick(uint32_t elapsed_ms) {
    clock_ms += elapsed_ms;
    app_update();
}

static void run_for(uint32_t duration_ms) {
    while (duration_ms != 0) {
        const uint32_t step = duration_ms < SENSOR_SAMPLE_MS ? duration_ms : SENSOR_SAMPLE_MS;
        tick(step);
        duration_ms -= step;
    }
}

static void queue_book(uint32_t session, uint32_t round, game_state_t state,
                       bool ready, uint32_t score) {
    CHECK(!queued);
    queued_packet = radio_packet_t{
        session, round, score,
        (uint8_t)state, 0, ready
    };
    queued_time = clock_ms;
    queued = true;
}

static void book_update(uint32_t session, uint32_t round, game_state_t state,
                        bool ready, uint32_t score) {
    queue_book(session, round, state, ready, score);
    tick(0);
}

int main(void) {
    clock_ms = 100;
    force_raw = FORCE_PRESS_ADC + 1u;
    app_init();
    CHECK(imu_init_calls == 1);
    CHECK(last_haptic_duration == 0);

    /* A held squeeze at startup and movement alone cannot start a game. */
    book_update(77, 0, GAME_IDLE, true, 0);
    run_for(CAST_NEUTRAL_MS + FORCE_STABLE_MS + 20u);
    gyro_speed = CAST_TRIGGER_RAD_S + 1.0f;
    run_for(RADIO_SEND_MS);
    CHECK(transmitted.state == GAME_IDLE);
    CHECK(transmitted.events == 0);
    CHECK(transmitted.ready);

    force_raw = 0;
    gyro_speed = 0;
    run_for(CAST_NEUTRAL_MS + FORCE_STABLE_MS + 20u);
    gyro_speed = CAST_TRIGGER_RAD_S + 1.0f;
    run_for(RADIO_SEND_MS + SENSOR_SAMPLE_MS);
    CHECK(transmitted.state == GAME_IDLE && transmitted.events == 0);
    gyro_speed = 0;
    run_for(CAST_NEUTRAL_MS + SENSOR_SAMPLE_MS);

    /* A fresh squeeze requests start even with simultaneous movement. Failed
       transmissions retain the request until retry succeeds or the grip ends. */
    send_allowed = false;
    const unsigned before_failed_start = sends;
    force_raw = FORCE_PRESS_ADC + 1u;
    run_for(FORCE_STABLE_MS);
    gyro_speed = CAST_TRIGGER_RAD_S + 1.0f;
    run_for(RADIO_SEND_MS + SENSOR_SAMPLE_MS);
    CHECK(sends == before_failed_start);
    send_allowed = true;
    tick(SENSOR_SAMPLE_MS);
    CHECK(sends > before_failed_start);
    CHECK(transmitted.session_id == 77 && transmitted.round_id == 0);
    CHECK(transmitted.state == GAME_IDLE && transmitted.events == ACTION_CHARGE);
    const unsigned before_start_retransmit = sends;
    run_for(3u * RADIO_SEND_MS);
    CHECK(sends >= before_start_retransmit + 2u);
    CHECK(transmitted.events == ACTION_CHARGE);
    force_raw = 0;
    run_for(FORCE_STABLE_MS + RADIO_SEND_MS + SENSOR_SAMPLE_MS);
    CHECK(transmitted.events == 0);

    force_raw = FORCE_PRESS_ADC + 1u;
    run_for(FORCE_STABLE_MS + RADIO_SEND_MS + SENSOR_SAMPLE_MS);
    CHECK(transmitted.events == ACTION_CHARGE);
    book_update(77, 0, GAME_IDLE, false, 0);
    run_for(RADIO_SEND_MS);
    CHECK(transmitted.events == 0);
    book_update(77, 0, GAME_IDLE, true, 0);
    run_for(FORCE_STABLE_MS + RADIO_SEND_MS + SENSOR_SAMPLE_MS);
    CHECK(transmitted.events == 0); // Readiness returning cannot reuse the held request.
    force_raw = 0;
    run_for(FORCE_STABLE_MS + SENSOR_SAMPLE_MS);
    force_raw = FORCE_PRESS_ADC + 1u;
    run_for(FORCE_STABLE_MS + RADIO_SEND_MS + SENSOR_SAMPLE_MS);
    CHECK(transmitted.events == ACTION_CHARGE);

    link_up = false;
    run_for(RADIO_SEND_MS);
    CHECK(transmitted.events == 0);
    link_up = true;
    book_update(77, 0, GAME_IDLE, true, 0);
    run_for(FORCE_STABLE_MS + RADIO_SEND_MS + SENSOR_SAMPLE_MS);
    CHECK(transmitted.events == 0);
    force_raw = 0;
    run_for(FORCE_STABLE_MS + SENSOR_SAMPLE_MS);
    force_raw = FORCE_PRESS_ADC + 1u;
    run_for(FORCE_STABLE_MS + RADIO_SEND_MS + SENSOR_SAMPLE_MS);
    CHECK(transmitted.events == ACTION_CHARGE);

    /* A held squeeze/motion at the round boundary requires a fresh release. */
    book_update(77, 1, GAME_WAIT_ACTION, true, 0);
    run_for(CAST_NEUTRAL_MS + RADIO_SEND_MS + 10u);
    CHECK(transmitted.round_id == 1);
    CHECK(transmitted.events == 0);
    force_raw = 0;
    gyro_speed = 0;
    run_for(CAST_NEUTRAL_MS + FORCE_STABLE_MS + 20u);
    CHECK(transmitted.events == 0);
    force_raw = FORCE_PRESS_ADC + 1u;
    run_for(FORCE_STABLE_MS + RADIO_SEND_MS + 10u);
    CHECK(transmitted.events == ACTION_CHARGE);
    const unsigned before_retransmit = sends;
    run_for(3u * RADIO_SEND_MS);
    CHECK(sends >= before_retransmit + 2u);
    CHECK(transmitted.events == ACTION_CHARGE);
    CHECK(transmitted.session_id == 77 && transmitted.round_id == 1);

    /* Only the first action is latched. Later movement cannot mutate that event. */
    gyro_speed = CAST_TRIGGER_RAD_S + 1.0f;
    run_for(RADIO_SEND_MS);
    CHECK(transmitted.events == ACTION_CHARGE);

    /* Acknowledgment clears the event, and repeated success snapshots do not
       restart the haptic pulse while radio and sensors keep running. */
    const unsigned starts_before_success = haptic_starts;
    book_update(77, 1, GAME_SUCCESS, true, 1);
    CHECK(pixel_color == 0x002000);
    CHECK(last_haptic_duration == HAPTIC_SUCCESS_MS);
    run_for(HAPTIC_SUCCESS_MS / 2u);
    CHECK(transmitted.events == 0);
    CHECK(transmitted.score == 1);
    book_update(77, 1, GAME_SUCCESS, true, 1);
    run_for(HAPTIC_SUCCESS_MS / 2u + SENSOR_SAMPLE_MS);
    CHECK(pixel_color == 0x301600);
    run_for(GAME_SUCCESS_MS / 3u);
    CHECK(pixel_color == 0x002000);
    CHECK(haptic_starts == starts_before_success + 1u);

    /* Another round cannot reuse a still-held charge or a sustained cast. */
    book_update(77, 2, GAME_WAIT_ACTION, true, 1);
    CHECK(pixel_color == 0x000020);
    run_for(CAST_NEUTRAL_MS + RADIO_SEND_MS + 10u);
    CHECK(transmitted.events == 0);
    CHECK(transmitted.round_id == 2);
    force_raw = 0;
    gyro_speed = 0;
    run_for(CAST_NEUTRAL_MS + FORCE_STABLE_MS + 20u);
    gyro_speed = CAST_TRIGGER_RAD_S + 1.0f;
    run_for(RADIO_SEND_MS + SENSOR_SAMPLE_MS);
    CHECK(transmitted.events == ACTION_CAST);
    run_for(2u * RADIO_SEND_MS);
    CHECK(transmitted.events == ACTION_CAST);

    /* A new game resets the pending action; unavailable book hardware gates
       inputs independently from the wand's own IMU-health reply. */
    book_update(88, 1, GAME_WAIT_ACTION, false, 0);
    force_raw = 0;
    gyro_speed = 0;
    run_for(CAST_NEUTRAL_MS + FORCE_STABLE_MS + 20u);
    force_raw = FORCE_PRESS_ADC + 1u;
    run_for(FORCE_STABLE_MS + RADIO_SEND_MS + 10u);
    CHECK(transmitted.session_id == 88);
    CHECK(transmitted.events == 0);
    CHECK(transmitted.ready);
    book_update(88, 1, GAME_WAIT_ACTION, true, 0);
    run_for(RADIO_SEND_MS);
    CHECK(transmitted.events == 0);
    force_raw = 0;
    run_for(FORCE_STABLE_MS + SENSOR_SAMPLE_MS);
    force_raw = FORCE_PRESS_ADC + 1u;
    run_for(FORCE_STABLE_MS + RADIO_SEND_MS + 10u);
    CHECK(transmitted.events == ACTION_CHARGE);

    /* Stale status must not change session, clear an action, or buzz the motor. */
    const unsigned starts_before_stale = haptic_starts;
    queue_book(99, 9, GAME_OVER, true, 99);
    queued_time = clock_ms - RADIO_TIMEOUT_MS;
    tick(0);
    run_for(RADIO_SEND_MS);
    CHECK(transmitted.session_id == 88 && transmitted.round_id == 1);
    CHECK(transmitted.events == ACTION_CHARGE);
    CHECK(haptic_starts == starts_before_stale);

    /* Regression: a packet received after the loop's first clock snapshot is
       fresh, not unsigned-underflow 'old'. The updated round must be accepted. */
    queue_book(88, 2, GAME_WAIT_ACTION, true, 1);
    queued_time = clock_ms + 1u;
    advance_during_receive = 1;
    tick(0);
    run_for(RADIO_SEND_MS);
    CHECK(transmitted.round_id == 2);
    CHECK(transmitted.events == 0);

    /* Failed sends retain the pending action and are retried by the main loop. */
    force_raw = 0;
    gyro_speed = 0;
    run_for(CAST_NEUTRAL_MS + FORCE_STABLE_MS + 20u);
    send_allowed = false;
    const unsigned before_failed_send = sends;
    force_raw = FORCE_PRESS_ADC + 1u;
    run_for(FORCE_STABLE_MS + RADIO_SEND_MS + 10u);
    CHECK(sends == before_failed_send);
    send_allowed = true;
    tick(SENSOR_SAMPLE_MS);
    CHECK(sends > before_failed_send);
    CHECK(transmitted.events == ACTION_CHARGE);

    /* An I2C failure is advertised to the book. Disconnect stops feedback and
       clears the outstanding action rather than replaying it on reconnection. */
    imu_read_ok = false;
    run_for(RADIO_SEND_MS + SENSOR_SAMPLE_MS);
    CHECK(!transmitted.ready);
    book_update(88, 2, GAME_OVER, true, 1);
    CHECK(pixel_color == 0x200000);
    tick(249);
    book_update(88, 2, GAME_OVER, true, 1);
    CHECK(pixel_color == 0x200000);
    tick(1);
    CHECK(pixel_color == 0);
    tick(250);
    CHECK(pixel_color == 0x200000);
    CHECK(last_haptic_duration == HAPTIC_FAILURE_MS);
    link_up = false;
    tick(0);
    CHECK(last_haptic_duration == 0);
    CHECK(pixel_color == 0x040404);
    run_for(RADIO_SEND_MS);
    CHECK(transmitted.events == 0);
    CHECK(!transmitted.ready);

    /* Recovery is bounded by the retry timer; quiet/held inputs remain safe. */
    imu_read_ok = true;
    const unsigned initializations_before_recovery = imu_init_calls;
    link_up = true;
    book_update(89, 1, GAME_WAIT_ACTION, true, 0);
    run_for(RADIO_TIMEOUT_MS + RADIO_SEND_MS);
    CHECK(imu_init_calls > initializations_before_recovery);
    CHECK(transmitted.ready);
    CHECK(transmitted.events == 0);
    CHECK(transmitted.session_id == 89 && transmitted.round_id == 1);

    /* The charge that loses a game must not become a restart when GAME_OVER
       arrives with the same round/session. Only a newly released squeeze starts. */
    force_raw = 0;
    gyro_speed = 0;
    run_for(CAST_NEUTRAL_MS + FORCE_STABLE_MS + 20u);
    force_raw = FORCE_PRESS_ADC + 1u;
    run_for(FORCE_STABLE_MS + RADIO_SEND_MS + SENSOR_SAMPLE_MS);
    CHECK(transmitted.events == ACTION_CHARGE);
    book_update(89, 1, GAME_OVER, true, 0);
    run_for(FORCE_STABLE_MS + RADIO_SEND_MS + SENSOR_SAMPLE_MS);
    CHECK(transmitted.state == GAME_OVER && transmitted.events == 0);
    force_raw = 0;
    run_for(CAST_NEUTRAL_MS + FORCE_STABLE_MS + 20u);
    gyro_speed = CAST_TRIGGER_RAD_S + 1.0f;
    run_for(RADIO_SEND_MS + SENSOR_SAMPLE_MS);
    CHECK(transmitted.events == 0);
    force_raw = FORCE_PRESS_ADC + 1u;
    run_for(FORCE_STABLE_MS + RADIO_SEND_MS + SENSOR_SAMPLE_MS);
    CHECK(transmitted.state == GAME_OVER && transmitted.events == ACTION_CHARGE);
    CHECK(transmitted.session_id == 89 && transmitted.round_id == 1);

    /* Losing wand health cancels a start request. Recovery while still holding
       the FSR needs another release and squeeze, even with the book ready. */
    imu_read_ok = false;
    run_for(RADIO_SEND_MS + SENSOR_SAMPLE_MS);
    CHECK(!transmitted.ready && transmitted.events == 0);
    imu_read_ok = true;
    run_for(RADIO_TIMEOUT_MS + RADIO_SEND_MS);
    CHECK(transmitted.ready && transmitted.events == 0);
    force_raw = 0;
    gyro_speed = 0;
    run_for(CAST_NEUTRAL_MS + FORCE_STABLE_MS + 20u);
    force_raw = FORCE_PRESS_ADC + 1u;
    run_for(FORCE_STABLE_MS + RADIO_SEND_MS + SENSOR_SAMPLE_MS);
    CHECK(transmitted.events == ACTION_CHARGE);
    book_update(90, 1, GAME_WAIT_ACTION, true, 0);
    run_for(FORCE_STABLE_MS + RADIO_SEND_MS + SENSOR_SAMPLE_MS);
    CHECK(transmitted.session_id == 90 && transmitted.state == GAME_WAIT_ACTION);
    CHECK(transmitted.events == 0);

    printf("Wand app: %u checks passed.\n", checks);
    return 0;
}

