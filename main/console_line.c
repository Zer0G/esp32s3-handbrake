#include "console_line.h"

void console_line_reset(console_line_t *line)
{
    line->text[0] = '\0';
    line->length = 0;
    line->invalid = false;
    line->overflow = false;
    line->escape = 0;
    line->escape_length = 0;
}

console_line_result_t console_line_feed(console_line_t *line, uint8_t ch)
{
    if (ch == '\r' || ch == '\n') {
        bool rejected = line->overflow || line->invalid;
        line->text[line->length] = '\0';
        bool ready = line->length != 0;
        line->length = 0;
        line->escape = 0;
        line->escape_length = 0;
        line->overflow = false;
        line->invalid = false;
        return rejected ? CONSOLE_LINE_REJECTED : ready ? CONSOLE_LINE_READY : CONSOLE_LINE_PENDING;
    }
    // Ctrl+C and Ctrl+U cancel the current command, including an overflow.
    if (ch == 3 || ch == 21) {
        console_line_reset(line);
        return CONSOLE_LINE_PENDING;
    }
    if (line->escape) {
        if (++line->escape_length > 64) {
            line->escape = 0;
            line->invalid = true;
        } else if (line->escape == 1) {
            line->escape = ch == '[' ? 2 : ch == 'O' ? 3 : ch == ']' ? 4 : 0;
        } else if (line->escape == 2) {
            // CSI, including cursor keys and bracketed-paste delimiters.
            if (ch >= 0x40 && ch <= 0x7E) {
                line->escape = 0;
            }
        } else if (line->escape == 3) {
            line->escape = 0; // SS3 function/cursor key: consume the final byte.
        } else if (line->escape == 4) {
            if (ch == 7) {
                line->escape = 0; // OSC ends with BEL or ESC + backslash.
            } else if (ch == 27) {
                line->escape = 5;
            }
        } else if (line->escape == 5) {
            line->escape = ch == '\\' ? 0 : 4;
        }
        return CONSOLE_LINE_PENDING;
    }
    if (ch == 27) {
        line->escape = 1;
        line->escape_length = 0;
    } else if (ch == 8 || ch == 127) {
        if (line->length && !line->overflow) {
            --line->length;
        }
    } else if ((ch >= 32 && ch < 127) || ch == '\t') {
        if (!line->overflow && line->length < sizeof(line->text) - 1) {
            line->text[line->length++] = ch == '\t' ? ' ' : (char)ch;
        } else {
            line->overflow = true;
        }
    } else if (ch >= 128) {
        // Do not turn malformed/non-ASCII command arguments into valid commands.
        line->invalid = true;
    }
    // Other C0 control bytes (NUL, XON/XOFF, etc.) are terminal traffic.
    return CONSOLE_LINE_PENDING;
}
