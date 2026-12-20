#include "ui_network.h"
#include "app_cfg.h"
#include "net_mgr.h"
#include <stdio.h>
#include <string.h>

static lv_obj_t *g_top_label = NULL;
static lv_obj_t *g_wlan_lbl = NULL;
static lv_obj_t *g_eth_lbl = NULL;
static lv_obj_t *g_wifi_list = NULL;
static lv_obj_t *g_msg_lbl = NULL;

static lv_obj_t *g_eth_dhcp_sw = NULL;
static lv_obj_t *g_ta_ip = NULL;
static lv_obj_t *g_ta_mask = NULL;
static lv_obj_t *g_ta_gw = NULL;
static lv_obj_t *g_ta_ping = NULL;
static lv_obj_t *g_kb = NULL;

/* Wi-Fi password modal */
static lv_obj_t *g_modal = NULL;
static lv_obj_t *g_modal_title = NULL;
static lv_obj_t *g_modal_ta = NULL;
static lv_obj_t *g_modal_kb = NULL;
static char g_selected_ssid[64];

static wifi_ap_t g_aps[MAX_WIFI_APS];

void ui_network_refresh_status(void) {
    net_status_t st;
    net_get_status(&st);

    if (g_wlan_lbl) {
        lv_label_set_text_fmt(g_wlan_lbl, "Wi-Fi (wlan0): %s  |  %s  |  %s",
                              st.wlan_ssid[0] ? st.wlan_ssid : "-",
                              st.wlan_ip[0] ? st.wlan_ip : "No IP",
                              st.wlan_state);
    }
    if (g_eth_lbl) {
        lv_label_set_text_fmt(g_eth_lbl, "Ethernet (eth0): %s  |  %s",
                              st.eth_up ? "UP" : "DOWN",
                              st.eth_ip);
    }
    if (g_top_label) {
        lv_label_set_text_fmt(g_top_label, "Wi-Fi: %s (%s)  |  ETH: %s",
                              st.wlan_ssid[0] ? st.wlan_ssid : "OFF",
                              st.wlan_ip[0] ? st.wlan_ip : "-",
                              st.eth_ip);
    }
}

static void ta_focus_cb(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *ta = lv_event_get_target(e);
    if (code == LV_EVENT_FOCUSED || code == LV_EVENT_CLICKED) {
        if (g_kb) {
            lv_keyboard_set_textarea(g_kb, ta);
            lv_obj_remove_flag(g_kb, LV_OBJ_FLAG_HIDDEN);
        }
    } else if (code == LV_EVENT_DEFOCUSED) {
        if (g_kb) {
            lv_obj_add_flag(g_kb, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

static void kb_event_cb(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_READY || code == LV_EVENT_CANCEL) {
        if (g_kb) lv_obj_add_flag(g_kb, LV_OBJ_FLAG_HIDDEN);
    }
}

static void modal_close_cb(lv_event_t *e) {
    (void)e;
    if (g_modal) lv_obj_add_flag(g_modal, LV_OBJ_FLAG_HIDDEN);
}

static void modal_connect_cb(lv_event_t *e) {
    (void)e;
    const char *psk = lv_textarea_get_text(g_modal_ta);
    char msg[128];
    net_wifi_connect(g_selected_ssid, psk, msg, sizeof(msg));
    if (g_msg_lbl) lv_label_set_text(g_msg_lbl, msg);
    if (g_modal) lv_obj_add_flag(g_modal, LV_OBJ_FLAG_HIDDEN);
}

static void wifi_item_click_cb(lv_event_t *e) {
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= MAX_WIFI_APS) return;
    snprintf(g_selected_ssid, sizeof(g_selected_ssid), "%s", g_aps[idx].ssid);
    lv_label_set_text_fmt(g_modal_title, "Connect to: %s", g_selected_ssid);
    lv_textarea_set_text(g_modal_ta, "");
    lv_keyboard_set_textarea(g_modal_kb, g_modal_ta);
    lv_obj_remove_flag(g_modal, LV_OBJ_FLAG_HIDDEN);
}

static void scan_btn_cb(lv_event_t *e) {
    (void)e;
    if (g_msg_lbl) lv_label_set_text(g_msg_lbl, "Scanning Wi-Fi...");
    lv_refr_now(NULL);

    int count = net_wifi_scan(g_aps, MAX_WIFI_APS);
    lv_obj_clean(g_wifi_list);

    for (int i = 0; i < count; i++) {
        char item_txt[96];
        snprintf(item_txt, sizeof(item_txt), "%s  (%d dBm)", g_aps[i].ssid, g_aps[i].signal);
        lv_obj_t *btn = lv_list_add_button(g_wifi_list, LV_SYMBOL_WIFI, item_txt);
        lv_obj_add_event_cb(btn, wifi_item_click_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
    if (g_msg_lbl) lv_label_set_text_fmt(g_msg_lbl, "Found %d Wi-Fi networks", count);
}

static void refresh_btn_cb(lv_event_t *e) {
    (void)e;
    ui_network_refresh_status();
    if (g_msg_lbl) lv_label_set_text(g_msg_lbl, "Network status refreshed");
}

static void eth_dhcp_sw_cb(lv_event_t *e) {
    (void)e;
    bool dhcp = lv_obj_has_state(g_eth_dhcp_sw, LV_STATE_CHECKED);
    if (dhcp) {
        lv_obj_add_state(g_ta_ip, LV_STATE_DISABLED);
        lv_obj_add_state(g_ta_mask, LV_STATE_DISABLED);
        lv_obj_add_state(g_ta_gw, LV_STATE_DISABLED);
    } else {
        lv_obj_remove_state(g_ta_ip, LV_STATE_DISABLED);
        lv_obj_remove_state(g_ta_mask, LV_STATE_DISABLED);
        lv_obj_remove_state(g_ta_gw, LV_STATE_DISABLED);
    }
}

static void eth_apply_cb(lv_event_t *e) {
    (void)e;
    bool dhcp = lv_obj_has_state(g_eth_dhcp_sw, LV_STATE_CHECKED);
    g_cfg.eth_dhcp = dhcp;
    snprintf(g_cfg.eth_ip, sizeof(g_cfg.eth_ip), "%s", lv_textarea_get_text(g_ta_ip));
    snprintf(g_cfg.eth_mask, sizeof(g_cfg.eth_mask), "%s", lv_textarea_get_text(g_ta_mask));
    snprintf(g_cfg.eth_gw, sizeof(g_cfg.eth_gw), "%s", lv_textarea_get_text(g_ta_gw));
    app_cfg_save();
    if (dhcp) {
        net_eth_set_dhcp();
        if (g_msg_lbl) lv_label_set_text(g_msg_lbl, "Ethernet switched to DHCP");
    } else {
        if (net_eth_set_static(g_cfg.eth_ip, g_cfg.eth_mask, g_cfg.eth_gw)) {
            if (g_msg_lbl) lv_label_set_text_fmt(g_msg_lbl, "Ethernet static IP applied: %s", g_cfg.eth_ip);
        } else {
            if (g_msg_lbl) lv_label_set_text(g_msg_lbl, "Failed to apply static IP");
        }
    }
    ui_network_refresh_status();
}

static void ping_btn_cb(lv_event_t *e) {
    (void)e;
    const char *host = lv_textarea_get_text(g_ta_ping);
    if (g_msg_lbl) lv_label_set_text_fmt(g_msg_lbl, "Pinging %s...", host[0] ? host : "8.8.8.8");
    lv_refr_now(NULL);
    char out[256];
    net_ping_test(host, out, sizeof(out));
    if (g_msg_lbl) lv_label_set_text(g_msg_lbl, out);
}

static lv_obj_t *make_card(lv_obj_t *parent, lv_coord_t x, lv_coord_t y, lv_coord_t w, lv_coord_t h) {
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_set_pos(card, x, y);
    lv_obj_set_size(card, w, h);
    lv_obj_set_style_bg_color(card, lv_color_hex(0x1E2430), 0);
    lv_obj_set_style_border_color(card, lv_color_hex(0x2E3748), 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_radius(card, 12, 0);
    lv_obj_set_style_pad_all(card, 14, 0);
    return card;
}

void ui_network_create(lv_obj_t *parent, lv_obj_t *top_status_label) {
    g_top_label = top_status_label;
    lv_obj_set_style_pad_all(parent, 12, 0);

    /* Top summary card */
    lv_obj_t *sum_card = make_card(parent, 0, 0, 928, 78);
    lv_obj_remove_flag(sum_card, LV_OBJ_FLAG_SCROLLABLE);

    g_wlan_lbl = lv_label_create(sum_card);
    lv_obj_set_pos(g_wlan_lbl, 0, -2);
    lv_label_set_text(g_wlan_lbl, "Wi-Fi (wlan0): loading...");

    g_eth_lbl = lv_label_create(sum_card);
    lv_obj_set_pos(g_eth_lbl, 0, 22);
    lv_label_set_text(g_eth_lbl, "Ethernet (eth0): loading...");

    lv_obj_t *ref_btn = lv_button_create(sum_card);
    lv_obj_set_size(ref_btn, 104, 38);
    lv_obj_align(ref_btn, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_add_event_cb(ref_btn, refresh_btn_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *ref_lbl = lv_label_create(ref_btn);
    lv_label_set_text(ref_lbl, "Refresh");
    lv_obj_center(ref_lbl);

    /* Left card: Wi-Fi list */
    lv_obj_t *wifi_card = make_card(parent, 0, 90, 464, 438);
    lv_obj_remove_flag(wifi_card, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *wifi_title = lv_label_create(wifi_card);
    lv_obj_set_pos(wifi_title, 0, 2);
    lv_obj_set_style_text_font(wifi_title, &lv_font_montserrat_20, 0);
    lv_label_set_text(wifi_title, "Wi-Fi Networks");

    lv_obj_t *scan_btn = lv_button_create(wifi_card);
    lv_obj_set_size(scan_btn, 114, 34);
    lv_obj_align(scan_btn, LV_ALIGN_TOP_RIGHT, 0, -2);
    lv_obj_add_event_cb(scan_btn, scan_btn_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *scan_lbl = lv_label_create(scan_btn);
    lv_label_set_text(scan_lbl, "Scan Wi-Fi");
    lv_obj_center(scan_lbl);

    g_wifi_list = lv_list_create(wifi_card);
    lv_obj_set_pos(g_wifi_list, 0, 42);
    lv_obj_set_size(g_wifi_list, 436, 364);
    lv_obj_set_style_bg_color(g_wifi_list, lv_color_hex(0x141820), 0);

    /* Top-right panel: Ethernet (eth0) */
    lv_obj_t *eth_card = make_card(parent, 476, 90, 452, 240);
    lv_obj_remove_flag(eth_card, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *eth_title = lv_label_create(eth_card);
    lv_obj_set_pos(eth_title, 0, 0);
    lv_obj_set_style_text_font(eth_title, &lv_font_montserrat_20, 0);
    lv_label_set_text(eth_title, "Ethernet (eth0)");

    lv_obj_t *dhcp_lbl = lv_label_create(eth_card);
    lv_obj_set_pos(dhcp_lbl, 0, 36);
    lv_label_set_text(dhcp_lbl, "DHCP Mode:");

    g_eth_dhcp_sw = lv_switch_create(eth_card);
    lv_obj_set_pos(g_eth_dhcp_sw, 118, 32);
    if (g_cfg.eth_dhcp) lv_obj_add_state(g_eth_dhcp_sw, LV_STATE_CHECKED);
    lv_obj_add_event_cb(g_eth_dhcp_sw, eth_dhcp_sw_cb, LV_EVENT_VALUE_CHANGED, NULL);

    lv_obj_t *apply_btn = lv_button_create(eth_card);
    lv_obj_set_pos(apply_btn, 224, 28);
    lv_obj_set_size(apply_btn, 122, 34);
    lv_obj_add_event_cb(apply_btn, eth_apply_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *apply_lbl = lv_label_create(apply_btn);
    lv_label_set_text(apply_lbl, "Apply ETH");
    lv_obj_center(apply_lbl);

    lv_obj_t *l1 = lv_label_create(eth_card);
    lv_obj_set_pos(l1, 0, 76);
    lv_label_set_text(l1, "IP:");
    g_ta_ip = lv_textarea_create(eth_card);
    lv_obj_set_pos(g_ta_ip, 82, 70);
    lv_obj_set_size(g_ta_ip, 264, 34);
    lv_textarea_set_one_line(g_ta_ip, true);
    lv_textarea_set_text(g_ta_ip, g_cfg.eth_ip);
    if (g_cfg.eth_dhcp) lv_obj_add_state(g_ta_ip, LV_STATE_DISABLED);
    lv_obj_add_event_cb(g_ta_ip, ta_focus_cb, LV_EVENT_ALL, NULL);

    lv_obj_t *l2 = lv_label_create(eth_card);
    lv_obj_set_pos(l2, 0, 118);
    lv_label_set_text(l2, "Mask:");
    g_ta_mask = lv_textarea_create(eth_card);
    lv_obj_set_pos(g_ta_mask, 82, 112);
    lv_obj_set_size(g_ta_mask, 264, 34);
    lv_textarea_set_one_line(g_ta_mask, true);
    lv_textarea_set_text(g_ta_mask, g_cfg.eth_mask);
    if (g_cfg.eth_dhcp) lv_obj_add_state(g_ta_mask, LV_STATE_DISABLED);
    lv_obj_add_event_cb(g_ta_mask, ta_focus_cb, LV_EVENT_ALL, NULL);

    lv_obj_t *l3 = lv_label_create(eth_card);
    lv_obj_set_pos(l3, 0, 160);
    lv_label_set_text(l3, "Gateway:");
    g_ta_gw = lv_textarea_create(eth_card);
    lv_obj_set_pos(g_ta_gw, 82, 154);
    lv_obj_set_size(g_ta_gw, 264, 34);
    lv_textarea_set_one_line(g_ta_gw, true);
    lv_textarea_set_text(g_ta_gw, g_cfg.eth_gw);
    if (g_cfg.eth_dhcp) lv_obj_add_state(g_ta_gw, LV_STATE_DISABLED);
    lv_obj_add_event_cb(g_ta_gw, ta_focus_cb, LV_EVENT_ALL, NULL);

    /* Bottom-right independent panel: Network Ping Test */
    lv_obj_t *ping_card = make_card(parent, 476, 342, 452, 186);
    lv_obj_remove_flag(ping_card, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *ping_title = lv_label_create(ping_card);
    lv_obj_set_pos(ping_title, 0, 0);
    lv_obj_set_style_text_font(ping_title, &lv_font_montserrat_20, 0);
    lv_label_set_text(ping_title, "Network Ping Test");

    g_ta_ping = lv_textarea_create(ping_card);
    lv_obj_set_pos(g_ta_ping, 0, 36);
    lv_obj_set_size(g_ta_ping, 286, 38);
    lv_textarea_set_one_line(g_ta_ping, true);
    lv_textarea_set_text(g_ta_ping, "8.8.8.8");
    lv_obj_add_event_cb(g_ta_ping, ta_focus_cb, LV_EVENT_ALL, NULL);

    lv_obj_t *ping_btn = lv_button_create(ping_card);
    lv_obj_set_pos(ping_btn, 296, 36);
    lv_obj_set_size(ping_btn, 124, 38);
    lv_obj_set_style_bg_color(ping_btn, lv_color_hex(0x059669), 0);
    lv_obj_add_event_cb(ping_btn, ping_btn_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *ping_lbl = lv_label_create(ping_btn);
    lv_label_set_text(ping_lbl, "Ping Test");
    lv_obj_center(ping_lbl);

    g_msg_lbl = lv_label_create(ping_card);
    lv_obj_set_pos(g_msg_lbl, 0, 84);
    lv_obj_set_size(g_msg_lbl, 420, 74);
    lv_label_set_long_mode(g_msg_lbl, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_color(g_msg_lbl, lv_color_hex(0x6EE7B7), 0);
    lv_label_set_text(g_msg_lbl, "Ready");

    /* Shared keyboard for static IP inputs */
    g_kb = lv_keyboard_create(lv_screen_active());
    lv_obj_set_size(g_kb, 1024, 240);
    lv_obj_align(g_kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_mode(g_kb, LV_KEYBOARD_MODE_NUMBER);
    lv_obj_add_flag(g_kb, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(g_kb, kb_event_cb, LV_EVENT_ALL, NULL);

    /* Wi-Fi Password Modal */
    g_modal = lv_obj_create(lv_screen_active());
    lv_obj_set_size(g_modal, 1024, 600);
    lv_obj_set_style_bg_color(g_modal, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(g_modal, LV_OPA_80, 0);
    lv_obj_set_style_border_width(g_modal, 0, 0);
    lv_obj_add_flag(g_modal, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *box = lv_obj_create(g_modal);
    lv_obj_set_size(box, 520, 170);
    lv_obj_align(box, LV_ALIGN_TOP_MID, 0, 24);
    lv_obj_set_style_bg_color(box, lv_color_hex(0x1E2430), 0);

    g_modal_title = lv_label_create(box);
    lv_obj_set_pos(g_modal_title, 0, 0);
    lv_obj_set_style_text_font(g_modal_title, &lv_font_montserrat_20, 0);
    lv_label_set_text(g_modal_title, "Connect to Wi-Fi");

    g_modal_ta = lv_textarea_create(box);
    lv_obj_set_pos(g_modal_ta, 0, 38);
    lv_obj_set_size(g_modal_ta, 480, 42);
    lv_textarea_set_one_line(g_modal_ta, true);
    lv_textarea_set_password_mode(g_modal_ta, true);
    lv_textarea_set_placeholder_text(g_modal_ta, "Enter Wi-Fi password");

    lv_obj_t *ok_btn = lv_button_create(box);
    lv_obj_set_pos(ok_btn, 0, 94);
    lv_obj_set_size(ok_btn, 130, 40);
    lv_obj_add_event_cb(ok_btn, modal_connect_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *ok_l = lv_label_create(ok_btn);
    lv_label_set_text(ok_l, "Connect");
    lv_obj_center(ok_l);

    lv_obj_t *cancel_btn = lv_button_create(box);
    lv_obj_set_pos(cancel_btn, 150, 94);
    lv_obj_set_size(cancel_btn, 110, 40);
    lv_obj_set_style_bg_color(cancel_btn, lv_color_hex(0x4B5563), 0);
    lv_obj_add_event_cb(cancel_btn, modal_close_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *ca_l = lv_label_create(cancel_btn);
    lv_label_set_text(ca_l, "Cancel");
    lv_obj_center(ca_l);

    g_modal_kb = lv_keyboard_create(g_modal);
    lv_obj_set_size(g_modal_kb, 1024, 280);
    lv_obj_align(g_modal_kb, LV_ALIGN_BOTTOM_MID, 0, 0);

    ui_network_refresh_status();
}
