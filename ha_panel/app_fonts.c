#include "app_fonts.h"
#include <stdio.h>
#include <unistd.h>

const lv_font_t *g_font_mdi_24 = &lv_font_montserrat_20;
const lv_font_t *g_font_mdi_28 = &lv_font_montserrat_24;
const lv_font_t *g_font_cjk_16 = &lv_font_montserrat_16;
const lv_font_t *g_font_cjk_20 = &lv_font_montserrat_20;
const lv_font_t *g_font_cjk_24 = &lv_font_montserrat_24;

void app_fonts_init(void) {
    if (access("/data/etc/mdi.ttf", R_OK) == 0) {
        lv_font_t *m24 = lv_tiny_ttf_create_file("A:/data/etc/mdi.ttf", 30);
        lv_font_t *m28 = lv_tiny_ttf_create_file("A:/data/etc/mdi.ttf", 32);
        if (m24) g_font_mdi_24 = m24;
        if (m28) g_font_mdi_28 = m28;
    }

    const char *cjk_path = "/system/user/etc/useretc/conf/lvgl/SourceHanSansCN-Regular.ttf";
    if (access(cjk_path, R_OK) != 0) {
        cjk_path = "/data/conf/lvgl/SourceHanSansCN-Regular.ttf";
    }
    if (access(cjk_path, R_OK) == 0) {
        char lv_path[160];
        snprintf(lv_path, sizeof(lv_path), "A:%s", cjk_path);
        lv_font_t *c16 = lv_tiny_ttf_create_file(lv_path, 20);
        lv_font_t *c20 = lv_tiny_ttf_create_file(lv_path, 24);
        lv_font_t *c24 = lv_tiny_ttf_create_file(lv_path, 28);
        if (c16) g_font_cjk_16 = c16;
        if (c20) g_font_cjk_20 = c20;
        if (c24) g_font_cjk_24 = c24;
    }
}
