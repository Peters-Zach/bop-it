#include "haptic.h"
#include "config.h"

#if BOPIT_ROLE_WAND
#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_DRV2605.h>

namespace {
Adafruit_DRV2605 driver;
bool ready = false;
bool driver_ready = false;
bool vibrating = false;
bool stop_pending = false;
bool stop_attempted = false;
uint32_t started_ms = 0;
uint32_t pulse_ms = 0;
uint32_t last_stop_attempt_ms = 0;

bool read_register(uint8_t reg, uint8_t &value) {
    Wire.beginTransmission(DRV2605_ADDR);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom(DRV2605_ADDR, static_cast<uint8_t>(1)) != 1) return false;
    value = static_cast<uint8_t>(Wire.read());
    return true;
}

bool write_register(uint8_t reg, uint8_t value) {
    Wire.beginTransmission(DRV2605_ADDR);
    Wire.write(reg);
    Wire.write(value);
    return Wire.endTransmission() == 0;
}

bool verify_register(uint8_t reg, uint8_t expected) {
    uint8_t value = 0;
    return read_register(reg, value) && value == expected;
}

bool write_motor(uint8_t strength) {
    if (!driver_ready && strength != 0) return false;
    if (strength > 127) strength = 127;
    if (strength == 0) {
        // Try both stop writes, even if the first one fails.
        const bool zeroed = write_register(DRV2605_REG_RTPIN, 0);
        const bool idled = write_register(DRV2605_REG_MODE, DRV2605_MODE_INTTRIG);
        if (!zeroed || !idled) driver_ready = false;
        return zeroed && idled;
    }
    if (write_register(DRV2605_REG_RTPIN, 0) &&
        write_register(DRV2605_REG_MODE, DRV2605_MODE_REALTIME) &&
        write_register(DRV2605_REG_RTPIN, strength)) return true;

    driver_ready = false;
    (void)write_register(DRV2605_REG_RTPIN, 0);
    (void)write_register(DRV2605_REG_MODE, DRV2605_MODE_INTTRIG);
    return false;
}

void try_stop(uint32_t now) {
    last_stop_attempt_ms = now;
    stop_attempted = true;
    stop_pending = !write_motor(0);
    if (!stop_pending) vibrating = false;
}
}

bool haptic_init() {
    ready = false;
    driver_ready = false;
    vibrating = false;
    stop_pending = false;
    stop_attempted = false;
    started_ms = 0;
    pulse_ms = 0;
    last_stop_attempt_ms = 0;
    if (!driver.begin(&Wire)) return false;
    driver.setRealtimeValue(0);
    driver.setMode(DRV2605_MODE_INTTRIG);
    driver.stop();
    driver.useERM();

    uint8_t control3 = 0;
    if (!read_register(DRV2605_REG_CONTROL3, control3)) return false;
    control3 = (control3 | 0x20u) & ~0x18u; // ERM open-loop, signed strength.
    if (!write_register(DRV2605_REG_CONTROL3, control3) ||
        !write_register(DRV2605_REG_CLAMPV, HAPTIC_CLAMP_CODE) ||
        !verify_register(DRV2605_REG_CONTROL3, control3) ||
        !verify_register(DRV2605_REG_CLAMPV, HAPTIC_CLAMP_CODE)) return false;
    uint8_t feedback = 0;
    if (!read_register(DRV2605_REG_FEEDBACK, feedback) || (feedback & 0x80u) != 0)
        return false;

    // The configured clamp limits full-scale drive to about 3 V.
    driver_ready = true;
    ready = true;
    stop_pending = !write_motor(0);
    return true;
}

void haptic_play(uint32_t now, uint32_t duration_ms) {
    if (!ready) return;
    if (duration_ms == 0) {
        try_stop(now);
        return;
    }
    // Finish a failed stop before allowing another pulse.
    if (stop_pending) {
        try_stop(now);
        if (stop_pending) return;
    }
    started_ms = now;
    pulse_ms = duration_ms;
    if (write_motor(HAPTIC_STRENGTH)) {
        vibrating = true;
    } else {
        try_stop(now);
    }
}

void haptic_update(uint32_t now) {
    if (!ready) return;
    if (stop_pending) {
        if (!stop_attempted || now - last_stop_attempt_ms >= SENSOR_SAMPLE_MS)
            try_stop(now);
        return;
    }
    if (vibrating && now - started_ms >= pulse_ms) try_stop(now);
}
#endif
