
**Name:** Sahil Makim  
**Class:** CS 3651 (Prototyping Intelligent Devices)

## What I'm Building
I'm building a 40% ortholinear mechanical keyboard (12×4 matrix, ~47 keys) that works like a normal wired USB keyboard, plus a voice-command mode. When I press a button, it listens through an I2S mic and matches what I say against a fixed list of commands right on the microcontroller, then sends the matching macOS shortcut over USB:
- `"close tab"` -> `Cmd + W`
- `"open brave"` -> `Cmd + Space`, wait, `"brave"` + `Enter`
- `"school mode"` -> `Cmd + Space`, wait, open Brave new tab, wait, `gatech.instructure.com` + `Enter`

Everything runs on the ESP32-S3 itself—no helper app on my laptop. I'm sticking to keyword spotting instead of full dictation since an MCU can't handle open-ended speech-to-text.

## Core vs. Stretch Goals
- **Core:** Working 12×4 keyboard with debounce, function layers, and USB HID on macOS; 10–15 voice commands running on-device; 3D-printed plate and case.
- **Stretch:** More commands or a custom wake word; extra macro layers; custom PCB; plug-and-play on any OS without extra software.

## Parts List
| Part | What it's for | Qty | Notes |
| :--- | :--- | :--- | :--- |
| Freenove ESP32-S3-WROOM N8R8 | Main MCU (8 MB flash / 8 MB octal PSRAM) | 1 | Need PSRAM for ESP-SR |
| Adafruit SPH0645 I2S MEMS Mic | Voice input | 1–2 | Digital I2S mic |
| Cherry MX2A Red linear switches | Key switches | ~47 | Swapped from Alpaca V2s |
| Keebio Amoeba single-switch PCBs | Switch mounts (diodes pre-soldered) | ~47 | Soldered directly (Kailh sockets didn't fit) |
| Push button | Voice-mode trigger | 1 | — |
| 24 AWG solid-core wire | Hand-wiring the matrix | — | Holds its shape when stripped |
| Filament, keycaps, M2/M3 screws | 3D-printed plate, case, and caps | — | Test-printed for fit |

## Useful Links
- **Matrix & Wiring:** [Keyboard matrix circuit](https://en.wikipedia.org/wiki/Keyboard_matrix_circuit) · [Instructables hand-wired guide](https://www.instructables.com/Building-a-Handwired-Keyboard/) · [QMK Docs](https://qmk.fm/)
- **Firmware & USB:** [ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/latest/) · [TinyUSB](https://github.com/hathach/tinyusb) · References: `MK32`, `paul356/esp32_keyboard`
- **Speech:** [ESP-SR / MultiNet](https://github.com/espressif/esp-sr) · [Edge Impulse](https://docs.edgeimpulse.com/docs/)
- **Hardware & Layout:** [Adafruit SPH0645](https://www.adafruit.com/product/3421) · [KLE](http://www.keyboard-layout-editor.com/) · [VIA](https://www.usevia.app/)

## Build Plan
1. **Setup & Research:** Set up the Git repo, pick ESP-IDF + ESP-SR (with Edge Impulse as a backup), and map out ~21 safe GPIOs (avoiding USB `19/20`, octal PSRAM `26–37`, and boot strapping pins `0/3/45/46`).
2. **Order Parts & Proposal:** Order the MCU and spare mics first so shipping doesn't stall the project. Lock in the mid-project goal (5+ recognized voice commands + a working test matrix over USB).
3. **Breadboard First:** Test each piece alone—ESP-IDF blink, raw I2S mic levels, ESP-SR command recognition, TinyUSB HID output, and a 2×2 diode matrix. Then combine them in FreeRTOS (Core 0 for audio/ML, Core 1 for matrix/USB).
4. **CAD & Hand-Wiring:** Export the KLE layout, do small 3D test prints for switch/port tolerances before printing the full plate and case, solder switches to Amoebas, wire rows/columns, and continuity-test everything before plugging it in.
5. **Full Firmware & Testing:** Finish the 12×4 keymap with layers, hook voice commands into the same USB sender, test accuracy in quiet vs. noisy rooms, and put together the demo video, PDF write-up, and `.zip` files.

## Main Risks
- **Speech accuracy:** Test ESP-SR early on a breadboard; tweak mic gain or use longer, more distinct phrases if it misses.
- **Wrong pins:** Double-check the N8R8 pinout before soldering anything.
- **3D print fit:** Always run small test prints first so I don't waste filament on warped or tight parts.
- **Wiring shorts:** Beep-test every switch with a multimeter before powering the board.