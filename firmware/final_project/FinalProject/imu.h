#ifndef BOPIT_IMU_H
#define BOPIT_IMU_H

#include <stdint.h>

struct imu_t {
    bool armed;
    bool neutral_pending;
    uint32_t neutral_since_ms;
};

// Hardware setup/read functions are used only by the wand.
bool imu_begin();
bool imu_read(float *gx, float *gy, float *gz);
void imu_init(imu_t *imu);
/* Gyroscope inputs are radians/second. A neutral hold rearms each cast. */
bool imu_update(imu_t *imu, float gx, float gy, float gz, uint32_t now);

#endif
