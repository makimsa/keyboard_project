// usb boot keyboard over tinyusb, shared by the matrix scan and the voice macros.
#include "usb_hid.h"

#include "class/hid/hid_device.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "tinyusb.h"

static const char* TAG = "usbhid";

// the matrix task (core 0) and voice task (core 1) both send reports
static SemaphoreHandle_t hid_lock = NULL;
static volatile uint32_t tap_count = 0;

static const uint8_t hid_report_desc[] = {TUD_HID_REPORT_DESC_KEYBOARD()};

// 0x303a is espressif's vendor id; the product id is arbitrary
static const tusb_desc_device_t dev_desc = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = 0x00,
    .bDeviceSubClass = 0x00,
    .bDeviceProtocol = 0x00,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = 0x303A,
    .idProduct = 0x4010,
    .bcdDevice = 0x0100,
    .iManufacturer = 0x01,
    .iProduct = 0x02,
    .iSerialNumber = 0x03,
    .bNumConfigurations = 0x01,
};

static const char* hid_strings[] = {
    (char[]){0x09, 0x04}, // language: english (us)
    "CS3651",
    "Voice Planck",
    "000001",
    "Voice Planck Keyboard", // index 4, used by the hid interface below
};

static const uint8_t hid_config_desc[] = {
    TUD_CONFIG_DESCRIPTOR(1, 1, 0, (TUD_CONFIG_DESC_LEN + TUD_HID_DESC_LEN),
                          TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 100),
    TUD_HID_DESCRIPTOR(0, 4, HID_ITF_PROTOCOL_KEYBOARD, sizeof(hid_report_desc), 0x81, 16, 10),
};

// tinyusb requires these three callbacks
uint8_t const* tud_hid_descriptor_report_cb(uint8_t instance) {
  return hid_report_desc;
}

uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t type, uint8_t* buffer,
                               uint16_t reqlen) {
  return 0;
}

// host led state (caps lock etc.) arrives here; ignored
void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t type, uint8_t const* buffer,
                           uint16_t bufsize) {}

void usb_hid_init(void) {
  hid_lock = xSemaphoreCreateMutex();
  const tinyusb_config_t cfg = {
      .device_descriptor = &dev_desc,
      .string_descriptor = hid_strings,
      .string_descriptor_count = sizeof(hid_strings) / sizeof(hid_strings[0]),
      .external_phy = false,
      .configuration_descriptor = hid_config_desc,
  };
  ESP_ERROR_CHECK(tinyusb_driver_install(&cfg));
  ESP_LOGI(TAG, "keyboard installed");
}

// counts ticks, not ms: at 100 hz pdMS_TO_TICKS(1) is 0, which once made these waits return instantly
static bool wait_ready(int timeout_ms) {
  TickType_t start = xTaskGetTickCount();
  TickType_t limit = pdMS_TO_TICKS(timeout_ms) + 1;
  while (!tud_hid_ready()) {
    if (xTaskGetTickCount() - start >= limit) {
      return false;
    }
    vTaskDelay(1);
  }
  return true;
}

// caller holds hid_lock. retries until the report is queued or the timeout passes.
static bool send_locked(uint8_t modifier, const uint8_t* keys, int timeout_ms) {
  TickType_t start = xTaskGetTickCount();
  TickType_t limit = pdMS_TO_TICKS(timeout_ms) + 1;
  while (1) {
    if (tud_hid_ready() && tud_hid_keyboard_report(0, modifier, (uint8_t*)keys)) {
      return true;
    }
    if (!tud_mounted() || xTaskGetTickCount() - start >= limit) {
      return false;
    }
    vTaskDelay(1);
  }
}

static bool ascii_to_hid(char c, uint8_t* modifier, uint8_t* key) {
  *modifier = 0;
  if (c >= 'a' && c <= 'z') {
    *key = HID_KEY_A + (c - 'a');
    return true;
  }
  if (c >= 'A' && c <= 'Z') {
    *modifier = KEYBOARD_MODIFIER_LEFTSHIFT;
    *key = HID_KEY_A + (c - 'A');
    return true;
  }
  if (c >= '1' && c <= '9') {
    *key = HID_KEY_1 + (c - '1');
    return true;
  }
  switch (c) {
    case '0':
      *key = HID_KEY_0;
      return true;
    case ' ':
      *key = HID_KEY_SPACE;
      return true;
    case '\n':
    case '\r':
      *key = HID_KEY_ENTER;
      return true;
    case '\t':
      *key = HID_KEY_TAB;
      return true;
    case '-':
      *key = HID_KEY_MINUS;
      return true;
    case '.':
      *key = HID_KEY_PERIOD;
      return true;
    case ',':
      *key = HID_KEY_COMMA;
      return true;
    case '/':
      *key = HID_KEY_SLASH;
      return true;
    case ':':
      *modifier = KEYBOARD_MODIFIER_LEFTSHIFT;
      *key = HID_KEY_SEMICOLON;
      return true;
  }
  return false;
}

bool usb_hid_send(uint8_t modifier, const uint8_t keys[6]) {
  xSemaphoreTake(hid_lock, portMAX_DELAY);
  bool sent = send_locked(modifier, keys, 20);
  xSemaphoreGive(hid_lock);
  return sent;
}

uint32_t usb_hid_tap_count(void) {
  return tap_count;
}

void usb_hid_tap(uint8_t modifier, uint8_t key) {
  const uint8_t press[6] = {key, 0, 0, 0, 0, 0};
  const uint8_t release[6] = {0};
  xSemaphoreTake(hid_lock, portMAX_DELAY);
  if (send_locked(modifier, press, 100)) {
    wait_ready(50);
    // a lost key-up makes the host auto-repeat the key until unplugged
    if (!send_locked(0, release, 500)) {
      ESP_LOGE(TAG, "key-up not sent, matrix will resend");
    }
    wait_ready(50);
  }
  tap_count++;
  xSemaphoreGive(hid_lock);
}

void usb_hid_type_str(const char* s) {
  for (; *s != '\0'; s++) {
    uint8_t modifier;
    uint8_t key;
    if (ascii_to_hid(*s, &modifier, &key)) {
      usb_hid_tap(modifier, key);
    }
  }
}
