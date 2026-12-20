#include "lvgl.h"
#include "app_cfg.h"
#include "app_fonts.h"
#include "ha_api.h"
#include "hw_io.h"
#include "ui_dashboard.h"
#include "ui_network.h"
#include "ui_settings.h"
#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>

#define SIDEBAR_W 72
#define CONTENT_W (1024 - SIDEBAR_W)

static void status_timer_cb(lv_timer_t *t) {
    (void)t;
    ui_network_refresh_status();
}

static void dash_timer_cb(lv_timer_t *t) {
    (void)t;
    ui_dashboard_refresh_states();
}

static void key_poll_timer_cb(lv_timer_t *t) {
    (void)t;
    uint8_t mask = 0x0F;
    if (hw_poll_keys(&mask)) {
        ui_settings_update_keys(mask);
    }
}

int main(void) {
    setenv("LD_LIBRARY_PATH", "/system/lib:/system/user/lib", 1);
    app_cfg_load();
    hw_init(g_cfg.lcd_brightness);
    hw_touch_init();
    if (!g_cfg.rgb_breathe) {
        hw_set_rgb(g_cfg.rgb_r, g_cfg.rgb_g, g_cfg.rgb_b);
    }
    for (int i = 0; i < 4; i++) {
        hw_set_key_led(i, g_cfg.key_leds[i]);
    }
    ha_api_start();
    lv_init();
    app_fonts_init();

    lv_display_t *disp = lv_linux_fbdev_create();
    lv_linux_fbdev_set_file(disp, "/dev/fb0");
    lv_indev_t *indev = lv_indev_create();
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev, hw_touch_read_cb);

    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x11151C), 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    /* Compact Left Icon Rail (72x600) */
    lv_obj_t *sidebar = lv_obj_create(scr);
    lv_obj_set_pos(sidebar, 0, 0);
    lv_obj_set_size(sidebar, SIDEBAR_W, 600);
    lv_obj_set_style_bg_color(sidebar, lv_color_hex(0x151922), 0);
    lv_obj_set_style_border_width(sidebar, 0, 0);
    lv_obj_set_style_radius(sidebar, 0, 0);
    lv_obj_set_style_pad_all(sidebar, 0, 0);
    lv_obj_remove_flag(sidebar, LV_OBJ_FLAG_SCROLLABLE);

    /* Full-height Main Content Container (952x600) */
    lv_obj_t *content = lv_obj_create(scr);
    lv_obj_set_pos(content, SIDEBAR_W, 0);
    lv_obj_set_size(content, CONTENT_W, 600);
    lv_obj_set_style_bg_opa(content, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(content, 0, 0);
    lv_obj_set_style_pad_all(content, 0, 0);
    lv_obj_remove_flag(content, LV_OBJ_FLAG_SCROLLABLE);

    /* Bottom Settings button & page */
    lv_obj_t *settings_btn = lv_button_create(sidebar);
    lv_obj_set_pos(settings_btn, 0, 520);
    lv_obj_set_size(settings_btn, SIDEBAR_W, 80);
    lv_obj_set_style_radius(settings_btn, 0, 0);
    lv_obj_set_style_bg_color(settings_btn, lv_color_hex(0x151922), 0);
    lv_obj_t *slbl = lv_label_create(settings_btn);
    lv_obj_set_style_text_font(slbl, &lv_font_montserrat_20, 0);
    lv_label_set_text(slbl, LV_SYMBOL_SETTINGS);
    lv_obj_center(slbl);

    lv_obj_t *settings_page = lv_obj_create(content);
    lv_obj_set_pos(settings_page, 0, 0);
    lv_obj_set_size(settings_page, CONTENT_W, 600);
    lv_obj_set_style_bg_opa(settings_page, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(settings_page, 0, 0);
    lv_obj_set_style_pad_all(settings_page, 0, 0);
    lv_obj_remove_flag(settings_page, LV_OBJ_FLAG_SCROLLABLE);
    ui_settings_create(settings_page, NULL);

    ui_dashboard_init(sidebar, content, settings_btn, settings_page);

    lv_timer_create(status_timer_cb, 5000, NULL);
    lv_timer_create(dash_timer_cb, 500, NULL);
    lv_timer_create(key_poll_timer_cb, 50, NULL);

    while (1) {
        uint32_t ms = lv_timer_handler();
        if (ms > 10) ms = 10;
        usleep(ms * 1000);
    }
    return 0;
}
