#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "as5600.h"
#include "axis.h"
#include "console_line.h"
#include "usb_device.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"

static nvs_handle_t s_nvs;
static axis_calibration_t s_cal;
static axis_auto_t s_auto;
static bool s_calibrating, s_monitor, s_hid_mode, s_sensor_valid;
static as5600_sample_t s_sample;
static esp_err_t s_sensor_error;

static void reply(const char *format, ...)
{
    char buffer[256];
    va_list args;
    va_start(args, format);
    int size = vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    if (size > 0) {
        usb_console_write(buffer, (size_t)size < sizeof(buffer) ? (size_t)size : sizeof(buffer) - 1);
    }
}

static double degrees(int32_t counts)
{
    return (((counts % 4096) + 4096) % 4096) * (360.0 / 4096);
}

typedef struct {
    uint32_t version;
    int32_t minimum, maximum;
    uint32_t flags;
} stored_calibration_t;

static esp_err_t save_calibration(const axis_calibration_t *cal)
{
    stored_calibration_t data = {
        .version = 1, .minimum = cal->minimum, .maximum = cal->maximum,
        .flags = (cal->has_minimum ? 1U : 0U) | (cal->has_maximum ? 2U : 0U),
    };
    esp_err_t err = nvs_set_blob(s_nvs, "calibration", &data, sizeof(data));
    return err == ESP_OK ? nvs_commit(s_nvs) : err;
}

static void load_calibration(void)
{
    stored_calibration_t data;
    size_t size = sizeof(data);
    esp_err_t err = nvs_get_blob(s_nvs, "calibration", &data, &size);
    if (err != ESP_OK || size != sizeof(data) || data.version != 1 || data.flags > 3 ||
        data.minimum < -8192 || data.minimum > 8192 ||
        data.maximum < -8192 || data.maximum > 8192) {
        return;
    }
    axis_calibration_t cal = {
        .minimum = data.minimum, .maximum = data.maximum,
        .has_minimum = (data.flags & 1) != 0, .has_maximum = (data.flags & 2) != 0,
    };
    if (!cal.has_minimum || !cal.has_maximum || axis_calibration_valid(&cal)) {
        s_cal = cal;
    }
}

static axis_calibration_t current_calibration(void)
{
    return s_calibrating ? axis_auto_calibration(&s_auto) : s_cal;
}

static void print_status(void)
{
    axis_calibration_t cal = current_calibration();
    reply("USB=%s; monitor=%s; autocal=%s; calibrazione=%s\r\n",
          s_hid_mode ? "HID+CDC" : "Serial/JTAG", s_monitor ? "on" : "off",
          s_calibrating ? "attiva" : "ferma", axis_calibration_valid(&cal) ? "valida" : "incompleta");
    if (cal.has_minimum) {
        reply("Min=%.3f deg\r\n", degrees(cal.minimum));
    }
    if (cal.has_maximum) {
        reply("Max=%.3f deg; corsa firmata=%.3f deg\r\n", degrees(cal.maximum),
              (cal.maximum - cal.minimum) * (360.0 / 4096));
    }
}

static void print_position(void)
{
    if (s_sensor_error != ESP_OK) {
        reply("ERRORE AS5600: %s; HID=0\r\n", esp_err_to_name(s_sensor_error));
    } else if (!s_sensor_valid) {
        reply("ERRORE magnete: STATUS=0x%02X (MD=%u ML=%u MH=%u); HID=0\r\n",
              s_sample.status, (unsigned)!!(s_sample.status & AS5600_STATUS_MAGNET_DETECTED),
              (unsigned)!!(s_sample.status & AS5600_STATUS_MAGNET_TOO_WEAK),
              (unsigned)!!(s_sample.status & AS5600_STATUS_MAGNET_TOO_STRONG));
    } else {
        axis_calibration_t cal = current_calibration();
        reply("raw=%u; angolo=%.3f deg; HID=%u; autocal=%s%s\r\n",
              (unsigned)s_sample.raw_angle, degrees(s_sample.raw_angle),
              (unsigned)axis_map(&cal, s_sample.raw_angle), s_calibrating ? "on" : "off",
              axis_calibration_valid(&cal) ? "" : "; calibrazione incompleta");
    }
}

static void help(void)
{
    const char *lines[] = {
        "help                    Elenco comandi\r\n",
        "status                  Stato USB, sensore e calibrazione\r\n",
        "monitor [on|off]        Coordinate ogni 100 ms (senza argomento: on)\r\n",
        "set min [gradi]         Angolo corrispondente a HID=0\r\n",
        "set max [gradi]         Angolo corrispondente a HID=65535\r\n",
        "                        Senza gradi: posizione attuale; gradi in [0,360)\r\n",
        "cal start               Avvia autocalibrazione con nuovi estremi temporanei\r\n",
        "cal stop                Ferma e salva estremi in NVS\r\n",
        "cal cancel              Annulla e ripristina calibrazione precedente\r\n",
        "cal reset               Cancella gli estremi salvati (HID torna a 0)\r\n",
        "reboot jtag             Serial/JTAG per una sessione, poi default HID\r\n",
        "reboot hid              Riavvia con HID+console (predefinita)\r\n",
        "Esempi: set min 170.5 | set max | cal start | cal stop\r\n",
        "Set manuale: arco piu breve, anche inverso e oltre 0 deg.\r\n",
        "Autocal: muovere tra estremi; corsa <360 deg; minimo angolare=HID 0.\r\n",
        "Calibrazione incompleta o sensore non valido: HID=0.\r\n",
    };
    for (size_t i = 0; i < sizeof(lines) / sizeof(lines[0]); ++i) {
        reply("%s", lines[i]);
    }
}

static void set_endpoint(bool minimum, const char *angle)
{
    if (s_calibrating) {
        reply("ERRORE: usare prima cal stop oppure cal cancel\r\n");
        return;
    }
    uint16_t raw;
    if (angle == NULL) {
        if (!s_sensor_valid) {
            reply("ERRORE: posizione attuale non valida; controllare sensore e magnete\r\n");
            return;
        }
        raw = s_sample.raw_angle;
    } else {
        errno = 0;
        char *end;
        float value = strtof(angle, &end);
        if (errno || end == angle || *end != '\0' || !isfinite(value) || value < 0 || value >= 360) {
            reply("ERRORE: specificare gradi con punto decimale in [0,360)\r\n");
            return;
        }
        raw = (uint16_t)lroundf(value * (4096.0f / 360.0f)) % 4096;
    }
    axis_calibration_t next = s_cal;
    if (!axis_set_endpoint(&next, minimum, raw)) {
        reply("ERRORE: minimo e massimo coincidono alla risoluzione del sensore\r\n");
        return;
    }
    esp_err_t err = save_calibration(&next);
    if (err != ESP_OK) {
        reply("ERRORE salvataggio: %s\r\n", esp_err_to_name(err));
        return;
    }
    s_cal = next;
    reply("OK %s=%.3f deg salvato\r\n", minimum ? "min" : "max", degrees(raw));
    print_status();
}

static void calibration_command(const char *action)
{
    if (!strcmp(action, "reset")) {
        if (s_calibrating) {
            reply("ERRORE: usare prima cal stop oppure cal cancel\r\n");
            return;
        }
        esp_err_t err = nvs_erase_key(s_nvs, "calibration");
        if (err == ESP_ERR_NVS_NOT_FOUND) {
            err = ESP_OK;
        }
        if (err == ESP_OK) {
            err = nvs_commit(s_nvs);
        }
        if (err != ESP_OK) {
            reply("ERRORE reset calibrazione: %s\r\n", esp_err_to_name(err));
            return;
        }
        s_cal = (axis_calibration_t) {0};
        reply("OK calibrazione cancellata; HID=0 fino a nuovi estremi\r\n");
    } else if (!strcmp(action, "start")) {
        if (s_calibrating || !s_sensor_valid) {
            reply("ERRORE: calibrazione gia attiva oppure sensore non valido\r\n");
            return;
        }
        axis_auto_start(&s_auto, s_sample.raw_angle);
        s_calibrating = true;
        reply("OK autocal attiva: muovere fino ai due estremi, poi cal stop\r\n");
    } else if (!strcmp(action, "stop")) {
        if (!s_calibrating) {
            reply("ERRORE: autocal non attiva\r\n");
            return;
        }
        axis_calibration_t next = axis_auto_calibration(&s_auto);
        if (!s_sensor_valid || !axis_calibration_valid(&next) || next.maximum - next.minimum < 8) {
            reply("ERRORE: sensore non valido o corsa insufficiente/eccessiva; continuare o cal cancel\r\n");
            return;
        }
        esp_err_t err = save_calibration(&next);
        if (err != ESP_OK) {
            reply("ERRORE salvataggio: %s; autocal ancora attiva\r\n", esp_err_to_name(err));
            return;
        }
        s_cal = next;
        s_calibrating = false;
        reply("OK autocal fermata e salvata\r\n");
        print_status();
    } else if (!strcmp(action, "cancel")) {
        s_calibrating = false;
        reply("OK autocal annullata; ripristinati gli estremi salvati\r\n");
    } else {
        reply("ERRORE sintassi: cal start|stop|cancel|reset\r\n");
    }
}

static void reboot_command(const char *mode)
{
    if (s_calibrating) {
        reply("ERRORE: terminare prima con cal stop oppure cal cancel\r\n");
        return;
    }
    if (strcmp(mode, "jtag") && strcmp(mode, "hid")) {
        reply("ERRORE sintassi: reboot jtag|hid\r\n");
        return;
    }
    esp_err_t err = nvs_set_u8(s_nvs, "next_jtag", !strcmp(mode, "jtag"));
    if (err == ESP_OK) {
        err = nvs_commit(s_nvs);
    }
    if (err != ESP_OK) {
        reply("ERRORE: riavvio annullato, %s\r\n", esp_err_to_name(err));
        return;
    }
    reply("OK riavvio in modalita %s; la porta COM puo cambiare\r\n", mode);
    vTaskDelay(pdMS_TO_TICKS(250));
    usb_device_stop();
    esp_restart();
}

static void command(char *line)
{
    char *argv[4];
    size_t argc = 0;
    char *save;
    for (char *token = strtok_r(line, " \t", &save); token; token = strtok_r(NULL, " \t", &save)) {
        if (argc == 4) {
            reply("ERRORE: troppi argomenti; digitare help\r\n");
            return;
        }
        argv[argc++] = token;
    }
    if (!argc) {
        return;
    }
    if (!strcmp(argv[0], "help") && argc == 1) {
        help();
    } else if (!strcmp(argv[0], "status") && argc == 1) {
        print_status();
        print_position();
    } else if (!strcmp(argv[0], "monitor") && (argc == 1 || (argc == 2 &&
               (!strcmp(argv[1], "on") || !strcmp(argv[1], "off"))))) {
        s_monitor = argc == 1 || !strcmp(argv[1], "on");
        reply("OK monitor %s\r\n", s_monitor ? "on" : "off");
    } else if (!strcmp(argv[0], "set") && (argc == 2 || argc == 3) &&
               (!strcmp(argv[1], "min") || !strcmp(argv[1], "max"))) {
        set_endpoint(!strcmp(argv[1], "min"), argc == 3 ? argv[2] : NULL);
    } else if (!strcmp(argv[0], "cal") && argc == 2) {
        calibration_command(argv[1]);
    } else if (!strcmp(argv[0], "reboot") && argc == 2) {
        reboot_command(argv[1]);
    } else {
        reply("ERRORE comando o sintassi; digitare help\r\n");
    }
}

static void console_poll(void)
{
    static console_line_t line;
    static bool was_connected;
    bool connected = usb_console_connected();
    if (connected != was_connected) {
        console_line_reset(&line);
        was_connected = connected;
    }
    for (unsigned i = 0; i < 128; ++i) {
        int ch = usb_console_read();
        if (ch < 0) {
            break;
        }
        console_line_result_t result = console_line_feed(&line, (uint8_t)ch);
        if (result == CONSOLE_LINE_READY) {
            command(line.text);
        } else if (result == CONSOLE_LINE_REJECTED) {
            reply("ERRORE: riga troppo lunga o carattere non ASCII; comando scartato\r\n");
        }
    }
}

void app_main(void)
{
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(nvs_open("handbrake", NVS_READWRITE, &s_nvs));
    load_calibration();
    // Consume the request once: every subsequent reset defaults to HID.
    uint8_t next_jtag = 0;
    esp_err_t err = nvs_get_u8(s_nvs, "next_jtag", &next_jtag);
    if (err != ESP_ERR_NVS_NOT_FOUND) {
        ESP_ERROR_CHECK(err);
        ESP_ERROR_CHECK(nvs_erase_key(s_nvs, "next_jtag"));
        ESP_ERROR_CHECK(nvs_commit(s_nvs));
    }
    s_hid_mode = next_jtag != 1;
    usb_device_start(s_hid_mode);

    const i2c_master_bus_config_t bus_config = {
        .i2c_port = I2C_NUM_0, .sda_io_num = GPIO_NUM_8, .scl_io_num = GPIO_NUM_9,
        .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus = NULL;
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_config, &bus));
    as5600_t sensor = {0};
    ESP_ERROR_CHECK(as5600_init(bus, &sensor));
    TickType_t last_monitor = xTaskGetTickCount();
    while (true) {
        s_sensor_error = as5600_read(&sensor, &s_sample);
        s_sensor_valid = s_sensor_error == ESP_OK &&
            (s_sample.status & AS5600_STATUS_MAGNET_DETECTED) &&
            !(s_sample.status & (AS5600_STATUS_MAGNET_TOO_WEAK | AS5600_STATUS_MAGNET_TOO_STRONG));
        if (s_sensor_valid && s_calibrating && s_auto.high - s_auto.low < 4096) {
            axis_auto_update(&s_auto, s_sample.raw_angle);
        }
        axis_calibration_t cal = current_calibration();
        usb_device_send_axis(s_sensor_valid ? axis_map(&cal, s_sample.raw_angle) : 0);
        console_poll();
        TickType_t now = xTaskGetTickCount();
        if (s_monitor && now - last_monitor >= pdMS_TO_TICKS(100)) {
            print_position();
            last_monitor = now;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
