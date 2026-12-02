#include "imu.h"
#include "config.h"
#include <cmath>

void imu_init(imu_t *imu) {
    *imu = {};
}

bool imu_update(imu_t *imu, float gx, float gy, float gz, uint32_t now) {
    const float speed_squared = gx * gx + gy * gy + gz * gz;
    if (!std::isfinite(gx) || !std::isfinite(gy) || !std::isfinite(gz) ||
        !std::isfinite(speed_squared)) {
        // Bad readings must not count as a cast or a quiet period.
        imu->armed = false;
        imu->neutral_pending = false;
        return false;
    }

    if (speed_squared < CAST_RELEASE_RAD_S * CAST_RELEASE_RAD_S) {
        if (!imu->neutral_pending) {
            imu->neutral_pending = true;
            imu->neutral_since_ms = now;
        }
        if (now - imu->neutral_since_ms >= CAST_NEUTRAL_MS) imu->armed = true;
    } else {
        imu->neutral_pending = false;
    }

    if (imu->armed && speed_squared > CAST_TRIGGER_RAD_S * CAST_TRIGGER_RAD_S) {
        imu->armed = false;
        return true;
    }
    return false;
}

#if BOPIT_ROLE_WAND
#include <Arduino.h>
#include <Wire.h>

namespace {
uint8_t imu_address = 0;

bool read_registers(uint8_t address, uint8_t reg, uint8_t *data, uint8_t count) {
    Wire.beginTransmission(address);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom(address, count) != count) return false;
    for (uint8_t i = 0; i < count; ++i) data[i] = static_cast<uint8_t>(Wire.read());
    return true;
}

bool write_register(uint8_t address, uint8_t reg, uint8_t value) {
    Wire.beginTransmission(address);
    Wire.write(reg);
    Wire.write(value);
    return Wire.endTransmission() == 0;
}

bool verify_register(uint8_t address, uint8_t reg, uint8_t expected) {
    uint8_t value = 0;
    return read_registers(address, reg, &value, 1) && value == expected;
}

bool imu_identity(uint8_t address) {
    return verify_register(address, 0x0F, 0x6C);
}

float gyro_radians(const uint8_t *bytes) {
    const int16_t raw = static_cast<int16_t>(
        static_cast<uint16_t>(bytes[0]) | (static_cast<uint16_t>(bytes[1]) << 8));
    // At +/-500 degrees/second, each count is 17.5 millidegrees/second.
    return static_cast<float>(raw) * 0.0175f * DEG_TO_RAD;
}
}

bool imu_begin() {
    imu_address = 0;
    const uint8_t addresses[] = {0x6A, 0x6B};
    for (uint8_t address : addresses) {
        if (!imu_identity(address)) continue;
        if (!write_register(address, 0x12, 0x01)) continue; // Reset the sensor.
        const uint32_t reset_started = millis();
        uint8_t control = 1;
        bool reset_ok = false;
        do {
            if (!read_registers(address, 0x12, &control, 1)) break;
            if ((control & 0x01u) == 0) { reset_ok = true; break; }
            delay(1);
        } while (millis() - reset_started < 100u);
        if (!reset_ok) continue;

        // Read complete samples, at 104 Hz, with a +/-500 dps gyro range.
        if (!write_register(address, 0x12, 0x44) ||
            !write_register(address, 0x10, 0x48) ||
            !write_register(address, 0x11, 0x44) ||
            !verify_register(address, 0x12, 0x44) ||
            !verify_register(address, 0x10, 0x48) ||
            !verify_register(address, 0x11, 0x44)) continue;
        delay(100); // Let the first sample settle during initialization.
        imu_address = address;
        return true;
    }
    Serial.println("LSM6DSOX initialization failed; check I2C wiring and power.");
    return false;
}

bool imu_read(float *gx, float *gy, float *gz) {
    if (!gx || !gy || !gz || !imu_address || !imu_identity(imu_address)) return false;
    uint8_t bytes[6];
    if (!read_registers(imu_address, 0x22, bytes, sizeof(bytes))) return false;
    *gx = gyro_radians(bytes);
    *gy = gyro_radians(bytes + 2);
    *gz = gyro_radians(bytes + 4);
    return true;
}
#endif
