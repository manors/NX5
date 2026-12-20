#ifndef APP_FONTS_H
#define APP_FONTS_H

#include "lvgl.h"

extern const lv_font_t *g_font_mdi_24;
extern const lv_font_t *g_font_mdi_28;
extern const lv_font_t *g_font_cjk_16;
extern const lv_font_t *g_font_cjk_20;
extern const lv_font_t *g_font_cjk_24;

void app_fonts_init(void);

#endif
