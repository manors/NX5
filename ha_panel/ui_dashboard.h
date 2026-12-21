#ifndef UI_DASHBOARD_H
#define UI_DASHBOARD_H

#include "card_common.h"
#include "lvgl.h"
#include <stdbool.h>

void ui_dashboard_init(lv_obj_t *sidebar, lv_obj_t *content,
                       lv_obj_t *settings_btn, lv_obj_t *settings_page);
void ui_dashboard_rebuild(void);
void ui_dashboard_refresh_states(void);
void ui_dashboard_set_edit_mode(bool enabled);
bool ui_dashboard_get_edit_mode(void);
card_rt_t *ui_dashboard_get_rt_cards(void);
int ui_dashboard_get_rt_count(void);

#endif
