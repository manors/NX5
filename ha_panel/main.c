#include "lvgl.h"
#include "app_cfg.h"
#include "hw_io.h"
#include "ui_network.h"
#include "ui_settings.h"
#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>

#define NUM_TABS 5

static lv_obj_t *g_pages[NUM_TABS];
static lv_obj_t *g_nav_btns[NUM_TABS];

static void nav_btn_cb(lv_event_t *e) {
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    for (int i = 0; i < NUM_TABS; i++) {
        if (i == idx) {
            lv_obj_remove_flag(g_pages[i], LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_style_bg_color(g_nav_btns[i], lv_color_hex(0x2563EB), 0);
        } else {
            lv_obj_add_flag(g_pages[i], LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_style_bg_color(g_nav_btns[i], lv_color_hex(0x1E2430), 0);
        }
    }
}

static void create_placeholder(lv_obj_t *page, const char *title, const char *subtitle) {
    lv_obj_t *card = lv_obj_create(page);
    lv_obj_set_size(card, 760, 440);
    lv_obj_center(card);
    lv_obj_set_style_bg_color(card, lv_color_hex(0x1E2430), 0);
    lv_obj_set_style_border_color(card, lv_color_hex(0x2E3748), 0);
    lv_obj_set_style_radius(card, 16, 0);

    lv_obj_t *t = lv_label_create(card);
    lv_obj_set_style_text_font(t, &lv_font_montserrat_24, 0);
    lv_label_set_text(t, title);
    lv_obj_align(t, LV_ALIGN_CENTER, 0, -24);

    lv_obj_t *s = lv_label_create(card);
    lv_obj_set_style_text_color(s, lv_color_hex(0x9CA3AF), 0);
    lv_label_set_text(s, subtitle);
    lv_obj_align(s, LV_ALIGN_CENTER, 0, 18);
}

static void status_timer_cb(lv_timer_t *t) {
    (void)t;
    ui_network_refresh_status();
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
    lv_init();

    lv_display_t *disp = lv_linux_fbdev_create();
    lv_linux_fbdev_set_file(disp, "/dev/fb0");
    lv_indev_t *indev = lv_indev_create();
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev, hw_touch_read_cb);

    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x11151C), 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    /* Top Status Bar */
    lv_obj_t *topbar = lv_obj_create(scr);
    lv_obj_set_pos(topbar, 0, 0);
    lv_obj_set_size(topbar, 1024, 48);
    lv_obj_set_style_bg_color(topbar, lv_color_hex(0x181C26), 0);
    lv_obj_set_style_border_width(topbar, 0, 0);
    lv_obj_set_style_radius(topbar, 0, 0);
    lv_obj_remove_flag(topbar, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *brand = lv_label_create(topbar);
    lv_obj_set_style_text_font(brand, &lv_font_montserrat_20, 0);
    lv_label_set_text(brand, "NX5 HA Panel");
    lv_obj_align(brand, LV_ALIGN_LEFT_MID, 8, 0);

    lv_obj_t *top_status = lv_label_create(topbar);
    lv_obj_set_style_text_color(top_status, lv_color_hex(0x93C5FD), 0);
    lv_obj_align(top_status, LV_ALIGN_RIGHT_MID, -8, 0);
    lv_label_set_text(top_status, "Loading network...");

    /* Left Navigation Rail */
    lv_obj_t *sidebar = lv_obj_create(scr);
    lv_obj_set_pos(sidebar, 0, 48);
    lv_obj_set_size(sidebar, 190, 552);
    lv_obj_set_style_bg_color(sidebar, lv_color_hex(0x151922), 0);
    lv_obj_set_style_border_width(sidebar, 0, 0);
    lv_obj_set_style_radius(sidebar, 0, 0);
    lv_obj_set_style_pad_all(sidebar, 12, 0);
    lv_obj_remove_flag(sidebar, LV_OBJ_FLAG_SCROLLABLE);

    const char *titles[NUM_TABS] = {
        LV_SYMBOL_HOME "  Home",
        LV_SYMBOL_CHARGE "  Climate",
        LV_SYMBOL_LIST "  Switches",
        LV_SYMBOL_VIDEO "  Camera",
        LV_SYMBOL_SETTINGS "  Settings"
    };

    /* Main Content Container */
    lv_obj_t *content = lv_obj_create(scr);
    lv_obj_set_pos(content, 190, 48);
    lv_obj_set_size(content, 834, 552);
    lv_obj_set_style_bg_opa(content, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(content, 0, 0);
    lv_obj_set_style_pad_all(content, 0, 0);
    lv_obj_remove_flag(content, LV_OBJ_FLAG_SCROLLABLE);

    for (int i = 0; i < NUM_TABS; i++) {
        lv_obj_t *btn = lv_button_create(sidebar);
        /* Pin Settings (index 4) at the bottom of the left rail */
        lv_obj_set_pos(btn, 0, (i == 4) ? 476 : (i * 64));
        lv_obj_set_size(btn, 166, 52);
        lv_obj_set_style_radius(btn, 10, 0);
        lv_obj_set_style_bg_color(btn, lv_color_hex(i == 4 ? 0x2563EB : 0x1E2430), 0);
        lv_obj_add_event_cb(btn, nav_btn_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);

        lv_obj_t *lbl = lv_label_create(btn);
        lv_label_set_text(lbl, titles[i]);
        lv_obj_align(lbl, LV_ALIGN_LEFT_MID, 10, 0);
        g_nav_btns[i] = btn;

        lv_obj_t *page = lv_obj_create(content);
        lv_obj_set_pos(page, 0, 0);
        lv_obj_set_size(page, 834, 552);
        lv_obj_set_style_bg_opa(page, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(page, 0, 0);
        lv_obj_remove_flag(page, LV_OBJ_FLAG_SCROLLABLE);
        if (i != 4) lv_obj_add_flag(page, LV_OBJ_FLAG_HIDDEN);
        g_pages[i] = page;
    }

    create_placeholder(g_pages[0], "Home Overview", "Placeholder: Temperature, Humidity & Quick Scenes (HA WebSocket API)");
    create_placeholder(g_pages[1], "Climate / AC Control", "Placeholder: Thermostat Dial, Mode & Fan Speed (HA Climate)");
    create_placeholder(g_pages[2], "Lights & Switches", "Placeholder: Room Switches & Brightness Sliders (HA Entities)");
    create_placeholder(g_pages[3], "RTSP Camera View", "Placeholder: Hardware Video Decode Layer (vdu.ko + vou.ko)");
    ui_settings_create(g_pages[4], top_status);

    lv_timer_create(status_timer_cb, 5000, NULL);
    lv_timer_create(key_poll_timer_cb, 50, NULL);

    while (1) {
        uint32_t ms = lv_timer_handler();
        if (ms > 10) ms = 10;
        usleep(ms * 1000);
    }
    return 0;
}
