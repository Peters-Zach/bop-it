#include "config.h"
#if BOPIT_ROLE_WAND

#include <Arduino.h>
#include <Wire.h>
#include "app.h"
#include "force.h"
#include "game.h"
#include "haptic.h"
#include "imu.h"
#include "led.h"
#include "radio.h"

#if !defined(ARDUINO_USB_CDC_ON_BOOT) || !ARDUINO_USB_CDC_ON_BOOT
#error "Enable USB CDC On Boot for the XIAO wand"
#endif

// The wand reads its sensors and sends actions to the book.
static force_t force_sensor;
static imu_t gesture;
static radio_packet_t book;
static bool radio_ready;
static bool imu_ready;
static bool had_connection;
static uint8_t pending_events;
static uint32_t last_sample_ms;
static uint32_t last_send_ms;
static uint32_t last_imu_retry_ms;
static uint32_t feedback_started_ms;

void app_init() {
    Serial.begin(115200);
    // The IMU and vibration driver share the same I2C bus.
    Wire.begin(WAND_SDA_PIN, WAND_SCL_PIN, 100000);
    Wire.setTimeOut(20);
    force_begin();
    force_init(&force_sensor);
    imu_init(&gesture);
    led_init();
    imu_ready = imu_begin();
    if (!imu_ready) Serial.println("IMU unavailable; check wand wiring.");
    if (!haptic_init()) Serial.println("Haptic driver unavailable; vibration disabled.");
    radio_ready = radio_init();
    if (!radio_ready) Serial.println("Radio initialization failed; reset after checking setup.");
    last_sample_ms = millis();
    last_send_ms = last_sample_ms - RADIO_SEND_MS;
    last_imu_retry_ms = last_sample_ms;
    Serial.println("Wand ready. Release, then squeeze to start/restart. Hold still before each action.");
}

void app_update() {
    uint32_t now = millis();
    radio_packet_t incoming;
    uint32_t received_ms;
    while (radio_receive(&incoming, &received_ms)) {
        now = millis();
        if ((uint32_t)(now - received_ms) >= RADIO_TIMEOUT_MS) continue;
        const bool new_round = incoming.session_id != book.session_id ||
                               incoming.round_id != book.round_id;
        const bool state_changed = new_round || incoming.state != book.state;
        const bool entering_start = state_changed &&
            (incoming.state == GAME_IDLE || incoming.state == GAME_OVER);
        if (state_changed) pending_events = 0;
        if (state_changed || !had_connection) feedback_started_ms = now;
        if (new_round || entering_start) {
            force_init(&force_sensor);
            imu_init(&gesture);
        }
        if (state_changed && incoming.state == GAME_SUCCESS)
            haptic_play(now, HAPTIC_SUCCESS_MS);
        else if (state_changed && incoming.state == GAME_OVER)
            haptic_play(now, HAPTIC_FAILURE_MS);
        book = incoming;
    }

    const bool connected = radio_ready && radio_connected(now);
    if (!connected && had_connection) {
        pending_events = 0;
        force_init(&force_sensor);
        imu_init(&gesture);
        haptic_play(now, 0);
    }
    had_connection = connected;
    const bool accepting = connected && book.ready && book.state == GAME_WAIT_ACTION;
    const bool start_mode = book.state == GAME_IDLE || book.state == GAME_OVER;

    if (!imu_ready && (uint32_t)(now - last_imu_retry_ms) >= RADIO_TIMEOUT_MS) {
        last_imu_retry_ms = now;
        imu_ready = imu_begin();
        imu_init(&gesture);
        now = millis();
    }
    if ((uint32_t)(now - last_sample_ms) >= SENSOR_SAMPLE_MS) {
        last_sample_ms = now;
        uint8_t events = 0;
        if (force_update(&force_sensor, force_read(), now)) events |= ACTION_CHARGE;
        float gx = 0, gy = 0, gz = 0;
        if (imu_ready) {
            imu_ready = imu_read(&gx, &gy, &gz);
            if (!imu_ready) {
                imu_init(&gesture);
                Serial.println("Lost IMU connection.");
            } else if (imu_update(&gesture, gx, gy, gz, now)) {
                events |= ACTION_CAST;
            }
        }
        if (start_mode) {
            // A start request lasts only while this fresh squeeze is held.
            // Movement does not change a deliberate squeeze into a wrong action.
            if (!force_sensor.pressed) pending_events = 0;
            else if (connected && book.ready && imu_ready && pending_events == 0)
                pending_events = events & ACTION_CHARGE;
        } else if (accepting && pending_events == 0) {
            // Resend the first game action until the book acknowledges it.
            pending_events = events;
        }
    }
    if (start_mode) {
        if (!connected || !book.ready || !imu_ready) {
            pending_events = 0;
            // Restoring hardware readiness while held must not start a game.
            force_init(&force_sensor);
        }
    } else if (!accepting) pending_events = 0;

    if (radio_ready && (uint32_t)(now - last_send_ms) >= RADIO_SEND_MS) {
        radio_packet_t reply = book;
        reply.events = pending_events;
        reply.ready = imu_ready;
        if (radio_send(&reply)) last_send_ms = now;
    }
    haptic_update(now);
    led_update(connected ? static_cast<game_state_t>(book.state) : GAME_IDLE,
               now - feedback_started_ms);

    for (unsigned i = 0; i < 8 && Serial.available(); ++i) {
        const int command = Serial.read();
        if (command == 'd' || command == 'D') {
            Serial.print("FSR ADC: ");
            Serial.println(force_read());
        }
    }
}
#endif
