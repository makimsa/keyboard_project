#pragma once
#include <stdint.h>

#include "class/hid/hid.h"

enum { L_BASE = 0, L_LOWER = 1, L_RAISE = 2, L_ADJUST = 3, NUM_LAYERS };

// keycode encoding (16 bits):
//   0x0000  no key
//   0x0001  transparent, use the base layer's key
//   0x02uu  usage uu sent with left shift
//   0x040L  hold for layer L, sends nothing
//   0x00uu  plain hid usage uu (0xe0-0xe7 are modifiers)
#define KC_NO 0x0000u
#define KC_TRNS 0x0001u
#define SFT(u) (0x0200u | (uint16_t)(u))
#define MO(l) (0x0400u | (uint16_t)(l))
#define IS_TRNS(c) ((c) == KC_TRNS)
#define IS_MO(c) (((c) & 0x0400u) != 0u)
#define MO_LAYER(c) ((c) & 0x000Fu)
#define IS_SFT(c) (((c) & 0x0200u) != 0u)
#define USAGE(c) ((uint8_t)((c) & 0x00FFu))

#define TRNS_ROW \
  {KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS}

// columns run right to left (index 0 is the rightmost key), matching COL_PINS.
static const uint16_t KEYCODES[NUM_LAYERS][4][12] = {
    [L_BASE] = {{HID_KEY_BACKSPACE, HID_KEY_P, HID_KEY_O, HID_KEY_I, HID_KEY_U, HID_KEY_Y, HID_KEY_T,
                 HID_KEY_R, HID_KEY_E, HID_KEY_W, HID_KEY_Q, HID_KEY_TAB},
                {HID_KEY_APOSTROPHE, HID_KEY_SEMICOLON, HID_KEY_L, HID_KEY_K, HID_KEY_J, HID_KEY_H, HID_KEY_G,
                 HID_KEY_F, HID_KEY_D, HID_KEY_S, HID_KEY_A, HID_KEY_ESCAPE},
                {HID_KEY_ENTER, HID_KEY_SLASH, HID_KEY_PERIOD, HID_KEY_COMMA, HID_KEY_M, HID_KEY_N, HID_KEY_B,
                 HID_KEY_V, HID_KEY_C, HID_KEY_X, HID_KEY_Z, HID_KEY_SHIFT_LEFT},
                {HID_KEY_ARROW_RIGHT, HID_KEY_ARROW_UP, HID_KEY_ARROW_DOWN, HID_KEY_ARROW_LEFT, MO(L_RAISE),
                 HID_KEY_SPACE, HID_KEY_SPACE, MO(L_LOWER), HID_KEY_GUI_LEFT, HID_KEY_ALT_LEFT,
                 HID_KEY_CONTROL_LEFT, KC_NO}},
    [L_LOWER] = {{HID_KEY_EQUAL, HID_KEY_MINUS, HID_KEY_0, HID_KEY_9, HID_KEY_8, HID_KEY_7, HID_KEY_6,
                  HID_KEY_5, HID_KEY_4, HID_KEY_3, HID_KEY_2, HID_KEY_1},
                 TRNS_ROW,
                 TRNS_ROW,
                 TRNS_ROW},
    [L_RAISE] = {{SFT(HID_KEY_EQUAL), SFT(HID_KEY_MINUS), SFT(HID_KEY_0), SFT(HID_KEY_9), SFT(HID_KEY_8),
                  SFT(HID_KEY_7), SFT(HID_KEY_6), SFT(HID_KEY_5), SFT(HID_KEY_4), SFT(HID_KEY_3),
                  SFT(HID_KEY_2), SFT(HID_KEY_1)},
                 TRNS_ROW,
                 TRNS_ROW,
                 TRNS_ROW},
    // reserved; reached by holding lower and raise together
    [L_ADJUST] = {TRNS_ROW, TRNS_ROW, TRNS_ROW, TRNS_ROW}};
