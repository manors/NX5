#ifndef UI_SETTINGS_H
#define UI_SETTINGS_H

#include "lvgl.h"
#include <stdint.h>

void ui_settings_create(lv_obj_t *parent, lv_obj_t *top_status_label);
void ui_settings_update_keys(uint8_t key_mask);
void ui_settings_on_leave(void);

#endif
