#pragma once
#include <stdbool.h>
#include <stdint.h>

// installs the tinyusb boot keyboard on the native usb port. call once, before any other usb_hid call.
void usb_hid_init(void);

// sends one report (modifier bits + up to 6 keys). returns false if the host didn't take it in time.
bool usb_hid_send(uint8_t modifier, const uint8_t keys[6]);

// goes up after every usb_hid_tap, so the matrix knows the host may be out of sync and resends its state.
uint32_t usb_hid_tap_count(void);

// press and release one key. holds the hid lock across both, so a matrix report can't land in between.
void usb_hid_tap(uint8_t modifier, uint8_t key);

// types ascii letters, digits, space, newline, tab and - . , / :. other characters are skipped.
void usb_hid_type_str(const char* s);
