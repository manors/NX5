#ifndef UI_NETWORK_H
#define UI_NETWORK_H

#include "lvgl.h"

void ui_network_create(lv_obj_t *parent, lv_obj_t *top_status_label);
void ui_network_refresh_status(void);

#endif
