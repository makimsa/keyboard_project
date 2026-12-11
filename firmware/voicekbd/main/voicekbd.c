// voice planck: 4x12 matrix keyboard over usb hid, plus push-to-talk voice commands (esp-sr multinet).
//
// pinout (freenove esp32-s3-wroom n8r8, 8 mb octal psram):
//   mic (sph0645): bclk 5, ws 4, dout 6, sel to gnd (left slot), vdd 3v3
//   rows: 39, 40, 41, 42
//   cols: 17, 14, 13, 12, 11, 10, 9, 8, 18, 7, 21, 47
//   don't use: 19/20 native usb, 43/44 uart0 console, 26-37 flash and psram, 0/3/45/46 strapping
#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "driver/gpio.h"
#include "driver/i2s_std.h"

#include "model_path.h"
#include "esp_afe_config.h"
#include "esp_afe_sr_models.h"
#include "esp_mn_models.h"
#include "esp_mn_iface.h"
#include "esp_mn_speech_commands.h"

#include "keymap.h"
#include "usb_hid.h"

static const char* TAG = "kws";

#define I2S_BCLK GPIO_NUM_5
#define I2S_WS GPIO_NUM_4
#define I2S_DIN GPIO_NUM_6
#define SAMPLE_RATE 16000

// 1 = col2row (diode stripe toward the row, confirmed on this build), 0 = row2col
#define MATRIX_DIODE_COL2ROW 1
#define DEBOUNCE_SAMPLES 3
// must be at least one freertos tick (10 ms at 100 hz) or the scan task never yields
#define SCAN_PERIOD_MS 10

// the blank key left of ctrl; voice commands only run while it's held
#define PTT_ROW 3
#define PTT_COL 11

// cmd is the gui key on macos
#define MOD_CMD KEYBOARD_MODIFIER_LEFTGUI
#define MOD_SHIFT KEYBOARD_MODIFIER_LEFTSHIFT
#define MOD_CTRL KEYBOARD_MODIFIER_LEFTCTRL

static const gpio_num_t ROW_PINS[] = {39, 40, 41, 42};
static const gpio_num_t COL_PINS[] = {17, 14, 13, 12, 11, 10, 9, 8, 18, 7, 21, 47};
#define NUM_ROWS (sizeof(ROW_PINS) / sizeof(ROW_PINS[0]))
#define NUM_COLS (sizeof(COL_PINS) / sizeof(COL_PINS[0]))

#if MATRIX_DIODE_COL2ROW
#define DRIVE_PINS ROW_PINS
#define SENSE_PINS COL_PINS
#define NUM_DRIVE NUM_ROWS
#define NUM_SENSE NUM_COLS
#else
#define DRIVE_PINS COL_PINS
#define SENSE_PINS ROW_PINS
#define NUM_DRIVE NUM_COLS
#define NUM_SENSE NUM_ROWS
#endif

// multinet command ids; phrases are registered in app_main
enum {
  CMD_OPEN_BROWSER = 1,
  CMD_OPEN_SHELL,
  CMD_VOICE_TO_TEXT,
  CMD_SPOTLIGHT,
  CMD_NEW_TAB,
  CMD_CLOSE_TAB,
  CMD_COPY,
  CMD_PASTE,
  CMD_CUT,
  CMD_UNDO,
  CMD_REDO,
  CMD_SELECT_ALL,
  CMD_SAVE_FILE,
  CMD_SWITCH_APP,
  CMD_MISSION_CONTROL,
};

static bool key_down[NUM_ROWS][NUM_COLS];
static uint8_t debounce_count[NUM_ROWS][NUM_COLS];
static volatile bool ptt_held = false;

// for the key log. the 2u space spans c5 and c6.
static const char* KEY_NAMES[NUM_ROWS][NUM_COLS] = {
    {"Back Space", "P", "O", "I", "U", "Y", "T", "R", "E", "W", "Q", "Tab"},
    {"'", ";", "L", "K", "J", "H", "G", "F", "D", "S", "A", "Esc"},
    {"Return", "/", ".", ",", "M", "N", "B", "V", "C", "X", "Z", "Shift"},
    {"Right", "Up", "Down", "Left", "Raise", "Space", "Space", "Lower", "Super", "Alt", "Ctrl", ""},
};

static i2s_chan_handle_t rx_handle = NULL;
static const esp_afe_sr_iface_t* afe_handle = NULL;
static esp_afe_sr_data_t* afe_data = NULL;
static esp_mn_iface_t* multinet = NULL;
static model_iface_data_t* mn_data = NULL;

static void i2s_mic_init(void) {
  i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  ESP_ERROR_CHECK(i2s_new_channel(&chan_cfg, NULL, &rx_handle));

  i2s_std_config_t std_cfg = {
      .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SAMPLE_RATE),
      .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO),
      .gpio_cfg =
          {
              .mclk = I2S_GPIO_UNUSED,
              .bclk = I2S_BCLK,
              .ws = I2S_WS,
              .dout = I2S_GPIO_UNUSED,
              .din = I2S_DIN,
              .invert_flags = {.mclk_inv = false, .bclk_inv = false, .ws_inv = false},
          },
  };
  // sel is tied to gnd
  std_cfg.slot_cfg.slot_mask = I2S_STD_SLOT_LEFT;
  ESP_ERROR_CHECK(i2s_channel_init_std_mode(rx_handle, &std_cfg));
  ESP_ERROR_CHECK(i2s_channel_enable(rx_handle));
}

static void feed_task(void* arg) {
  int chunk = afe_handle->get_feed_chunksize(afe_data);
  int channels = afe_handle->get_feed_channel_num(afe_data);
  int32_t* i2s_buf = malloc(chunk * sizeof(int32_t));
  int16_t* feed_buf = malloc(chunk * channels * sizeof(int16_t));
  assert(i2s_buf && feed_buf);

  while (1) {
    size_t bytes_read = 0;
    i2s_channel_read(rx_handle, i2s_buf, chunk * sizeof(int32_t), &bytes_read, portMAX_DELAY);
    int count = bytes_read / sizeof(int32_t);
    for (int i = 0; i < count; i++) {
      // sph0645 samples are left-justified in 32 bits. >> 14 instead of >> 16 adds 4x gain, so clamp.
      int32_t sample = i2s_buf[i] >> 14;
      if (sample > 32767) {
        sample = 32767;
      } else if (sample < -32768) {
        sample = -32768;
      }
      feed_buf[i] = (int16_t)sample;
    }
    afe_handle->feed(afe_data, feed_buf);
  }
}

// spotlight, type the app name, enter. the delays give spotlight time to open and search.
static void open_app(const char* name) {
  usb_hid_tap(MOD_CMD, HID_KEY_SPACE);
  vTaskDelay(pdMS_TO_TICKS(250));
  usb_hid_type_str(name);
  vTaskDelay(pdMS_TO_TICKS(150));
  usb_hid_tap(0, HID_KEY_ENTER);
}

static void run_voice_command(int id) {
  switch (id) {
    case CMD_OPEN_BROWSER:
      open_app("Chrome");
      break;
    case CMD_OPEN_SHELL:
      open_app("Terminal");
      break;
    case CMD_VOICE_TO_TEXT:
      // f5 is a guess at macos dictation; may need changing to the mac's dictation shortcut
      usb_hid_tap(0, HID_KEY_F5);
      break;
    case CMD_SPOTLIGHT:
      usb_hid_tap(MOD_CMD, HID_KEY_SPACE);
      break;
    case CMD_NEW_TAB:
      usb_hid_tap(MOD_CMD, HID_KEY_T);
      break;
    case CMD_CLOSE_TAB:
      usb_hid_tap(MOD_CMD, HID_KEY_W);
      break;
    case CMD_COPY:
      usb_hid_tap(MOD_CMD, HID_KEY_C);
      break;
    case CMD_PASTE:
      usb_hid_tap(MOD_CMD, HID_KEY_V);
      break;
    case CMD_CUT:
      usb_hid_tap(MOD_CMD, HID_KEY_X);
      break;
    case CMD_UNDO:
      usb_hid_tap(MOD_CMD, HID_KEY_Z);
      break;
    case CMD_REDO:
      usb_hid_tap(MOD_CMD | MOD_SHIFT, HID_KEY_Z);
      break;
    case CMD_SELECT_ALL:
      usb_hid_tap(MOD_CMD, HID_KEY_A);
      break;
    case CMD_SAVE_FILE:
      usb_hid_tap(MOD_CMD, HID_KEY_S);
      break;
    case CMD_SWITCH_APP:
      usb_hid_tap(MOD_CMD, HID_KEY_TAB);
      break;
    case CMD_MISSION_CONTROL:
      usb_hid_tap(MOD_CTRL, HID_KEY_ARROW_UP);
      break;
    default:
      ESP_LOGW(TAG, "no macro for cmd %d", id);
      break;
  }
}

static void detect_task(void* arg) {
  ESP_LOGI(TAG, "listening, hold the ptt key (r%dc%d) to give a command", PTT_ROW, PTT_COL);
  // multinet keeps re-detecting the phrase while the key is held, so allow one command per hold
  bool fired = false;
  while (1) {
    afe_fetch_result_t* fetched = afe_handle->fetch(afe_data);
    if (!fetched || fetched->ret_value == ESP_FAIL) {
      continue;
    }

    esp_mn_state_t state = multinet->detect(mn_data, fetched->data);

    if (!ptt_held) {
      multinet->clean(mn_data);
      fired = false;
      continue;
    }
    if (state == ESP_MN_STATE_TIMEOUT) {
      multinet->clean(mn_data);
      continue;
    }
    if (state != ESP_MN_STATE_DETECTED) {
      continue;
    }

    esp_mn_results_t* results = multinet->get_results(mn_data);
    for (int i = 0; i < results->num; i++) {
      ESP_LOGI(TAG, "cmd id=%d prob=%.3f \"%s\"", results->command_id[i], results->prob[i],
               esp_mn_commands_get_string(results->command_id[i]));
    }
    if (!fired && results->num > 0) {
      run_voice_command(results->command_id[0]);
      fired = true;
    }
    multinet->clean(mn_data);
  }
}

// drive pins are outputs idling high; sense pins are pulled-up inputs, so a pressed key reads low
static void matrix_init(void) {
  uint64_t drive_mask = 0;
  uint64_t sense_mask = 0;
  for (int i = 0; i < NUM_DRIVE; i++) {
    drive_mask |= (1ULL << DRIVE_PINS[i]);
  }
  for (int i = 0; i < NUM_SENSE; i++) {
    sense_mask |= (1ULL << SENSE_PINS[i]);
  }

  gpio_config_t out_cfg = {
      .pin_bit_mask = drive_mask,
      .mode = GPIO_MODE_OUTPUT,
      .pull_up_en = GPIO_PULLUP_DISABLE,
      .pull_down_en = GPIO_PULLDOWN_DISABLE,
      .intr_type = GPIO_INTR_DISABLE,
  };
  ESP_ERROR_CHECK(gpio_config(&out_cfg));
  for (int i = 0; i < NUM_DRIVE; i++) {
    gpio_set_level(DRIVE_PINS[i], 1);
  }

  gpio_config_t in_cfg = {
      .pin_bit_mask = sense_mask,
      .mode = GPIO_MODE_INPUT,
      .pull_up_en = GPIO_PULLUP_ENABLE,
      .pull_down_en = GPIO_PULLDOWN_DISABLE,
      .intr_type = GPIO_INTR_DISABLE,
  };
  ESP_ERROR_CHECK(gpio_config(&in_cfg));
}

static void log_key(int row, int col, bool pressed) {
  const char* name = KEY_NAMES[row][col];
  if (name[0] == '\0') {
    name = "(none)";
  }
  ESP_LOGI(TAG, "KEY (r%d,c%d) %-10s %s", row, col, name, pressed ? "DOWN" : "UP");
}

// builds the 6-key report from the debounced matrix and sends it when it changes.
// holding lower or raise switches layers, both together gives adjust. KC_TRNS keys use the base layer.
static void send_key_report(void) {
  bool lower = false;
  bool raise = false;
  for (int r = 0; r < NUM_ROWS; r++) {
    for (int c = 0; c < NUM_COLS; c++) {
      if (!key_down[r][c]) {
        continue;
      }
      uint16_t base = KEYCODES[L_BASE][r][c];
      if (!IS_MO(base)) {
        continue;
      }
      if (MO_LAYER(base) == L_LOWER) {
        lower = true;
      } else if (MO_LAYER(base) == L_RAISE) {
        raise = true;
      }
    }
  }
  int layer = L_BASE;
  if (lower && raise) {
    layer = L_ADJUST;
  } else if (lower) {
    layer = L_LOWER;
  } else if (raise) {
    layer = L_RAISE;
  }

  ptt_held = key_down[PTT_ROW][PTT_COL];

  uint8_t modifier = 0;
  uint8_t keys[6] = {0};
  int num_keys = 0;
  for (int r = 0; r < NUM_ROWS; r++) {
    for (int c = 0; c < NUM_COLS; c++) {
      if (!key_down[r][c]) {
        continue;
      }
      uint16_t code = KEYCODES[layer][r][c];
      if (IS_TRNS(code)) {
        code = KEYCODES[L_BASE][r][c];
      }
      if (code == KC_NO || IS_MO(code)) {
        continue;
      }
      if (IS_SFT(code)) {
        modifier |= KEYBOARD_MODIFIER_LEFTSHIFT;
      }
      uint8_t usage = USAGE(code);
      if (usage >= HID_KEY_CONTROL_LEFT && usage <= HID_KEY_GUI_RIGHT) {
        // usages 0xe0-0xe7 map to modifier bits 0-7
        modifier |= (1u << (usage - HID_KEY_CONTROL_LEFT));
      } else if (num_keys < 6) {
        keys[num_keys++] = usage;
      }
    }
  }

  // also resend after a voice macro, since its taps left the host with a different state.
  // only remember what was sent on success, so a dropped report is retried next scan.
  static uint8_t last_modifier = 0;
  static uint8_t last_keys[6] = {0};
  static uint32_t last_tap_count = 0;
  uint32_t tap_count = usb_hid_tap_count();
  if (tap_count == last_tap_count && modifier == last_modifier &&
      memcmp(keys, last_keys, sizeof(keys)) == 0) {
    return;
  }
  if (usb_hid_send(modifier, keys)) {
    last_modifier = modifier;
    memcpy(last_keys, keys, sizeof(keys));
    last_tap_count = tap_count;
  }
}

static void matrix_scan_task(void* arg) {
  ESP_LOGI(TAG, "matrix: %ux%u, %s", (unsigned)NUM_ROWS, (unsigned)NUM_COLS,
           MATRIX_DIODE_COL2ROW ? "col2row" : "row2col");

  while (1) {
    for (int d = 0; d < NUM_DRIVE; d++) {
      gpio_set_level(DRIVE_PINS[d], 0);
      // give the line time to settle through the diodes
      esp_rom_delay_us(5);

      for (int s = 0; s < NUM_SENSE; s++) {
        bool pressed = (gpio_get_level(SENSE_PINS[s]) == 0);
#if MATRIX_DIODE_COL2ROW
        int row = d;
        int col = s;
#else
        int row = s;
        int col = d;
#endif
        if (pressed == key_down[row][col]) {
          debounce_count[row][col] = 0;
          continue;
        }
        if (++debounce_count[row][col] >= DEBOUNCE_SAMPLES) {
          key_down[row][col] = pressed;
          debounce_count[row][col] = 0;
          log_key(row, col, pressed);
        }
      }

      gpio_set_level(DRIVE_PINS[d], 1);
    }
    send_key_report();
    TickType_t delay = pdMS_TO_TICKS(SCAN_PERIOD_MS);
    // a 0-tick delay starves the idle task and trips the watchdog
    vTaskDelay(delay ? delay : 1);
  }
}

void app_main(void) {
  // usb and matrix first, so typing works even if voice setup fails
  usb_hid_init();
  matrix_init();
  xTaskCreatePinnedToCore(matrix_scan_task, "matrix", 3 * 1024, NULL, 6, NULL, 0);

  i2s_mic_init();
  srmodel_list_t* models = esp_srmodel_init("model");

  // wakenet off: loading wn10 corrupts the heap (esp-sr #242), and push-to-talk replaces the wake word
  afe_config_t* afe_config = afe_config_init("M", models, AFE_TYPE_SR, AFE_MODE_LOW_COST);
  afe_config->wakenet_init = false;
  afe_handle = esp_afe_handle_from_config(afe_config);
  afe_data = afe_handle->create_from_config(afe_config);

  char* model_name = esp_srmodel_filter(models, ESP_MN_PREFIX, ESP_MN_ENGLISH);
  if (!model_name) {
    ESP_LOGE(TAG, "no english multinet model in partition");
    return;
  }
  ESP_LOGI(TAG, "multinet model: %s", model_name);
  multinet = esp_mn_handle_from_name(model_name);
  // 6 s command timeout
  mn_data = multinet->create(model_name, 6000);

  // multinet7 converts the plain english phrases to phonemes itself
  esp_mn_commands_alloc(multinet, mn_data);
  esp_mn_commands_clear();
  esp_mn_commands_add(CMD_OPEN_BROWSER, "open browser");
  esp_mn_commands_add(CMD_OPEN_SHELL, "open shell");
  esp_mn_commands_add(CMD_VOICE_TO_TEXT, "voice to text");
  esp_mn_commands_add(CMD_SPOTLIGHT, "spotlight");
  esp_mn_commands_add(CMD_NEW_TAB, "new tab");
  esp_mn_commands_add(CMD_CLOSE_TAB, "close tab");
  esp_mn_commands_add(CMD_COPY, "copy");
  esp_mn_commands_add(CMD_PASTE, "paste");
  esp_mn_commands_add(CMD_CUT, "cut");
  esp_mn_commands_add(CMD_UNDO, "undo");
  esp_mn_commands_add(CMD_REDO, "redo");
  esp_mn_commands_add(CMD_SELECT_ALL, "select all");
  esp_mn_commands_add(CMD_SAVE_FILE, "save file");
  esp_mn_commands_add(CMD_SWITCH_APP, "switch app");
  esp_mn_commands_add(CMD_MISSION_CONTROL, "mission control");
  esp_mn_error_t* rejected = esp_mn_commands_update();
  if (rejected) {
    for (int i = 0; i < rejected->num; i++) {
      ESP_LOGW(TAG, "phrase rejected: \"%s\"", rejected->phrases[i]->string);
    }
  }
  multinet->print_active_speech_commands(mn_data);

  xTaskCreatePinnedToCore(feed_task, "feed", 4 * 1024, NULL, 5, NULL, 0);
  xTaskCreatePinnedToCore(detect_task, "detect", 8 * 1024, NULL, 5, NULL, 1);
  ESP_LOGI(TAG, "ready");
}
