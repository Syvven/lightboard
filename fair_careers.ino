#include <Adafruit_GFX.h>
/* Expose the matrix and pixel classes for lightboard control */
#include <Adafruit_NeoPixel.h>
#include <Adafruit_NeoMatrix.h>

extern "C" {
#include "hardware/sync.h"
};

// #undef USB_HOST_SUPPORT
#define USB_HOST_SUPPORT
#ifdef USB_HOST_SUPPORT
/* For USB hosting */
#include "Adafruit_TinyUSB.h"

#ifndef USE_TINYUSB_HOST
  #error This example requires usb stack configured as host in "Tools -> USB Stack -> Adafruit TinyUSB Host"
#endif
#endif

#include "images.h"

// #define DO_DEBUG
#undef DO_DEBUG
#ifdef DO_DEBUG
String vals = "";
#endif

/* Matrix Globals */
#define PIN 16
Adafruit_NeoMatrix matrix = Adafruit_NeoMatrix(20, 20, PIN,
  NEO_MATRIX_TOP + NEO_MATRIX_RIGHT + NEO_MATRIX_ROWS + NEO_MATRIX_ZIGZAG,
  NEO_RGB + NEO_KHZ800
);

uint8_t n_imgs = sizeof(images) / sizeof(images[0]);
uint8_t curr_image = UINT8_MAX;
const uint8_t* last_img_drawn = nullptr;

#define KB_USAGE 6
#define KB_USAGE_PAGE 1
#define MOUSE_USAGE 2
#define MOUSE_USAGE_PAGE 1

#define REPORT_KB_IND 0
#define REPORT_MOUSE_IND 1
static uint8_t report_ids[2] = {
  0, /* Keyboard Report ID */
  0  /* Mouse Report ID    */
};

/* USB Globals */
#define SET_BIT(flag, bit) ((flag) |= (1U << bit))
#define UNSET_BIT(flag, bit) ((flag) &= ~(1U << bit))
#define CHECK_BIT(flag, bit) (!!((flag) & (1U << bit)))

uint16_t pressed = 0;
uint16_t changed = 0;

uint8_t last_btns[2] = {UINT8_MAX, UINT8_MAX};
uint8_t btn_ind = 0;

enum Keys {
  /* Main Keys (8) */
   KEY_W,
   KEY_A,
   KEY_S,
   KEY_D,
   KEY_F,
   KEY_G,
  KEY_SP, /* Space */
  MB_LMB,
  // MB_RMB,
  /* Extras? */
  KEY_AU, /* Arrow Keys */
  KEY_AD,
  KEY_AL,
  KEY_AR,
  MB_SCROLL_X_POS,
  MB_SCROLL_Y_POS,
  MB_SCROLL_X_NEG,
  MB_SCROLL_Y_NEG
};

static uint8_t key_arr[11] = { KEY_W, KEY_A, KEY_S, KEY_D, KEY_F, KEY_G, KEY_SP, KEY_AU, KEY_AD, KEY_AL, KEY_AR };
static uint8_t mb_arr[5] = { MB_LMB, MB_SCROLL_X_NEG, MB_SCROLL_X_POS, MB_SCROLL_Y_NEG, MB_SCROLL_Y_POS };
static uint8_t keypairs_to_images[8][2] = {
  {KEY_W, KEY_A},
  {KEY_S, KEY_D},
  {KEY_F, KEY_G},
  {KEY_SP, MB_LMB},
  {KEY_AU, KEY_AL},
  {KEY_AR, KEY_AD},
  {MB_SCROLL_X_POS, MB_SCROLL_Y_POS},
  {MB_SCROLL_X_NEG, MB_SCROLL_Y_NEG}
};

void press_key(uint8_t key) {
  SET_BIT(changed, key);
  SET_BIT(pressed, key);
}

void release_buttons(uint8_t* arr, uint8_t len) {
  for (uint8_t ind = 0; ind < len; ++ind) {
    /* check each bit */
    uint8_t key = arr[ind];

    if (CHECK_BIT(pressed, key) && !CHECK_BIT(changed, key)) {
      /* key had been pressed, but wasn't changed this time through */
      /* record the button press on release */
#ifdef DO_DEBUG
      matrix.setCursor(0, 0);
      /* setup finished */
      matrix.println("Init");
      matrix.show();
#endif
      if (last_btns[btn_ind] != key) {
        btn_ind = !btn_ind;
        last_btns[btn_ind] = key;
      }

      UNSET_BIT(pressed, key);
    }

    /* always unset the pressed and changed bits for every key for next time */
    UNSET_BIT(changed, key);
  }
}

void clear_last_btns() {
  last_btns[0] = UINT8_MAX;
  last_btns[1] = UINT8_MAX;
}

Adafruit_USBH_Host USBHost;

/* Buttons */

enum Buttons {
  CHASSIS_BTN_SELECT,
  CHASSIS_BTN_SNAKE,
  CHASSIS_BTN_RESET
};

static bool button_lockout = false;

uint8_t get_buttons() {
  uint8_t btn_vals = 0;
  for (uint8_t i = 15; i >= 13; --i) {
    if (!digitalRead(i)) {
      btn_vals += 1;
    }
    btn_vals <<= 1;
  }
  btn_vals >>= 1;
  if (btn_vals) {
    if (button_lockout) {
      btn_vals = 0;
    }
    button_lockout = true;
  } else {
    button_lockout = false;
  }

  delay(4);
  return btn_vals;
}

/* Modes */
enum Mode {
  MODE_INIT,
  MODE_SETTING_PAIRS,
  MODE_MATCHING_GAME,
  MODE_WRONG_MATCH,
  MODE_SNAKE
};
static uint8_t curr_mode = MODE_INIT;
static bool did_mode_change = false;

/* Timing */
unsigned long tm0, tm1;
bool is_timeout_done(long timeout) {
  return ((tm1 - tm0) > timeout);
}

#define INIT_MILLIS 3000
#define MODE_CHANGE_TIMEOUT 1500

void matrix_show_target() {
#ifdef DO_DEBUG
  return;
#endif

  matrix.fillScreen(matrix.Color(0,0,0));
  /* draws the Target logo in the middle of the matrix */
  matrix.fillCircle(matrix.width() / 2, matrix.height() / 2, 9, matrix.Color(255, 0, 0));
  matrix.fillCircle(matrix.width() / 2, matrix.height() / 2, 6, matrix.Color(255, 255, 255));
  matrix.fillCircle(matrix.width() / 2, matrix.height() / 2, 3, matrix.Color(255, 0, 0));
  matrix.show();
  last_img_drawn = nullptr;
}

void matrix_show_image(const uint8_t *ref) {
#ifdef DO_DEBUG
  return;
#endif

  /* takes as input a reference to a 1200 long int8_t array of r,g,b triplets */
  if (ref == last_img_drawn) {
    return;
  }

  uint16_t p = 0;
  uint16_t w = matrix.width();
  for (uint16_t i = 0; i < 1200; i+=3, p+=1) {
    matrix.drawPixel((p % w), (p / w), matrix.Color(ref[i], ref[i+1], ref[i+2]));
  }

  matrix.show();
  last_img_drawn = ref;
}

void setup_usb() {
  // Init USB Host on native controller roothub port0
#ifdef USB_HOST_SUPPORT
  USBHost.begin(0);
#endif
}

void setup_matrix() {
  matrix.begin();
  matrix.setTextWrap(true);
  matrix.setBrightness(40);
  /* red :) */
  matrix.setTextColor(matrix.Color(255,0,0));
  matrix.setCursor(0, 0);
  /* setup finished */
  matrix.println("Init");
  matrix.show();
}

void setup_buttons() {
  pinMode(13, INPUT_PULLUP);
  pinMode(14, INPUT_PULLUP);
  pinMode(15, INPUT_PULLUP);
}

void setup() {
  setup_matrix();
  setup_usb();
  setup_buttons();
  delay(2000);
  tm0 = millis();
}

void set_mode(uint8_t new_mode, bool ignore_timeout = false) {
  curr_mode = new_mode;

  /* any mode change should reset certain state state */
  tm0 = millis();
  curr_image = 0;
  clear_last_btns();

  /* mode based changes */
  if (curr_mode == MODE_MATCHING_GAME) {
    matrix_show_target();
  } else if (curr_mode == MODE_SETTING_PAIRS) {
    matrix_show_image(images[curr_image]);
  } else if (curr_mode == MODE_WRONG_MATCH) {
    matrix_show_image(nl_logo);
  }

  if (ignore_timeout) {
    return;
  }
  did_mode_change = true;
}

void handle_mode_setting_pairs() {
  /* Check the makey-makey keys that are pressed */
  if (last_btns[0] == UINT8_MAX || last_btns[1] == UINT8_MAX) {
    /* both buttons need to be pressed */
    return;
  }

  keypairs_to_images[curr_image][0] = last_btns[0];
  keypairs_to_images[curr_image][1] = last_btns[1];
  curr_image += 1;
  if (curr_image >= n_imgs) {
    /* all images were set, go into guessing mode now */
    curr_mode = MODE_MATCHING_GAME;
    matrix_show_target();
  } else {
    matrix_show_image(images[curr_image]);
  }

  clear_last_btns();
}

void handle_mode_matching_game() {
  if (last_btns[0] == UINT8_MAX || last_btns[1] == UINT8_MAX) {
    /* both buttons need to be pressed */
    return;
  }

  bool shown = false;
  /* check if there is a pair that matches this pair of buttons */
  for (uint8_t i = 0; i < 8; ++i) {
    if ((keypairs_to_images[i][0] == last_btns[0] || keypairs_to_images[i][1] == last_btns[0]) &&
        (keypairs_to_images[i][0] == last_btns[1] || keypairs_to_images[i][1] == last_btns[1])) {
      matrix_show_image(images[i]);
      shown = true;
      break;
    }
  }

  if (!shown) {
    set_mode(MODE_WRONG_MATCH);
  }
  clear_last_btns();
}

void handle_mode_snake() {
  /* unused at the moment */
}

void loop() {
  /* update time delta */
  tm1 = millis();

  /* process pending USB task */
#ifdef USB_HOST_SUPPORT
  USBHost.task();
#endif

  if (curr_mode == MODE_INIT && is_timeout_done(INIT_MILLIS)) {
    /* After X seconds, just go into the normal matching mode */
    set_mode(MODE_MATCHING_GAME);
  }

#ifdef DO_DEBUG
  if (vals != "") {
    matrix.fillScreen(matrix.Color(0,0,0));
    matrix.setCursor(0, 0);
    matrix.println(vals);
    matrix.show();
    vals = "";
  }
#endif

  if (did_mode_change) {
    if (!is_timeout_done(MODE_CHANGE_TIMEOUT)) {
      return;
    }
    /* we can continue now */
    did_mode_change = false;
  }

  uint8_t btns = get_buttons();

  if (CHECK_BIT(btns, CHASSIS_BTN_SELECT)) {
    if (curr_mode != MODE_SETTING_PAIRS) {
      /* We are transitioning into setting pairs */
      set_mode(MODE_SETTING_PAIRS);
    } else {
      handle_mode_setting_pairs();
    }
  } else if (CHECK_BIT(btns, CHASSIS_BTN_SNAKE)) {
    set_mode(MODE_SNAKE);
  } else if (curr_mode != MODE_SETTING_PAIRS && CHECK_BIT(btns, CHASSIS_BTN_RESET)) {
    /* reset all values and put mode into matching game */
    set_mode(MODE_MATCHING_GAME);
  }

  if (curr_mode == MODE_WRONG_MATCH) {
    set_mode(MODE_MATCHING_GAME, true);
  }

  if (curr_mode == MODE_MATCHING_GAME) {
    handle_mode_matching_game();
  } else if (curr_mode == MODE_SNAKE) {
    handle_mode_snake();
  }
}

#ifdef USB_HOST_SUPPORT
/* TINYUSB CALLBACKS */

/* is invoked on start of each key press, required to receive report */
void tuh_hid_mount_cb(uint8_t dev_addr, uint8_t instance, uint8_t const* desc_report, uint16_t desc_len) {
  tuh_hid_set_protocol(dev_addr, instance, HID_PROTOCOL_REPORT);

  uint8_t rpt_len = 0;
  tuh_hid_report_info_t rpt_info[8];
  if (desc_report && desc_len) {
    rpt_len = tuh_hid_parse_report_descriptor(rpt_info, TU_ARRAY_SIZE(rpt_info), desc_report, desc_len);
  }

  for (uint8_t i = 0; i < rpt_len; ++i) {
    /* assign report ids to the global structure */
    if (rpt_info[i].usage_page == KB_USAGE_PAGE && rpt_info[i].usage == KB_USAGE) {
      report_ids[REPORT_KB_IND] = rpt_info[i].report_id;
    } else if (rpt_info[i].usage_page == MOUSE_USAGE_PAGE && rpt_info[i].usage == MOUSE_USAGE) {
      report_ids[REPORT_MOUSE_IND] = rpt_info[i].report_id;
    }
  }

  tuh_hid_receive_report(dev_addr, instance);
}

/* is invoked after each key press is done */
void tuh_hid_umount_cb(uint8_t dev_addr, uint8_t instance) {}

/* Invoked when a new HID report packet is received from the device */
void tuh_hid_report_received_cb(uint8_t dev_addr, uint8_t instance, uint8_t const* report, uint16_t len) {
  if (report[0] == report_ids[REPORT_KB_IND]) {
    // Standard HID Keyboard report structure (usually 8 bytes long)
    hid_keyboard_report_t kbd_report;
    memcpy(&kbd_report, report+1, sizeof(kbd_report));

    /* Makey-Makey doesn't use keyboard modifiers */
    // uint8_t modifier = kbd_report.modifier;

    // Parse keycodes array (supports up to 6 simultaneous key presses)
    for (uint8_t i = 0; i < 6; i++) {
      switch (kbd_report.keycode[i]) {
        case HID_KEY_SPACE: {
          press_key(KEY_SP);
#ifdef DO_DEBUG
          vals += "SP";
#endif
          break;
        }
        case HID_KEY_W: {
          press_key(KEY_W);
#ifdef DO_DEBUG
          vals += "W";
          break;
#endif
        }
        case HID_KEY_A: {
          press_key(KEY_A);
#ifdef DO_DEBUG
          vals += "A";
#endif
          break;
        }
        case HID_KEY_S: {
          press_key(KEY_S);
#ifdef DO_DEBUG
          vals += "S";
#endif
          break;
        }
        case HID_KEY_D: {
          press_key(KEY_D);
#ifdef DO_DEBUG
          vals += "D";
#endif
          break;
        }
        case HID_KEY_F: {
          press_key(KEY_F);
#ifdef DO_DEBUG
          vals += "F";
#endif
          break;
        }
        case HID_KEY_G: {
          press_key(KEY_G);
#ifdef DO_DEBUG
          vals += "G";
#endif
          break;
        }
        case HID_KEY_ARROW_LEFT: {
          press_key(KEY_AL);
#ifdef DO_DEBUG
          vals += "AL";
#endif
          break;
        }
        case HID_KEY_ARROW_RIGHT: {
          press_key(KEY_AR);
#ifdef DO_DEBUG
          vals += "AR";
#endif
          break;
        }
        case HID_KEY_ARROW_UP: {
          press_key(KEY_AU);
#ifdef DO_DEBUG
          vals += "AU";
#endif
          break;
        }
        case HID_KEY_ARROW_DOWN: {
          press_key(KEY_AD);
#ifdef DO_DEBUG
          vals += "AD";
#endif
          break;
        }
      }
    }

    /* need to unpress any keys that were pressed and not changed */
    release_buttons(key_arr, sizeof(key_arr) / sizeof(key_arr[0]));
  } else if (report[0] == report_ids[REPORT_MOUSE_IND]) {
    /* Makey-Makey front buttons are considered mouse buttons */
    hid_mouse_report_t ms_report;
    memcpy(&ms_report, report+1, sizeof(ms_report));

    if (ms_report.buttons & MOUSE_BUTTON_LEFT) {
      press_key(MB_LMB);
#ifdef DO_DEBUG
      vals += "L";
#endif
    }
    if (ms_report.x > 0) {
      press_key(MB_SCROLL_X_POS);
#ifdef DO_DEBUG
      vals += "SPX";
#endif
    }
    if (ms_report.y > 0) {
      press_key(MB_SCROLL_Y_POS);
#ifdef DO_DEBUG
      vals += "SPY";
#endif
    }
    if (ms_report.x < 0) {
      press_key(MB_SCROLL_X_NEG);
#ifdef DO_DEBUG
      vals += "SNX";
#endif
    }
    if (ms_report.y < 0) {
      press_key(MB_SCROLL_Y_NEG);
#ifdef DO_DEBUG
      vals += "SNY";
#endif
    }
#ifdef DO_DEBUG
    if (ms_report.buttons & MOUSE_BUTTON_RIGHT) {
      vals += "RMB";
    }
    if (ms_report.buttons & MOUSE_BUTTON_FORWARD) {
      vals += "F";
    }
    if (ms_report.buttons & MOUSE_BUTTON_BACKWARD) {
      vals += "B";
    }
    /* up is -y, down is y, left is -x, right is x, counts up to abs(20), resets if let go */
    vals += String(ms_report.x);
    vals += String(ms_report.y);
#endif
    release_buttons(mb_arr, sizeof(mb_arr) / sizeof(mb_arr[0]));
  }

  // Crucial: Ask for the next report so the stream continues
  tuh_hid_receive_report(dev_addr, instance);
}
#endif
