#include "axis.h"

#define TURN 4096

// Lift a circular reading to the revolution nearest the reference point.
static int32_t nearest(int32_t raw, int32_t reference)
{
    int32_t delta = (raw - reference) % TURN;
    if (delta > TURN / 2) {
        delta -= TURN;
    } else if (delta < -TURN / 2) {
        delta += TURN;
    }
    return reference + delta;
}

bool axis_calibration_valid(const axis_calibration_t *cal)
{
    int32_t span = cal->maximum - cal->minimum;
    return cal->has_minimum && cal->has_maximum && span != 0 &&
           span > -TURN && span < TURN;
}

bool axis_set_endpoint(axis_calibration_t *cal, bool minimum, uint16_t raw)
{
    axis_calibration_t next = *cal;
    if (minimum) {
        next.minimum = cal->has_maximum ? nearest(raw, cal->maximum) : raw;
        next.has_minimum = true;
    } else {
        next.maximum = cal->has_minimum ? nearest(raw, cal->minimum) : raw;
        next.has_maximum = true;
    }
    if (next.has_minimum && next.has_maximum && !axis_calibration_valid(&next)) {
        return false;
    }
    if (next.has_minimum && next.has_maximum) {
        int32_t normalized = ((next.minimum % TURN) + TURN) % TURN;
        next.maximum += normalized - next.minimum;
        next.minimum = normalized;
    }
    *cal = next;
    return true;
}

uint16_t axis_map(const axis_calibration_t *cal, uint16_t raw)
{
    if (!axis_calibration_valid(cal)) {
        return 0;
    }
    int32_t span = cal->maximum - cal->minimum;
    int32_t position = nearest(raw, (cal->minimum + cal->maximum) / 2);
    int32_t offset = position - cal->minimum;
    if (span < 0) {
        span = -span;
        offset = -offset;
    }
    if (offset <= 0) {
        return 0;
    }
    if (offset >= span) {
        return UINT16_MAX;
    }
    return (uint16_t)(((int64_t)offset * UINT16_MAX + span / 2) / span);
}

void axis_auto_start(axis_auto_t *state, uint16_t raw)
{
    *state = (axis_auto_t) {
        .position = raw, .low = raw, .high = raw, .last_raw = raw,
    };
}

void axis_auto_update(axis_auto_t *state, uint16_t raw)
{
    state->position += nearest(raw, state->last_raw) - state->last_raw;
    state->last_raw = raw;
    if (state->position < state->low) {
        state->low = state->position;
    }
    if (state->position > state->high) {
        state->high = state->position;
    }
}

axis_calibration_t axis_auto_calibration(const axis_auto_t *state)
{
    // Normalize to keep persisted endpoints small, including across 0 degrees.
    int32_t low = ((state->low % TURN) + TURN) % TURN;
    return (axis_calibration_t) {
        .minimum = low, .maximum = low + (state->high - state->low),
        .has_minimum = true, .has_maximum = true,
    };
}
