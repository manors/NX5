#ifndef HW_IO_H
#define HW_IO_H

#include "lvgl.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int min_x, max_x;
    int min_y, max_y;
    int last_raw_x, last_raw_y;
    int last_x, last_y;
    bool pressed;
    uint32_t event_count;
} touch_info_t;

void hw_init(int brightness);
void hw_deinit(void);
void hw_set_brightness(int level);
void hw_set_rgb(int r, int g, int b);
void hw_set_key_led(int idx, bool on);
bool hw_poll_keys(uint8_t *key_mask_out);

void hw_touch_init(void);
void hw_touch_read_cb(lv_indev_t *indev, lv_indev_data_t *data);
void hw_touch_get_info(touch_info_t *info);

#endif
