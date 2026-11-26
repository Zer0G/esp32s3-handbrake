#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int32_t minimum;
    int32_t maximum;
    bool has_minimum;
    bool has_maximum;
} axis_calibration_t;

typedef struct {
    int32_t position;
    int32_t low;
    int32_t high;
    uint16_t last_raw;
} axis_auto_t;

bool axis_calibration_valid(const axis_calibration_t *cal);
bool axis_set_endpoint(axis_calibration_t *cal, bool minimum, uint16_t raw);
uint16_t axis_map(const axis_calibration_t *cal, uint16_t raw);
void axis_auto_start(axis_auto_t *state, uint16_t raw);
void axis_auto_update(axis_auto_t *state, uint16_t raw);
axis_calibration_t axis_auto_calibration(const axis_auto_t *state);
