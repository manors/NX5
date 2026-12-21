#include "lvgl.h"
#include "app_cfg.h"
#include "app_fonts.h"
#include "cam_mgr.h"
#include "dash_cfg.h"
#include "ha_api.h"
#include "hw_io.h"
#include "ui_dashboard.h"
#include "ui_network.h"
#include "ui_settings.h"
#include <fcntl.h>
#include <linux/fb.h>
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <unistd.h>

static int g_vsync_fb_fd = -1;
static void vsync_flush_start_cb(lv_event_t *e) {
    (void)e;
    if (g_vsync_fb_fd >= 0) {
        uint32_t zero = 0;
        ioctl(g_vsync_fb_fd, FBIO_WAITFORVSYNC, &zero);
    }
}

static volatile sig_atomic_t g_quit = 0;
static void on_sig(int sig) { (void)sig; g_quit = 1; }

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

static void cam_timer_cb(lv_timer_t *t) {
    (void)t;
    cam_mgr_tick();
}

static void toast_del_cb(lv_timer_t *t) {
    lv_obj_t *obj = (lv_obj_t *)lv_timer_get_user_data(t);
    if (obj) lv_obj_delete(obj);
    lv_timer_delete(t);
}

static void show_cfg_toast(const char *msg) {
    lv_obj_t *toast = lv_obj_create(lv_layer_top());
    lv_obj_set_size(toast, 360, 44);
    lv_obj_align(toast, LV_ALIGN_TOP_MID, 0, 14);
    lv_obj_set_style_bg_color(toast, lv_color_hex(0x065F46), 0);
    lv_obj_set_style_border_color(toast, lv_color_hex(0x10B981), 0);
    lv_obj_set_style_border_width(toast, 1, 0);
    lv_obj_set_style_radius(toast, 10, 0);
    lv_obj_remove_flag(toast, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *lbl = lv_label_create(toast);
    lv_obj_set_style_text_color(lbl, lv_color_hex(0xFFFFFF), 0);
    lv_label_set_text(lbl, msg);
    lv_obj_center(lbl);
    lv_timer_create(toast_del_cb, 2200, toast);
}

static void err_modal_ok_cb(lv_event_t *e) {
    lv_obj_t *modal = (lv_obj_t *)lv_event_get_user_data(e);
    if (modal) lv_obj_delete(modal);
}

static void show_cfg_error_modal(void) {
    lv_obj_t *modal = lv_obj_create(lv_layer_top());
    lv_obj_set_size(modal, 1024, 600);
    lv_obj_set_style_bg_color(modal, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(modal, LV_OPA_70, 0);
    lv_obj_set_style_border_width(modal, 0, 0);
    lv_obj_remove_flag(modal, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *box = lv_obj_create(modal);
    lv_obj_set_size(box, 540, 210);
    lv_obj_center(box);
    lv_obj_set_style_bg_color(box, lv_color_hex(0x1E2430), 0);
    lv_obj_set_style_border_color(box, lv_color_hex(0xEF4444), 0);
    lv_obj_set_style_border_width(box, 2, 0);
    lv_obj_set_style_radius(box, 14, 0);
    lv_obj_set_style_pad_all(box, 20, 0);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *t = lv_label_create(box);
    lv_obj_set_style_text_font(t, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(t, lv_color_hex(0xF87171), 0);
    lv_label_set_text(t, "Invalid ha_dashboard.json");
    lv_obj_set_pos(t, 0, 0);

    lv_obj_t *msg = lv_label_create(box);
    lv_obj_set_pos(msg, 0, 42);
    lv_obj_set_size(msg, 496, 68);
    lv_label_set_long_mode(msg, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_color(msg, lv_color_hex(0xE5E7EB), 0);
    lv_label_set_text(msg, "Configuration reload was cancelled and reverted to the previous valid layout.");

    lv_obj_t *ok = lv_button_create(box);
    lv_obj_set_size(ok, 140, 42);
    lv_obj_align(ok, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
    lv_obj_set_style_bg_color(ok, lv_color_hex(0xDC2626), 0);
    lv_obj_add_event_cb(ok, err_modal_ok_cb, LV_EVENT_CLICKED, modal);
    lv_obj_t *ol = lv_label_create(ok);
    lv_label_set_text(ol, "OK");
    lv_obj_center(ol);
}

static void cfg_watch_timer_cb(lv_timer_t *t) {
    (void)t;
    int rc = dash_cfg_check_reload();
    if (rc == 1) {
        ui_dashboard_rebuild();
        show_cfg_toast("ha_dashboard.json reloaded");
    } else if (rc == -1) {
        show_cfg_error_modal();
    }
}

int main(void) {
    signal(SIGTERM, on_sig);
    signal(SIGINT, on_sig);
    signal(SIGPIPE, SIG_IGN);

    setenv("LD_LIBRARY_PATH", "/system/lib:/system/user/lib", 1);
    app_cfg_load();
    cam_mgr_init();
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
    g_vsync_fb_fd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
    if (g_vsync_fb_fd >= 0) {
        lv_display_add_event_cb(disp, vsync_flush_start_cb, LV_EVENT_FLUSH_START, NULL);
    }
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
    lv_timer_create(cfg_watch_timer_cb, 1500, NULL);
    lv_timer_create(cam_timer_cb, 20, NULL);

    while (!g_quit) {
        uint32_t ms = lv_timer_handler();
        if (ms > 10) ms = 10;
        usleep(ms * 1000);
    }
    cam_mgr_deinit();
    hw_deinit();
    return 0;
}
