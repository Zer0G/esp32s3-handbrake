#include "usb_device.h"

#include <stdatomic.h>
#include <stdio.h>
#include "driver/usb_serial_jtag.h"
#include "esp_mac.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tinyusb.h"
#include "tinyusb_default_config.h"

static bool s_hid_mode;
static atomic_uint_least16_t s_axis;

// Experimental joystick collection with Simulation Controls Brake, unsigned 16-bit absolute position.
// Same two-byte report as the joystick variant; no buttons or padding.
static const uint8_t s_report_descriptor[] = {
    0x05, 0x01,       // Usage Page (Generic Desktop)
    0x09, 0x04,       // Usage (Joystick)
    0xA1, 0x01,       // Collection (Application)
    0x05, 0x02,       // Usage Page (Simulation Controls)
    0x09, 0xC5,       // Usage (Brake)
    0x15, 0x00,       // Logical Minimum (0)
    0x27, 0xFF, 0xFF, 0x00, 0x00, // Logical Maximum (65535)
    0x75, 0x10,       // Report Size (16)
    0x95, 0x01,       // Report Count (1)
    0x81, 0x02,       // Input (Data, Variable, Absolute)
    0xC0,
};

static const tusb_desc_device_t s_device_descriptor = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = TUSB_CLASS_MISC,
    .bDeviceSubClass = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0 = 64,
    // Espressif development VID/PID; assign licensed IDs before distribution.
    .idVendor = 0x303A,
    .idProduct = 0x4002,
    .bcdDevice = 0x0103,
    .iManufacturer = 1,
    .iProduct = 2,
    .iSerialNumber = 3,
    .bNumConfigurations = 1,
};

#define CONFIG_LENGTH (TUD_CONFIG_DESC_LEN + TUD_CDC_DESC_LEN + TUD_HID_DESC_LEN)
static const uint8_t s_configuration[] = {
    TUD_CONFIG_DESCRIPTOR(1, 3, 0, CONFIG_LENGTH, 0, 100),
    TUD_CDC_DESCRIPTOR(0, 4, 0x81, 8, 0x02, 0x82, 64),
    TUD_HID_DESCRIPTOR(2, 5, HID_ITF_PROTOCOL_NONE, sizeof(s_report_descriptor), 0x83, 16, 10),
};
static char s_serial[13];
static const char *s_strings[] = {
    (const char[]) {0x09, 0x04}, "Handbrake", "Handbrake Brake HID + Console",
    s_serial, "Handbrake Console", "Handbrake Brake Axis",
};

const uint8_t *tud_hid_descriptor_report_cb(uint8_t instance)
{
    (void)instance;
    return s_report_descriptor;
}

uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id,
                             hid_report_type_t report_type, uint8_t *buffer, uint16_t length)
{
    (void)instance;
    if (report_id != 0 || report_type != HID_REPORT_TYPE_INPUT || length < 2) {
        return 0;
    }
    uint16_t axis = atomic_load(&s_axis);
    buffer[0] = axis & 0xFF;
    buffer[1] = axis >> 8;
    return 2;
}

void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id,
                         hid_report_type_t report_type, const uint8_t *buffer, uint16_t length)
{
    (void)instance; (void)report_id; (void)report_type; (void)buffer; (void)length;
}

void usb_device_start(bool hid_mode)
{
    s_hid_mode = hid_mode;
    if (!hid_mode) {
        usb_serial_jtag_driver_config_t config = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
        config.tx_buffer_size = 2048;
        config.rx_buffer_size = 512;
        ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&config));
        return;
    }
    uint8_t mac[6];
    ESP_ERROR_CHECK(esp_efuse_mac_get_default(mac));
    snprintf(s_serial, sizeof(s_serial), "%02X%02X%02X%02X%02X%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    tinyusb_config_t config = TINYUSB_DEFAULT_CONFIG();
    config.descriptor.device = &s_device_descriptor;
    config.descriptor.full_speed_config = s_configuration;
    config.descriptor.string = s_strings;
    config.descriptor.string_count = sizeof(s_strings) / sizeof(s_strings[0]);
    ESP_ERROR_CHECK(tinyusb_driver_install(&config));
}

int usb_console_read(void)
{
    if (s_hid_mode) {
        return tud_cdc_available() ? tud_cdc_read_char() : -1;
    }
    uint8_t byte;
    return usb_serial_jtag_read_bytes(&byte, 1, 0) == 1 ? byte : -1;
}

bool usb_console_connected(void)
{
    return s_hid_mode ? tud_cdc_connected() : usb_serial_jtag_is_connected();
}

void usb_console_write(const char *text, size_t length)
{
    if (!s_hid_mode) {
        usb_serial_jtag_write_bytes(text, length, pdMS_TO_TICKS(20));
    } else if (tud_cdc_connected()) {
        // Bounded writes: an unopened or stalled console must not stop HID.
        tud_cdc_write(text, length);
        tud_cdc_write_flush();
    }
}

void usb_device_send_axis(uint16_t position)
{
    atomic_store(&s_axis, position);
    if (s_hid_mode && tud_hid_ready()) {
        uint8_t report[] = {position & 0xFF, position >> 8};
        tud_hid_report(0, report, sizeof(report));
    }
}

void usb_device_stop(void)
{
    if (s_hid_mode) {
        tud_disconnect();
        vTaskDelay(pdMS_TO_TICKS(100));
        ESP_ERROR_CHECK(tinyusb_driver_uninstall());
    } else {
        usb_serial_jtag_wait_tx_done(pdMS_TO_TICKS(200));
        ESP_ERROR_CHECK(usb_serial_jtag_driver_uninstall());
    }
}
