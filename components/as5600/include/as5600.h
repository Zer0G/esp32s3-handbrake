#pragma once

#include <stdint.h>

#include "driver/i2c_master.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AS5600_I2C_ADDRESS           0x36
#define AS5600_COUNTS_PER_REVOLUTION 4096
#define AS5600_STATUS_MAGNET_DETECTED (1U << 5)
#define AS5600_STATUS_MAGNET_TOO_WEAK (1U << 4)
#define AS5600_STATUS_MAGNET_TOO_STRONG (1U << 3)

typedef struct {
    i2c_master_dev_handle_t i2c_dev;
} as5600_t;

typedef struct {
    uint16_t raw_angle;  /**< Unscaled 12-bit angle, 0..4095. */
    uint8_t status;      /**< STATUS register; check magnet flags before use. */
} as5600_sample_t;

/**
 * Attach the sensor at 0x36, using 100 kHz, to an existing synchronous I2C bus.
 * Pass a zero-initialized sensor. The caller retains ownership of the bus.
 * This registers the device; communication is checked by as5600_read().
 */
esp_err_t as5600_init(i2c_master_bus_handle_t bus, as5600_t *sensor);

/** Remove the sensor from its bus. Does not delete the caller's bus. */
esp_err_t as5600_deinit(as5600_t *sensor);

/**
 * Read STATUS and RAW ANGLE with a 100 ms timeout per transaction.
 * The sample is updated only if both transactions succeed. ESP_OK indicates
 * successful communication, not a valid magnetic field: inspect sample.status.
 * RAW ANGLE ignores programmed zero/range settings. No OTP registers are written.
 */
esp_err_t as5600_read(const as5600_t *sensor, as5600_sample_t *sample);

#ifdef __cplusplus
}
#endif
