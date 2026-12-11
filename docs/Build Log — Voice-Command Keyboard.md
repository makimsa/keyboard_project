## Oct 23 – Nov 2 — Setup & Parts Ordering
- **Oct 23:** Set up Git/`jj` and the repo folders. Read through the Instructables hand-wired keyboard guide to get a baseline parts list (MX switches, 24 AWG solid-core wire, 1N4148 diodes).
- **Oct 24:** Started the project proposal, researched parts, and sketched out the basic plan.
- **Nov 2:** Ordered switches, Keebio Amoeba single-switch PCBs (they already have diodes on them, so I didn't need separate 1N4148s), and Kailh hot-swap sockets. Decided to use a Freenove ESP32-S3-WROOM instead of an Arduino Pro Micro so it can run on-device speech recognition.

## Nov 9 — Soldering & ESP-IDF Setup
- **Hardware:** Soldered all ~48 Cherry MX2A Red switches directly to the Amoeba PCBs. Dropped the Kailh hot-swap sockets because Amoebas use a Mill-Max/solder footprint and the sockets don't fit. First 4 passed the multimeter beep test; waiting to wire the matrix until the plate is ready.
- **ESP-IDF v5.4:** Installed v5.4 instead of v6.0 to avoid breaking `esp-sr`.
  - *Gotcha:* My Mac's default `python3` is 3.15, which v5.4 doesn't support, and `install.sh` silently built a broken 3.15 venv. Fixed it by switching to Python 3.12 (`idf5.4_py3.12_env`), deleting the 3.15 env, and making `~/esp/activate-idf.sh` to load it cleanly.
- **Project Scaffold:** Installed IDF's `cmake` and `ninja`, created `firmware/voicekbd`, and added `espressif/esp-sr` (it pulled in `esp-dl`, `esp-dsp`, and `dl_fft` cleanly on v5.4).
  - *Gotcha:* An early run left the target set to `esp32`; forced `set-target esp32s3` so the right libraries link.

## Step 1 — Board & PSRAM Check
- Configured `menuconfig` for 8 MB flash, 8 MB **Octal** PSRAM at 80 MHz, a custom `partitions.csv`, `MULTINET7_QUANT`, and `WN10_HIESP`.
- Flashed over native USB (`/dev/cu.usbmodem5C372393681`). Boot logs confirmed 8 MB flash, model partition, and `Found 8MB PSRAM device @ 80MHz`.
- *Note:* Once native USB switches to TinyUSB HID, I'll lose USB-serial-JTAG logs and switch to monitoring over the Freenove's other USB port (UART0 / CP210x on GPIO 43/44).

## Step 2 & 3 — Mic Capture & Keyword Spotting (Crash Fixed)
- Wired up the SPH0645 I2S mic and checked raw audio levels before feeding it into ESP-SR.
- **Boot-loop bug:** First run crashed inside `esp-sr`'s WakeNet loader (`Set WakeNet Model: wn10_hiesp`) with a heap assert (`block_trim_free ... block_is_free`). Turned out to be upstream `esp-sr` issue #242, not my code.
- **Fix:** Turned off WakeNet (`afe_config->wakenet_init = false`) and ran MultiNet continuously. That dodged the crash and actually fits my push-to-talk design better anyway.
- Boots clean now with WebRTC VAD + `mn7_en` running.

## Expanding to 15 Commands
- Added all 15 macOS commands: `open browser`, `open terminal`, `voice to text`, `spotlight`, `new tab`, `close tab`, `copy`, `paste`, `cut`, `undo`, `redo`, `select all`, `save file`, `switch app`, `mission control`.
- Everything loads with no rejections.
- **Watch-list:** Short or similar-sounding pairs (`undo`/`redo`, `copy`/`cut`, `switch app`) have rough G2P phonemes (`copy=KnPm`, `undo=cNDo`). Plan to test them in quiet vs. noisy rooms, tweak mic gain (`>> 14`), and add custom phonemes or longer phrases if any miss. Next up: wiring command IDs into USB HID.