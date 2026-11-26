#include "as5600.h"

#define AS5600_REG_STATUS    0x0B
#define AS5600_REG_RAW_ANGLE 0x0C
#define AS5600_I2C_SPEED_HZ  100000
#define AS5600_TIMEOUT_MS    100

esp_err_t as5600_init(i2c_master_bus_handle_t bus, as5600_t *sensor)
{
    if (bus == NULL || sensor == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (sensor->i2c_dev != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    const i2c_device_config_t config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = AS5600_I2C_ADDRESS,
        .scl_speed_hz = AS5600_I2C_SPEED_HZ,
    };
    return i2c_master_bus_add_device(bus, &config, &sensor->i2c_dev);
}

esp_err_t as5600_deinit(as5600_t *sensor)
{
    if (sensor == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (sensor->i2c_dev == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = i2c_master_bus_rm_device(sensor->i2c_dev);
    if (err == ESP_OK) {
        sensor->i2c_dev = NULL;
    }
    return err;
}

esp_err_t as5600_read(const as5600_t *sensor, as5600_sample_t *sample)
{
    if (sensor == NULL || sample == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (sensor->i2c_dev == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    const uint8_t status_reg = AS5600_REG_STATUS;
    uint8_t status;
    esp_err_t err = i2c_master_transmit_receive(sensor->i2c_dev,
                                              &status_reg, sizeof(status_reg),
                                              &status, sizeof(status),
                                              AS5600_TIMEOUT_MS);
    if (err != ESP_OK) {
        return err;
    }

    // Read both angle bytes together, MSB first, with a repeated START.
    const uint8_t angle_reg = AS5600_REG_RAW_ANGLE;
    uint8_t angle[2];
    err = i2c_master_transmit_receive(sensor->i2c_dev,
                                    &angle_reg, sizeof(angle_reg),
                                    angle, sizeof(angle), AS5600_TIMEOUT_MS);
    if (err != ESP_OK) {
        return err;
    }

    *sample = (as5600_sample_t) {
        .raw_angle = ((uint16_t)(angle[0] & 0x0F) << 8) | angle[1],
        .status = status,
    };
    return ESP_OK;
}
