#include "ui_settings.h"
#include "app_cfg.h"
#include "hw_io.h"
#include "ui_network.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
    app_cfg_save();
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
    app_cfg_save();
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
    app_cfg_save();
}

static void build_led_tab(lv_obj_t *tab) {
    lv_obj_set_style_pad_all(tab, 12, 0);
    g_rgb[0] = g_cfg.rgb_r;
    g_rgb[1] = g_cfg.rgb_g;
    g_rgb[2] = g_cfg.rgb_b;

    /* Left: RGB Ambient LED */
    lv_obj_t *c1 = lv_obj_create(tab);
    lv_obj_set_pos(c1, 0, 0);
    lv_obj_set_size(c1, 460, 424);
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
    lv_obj_set_pos(c2, 474, 0);
    lv_obj_set_size(c2, 316, 424);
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
        lv_obj_set_pos(row, 0, i * 102);
        lv_obj_set_size(row, 790, 88);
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
        lv_label_set_text(g_ha_msg_lbl, "Saved to " APP_CFG_PATH);
    } else {
        lv_label_set_text(g_ha_msg_lbl, "Failed to save config");
    }
}

static void parse_host_port(const char *url, char *host, size_t hlen, int *port) {
    bool is_https = (strncmp(url, "https://", 8) == 0);
    *port = is_https ? 443 : 80;
    const char *p = strstr(url, "://");
    p = p ? (p + 3) : url;
    const char *slash = strchr(p, '/');
    const char *colon = strchr(p, ':');
    if (colon && (!slash || colon < slash)) {
        size_t len = (size_t)(colon - p);
        if (len >= hlen) len = hlen - 1;
        memcpy(host, p, len);
        host[len] = '\0';
        int prt = atoi(colon + 1);
        if (prt > 0) *port = prt;
    } else {
        size_t len = slash ? (size_t)(slash - p) : strlen(p);
        if (len >= hlen) len = hlen - 1;
        memcpy(host, p, len);
        host[len] = '\0';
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

    char resolve_opt[160] = "";
    if (lan_ip && lan_ip[0]) {
        char host[128];
        int port = 443;
        parse_host_port(url, host, sizeof(host), &port);
        if (host[0]) {
            snprintf(resolve_opt, sizeof(resolve_opt), "--resolve '%s:%d:%s'", host, port, lan_ip);
        }
    }

    const char *tls_opt = insec ? "-k" : "--cacert /data/etc/ca-certificates.crt";
    char cmd[1280];
    snprintf(cmd, sizeof(cmd),
             "/bin/curl -sS -m 5 %s %s -w ' (HTTP %%{http_code})' -H 'Authorization: Bearer %s' '%s/api/' 2>&1",
             tls_opt, resolve_opt, tok, url);
    FILE *fp = popen(cmd, "r");
    char buf[256] = "No response";
    if (fp) {
        size_t n = fread(buf, 1, sizeof(buf) - 1, fp);
        buf[n] = '\0';
        pclose(fp);
    }
    lv_label_set_text(g_ha_msg_lbl, buf);
}

static void build_ha_tab(lv_obj_t *tab) {
    lv_obj_set_style_pad_all(tab, 12, 0);
    lv_obj_t *card = lv_obj_create(tab);
    lv_obj_set_size(card, 790, 424);
    lv_obj_set_style_bg_color(card, lv_color_hex(0x1E2430), 0);
    lv_obj_set_style_radius(card, 12, 0);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *t = lv_label_create(card);
    lv_obj_set_style_text_font(t, &lv_font_montserrat_20, 0);
    lv_label_set_text(t, "Home Assistant API Configuration");
    lv_obj_set_pos(t, 0, 0);

    lv_obj_t *lu = lv_label_create(card);
    lv_obj_set_pos(lu, 0, 52);
    lv_label_set_text(lu, "HA URL:");
    g_ta_ha_url = lv_textarea_create(card);
    lv_obj_set_pos(g_ta_ha_url, 140, 44);
    lv_obj_set_size(g_ta_ha_url, 600, 42);
    lv_textarea_set_one_line(g_ta_ha_url, true);
    lv_textarea_set_text(g_ta_ha_url, g_cfg.ha_url);
    lv_obj_add_event_cb(g_ta_ha_url, ha_ta_focus_cb, LV_EVENT_ALL, NULL);

    lv_obj_t *lt = lv_label_create(card);
    lv_obj_set_pos(lt, 0, 108);
    lv_label_set_text(lt, "Access Token:");
    g_ta_ha_tok = lv_textarea_create(card);
    lv_obj_set_pos(g_ta_ha_tok, 140, 100);
    lv_obj_set_size(g_ta_ha_tok, 600, 40);
    lv_textarea_set_one_line(g_ta_ha_tok, true);
    lv_textarea_set_password_mode(g_ta_ha_tok, true);
    lv_textarea_set_text(g_ta_ha_tok, g_cfg.ha_token);
    lv_obj_add_event_cb(g_ta_ha_tok, ha_ta_focus_cb, LV_EVENT_ALL, NULL);

    lv_obj_t *lip = lv_label_create(card);
    lv_obj_set_pos(lip, 0, 162);
    lv_label_set_text(lip, "LAN IP (Opt):");
    g_ta_ha_ip = lv_textarea_create(card);
    lv_obj_set_pos(g_ta_ha_ip, 140, 154);
    lv_obj_set_size(g_ta_ha_ip, 260, 40);
    lv_textarea_set_one_line(g_ta_ha_ip, true);
    lv_textarea_set_placeholder_text(g_ta_ha_ip, "e.g. 192.168.0.100");
    lv_textarea_set_text(g_ta_ha_ip, g_cfg.ha_lan_ip);
    lv_obj_add_event_cb(g_ta_ha_ip, ha_ta_focus_cb, LV_EVENT_ALL, NULL);

    g_cb_ha_insec = lv_checkbox_create(card);
    lv_checkbox_set_text(g_cb_ha_insec, "Ignore SSL Verify");
    lv_obj_set_pos(g_cb_ha_insec, 420, 162);
    if (g_cfg.ha_insecure) lv_obj_add_state(g_cb_ha_insec, LV_STATE_CHECKED);

    lv_obj_t *save_btn = lv_button_create(card);
    lv_obj_set_pos(save_btn, 140, 212);
    lv_obj_set_size(save_btn, 140, 42);
    lv_obj_add_event_cb(save_btn, ha_save_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *sl = lv_label_create(save_btn);
    lv_label_set_text(sl, "Save Config");
    lv_obj_center(sl);

    lv_obj_t *test_btn = lv_button_create(card);
    lv_obj_set_pos(test_btn, 300, 212);
    lv_obj_set_size(test_btn, 180, 42);
    lv_obj_set_style_bg_color(test_btn, lv_color_hex(0x059669), 0);
    lv_obj_add_event_cb(test_btn, ha_test_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *tl = lv_label_create(test_btn);
    lv_label_set_text(tl, "Test Connection");
    lv_obj_center(tl);

    g_ha_msg_lbl = lv_label_create(card);
    lv_obj_set_pos(g_ha_msg_lbl, 140, 268);
    lv_obj_set_size(g_ha_msg_lbl, 600, 110);
    lv_label_set_long_mode(g_ha_msg_lbl, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_color(g_ha_msg_lbl, lv_color_hex(0x6EE7B7), 0);
    lv_label_set_text(g_ha_msg_lbl, "LAN IP overrides DNS for IPv6-only domains while keeping TLS SNI");

    g_ha_kb = lv_keyboard_create(lv_screen_active());
    lv_obj_set_size(g_ha_kb, 1024, 260);
    lv_obj_align(g_ha_kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_add_flag(g_ha_kb, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(g_ha_kb, ha_kb_cb, LV_EVENT_ALL, NULL);
}

void ui_settings_create(lv_obj_t *parent, lv_obj_t *top_status_label) {
    lv_obj_set_style_pad_all(parent, 0, 0);

    lv_obj_t *tv = lv_tabview_create(parent);
    lv_tabview_set_tab_bar_size(tv, 46);
    lv_obj_set_size(tv, 834, 552);
    lv_obj_set_style_bg_opa(tv, LV_OPA_TRANSP, 0);
    /* Disable horizontal swipe switching to avoid accidental tab changes when dragging sliders */
    lv_obj_remove_flag(lv_tabview_get_content(tv), LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *t_net  = lv_tabview_add_tab(tv, "Network");
    lv_obj_t *t_led  = lv_tabview_add_tab(tv, "Ambient LED");
    lv_obj_t *t_keys = lv_tabview_add_tab(tv, "Physical Keys");
    lv_obj_t *t_ha   = lv_tabview_add_tab(tv, "Home Assistant");

    ui_network_create(t_net, top_status_label);
    build_led_tab(t_led);
    build_keys_tab(t_keys);
    build_ha_tab(t_ha);
}
