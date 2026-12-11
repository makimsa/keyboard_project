## Why Custom ESP-IDF Firmware?
- **No QMK:** QMK doesn't support native USB on the ESP32-S3, so I can't just flash it. Writing my own matrix scanner, layers, and USB HID inside ESP-IDF keeps the keyboard and `esp-sr` voice pipeline in one C project sharing the same USB path.
- **No KMK (CircuitPython):** It runs on the S3, but switching to CircuitPython would mean ditching the C/ESP-IDF speech stack.

## What the Firmware Needs to Do
- Show up over native USB as a standard plug-and-play keyboard (no drivers).
- Act like a full 48-key Planck: modifiers (`Shift`, `Ctrl`, `Alt`, `Cmd`) plus `Lower`, `Raise`, and `Adjust` layers.
- Send voice-triggered macros through the same USB path without colliding with normal typing.
- Stay easy to flash and debug (using the secondary CP2102 UART port for logs once native USB switches to HID).

## Step-by-Step Build
1. **USB HID Setup:** Add `esp_tinyusb` and set up a standard 8-byte boot-keyboard report (1 modifier byte, 1 reserved, 6 keys / 6KRO). Verify it can type a single test character on boot.
2. **HID Keymap:** Swap out the debug string legends for real `uint8_t` HID keycodes (`KC_A = 0x04`, `KC_TAB = 0x2B`, etc.) while keeping the fixed column order.
3. **Layers:** Move to a 3D `keymap[LAYER][ROW][COL]` array. Holding `Lower` gives numbers/symbols, holding `Raise` gives shifted symbols/arrows, and holding both opens `Adjust` (media/reset).
4. **Rollover & Debounce:** Build the 6-key report + modifier bits on each scan, cleanly ignore extra keys past 6KRO, and tune debounce so fast typing and shortcuts (`Shift+A`, `Cmd+C`) don't drop or stick.
5. **Voice -> HID:** Put a FreeRTOS mutex/queue in front of the USB sender so matrix typing and voice macros never step on each other. Map each MultiNet command ID to its key sequence (e.g., `"spotlight"` -> `Cmd+Space`, `"open terminal"` -> `Cmd+Space`, type `"Terminal"`, `Enter`).
6. **Polish:** Add clean status logs, document the flash/monitor workflow, and optionally add NKRO or media keys later.