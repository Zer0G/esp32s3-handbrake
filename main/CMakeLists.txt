idf_component_register(SRCS "main.c" "axis.c" "usb_device.c" "console_line.c"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES as5600 esp_driver_i2c esp_driver_usb_serial_jtag nvs_flash esp_system esp_hw_support esp_tinyusb)
