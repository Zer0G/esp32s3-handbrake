#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void usb_device_start(bool hid_mode);
int usb_console_read(void);
bool usb_console_connected(void);
void usb_console_write(const char *text, size_t length);
void usb_device_send_axis(uint16_t position);
void usb_device_stop(void);
