#include "ui_settings.h"
#include "app_cfg.h"
#include "cam_mgr.h"
#include "ha_api.h"
#include "hw_io.h"
#include "ui_dashboard.h"
#include "ui_network.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Physical Keys live badges */
static lv_obj_t *g_key_badges[4];
static lv_obj_t *g_key_state_lbls[4];

/* Ambient LED controls */
static lv_obj_t *g_sl_r = NULL, *g_sl_g = NULL, *g_sl_b = NULL;
static lv_obj_t *g_lbl_r = NULL, *g_lbl_g = NULL, *g_lbl_b = NULL;
static lv_obj_t *g_breathe_cb = NULL;
static lv_obj_t *g_key_led_sw[4];
static int g_rgb[3] = {0, 0, 0};
static int g_breathe_phase = 100;
static int g_breathe_dir = -1;
static bool g_settings_dirty = false;

void ui_settings_on_leave(void) {
    if (g_settings_dirty) {
        app_cfg_save();
        g_settings_dirty = false;
    }
}

/* HA API controls */
static lv_obj_t *g_ta_ha_url = NULL;
static lv_obj_t *g_ta_ha_tok = NULL;
static lv_obj_t *g_ta_ha_ip = NULL;
static lv_obj_t *g_cb_ha_insec = NULL;
static lv_obj_t *g_ha_msg_lbl = NULL;
static lv_obj_t *g_ha_kb = NULL;

static void apply_rgb_from_state(void) {
    if (!g_breathe_cb || !lv_obj_has_state(g_breathe_cb, LV_STATE_CHECKED)) {
        hw_set_rgb(g_rgb[0], g_rgb[1], g_rgb[2]);
    }
    g_cfg.rgb_r = g_rgb[0];
    g_cfg.rgb_g = g_rgb[1];
    g_cfg.rgb_b = g_rgb[2];
    g_cfg.rgb_breathe = (g_breathe_cb && lv_obj_has_state(g_breathe_cb, LV_STATE_CHECKED));
    if (g_lbl_r) lv_label_set_text_fmt(g_lbl_r, "Red: %d%%", g_rgb[0]);
    if (g_lbl_g) lv_label_set_text_fmt(g_lbl_g, "Green: %d%%", g_rgb[1]);
    if (g_lbl_b) lv_label_set_text_fmt(g_lbl_b, "Blue: %d%%", g_rgb[2]);
    g_settings_dirty = true;
}

static void rgb_breathe_timer_cb(lv_timer_t *t) {
    (void)t;
    if (!g_breathe_cb || !lv_obj_has_state(g_breathe_cb, LV_STATE_CHECKED)) return;
    g_breathe_phase += g_breathe_dir * 2;
    if (g_breathe_phase >= 100) {
        g_breathe_phase = 100;
        g_breathe_dir = -1;
    } else if (g_breathe_phase <= 6) {
        g_breathe_phase = 6;
        g_breathe_dir = 1;
    }
    hw_set_rgb((g_rgb[0] * g_breathe_phase) / 100,
               (g_rgb[1] * g_breathe_phase) / 100,
               (g_rgb[2] * g_breathe_phase) / 100);
}

static void breathe_cb_event(lv_event_t *e) {
    (void)e;
    if (lv_obj_has_state(g_breathe_cb, LV_STATE_CHECKED)) {
        if (g_rgb[0] == 0 && g_rgb[1] == 0 && g_rgb[2] == 0) {
            g_rgb[0] = 0; g_rgb[1] = 50; g_rgb[2] = 99;
            lv_slider_set_value(g_sl_r, g_rgb[0], LV_ANIM_OFF);
            lv_slider_set_value(g_sl_g, g_rgb[1], LV_ANIM_OFF);
            lv_slider_set_value(g_sl_b, g_rgb[2], LV_ANIM_OFF);
            apply_rgb_from_state();
        }
        g_breathe_phase = 100;
        g_breathe_dir = -1;
    } else {
        hw_set_rgb(g_rgb[0], g_rgb[1], g_rgb[2]);
    }
    g_cfg.rgb_breathe = lv_obj_has_state(g_breathe_cb, LV_STATE_CHECKED);
    g_settings_dirty = true;
}

static void rgb_slider_cb(lv_event_t *e) {
    int ch = (int)(intptr_t)lv_event_get_user_data(e);
    lv_obj_t *sl = lv_event_get_target(e);
    g_rgb[ch] = lv_slider_get_value(sl);
    apply_rgb_from_state();
}

static void rgb_preset_cb(lv_event_t *e) {
    int mode = (int)(intptr_t)lv_event_get_user_data(e);
    static const int presets[9][3] = {
        { 0,  0,  0}, /* All Off */
        {90, 35,  0}, /* Warm */
        {99,  0,  0}, /* Red */
        { 0, 99,  0}, /* Green */
        { 0,  0, 99}, /* Blue */
        { 0, 80, 90}, /* Cyan */
        {75,  0, 90}, /* Purple */
        {90, 80,  0}, /* Yellow */
        {80, 80, 80}  /* White */
    };
    if (mode < 0 || mode >= 9) return;
    g_rgb[0] = presets[mode][0];
    g_rgb[1] = presets[mode][1];
    g_rgb[2] = presets[mode][2];
    if (mode == 0 && g_breathe_cb) {
        lv_obj_remove_state(g_breathe_cb, LV_STATE_CHECKED);
    }
    lv_slider_set_value(g_sl_r, g_rgb[0], LV_ANIM_OFF);
    lv_slider_set_value(g_sl_g, g_rgb[1], LV_ANIM_OFF);
    lv_slider_set_value(g_sl_b, g_rgb[2], LV_ANIM_OFF);
    apply_rgb_from_state();
}

static void key_led_sw_cb(lv_event_t *e) {
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    lv_obj_t *sw = lv_event_get_target(e);
    bool on = lv_obj_has_state(sw, LV_STATE_CHECKED);
    hw_set_key_led(idx, on);
    g_cfg.key_leds[idx] = on;
    g_settings_dirty = true;
}

static void build_led_tab(lv_obj_t *tab) {
    lv_obj_set_style_pad_all(tab, 12, 0);
    g_rgb[0] = g_cfg.rgb_r;
    g_rgb[1] = g_cfg.rgb_g;
    g_rgb[2] = g_cfg.rgb_b;

    /* Left: RGB Ambient LED */
    lv_obj_t *c1 = lv_obj_create(tab);
    lv_obj_set_pos(c1, 0, 0);
    lv_obj_set_size(c1, 550, 528);
    lv_obj_set_style_bg_color(c1, lv_color_hex(0x1E2430), 0);
    lv_obj_set_style_radius(c1, 12, 0);
    lv_obj_remove_flag(c1, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *t1 = lv_label_create(c1);
    lv_obj_set_style_text_font(t1, &lv_font_montserrat_20, 0);
    lv_label_set_text(t1, "RGB Ambient LED");
    lv_obj_set_pos(t1, 0, 0);

    g_lbl_r = lv_label_create(c1);
    lv_obj_set_pos(g_lbl_r, 0, 44);
    lv_label_set_text_fmt(g_lbl_r, "Red: %d%%", g_rgb[0]);
    g_sl_r = lv_slider_create(c1);
    lv_obj_set_pos(g_sl_r, 120, 44);
    lv_obj_set_size(g_sl_r, 290, 16);
    lv_slider_set_range(g_sl_r, 0, 99);
    lv_slider_set_value(g_sl_r, g_rgb[0], LV_ANIM_OFF);
    lv_obj_set_style_bg_color(g_sl_r, lv_color_hex(0xEF4444), LV_PART_INDICATOR);
    lv_obj_add_event_cb(g_sl_r, rgb_slider_cb, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)0);

    g_lbl_g = lv_label_create(c1);
    lv_obj_set_pos(g_lbl_g, 0, 100);
    lv_label_set_text_fmt(g_lbl_g, "Green: %d%%", g_rgb[1]);
    g_sl_g = lv_slider_create(c1);
    lv_obj_set_pos(g_sl_g, 120, 100);
    lv_obj_set_size(g_sl_g, 290, 16);
    lv_slider_set_range(g_sl_g, 0, 99);
    lv_slider_set_value(g_sl_g, g_rgb[1], LV_ANIM_OFF);
    lv_obj_set_style_bg_color(g_sl_g, lv_color_hex(0x10B981), LV_PART_INDICATOR);
    lv_obj_add_event_cb(g_sl_g, rgb_slider_cb, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)1);

    g_lbl_b = lv_label_create(c1);
    lv_obj_set_pos(g_lbl_b, 0, 156);
    lv_label_set_text_fmt(g_lbl_b, "Blue: %d%%", g_rgb[2]);
    g_sl_b = lv_slider_create(c1);
    lv_obj_set_pos(g_sl_b, 120, 156);
    lv_obj_set_size(g_sl_b, 290, 16);
    lv_slider_set_range(g_sl_b, 0, 99);
    lv_slider_set_value(g_sl_b, g_rgb[2], LV_ANIM_OFF);
    lv_obj_set_style_bg_color(g_sl_b, lv_color_hex(0x3B82F6), LV_PART_INDICATOR);
    lv_obj_add_event_cb(g_sl_b, rgb_slider_cb, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)2);

    g_breathe_cb = lv_checkbox_create(c1);
    lv_checkbox_set_text(g_breathe_cb, "Breathe Effect (Current Color)");
    lv_obj_set_pos(g_breathe_cb, 0, 194);
    if (g_cfg.rgb_breathe) lv_obj_add_state(g_breathe_cb, LV_STATE_CHECKED);
    lv_obj_add_event_cb(g_breathe_cb, breathe_cb_event, LV_EVENT_VALUE_CHANGED, NULL);

    const char *pnames[9] = {"Off", "Warm", "Red", "Green", "Blue", "Cyan", "Purple", "Yellow", "White"};
    const uint32_t pcolors[9] = {0x4B5563, 0xD97706, 0xDC2626, 0x059669, 0x2563EB, 0x0891B2, 0x7C3AED, 0xCA8A04, 0x6B7280};
    for (int i = 0; i < 9; i++) {
        lv_obj_t *b = lv_button_create(c1);
        lv_obj_set_pos(b, (i % 3) * 140, 236 + (i / 3) * 52);
        lv_obj_set_size(b, 128, 42);
        lv_obj_set_style_bg_color(b, lv_color_hex(pcolors[i]), 0);
        lv_obj_add_event_cb(b, rgb_preset_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, pnames[i]);
        lv_obj_center(l);
    }

    lv_timer_create(rgb_breathe_timer_cb, 20, NULL);

    /* Right: 4 Physical Key LEDs */
    lv_obj_t *c2 = lv_obj_create(tab);
    lv_obj_set_pos(c2, 562, 0);
    lv_obj_set_size(c2, 366, 528);
    lv_obj_set_style_bg_color(c2, lv_color_hex(0x1E2430), 0);
    lv_obj_set_style_radius(c2, 12, 0);
    lv_obj_remove_flag(c2, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *t2 = lv_label_create(c2);
    lv_obj_set_style_text_font(t2, &lv_font_montserrat_20, 0);
    lv_label_set_text(t2, "Key Indicator LEDs");
    lv_obj_set_pos(t2, 0, 0);

    for (int i = 0; i < 4; i++) {
        lv_obj_t *lbl = lv_label_create(c2);
        lv_obj_set_pos(lbl, 0, 56 + i * 72);
        lv_label_set_text_fmt(lbl, "Key %d LED", i + 1);

        g_key_led_sw[i] = lv_switch_create(c2);
        lv_obj_set_pos(g_key_led_sw[i], 160, 50 + i * 72);
        if (g_cfg.key_leds[i]) lv_obj_add_state(g_key_led_sw[i], LV_STATE_CHECKED);
        lv_obj_add_event_cb(g_key_led_sw[i], key_led_sw_cb, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)i);
    }
}

void ui_settings_update_keys(uint8_t key_mask) {
    for (int i = 0; i < 4; i++) {
        bool pressed = !(key_mask & (1 << i));
        if (g_key_badges[i]) {
            lv_obj_set_style_bg_color(g_key_badges[i],
                                      lv_color_hex(pressed ? 0x2563EB : 0x2D3748), 0);
        }
        if (g_key_state_lbls[i]) {
            lv_label_set_text(g_key_state_lbls[i], pressed ? "PRESSED" : "Released");
        }
    }
}

static void build_keys_tab(lv_obj_t *tab) {
    lv_obj_set_style_pad_all(tab, 12, 0);
    for (int i = 0; i < 4; i++) {
        lv_obj_t *row = lv_obj_create(tab);
        lv_obj_set_pos(row, 0, i * 135);
        lv_obj_set_size(row, 928, 123);
        lv_obj_set_style_bg_color(row, lv_color_hex(0x1E2430), 0);
        lv_obj_set_style_radius(row, 12, 0);
        lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *title = lv_label_create(row);
        lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
        lv_label_set_text_fmt(title, "Physical Key %d", i + 1);
        lv_obj_align(title, LV_ALIGN_LEFT_MID, 0, 0);

        g_key_badges[i] = lv_obj_create(row);
        lv_obj_set_size(g_key_badges[i], 130, 42);
        lv_obj_set_pos(g_key_badges[i], 200, 8);
        lv_obj_set_style_bg_color(g_key_badges[i], lv_color_hex(0x2D3748), 0);
        lv_obj_set_style_border_width(g_key_badges[i], 0, 0);
        lv_obj_remove_flag(g_key_badges[i], LV_OBJ_FLAG_SCROLLABLE);

        g_key_state_lbls[i] = lv_label_create(g_key_badges[i]);
        lv_label_set_text(g_key_state_lbls[i], "Released");
        lv_obj_center(g_key_state_lbls[i]);

        lv_obj_t *dd = lv_dropdown_create(row);
        lv_dropdown_set_options(dd, "Action: None (Placeholder)\nToggle Screen\nHA Service (Placeholder)");
        lv_obj_set_size(dd, 340, 42);
        lv_obj_align(dd, LV_ALIGN_RIGHT_MID, 0, 0);
    }
}

static void ha_ta_focus_cb(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *ta = lv_event_get_target(e);
    if (code == LV_EVENT_FOCUSED || code == LV_EVENT_CLICKED) {
        lv_keyboard_set_textarea(g_ha_kb, ta);
        lv_obj_remove_flag(g_ha_kb, LV_OBJ_FLAG_HIDDEN);
    } else if (code == LV_EVENT_DEFOCUSED) {
        lv_obj_add_flag(g_ha_kb, LV_OBJ_FLAG_HIDDEN);
    }
}

static void ha_kb_cb(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_READY || code == LV_EVENT_CANCEL) {
        lv_obj_add_flag(g_ha_kb, LV_OBJ_FLAG_HIDDEN);
    }
}

static void ha_save_cb(lv_event_t *e) {
    (void)e;
    snprintf(g_cfg.ha_url, sizeof(g_cfg.ha_url), "%s", lv_textarea_get_text(g_ta_ha_url));
    snprintf(g_cfg.ha_token, sizeof(g_cfg.ha_token), "%s", lv_textarea_get_text(g_ta_ha_tok));
    snprintf(g_cfg.ha_lan_ip, sizeof(g_cfg.ha_lan_ip), "%s", lv_textarea_get_text(g_ta_ha_ip));
    g_cfg.ha_insecure = lv_obj_has_state(g_cb_ha_insec, LV_STATE_CHECKED);
    if (app_cfg_save()) {
        ha_api_request_refresh();
        lv_label_set_text(g_ha_msg_lbl, "Saved to " APP_CFG_PATH);
    } else {
        lv_label_set_text(g_ha_msg_lbl, "Failed to save config");
    }
}

static void ha_test_cb(lv_event_t *e) {
    (void)e;
    const char *url = lv_textarea_get_text(g_ta_ha_url);
    const char *tok = lv_textarea_get_text(g_ta_ha_tok);
    const char *lan_ip = lv_textarea_get_text(g_ta_ha_ip);
    bool insec = lv_obj_has_state(g_cb_ha_insec, LV_STATE_CHECKED);

    lv_label_set_text(g_ha_msg_lbl, "Testing HA API...");
    lv_refr_now(NULL);

    char buf[256];
    ha_api_test(url, tok, lan_ip, insec, buf, sizeof(buf));
    lv_label_set_text(g_ha_msg_lbl, buf);
}

static lv_obj_t *g_ha_ed_bar = NULL;
static lv_obj_t *g_ha_ed_sw = NULL;

static void sync_ha_edit_bar_style(bool on) {
    if (!g_ha_ed_bar) return;
    lv_obj_set_style_border_color(g_ha_ed_bar, lv_color_hex(on ? 0xF59E0B : 0x374151), 0);
    lv_obj_set_style_bg_color(g_ha_ed_bar, lv_color_hex(on ? 0x2D2418 : 0x252D3D), 0);
}

static void edit_mode_sw_cb(lv_event_t *e) {
    lv_obj_t *sw = lv_event_get_target(e);
    bool on = lv_obj_has_state(sw, LV_STATE_CHECKED);
    ui_dashboard_set_edit_mode(on);
    sync_ha_edit_bar_style(on);
}

static void edit_mode_bar_cb(lv_event_t *e) {
    (void)e;
    if (!g_ha_ed_sw) return;
    bool on = !lv_obj_has_state(g_ha_ed_sw, LV_STATE_CHECKED);
    if (on) lv_obj_add_state(g_ha_ed_sw, LV_STATE_CHECKED);
    else lv_obj_remove_state(g_ha_ed_sw, LV_STATE_CHECKED);
    ui_dashboard_set_edit_mode(on);
    sync_ha_edit_bar_style(on);
}

static void build_ha_tab(lv_obj_t *tab) {
    lv_obj_set_style_pad_all(tab, 12, 0);
    lv_obj_t *card = lv_obj_create(tab);
    lv_obj_set_size(card, 928, 528);
    lv_obj_set_style_bg_color(card, lv_color_hex(0x1E2430), 0);
    lv_obj_set_style_radius(card, 12, 0);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *t = lv_label_create(card);
    lv_obj_set_style_text_font(t, &lv_font_montserrat_20, 0);
    lv_label_set_text(t, "Home Assistant Configuration");
    lv_obj_set_pos(t, 0, 0);

    /* Prominent, easy-to-tap Card Edit Mode bar */
    g_ha_ed_bar = lv_obj_create(card);
    lv_obj_set_pos(g_ha_ed_bar, 0, 34);
    lv_obj_set_size(g_ha_ed_bar, 892, 54);
    lv_obj_set_style_radius(g_ha_ed_bar, 10, 0);
    lv_obj_set_style_border_width(g_ha_ed_bar, 2, 0);
    lv_obj_set_style_pad_hor(g_ha_ed_bar, 16, 0);
    lv_obj_set_style_pad_ver(g_ha_ed_bar, 8, 0);
    lv_obj_remove_flag(g_ha_ed_bar, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(g_ha_ed_bar, edit_mode_bar_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *ed_lbl = lv_label_create(g_ha_ed_bar);
    lv_obj_set_style_text_font(ed_lbl, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(ed_lbl, lv_color_hex(0xFBBF24), 0);
    lv_label_set_text(ed_lbl, "Card Edit Mode  (Tap cards/panels on Dashboard to edit)");
    lv_obj_align(ed_lbl, LV_ALIGN_LEFT_MID, 0, 0);

    g_ha_ed_sw = lv_switch_create(g_ha_ed_bar);
    lv_obj_set_size(g_ha_ed_sw, 64, 32);
    lv_obj_align(g_ha_ed_sw, LV_ALIGN_RIGHT_MID, 0, 0);
    if (ui_dashboard_get_edit_mode()) lv_obj_add_state(g_ha_ed_sw, LV_STATE_CHECKED);
    lv_obj_add_event_cb(g_ha_ed_sw, edit_mode_sw_cb, LV_EVENT_VALUE_CHANGED, NULL);
    sync_ha_edit_bar_style(ui_dashboard_get_edit_mode());

    lv_obj_t *lu = lv_label_create(card);
    lv_obj_set_pos(lu, 0, 110);
    lv_label_set_text(lu, "HA URL:");
    g_ta_ha_url = lv_textarea_create(card);
    lv_obj_set_pos(g_ta_ha_url, 140, 102);
    lv_obj_set_size(g_ta_ha_url, 752, 42);
    lv_textarea_set_one_line(g_ta_ha_url, true);
    lv_textarea_set_text(g_ta_ha_url, g_cfg.ha_url);
    lv_obj_add_event_cb(g_ta_ha_url, ha_ta_focus_cb, LV_EVENT_ALL, NULL);

    lv_obj_t *lt = lv_label_create(card);
    lv_obj_set_pos(lt, 0, 164);
    lv_label_set_text(lt, "Access Token:");
    g_ta_ha_tok = lv_textarea_create(card);
    lv_obj_set_pos(g_ta_ha_tok, 140, 156);
    lv_obj_set_size(g_ta_ha_tok, 752, 40);
    lv_textarea_set_one_line(g_ta_ha_tok, true);
    lv_textarea_set_password_mode(g_ta_ha_tok, true);
    lv_textarea_set_text(g_ta_ha_tok, g_cfg.ha_token);
    lv_obj_add_event_cb(g_ta_ha_tok, ha_ta_focus_cb, LV_EVENT_ALL, NULL);

    lv_obj_t *lip = lv_label_create(card);
    lv_obj_set_pos(lip, 0, 218);
    lv_label_set_text(lip, "LAN IP (Opt):");
    g_ta_ha_ip = lv_textarea_create(card);
    lv_obj_set_pos(g_ta_ha_ip, 140, 210);
    lv_obj_set_size(g_ta_ha_ip, 260, 40);
    lv_textarea_set_one_line(g_ta_ha_ip, true);
    lv_textarea_set_placeholder_text(g_ta_ha_ip, "e.g. 192.168.0.100");
    lv_textarea_set_text(g_ta_ha_ip, g_cfg.ha_lan_ip);
    lv_obj_add_event_cb(g_ta_ha_ip, ha_ta_focus_cb, LV_EVENT_ALL, NULL);

    g_cb_ha_insec = lv_checkbox_create(card);
    lv_checkbox_set_text(g_cb_ha_insec, "Ignore SSL Verify");
    lv_obj_set_pos(g_cb_ha_insec, 420, 218);
    if (g_cfg.ha_insecure) lv_obj_add_state(g_cb_ha_insec, LV_STATE_CHECKED);

    lv_obj_t *save_btn = lv_button_create(card);
    lv_obj_set_pos(save_btn, 140, 266);
    lv_obj_set_size(save_btn, 160, 44);
    lv_obj_add_event_cb(save_btn, ha_save_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *sl = lv_label_create(save_btn);
    lv_label_set_text(sl, "Save Config");
    lv_obj_center(sl);

    lv_obj_t *test_btn = lv_button_create(card);
    lv_obj_set_pos(test_btn, 320, 266);
    lv_obj_set_size(test_btn, 190, 44);
    lv_obj_set_style_bg_color(test_btn, lv_color_hex(0x059669), 0);
    lv_obj_add_event_cb(test_btn, ha_test_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *tl = lv_label_create(test_btn);
    lv_label_set_text(tl, "Test Connection");
    lv_obj_center(tl);

    g_ha_msg_lbl = lv_label_create(card);
    lv_obj_set_pos(g_ha_msg_lbl, 140, 324);
    lv_obj_set_size(g_ha_msg_lbl, 752, 120);
    lv_label_set_long_mode(g_ha_msg_lbl, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_color(g_ha_msg_lbl, lv_color_hex(0x6EE7B7), 0);
    lv_label_set_text(g_ha_msg_lbl, "LAN IP overrides DNS for IPv6-only domains while keeping TLS SNI");

    g_ha_kb = lv_keyboard_create(lv_screen_active());
    lv_obj_set_size(g_ha_kb, 1024, 260);
    lv_obj_align(g_ha_kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_add_flag(g_ha_kb, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(g_ha_kb, ha_kb_cb, LV_EVENT_ALL, NULL);
}

/* Screen & Touch test controls */
static lv_obj_t *g_bright_lbl = NULL;
static lv_obj_t *g_touch_info_lbl = NULL;
static lv_obj_t *g_touch_pad = NULL;
static lv_obj_t *g_touch_dot = NULL;
static lv_obj_t *g_color_overlay = NULL;

static void bright_slider_cb(lv_event_t *e) {
    lv_obj_t *sl = lv_event_get_target(e);
    int v = lv_slider_get_value(sl);
    hw_set_brightness(v);
    g_cfg.lcd_brightness = v;
    if (g_bright_lbl) lv_label_set_text_fmt(g_bright_lbl, "Backlight: %d / 10", v);
    g_settings_dirty = true;
}

static void color_overlay_click_cb(lv_event_t *e) {
    (void)e;
    if (g_color_overlay) lv_obj_add_flag(g_color_overlay, LV_OBJ_FLAG_HIDDEN);
}

static void color_test_btn_cb(lv_event_t *e) {
    uint32_t col = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    if (g_color_overlay) {
        lv_obj_set_style_bg_color(g_color_overlay, lv_color_hex(col), 0);
        lv_obj_remove_flag(g_color_overlay, LV_OBJ_FLAG_HIDDEN);
    }
}

static void touch_pad_event_cb(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSING || code == LV_EVENT_PRESSED) {
        lv_point_t p;
        lv_indev_get_point(lv_indev_active(), &p);
        lv_area_t a;
        lv_obj_get_coords(g_touch_pad, &a);
        int rx = p.x - a.x1 - 8;
        int ry = p.y - a.y1 - 8;
        if (g_touch_dot) {
            lv_obj_set_pos(g_touch_dot, rx, ry);
            lv_obj_remove_flag(g_touch_dot, LV_OBJ_FLAG_HIDDEN);
        }
        /* Spawn a persistent small dot to trace taps/drags */
        lv_obj_t *mark = lv_obj_create(g_touch_pad);
        lv_obj_set_size(mark, 8, 8);
        lv_obj_set_pos(mark, p.x - a.x1 - 4, p.y - a.y1 - 4);
        lv_obj_set_style_radius(mark, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(mark, lv_color_hex(0x34D399), 0);
        lv_obj_set_style_border_width(mark, 0, 0);
        lv_obj_remove_flag(mark, LV_OBJ_FLAG_CLICKABLE);
    }
}

static void touch_clear_cb(lv_event_t *e) {
    (void)e;
    if (g_touch_pad) {
        lv_obj_clean(g_touch_pad);
        g_touch_dot = lv_obj_create(g_touch_pad);
        lv_obj_set_size(g_touch_dot, 16, 16);
        lv_obj_set_style_radius(g_touch_dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(g_touch_dot, lv_color_hex(0xEF4444), 0);
        lv_obj_set_style_border_width(g_touch_dot, 0, 0);
        lv_obj_add_flag(g_touch_dot, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(g_touch_dot, LV_OBJ_FLAG_CLICKABLE);
    }
}

static void touch_info_timer_cb(lv_timer_t *t) {
    (void)t;
    if (!g_touch_info_lbl) return;
    touch_info_t ti;
    hw_touch_get_info(&ti);
    lv_label_set_text_fmt(g_touch_info_lbl,
                          "Range X:[%d..%d] Y:[%d..%d]\n"
                          "Pos: (%d, %d) Raw: (%d, %d)\n"
                          "State: %s  Events: %u",
                          ti.min_x, ti.max_x, ti.min_y, ti.max_y,
                          ti.last_x, ti.last_y, ti.last_raw_x, ti.last_raw_y,
                          ti.pressed ? "PRESSED" : "RELEASED",
                          (unsigned)ti.event_count);
}

static void build_screen_touch_tab(lv_obj_t *tab) {
    lv_obj_set_style_pad_all(tab, 12, 0);

    /* Left: Screen brightness & dead-pixel color test */
    lv_obj_t *c1 = lv_obj_create(tab);
    lv_obj_set_pos(c1, 0, 0);
    lv_obj_set_size(c1, 360, 528);
    lv_obj_set_style_bg_color(c1, lv_color_hex(0x1E2430), 0);
    lv_obj_set_style_radius(c1, 12, 0);
    lv_obj_remove_flag(c1, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *t1 = lv_label_create(c1);
    lv_obj_set_style_text_font(t1, &lv_font_montserrat_20, 0);
    lv_label_set_text(t1, "Screen Test (1024x600)");
    lv_obj_set_pos(t1, 0, 0);

    g_bright_lbl = lv_label_create(c1);
    lv_obj_set_pos(g_bright_lbl, 0, 40);
    lv_label_set_text_fmt(g_bright_lbl, "Backlight: %d / 10", g_cfg.lcd_brightness);

    lv_obj_t *sl = lv_slider_create(c1);
    lv_obj_set_pos(sl, 0, 72);
    lv_obj_set_size(sl, 320, 18);
    lv_slider_set_range(sl, 1, 10);
    lv_slider_set_value(sl, g_cfg.lcd_brightness, LV_ANIM_OFF);
    lv_obj_add_event_cb(sl, bright_slider_cb, LV_EVENT_VALUE_CHANGED, NULL);

    lv_obj_t *cl = lv_label_create(c1);
    lv_obj_set_pos(cl, 0, 114);
    lv_label_set_text(cl, "Full-Screen Color Test (Tap to exit):");

    const char *cnames[5] = {"Red", "Green", "Blue", "White", "Black"};
    const uint32_t cvals[5] = {0xFF0000, 0x00FF00, 0x0000FF, 0xFFFFFF, 0x000000};
    for (int i = 0; i < 5; i++) {
        lv_obj_t *b = lv_button_create(c1);
        lv_obj_set_pos(b, (i % 3) * 110, 144 + (i / 3) * 50);
        lv_obj_set_size(b, 100, 40);
        lv_obj_set_style_bg_color(b, lv_color_hex(cvals[i] == 0xFFFFFF ? 0x9CA3AF : cvals[i]), 0);
        lv_obj_add_event_cb(b, color_test_btn_cb, LV_EVENT_CLICKED, (void *)(uintptr_t)cvals[i]);
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, cnames[i]);
        lv_obj_center(l);
    }

    g_touch_info_lbl = lv_label_create(c1);
    lv_obj_set_pos(g_touch_info_lbl, 0, 260);
    lv_obj_set_size(g_touch_info_lbl, 330, 100);
    lv_obj_set_style_text_color(g_touch_info_lbl, lv_color_hex(0x93C5FD), 0);
    lv_label_set_text(g_touch_info_lbl, "Touch info...");

    lv_obj_t *clr_btn = lv_button_create(c1);
    lv_obj_set_pos(clr_btn, 0, 348);
    lv_obj_set_size(clr_btn, 140, 40);
    lv_obj_add_event_cb(clr_btn, touch_clear_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *clrl = lv_label_create(clr_btn);
    lv_label_set_text(clrl, "Clear Pad");
    lv_obj_center(clrl);

    /* Right: Interactive Touch Test Pad */
    g_touch_pad = lv_obj_create(tab);
    lv_obj_set_pos(g_touch_pad, 372, 0);
    lv_obj_set_size(g_touch_pad, 556, 528);
    lv_obj_set_style_bg_color(g_touch_pad, lv_color_hex(0x141820), 0);
    lv_obj_set_style_border_color(g_touch_pad, lv_color_hex(0x3B82F6), 0);
    lv_obj_set_style_border_width(g_touch_pad, 2, 0);
    lv_obj_set_style_radius(g_touch_pad, 12, 0);
    lv_obj_set_style_pad_all(g_touch_pad, 0, 0);
    lv_obj_remove_flag(g_touch_pad, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(g_touch_pad, touch_pad_event_cb, LV_EVENT_ALL, NULL);

    g_touch_dot = lv_obj_create(g_touch_pad);
    lv_obj_set_size(g_touch_dot, 16, 16);
    lv_obj_set_style_radius(g_touch_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(g_touch_dot, lv_color_hex(0xEF4444), 0);
    lv_obj_set_style_border_width(g_touch_dot, 0, 0);
    lv_obj_add_flag(g_touch_dot, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(g_touch_dot, LV_OBJ_FLAG_CLICKABLE);

    /* Fullscreen color test overlay */
    g_color_overlay = lv_obj_create(lv_screen_active());
    lv_obj_set_size(g_color_overlay, 1024, 600);
    lv_obj_set_style_border_width(g_color_overlay, 0, 0);
    lv_obj_set_style_radius(g_color_overlay, 0, 0);
    lv_obj_add_flag(g_color_overlay, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(g_color_overlay, color_overlay_click_cb, LV_EVENT_CLICKED, NULL);

    lv_timer_create(touch_info_timer_cb, 100, NULL);
}

static lv_obj_t *g_sys_status_lbl = NULL;
static lv_obj_t *g_sys_msg_lbl = NULL;
static lv_obj_t *g_sys_info_lbl = NULL;

static void sys_refresh_status(void) {
    bool has_hook = (access("/data/bin/start_app.sh", F_OK) == 0 &&
                     access("/data/bin/data_app.sh", F_OK) == 0);
    bool has_prod = (access("/data/productionTest", F_OK) == 0);
    bool has_perm_db = (access("/data/dropbear/dropbearmulti", X_OK) == 0);
    bool has_tmp_db  = (access("/tmp/dropbear/dropbearmulti", X_OK) == 0);
    bool has_backup  = (access("/data/backup/orig_data", F_OK) == 0);

    if (g_sys_status_lbl) {
        lv_label_set_text_fmt(g_sys_status_lbl,
            "Boot Mode: %s\n"
            "Stock UI Blocked: %s\n"
            "Dropbear SSH: %s | Backup: %s",
            has_hook ? "Persistent (ha_panel autostart)" : "Temporary (Stock UI on reboot)",
            has_prod ? "Yes (/data/productionTest)" : "No",
            has_perm_db ? "/data/dropbear" : (has_tmp_db ? "/tmp/dropbear" : "None"),
            has_backup ? "OK" : "Missing");
    }

    if (g_sys_info_lbl) {
        FILE *fp = popen("df -h /data | tail -n 1 | awk '{print $2, $3, $4, $5}'; free -m | awk '/Mem:/{print $2, $3, $4}'; uptime | sed 's/^ *//'", "r");
        if (fp) {
            char d_info[128] = "-", m_info[128] = "-", u_info[192] = "-";
            if (fgets(d_info, sizeof(d_info), fp)) d_info[strcspn(d_info, "\r\n")] = 0;
            if (fgets(m_info, sizeof(m_info), fp)) m_info[strcspn(m_info, "\r\n")] = 0;
            if (fgets(u_info, sizeof(u_info), fp)) u_info[strcspn(u_info, "\r\n")] = 0;
            pclose(fp);
            lv_label_set_text_fmt(g_sys_info_lbl,
                "/data (Total Used Avail Use%%):\n  %s\n\n"
                "RAM MB (Total Used Free):\n  %s\n\n"
                "Uptime:\n  %s",
                d_info, m_info, u_info);
        }
    }
}

static void sys_persist_cb(lv_event_t *e) {
    (void)e;
    int rc = system(
        "mkdir -p /data/bin /data/root/.ssh /data/dropbear/etc; "
        "if [ -x /tmp/dropbear/dropbearmulti ]; then "
        "  cp -f /tmp/dropbear/dropbearmulti /data/dropbear/dropbearmulti; "
        "  chmod 755 /data/dropbear/dropbearmulti; "
        "  for app in dropbear dbclient dropbearkey dropbearconvert scp; do "
        "    ln -sf /data/dropbear/dropbearmulti /data/dropbear/$app; "
        "  done; "
        "  [ -f /data/dropbear/etc/dropbear_ed25519_host_key ] || cp -a /tmp/dropbear/etc/* /data/dropbear/etc/ 2>/dev/null; "
        "  printf '#!/bin/sh\\n/data/dropbear/dropbear -p 22 -r /data/dropbear/etc/dropbear_ed25519_host_key -r /data/dropbear/etc/dropbear_rsa_host_key -P /tmp/dropbear.pid\\n' > /data/dropbear/start_dropbear.sh; "
        "  chmod 755 /data/dropbear/start_dropbear.sh; "
        "fi; "
        "if [ -f /tmp/root_home/.ssh/authorized_keys ]; then "
        "  cat /tmp/root_home/.ssh/authorized_keys >> /data/root/.ssh/authorized_keys; "
        "  sort -u /data/root/.ssh/authorized_keys -o /data/root/.ssh/authorized_keys 2>/dev/null || true; "
        "  chmod 700 /data/root /data/root/.ssh; chmod 600 /data/root/.ssh/authorized_keys; "
        "fi; "
        "touch /data/productionTest /data/bin/data_app.sh; "
        "cat << 'EOF' > /data/bin/start_app.sh\n"
        "#!/bin/sh\n"
        "export PATH=$PATH:/system/bin:/system/user/bin\n"
        "export LD_LIBRARY_PATH=$LD_LIBRARY_PATH:/system/lib:/system/user/lib\n"
        "mkdir -p /tmp/root_home/.ssh\n"
        "cp -a /data/root/. /tmp/root_home/ 2>/dev/null\n"
        "chmod 700 /tmp/root_home /tmp/root_home/.ssh\n"
        "chmod 600 /tmp/root_home/.ssh/authorized_keys 2>/dev/null\n"
        "printf 'NOTICE: /root is mounted on tmpfs (/tmp/root_home) and is NOT persistent.\\n"
        "Any runtime changes here (e.g. ssh-copy-id) will be lost on reboot.\\n"
        "For permanent changes, edit /data/root/ directly.\\n' > /tmp/root_home/README_NOT_PERSISTENT.txt\n"
        "umount /root 2>/dev/null\n"
        "mount --bind /tmp/root_home /root\n"
        "rm -f /nohup.out && ln -sf /tmp/nohup.out /nohup.out\n"
        "rm -rf /etc/dropbear && ln -sf /data/dropbear/etc /etc/dropbear\n"
        "[ -x /data/dropbear/start_dropbear.sh ] && /data/dropbear/start_dropbear.sh\n"
        "pidof feeddog >/dev/null || /system/user/bin/feeddog </dev/null >/dev/null 2>&1 &\n"
        "(\n"
        "  sleep 1\n"
        "  ETH_MAC=$(strings /dev/mtd7 2>/dev/null | awk -F'\"' '/\"mac\"/{print $4; exit}')\n"
        "  if [ -n \"$ETH_MAC\" ]; then\n"
        "    WLAN_MAC=$(echo \"$ETH_MAC\" | awk -F: '{printf \"%s:%s:%s:%02X:%s:%s\", $1,$2,$3,(\"0x\"$4)+1,$5,$6}')\n"
        "    ifconfig eth0 down 2>/dev/null\n"
        "    ifconfig eth0 hw ether \"$ETH_MAC\" 2>/dev/null\n"
        "    ifconfig eth0 up 2>/dev/null\n"
        "    if ! pidof wpa_supplicant >/dev/null; then\n"
        "      ifconfig wlan0 down 2>/dev/null\n"
        "      ifconfig wlan0 hw ether \"$WLAN_MAC\" 2>/dev/null\n"
        "    fi\n"
        "  fi\n"
        "  ifconfig wlan0 up 2>/dev/null\n"
        "  pidof wpa_supplicant >/dev/null || /system/bin/wpa_supplicant -B -D nl80211 -i wlan0 -c /data/etc/wpa_supplicant.config\n"
        "  ps | grep -q '[u]dhcpc -i wlan0' || udhcpc -i wlan0 -b\n"
        "  ifconfig eth0 0.0.0.0 2>/dev/null\n"
        "  ps | grep -q '[u]dhcpc -i eth0' || udhcpc -i eth0 -p /tmp/udhcpc_eth0.pid -b\n"
        "  [ -x /data/bin/ha_panel ] && (pidof ha_panel >/dev/null || /data/bin/ha_panel </dev/null >/tmp/ha_panel.log 2>&1 &)\n"
        ") </dev/null >/dev/null 2>&1 &\n"
        "EOF\n"
        "chmod 755 /data/bin/start_app.sh; sync"
    );
    if (g_sys_msg_lbl) {
        lv_label_set_text(g_sys_msg_lbl, rc == 0
            ? "Persistent install complete!\nStock UI blocked via /data/productionTest; ha_panel will start directly on boot."
            : "Persistent install failed (check logs).");
    }
    sys_refresh_status();
}

static void sys_restore_cb(lv_event_t *e) {
    (void)e;
    int rc = system("rm -f /data/productionTest /data/bin/start_app.sh /data/bin/data_app.sh; sync");
    if (g_sys_msg_lbl) {
        lv_label_set_text(g_sys_msg_lbl, rc == 0
            ? "Autostart hook removed.\nDevice will boot into Stock UI on next reboot."
            : "Failed to remove autostart hook.");
    }
    sys_refresh_status();
}

static void sys_backup_cb(lv_event_t *e) {
    (void)e;
    int rc = system("mkdir -p /data/backup/orig_data && cp -a /data/etc /data/config /data/backup/orig_data/ 2>/dev/null; sync");
    if (g_sys_msg_lbl) {
        lv_label_set_text(g_sys_msg_lbl, rc == 0
            ? "Saved /data/etc & /data/config to /data/backup/orig_data/."
            : "Backup completed with warnings (missing optional dirs).");
    }
    sys_refresh_status();
}

static void sys_reboot_cb(lv_event_t *e) {
    (void)e;
    if (g_sys_msg_lbl) lv_label_set_text(g_sys_msg_lbl, "Rebooting device...");
    system("sync && reboot");
}

static void sys_refresh_cb(lv_event_t *e) {
    (void)e;
    sys_refresh_status();
}

static void sys_debug_sw_cb(lv_event_t *e) {
    lv_obj_t *sw = lv_event_get_target(e);
    g_cfg.debug_log = lv_obj_has_state(sw, LV_STATE_CHECKED);
    g_settings_dirty = true;
    cam_mgr_set_debug(g_cfg.debug_log);
    if (g_sys_msg_lbl) {
        lv_label_set_text(g_sys_msg_lbl, g_cfg.debug_log
            ? "Debug logging enabled (/tmp/ha_panel.log)."
            : "Debug logging disabled (quiet mode).");
    }
}

static void build_system_tab(lv_obj_t *tab) {
    lv_obj_set_style_pad_all(tab, 12, 0);

    /* Left: Boot Mode & Install Actions */
    lv_obj_t *c1 = lv_obj_create(tab);
    lv_obj_set_pos(c1, 0, 0);
    lv_obj_set_size(c1, 458, 528);
    lv_obj_set_style_bg_color(c1, lv_color_hex(0x1E2430), 0);
    lv_obj_set_style_radius(c1, 12, 0);
    lv_obj_remove_flag(c1, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *t1 = lv_label_create(c1);
    lv_obj_set_style_text_font(t1, &lv_font_montserrat_20, 0);
    lv_label_set_text(t1, "System & Boot Mode");
    lv_obj_set_pos(t1, 0, 0);

    g_sys_status_lbl = lv_label_create(c1);
    lv_obj_set_pos(g_sys_status_lbl, 0, 42);
    lv_obj_set_size(g_sys_status_lbl, 426, 96);
    lv_label_set_long_mode(g_sys_status_lbl, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_color(g_sys_status_lbl, lv_color_hex(0x93C5FD), 0);

    lv_obj_t *b_persist = lv_button_create(c1);
    lv_obj_set_pos(b_persist, 0, 152);
    lv_obj_set_size(b_persist, 420, 48);
    lv_obj_set_style_bg_color(b_persist, lv_color_hex(0x2563EB), 0);
    lv_obj_add_event_cb(b_persist, sys_persist_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *lp = lv_label_create(b_persist);
    lv_label_set_text(lp, "Persistent Install (Auto-Start ha_panel)");
    lv_obj_center(lp);

    lv_obj_t *b_restore = lv_button_create(c1);
    lv_obj_set_pos(b_restore, 0, 214);
    lv_obj_set_size(b_restore, 420, 48);
    lv_obj_set_style_bg_color(b_restore, lv_color_hex(0xD97706), 0);
    lv_obj_add_event_cb(b_restore, sys_restore_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *lr = lv_label_create(b_restore);
    lv_label_set_text(lr, "Restore Default UI (Disable Auto-Start)");
    lv_obj_center(lr);

    lv_obj_t *b_reboot = lv_button_create(c1);
    lv_obj_set_pos(b_reboot, 0, 276);
    lv_obj_set_size(b_reboot, 204, 46);
    lv_obj_set_style_bg_color(b_reboot, lv_color_hex(0xDC2626), 0);
    lv_obj_add_event_cb(b_reboot, sys_reboot_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *lrb = lv_label_create(b_reboot);
    lv_label_set_text(lrb, "Reboot Device");
    lv_obj_center(lrb);

    lv_obj_t *b_bak = lv_button_create(c1);
    lv_obj_set_pos(b_bak, 216, 276);
    lv_obj_set_size(b_bak, 204, 46);
    lv_obj_set_style_bg_color(b_bak, lv_color_hex(0x059669), 0);
    lv_obj_add_event_cb(b_bak, sys_backup_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *lbk = lv_label_create(b_bak);
    lv_label_set_text(lbk, "Backup /data");
    lv_obj_center(lbk);

    lv_obj_t *lbl_dbg = lv_label_create(c1);
    lv_obj_set_pos(lbl_dbg, 0, 342);
    lv_label_set_text(lbl_dbg, "Debug Log (/tmp/ha_panel.log)");
    lv_obj_set_style_text_color(lbl_dbg, lv_color_hex(0xD1D5DB), 0);

    lv_obj_t *sw_dbg = lv_switch_create(c1);
    lv_obj_set_pos(sw_dbg, 360, 336);
    if (g_cfg.debug_log) lv_obj_add_state(sw_dbg, LV_STATE_CHECKED);
    lv_obj_add_event_cb(sw_dbg, sys_debug_sw_cb, LV_EVENT_VALUE_CHANGED, NULL);

    g_sys_msg_lbl = lv_label_create(c1);
    lv_obj_set_pos(g_sys_msg_lbl, 0, 384);
    lv_obj_set_size(g_sys_msg_lbl, 426, 108);
    lv_label_set_long_mode(g_sys_msg_lbl, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_color(g_sys_msg_lbl, lv_color_hex(0x6EE7B7), 0);
    lv_label_set_text(g_sys_msg_lbl, "Tip: Temporary deploy leaves Stock UI intact until you choose Persistent Install.");

    /* Right: System Info */
    lv_obj_t *c2 = lv_obj_create(tab);
    lv_obj_set_pos(c2, 470, 0);
    lv_obj_set_size(c2, 458, 528);
    lv_obj_set_style_bg_color(c2, lv_color_hex(0x1E2430), 0);
    lv_obj_set_style_radius(c2, 12, 0);
    lv_obj_remove_flag(c2, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *t2 = lv_label_create(c2);
    lv_obj_set_style_text_font(t2, &lv_font_montserrat_20, 0);
    lv_label_set_text(t2, "Device Status");
    lv_obj_set_pos(t2, 0, 0);

    lv_obj_t *b_ref = lv_button_create(c2);
    lv_obj_set_size(b_ref, 100, 34);
    lv_obj_align(b_ref, LV_ALIGN_TOP_RIGHT, 0, -2);
    lv_obj_add_event_cb(b_ref, sys_refresh_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *lrf = lv_label_create(b_ref);
    lv_label_set_text(lrf, "Refresh");
    lv_obj_center(lrf);

    g_sys_info_lbl = lv_label_create(c2);
    lv_obj_set_pos(g_sys_info_lbl, 0, 48);
    lv_obj_set_size(g_sys_info_lbl, 426, 440);
    lv_label_set_long_mode(g_sys_info_lbl, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_color(g_sys_info_lbl, lv_color_hex(0xD1D5DB), 0);

    sys_refresh_status();
}

void ui_settings_create(lv_obj_t *parent, lv_obj_t *top_status_label) {
    lv_obj_set_style_pad_all(parent, 0, 0);

    lv_obj_t *tv = lv_tabview_create(parent);
    lv_tabview_set_tab_bar_size(tv, 48);
    lv_obj_set_size(tv, 952, 600);
    lv_obj_set_style_bg_opa(tv, LV_OPA_TRANSP, 0);

    lv_obj_t *t_net  = lv_tabview_add_tab(tv, "Network");
    lv_obj_t *t_led  = lv_tabview_add_tab(tv, "Ambient LED");
    lv_obj_t *t_keys = lv_tabview_add_tab(tv, "Physical Keys");
    lv_obj_t *t_ha   = lv_tabview_add_tab(tv, "Home Assistant");
    lv_obj_t *t_scr  = lv_tabview_add_tab(tv, "Screen & Touch");
    lv_obj_t *t_sys  = lv_tabview_add_tab(tv, "System");

    ui_network_create(t_net, top_status_label);
    build_led_tab(t_led);
    build_keys_tab(t_keys);
    build_ha_tab(t_ha);
    build_screen_touch_tab(t_scr);
    build_system_tab(t_sys);
}
