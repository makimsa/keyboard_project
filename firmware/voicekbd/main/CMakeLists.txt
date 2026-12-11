idf_component_register(SRCS "voicekbd.c" "usb_hid.c"
                        INCLUDE_DIRS "."
                        REQUIRES driver esp_tinyusb)
