#include <Adafruit_GFX.h>
/* Expose the matrix and pixel classes for lightboard control */
#include <Adafruit_NeoPixel.h>
#include <Adafruit_NeoMatrix.h>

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

#define PIN 16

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

static Keys key_arr[11] = { KEY_W, KEY_A, KEY_S, KEY_D, KEY_F, KEY_G, KEY_SP, KEY_AU, KEY_AD, KEY_AL, KEY_AR };
static Keys mb_arr[5] = { MB_LMB, MB_SCROLL_X_NEG, MB_SCROLL_X_POS, MB_SCROLL_Y_NEG, MB_SCROLL_Y_POS };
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

uint8_t n_keys = 8;

void press_key(enum Keys key) {
  if (!CHECK_BIT(pressed, key)) {
    SET_BIT(changed, key);
    SET_BIT(pressed, key);
  }

  if (last_btns[btn_ind] != key) {
    btn_ind = !btn_ind;
    last_btns[btn_ind] = key;
  }
}

void release_keys() {
  uint8_t len = sizeof(key_arr) / sizeof(key_arr[0]);
  for (uint8_t ind = 0; ind < len; ++ind) {
    /* check each bit */
    if (!CHECK_BIT(changed, key_arr[ind])) {
      SET_BIT(changed, key_arr[ind]);
      UNSET_BIT(pressed, key_arr[ind]);
    }
  }
}

void release_mouse_buttons() {
  uint8_t len = sizeof(mb_arr) / sizeof(mb_arr[0]);
  for (uint8_t ind = 0; ind < len; ++ind) {
    if (!CHECK_BIT(changed, mb_arr[ind])) {
      SET_BIT(changed, mb_arr[ind]);
      UNSET_BIT(pressed, mb_arr[ind]);
    }
  }
}

Adafruit_USBH_Host USBHost;

/* Matrix Globals */

Adafruit_NeoMatrix matrix = Adafruit_NeoMatrix(20, 20, PIN,
  NEO_MATRIX_TOP + NEO_MATRIX_RIGHT + NEO_MATRIX_ROWS + NEO_MATRIX_ZIGZAG,
  NEO_RGB + NEO_KHZ800
);

uint8_t n_imgs = sizeof(images) / sizeof(images[0]);
uint8_t curr_image = UINT8_MAX;
uint8_t* last_img_drawn = NULL;

uint16_t colors[3] = {
  matrix.Color(255,0,0),
  matrix.Color(0,255,0),
  matrix.Color(0,0,255)
};
uint8_t n_colors = sizeof(colors) / sizeof(colors[0]);
uint8_t curr_color = 0;

/* Buttons */

enum Buttons {
  CHASSIS_BTN_SELECT,
  CHASSIS_BTN_SNAKE,
  CHASSIS_BTN_RESET
};

static bool button_lockout = false;

uint8_t get_buttons() {
  uint8_t vals = 0;
  for (uint8_t i = 15; i >= 13; --i) {
    if (!digitalRead(i)) {
      vals += 1;
    }
    vals <<= 1;
  }
  vals >>= 1;
  if (vals) {
    if (button_lockout) {
      vals = 0;
    }
    button_lockout = true;
  } else {
    button_lockout = false;
  }

  delay(4);
  return vals;
}

/* Modes */
enum Mode {
  MODE_INIT,
  MODE_SETTING_PAIRS,
  MODE_MATCHING_GAME,
  MODE_SNAKE
};
static uint8_t curr_mode = MODE_INIT;

/* Timing */
unsigned long tm0, tm1;

void matrix_show_target(uint16_t color) {
  matrix.fillScreen(matrix.Color(0,0,0));
  /* draws the Target logo in the middle of the matrix */
  matrix.fillCircle(matrix.width() / 2, matrix.height() / 2, 9, color);
  matrix.fillCircle(matrix.width() / 2, matrix.height() / 2, 6, matrix.Color(255, 255, 255));
  matrix.fillCircle(matrix.width() / 2, matrix.height() / 2, 3, color);
  matrix.show();
}

void matrix_show_image(uint8_t *ref) {
  /* takes as input a reference to a 1200 long int8_t array of r,g,b triplets */
  if (ref == last_img_drawn) {
    return;
  }

  uint16_t p = 0;
  uint16_t w = matrix.width();
  for (uint16_t i = 0; i < 1200; i+=3, p+=1) {
    matrix.drawPixel((p % w), (p / w), matrix.Color(ref[i], ref[i+1], ref[i+2]));
  }

  last_img_drawn = ref;
  matrix.show();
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

// void check_keypresses() {
//   /* checks for one pressed key, discards any following pressed keys*/
//   for (uint8_t i = 0; i < n_keys; ++i) {
//     if (CHECK_BIT(changed, i) && CHECK_BIT(pressed, i)) {
//       if (curr_image == i) {
//         /* don't draw the same image twice (just in case) */
//         break;
//       }
//       /* the button has been changed by being pressed, show image */
//       matrix_drawImage(images[i]);
//       curr_image = i;
//       matrix.show();
//       break;
//     }
//   }

//   /* unset all the changed flags since they've been processed */
//   for (uint8_t i = 0; i < n_keys; ++i) {
//     UNSET_BIT(changed, i);
//   }
// }

void handle_mode_setting_pairs() {
  /* Check the makey-makey keys that are pressed */
  // bool valid = true;
  // uint8_t btn1 = 0;
  // uint8_t btn2 = 0;
  // for (uint8_t i = 0; i < 16; ++i) {
  //   if (CHECK_BIT(pressed, i)) {
  //     if (!btn1) {
  //       btn1 = i;
  //     } else if (!btn2) {
  //       btn2 = i;
  //     } else {
  //       /* can't have pressed three buttons */
  //       valid = false;
  //     }
  //   }
  // }
  if (last_btns[0] == UINT8_MAX || last_btns[1] == UINT8_MAX) {
    /* both buttons need to be pressed */
    return;
  }

  keypairs_to_images[curr_image][0] = last_btns[0];
  keypairs_to_images[curr_image][1] = last_btns[1];
  curr_image += 1;
  if (curr_image >= n_imgs) {
    /* all images were set, go into guessing mode now */
    curr_image = UINT8_MAX;
    curr_mode = MODE_MATCHING_GAME;
    curr_color = 0;
    matrix_show_target(colors[curr_color]);
  } else {
    matrix_show_image(images[curr_image]);
  }

  last_btns[0] = UINT8_MAX;
  last_btns[1] = UINT8_MAX;
}

void handle_mode_matching_game() {
  /* if both buttons are pressed for an image, show that image */
  // bool valid = true;
  // uint8_t btn1 = 0;
  // uint8_t btn2 = 0;
  // for (uint8_t i = 0; i < 16; ++i) {
  //   if (CHECK_BIT(pressed, i)) {
  //     if (!btn1) {
  //       btn1 = i;
  //     } else if (!btn2) {
  //       btn2 = i;
  //     }
  //   }
  // }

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
    curr_color += 1;
    if (curr_color >= n_colors) {
      curr_color = 0;
    }
    matrix_show_target(colors[curr_color]);
  }
  last_btns[0] = UINT8_MAX;
  last_btns[1] = UINT8_MAX;
}

void handle_mode_snake() {

}

String vals = "";
void loop() {
  /* process pending USB task */
#ifdef USB_HOST_SUPPORT
  USBHost.task();
#endif

  tm1 = millis();
  if (curr_mode == MODE_INIT && (tm1 - tm0) > 5000) {
    /* After 5 seconds, just go into the normal matching mode */
    curr_mode = MODE_MATCHING_GAME;
    matrix_show_target(colors[curr_color]);
  }

  if (vals != "") {
    matrix.fillScreen(matrix.Color(0,0,0));
    matrix.setCursor(0, 0);
    matrix.println(vals);
    matrix.show();
    vals = "";
  }

  uint8_t btns = get_buttons();

  // check_keypresses();

  if (CHECK_BIT(btns, CHASSIS_BTN_SELECT)) {
    if (curr_mode != MODE_SETTING_PAIRS) {
      /* We are transitioning into setting pairs */
      curr_mode = MODE_SETTING_PAIRS;
      curr_image = 0;
      matrix_show_image(images[curr_image]);
      last_btns[0] = UINT8_MAX;
      last_btns[1] = UINT8_MAX;
    } else {
      handle_mode_setting_pairs();
    }
  } else if (CHECK_BIT(btns, CHASSIS_BTN_SNAKE)) {
    curr_mode = MODE_SNAKE;
  } else if (curr_mode != MODE_SETTING_PAIRS && CHECK_BIT(btns, CHASSIS_BTN_RESET)) {
    /* reset all values and put mode into matching game */
    curr_mode = MODE_MATCHING_GAME;
    last_btns[0] = UINT8_MAX;
    last_btns[1] = UINT8_MAX;
    curr_image = UINT8_MAX;
    curr_color = 0;
    matrix_show_target(colors[curr_color]);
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
void tuh_hid_umount_cb(uint8_t dev_addr, uint8_t instance) {
  
}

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
          // vals += "SP";
          break;
        }
        case HID_KEY_W: {
          press_key(KEY_W);
          // vals += "W";
          break;
        }
        case HID_KEY_A: {
          press_key(KEY_A);
          // vals += "A";
          break;
        }
        case HID_KEY_S: {
          press_key(KEY_S);
          // vals += "S";
          break;
        }
        case HID_KEY_D: {
          press_key(KEY_D);
          // vals += "D";
          break;
        }
        case HID_KEY_F: {
          press_key(KEY_F);
          // vals += "F";
          break;
        }
        case HID_KEY_G: {
          press_key(KEY_G);
          // vals += "G";
          break;
        }
        case HID_KEY_ARROW_LEFT: {
          press_key(KEY_AL);
          // vals += "AL";
          break;
        }
        case HID_KEY_ARROW_RIGHT: {
          press_key(KEY_AR);
          // vals += "AR";
          break;
        }
        case HID_KEY_ARROW_UP: {
          press_key(KEY_AU);
          // vals += "AU";
          break;
        }
        case HID_KEY_ARROW_DOWN: {
          press_key(KEY_AD);
          // vals += "AD";
          break;
        }
      }
    }

    /* need to unpress any keys that were pressed and not changed */
    release_keys();
  } else if (report[0] == report_ids[REPORT_MOUSE_IND]) {
    /* Makey-Makey front buttons are considered mouse buttons */
    hid_mouse_report_t ms_report;
    memcpy(&ms_report, report+1, sizeof(ms_report));

    if (ms_report.buttons & MOUSE_BUTTON_LEFT) {
      press_key(MB_LMB);
      // vals += "L";
    }
    if (ms_report.x > 0) {
      press_key(MB_SCROLL_X_POS);
      // vals += "SPX";
    }
    if (ms_report.y > 0) {
      press_key(MB_SCROLL_Y_POS);
      // vals += "SPY";
    }
    if (ms_report.x < 0) {
      press_key(MB_SCROLL_X_NEG);
      // vals += "SNX";
    }
    if (ms_report.y < 0) {
      press_key(MB_SCROLL_Y_NEG);
      // vals += "SNY";
    }
    // if (ms_report.buttons & MOUSE_BUTTON_RIGHT) {
    //   press_key(MB_RMB);
    //   // vals += "RMB";
    // }
    // if (ms_report.buttons & MOUSE_BUTTON_FORWARD) {
    //   vals += "F";
    // }
    // if (ms_report.buttons & MOUSE_BUTTON_BACKWARD) {
    //   vals += "B";
    // }
    /* up is -y, down is y, left is -x, right is x, counts up to abs(20), resets if let go */
    // vals += String(ms_report.x);
    // vals += String(ms_report.y);
    release_mouse_buttons();
  }

  // Crucial: Ask for the next report so the stream continues
  tuh_hid_receive_report(dev_addr, instance);
}
#endif
