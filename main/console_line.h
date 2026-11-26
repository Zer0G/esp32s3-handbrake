#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    char text[96];
    size_t length;
    bool invalid;
    bool overflow;
    uint8_t escape;
    uint8_t escape_length;
} console_line_t;

typedef enum {
    CONSOLE_LINE_PENDING,
    CONSOLE_LINE_READY,
    CONSOLE_LINE_REJECTED,
} console_line_result_t;

void console_line_reset(console_line_t *line);
console_line_result_t console_line_feed(console_line_t *line, uint8_t ch);
