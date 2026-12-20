#include "card_common.h"
#include "app_fonts.h"
#include "ha_api.h"
#include "ui_dashboard.h"
#include <stdio.h>
#include <string.h>

static uint32_t hvac_mode_color(const char *mode) {
    if (strcmp(mode, "cool") == 0)     return 0x0284C7;
    if (strcmp(mode, "heat") == 0)     return 0xEA580C;
    if (strcmp(mode, "dry") == 0)      return 0xFACC15;
    if (strcmp(mode, "fan_only") == 0) return 0x059669;
    if (strcmp(mode, "heat_cool") == 0 || strcmp(mode, "auto") == 0) return 0x7C3AED;
    return 0x2A3242;
}

static const char *hvac_mode_label(const char *mode) {
    if (strcmp(mode, "cool") == 0)      return "制冷";
    if (strcmp(mode, "heat") == 0)      return "制热";
    if (strcmp(mode, "dry") == 0)       return "除湿";
    if (strcmp(mode, "fan_only") == 0)  return "送风";
    if (strcmp(mode, "off") == 0)       return "关闭";
    if (strcmp(mode, "auto") == 0)      return "自动";
    if (strcmp(mode, "heat_cool") == 0) return "冷暖";
    return mode;
}

static lv_obj_t *setup_cjk_dropdown(lv_obj_t *dd, int x, int y, int w, int h) {
    lv_obj_set_pos(dd, x, y);
    lv_obj_set_size(dd, w, h);
    lv_obj_set_style_text_font(dd, g_font_cjk_16, 0);
    /* LV_SYMBOL_DOWN lives in Montserrat, not in the CJK font */
    lv_obj_set_style_text_font(dd, &lv_font_montserrat_14, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(dd, lv_color_hex(0x252D3D), 0);
    lv_obj_set_style_border_color(dd, lv_color_hex(0x374151), 0);
    lv_obj_set_style_pad_hor(dd, 8, 0);
    lv_obj_remove_flag(dd, LV_OBJ_FLAG_PRESS_LOCK);
    lv_dropdown_set_text(dd, "");
    lv_obj_t *list = lv_dropdown_get_list(dd);
    if (list) lv_obj_set_style_text_font(list, g_font_cjk_16, 0);

    lv_obj_t *lbl = lv_label_create(lv_obj_get_parent(dd));
    lv_obj_set_style_text_font(lbl, g_font_cjk_16, 0);
    lv_obj_set_style_text_color(lbl, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_pos(lbl, x + 8, y + 9);
    lv_obj_set_width(lbl, w - 30);
    lv_label_set_long_mode(lbl, LV_LABEL_LONG_CLIP);
    lv_label_set_text(lbl, "--");
    lv_obj_remove_flag(lbl, LV_OBJ_FLAG_CLICKABLE);
    return lbl;
}

static void clim_temp_step_cb(lv_event_t *e) {
    if (ui_dashboard_get_edit_mode()) return;
    intptr_t packed = (intptr_t)lv_event_get_user_data(e);
    int delta = (packed & 1) ? 1 : -1;
    card_rt_t *rt = (card_rt_t *)(packed & ~(intptr_t)1);
    if (!rt) return;

    ha_climate_t cl;
    if (!ha_api_get_climate(rt->node->entity_id, &cl)) return;
    float cur = (cl.target_temp > -500.0f) ? cl.target_temp : 24.0f;
    float step = (cl.temp_step > 0.0f) ? cl.temp_step : 1.0f;
    float nxt = cur + delta * step;
    if (nxt < cl.min_temp) nxt = cl.min_temp;
    if (nxt > cl.max_temp) nxt = cl.max_temp;

    ha_api_set_climate_optimistic(rt->node->entity_id, NULL, nxt, NULL);
    ui_dashboard_refresh_states();

    char extra[64];
    snprintf(extra, sizeof(extra), "\"temperature\": %.1f", nxt);
    ha_api_call_service("climate", "set_temperature", rt->node->entity_id, extra);
}

static void clim_mode_dd_cb(lv_event_t *e) {
    if (ui_dashboard_get_edit_mode()) return;
    card_rt_t *rt = (card_rt_t *)lv_event_get_user_data(e);
    if (!rt || !rt->clim_mode_dd) return;

    uint32_t sel = lv_dropdown_get_selected(rt->clim_mode_dd);
    if ((int)sel < 0 || (int)sel >= rt->clim_mode_cnt) return;

    const char *mode = rt->clim_mode_names[sel];
    if (rt->clim_mode_lbl) lv_label_set_text(rt->clim_mode_lbl, hvac_mode_label(mode));
    ha_api_set_climate_optimistic(rt->node->entity_id, mode, -999.0f, NULL);
    ui_dashboard_refresh_states();

    char extra[64];
    snprintf(extra, sizeof(extra), "\"hvac_mode\": \"%s\"", mode);
    ha_api_call_service("climate", "set_hvac_mode", rt->node->entity_id, extra);
}

static void clim_fan_dd_cb(lv_event_t *e) {
    if (ui_dashboard_get_edit_mode()) return;
    card_rt_t *rt = (card_rt_t *)lv_event_get_user_data(e);
    if (!rt || !rt->clim_fan_dd) return;

    char fan[32] = "";
    lv_dropdown_get_selected_str(rt->clim_fan_dd, fan, sizeof(fan));
    if (!fan[0] || strcmp(fan, "--") == 0) return;

    if (rt->clim_fan_lbl) lv_label_set_text(rt->clim_fan_lbl, fan);
    ha_api_set_climate_optimistic(rt->node->entity_id, NULL, -999.0f, fan);
    char extra[80];
    snprintf(extra, sizeof(extra), "\"fan_mode\": \"%s\"", fan);
    ha_api_call_service("climate", "set_fan_mode", rt->node->entity_id, extra);
}

void card_climate_build(card_rt_t *rt, int rt_idx) {
    (void)rt_idx;
    dash_node_t *n = rt->node;
    lv_obj_t *card = rt->card_obj;
    lv_obj_set_style_pad_ver(card, 6, 0);
    lv_obj_set_style_pad_hor(card, 8, 0);

    int inner_w = rt->pw - 16;

    /* 1. Centered Title + Top-Right Sensor Temp */
    lv_obj_t *tlbl = lv_label_create(card);
    lv_obj_set_pos(tlbl, 26, 2);
    lv_obj_set_width(tlbl, inner_w - 52);
    lv_obj_set_style_text_align(tlbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(tlbl, g_font_cjk_16, 0);
    lv_obj_set_style_text_color(tlbl, lv_color_hex(0xE5E7EB), 0);
    lv_label_set_long_mode(tlbl, LV_LABEL_LONG_DOT);
    lv_label_set_text(tlbl, n->title);

    rt->clim_cur_lbl = lv_label_create(card);
    lv_obj_set_style_text_font(rt->clim_cur_lbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(rt->clim_cur_lbl, lv_color_hex(0x9CA3AF), 0);
    lv_label_set_text(rt->clim_cur_lbl, "--");
    lv_obj_align(rt->clim_cur_lbl, LV_ALIGN_TOP_RIGHT, 0, 4);

    /* 2. Target Temp Row: [-]  26°  [+] */
    lv_obj_t *bm = lv_button_create(card);
    lv_obj_set_pos(bm, 0, 32);
    lv_obj_set_size(bm, 36, 34);
    lv_obj_set_style_radius(bm, 8, 0);
    lv_obj_set_style_bg_color(bm, lv_color_hex(0x252D3D), 0);
    lv_obj_remove_flag(bm, LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_add_event_cb(bm, clim_temp_step_cb, LV_EVENT_CLICKED, (void *)((intptr_t)rt | 0));
    lv_obj_t *lm = lv_label_create(bm);
    lv_label_set_text(lm, "-");
    lv_obj_center(lm);

    rt->state_lbl = lv_label_create(card);
    lv_obj_set_pos(rt->state_lbl, 38, 35);
    lv_obj_set_width(rt->state_lbl, inner_w - 76);
    lv_obj_set_style_text_align(rt->state_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(rt->state_lbl, g_font_cjk_24, 0);
    lv_obj_set_style_text_color(rt->state_lbl, lv_color_hex(0x9CA3AF), 0);
    lv_label_set_text(rt->state_lbl, "--");

    lv_obj_t *bp = lv_button_create(card);
    lv_obj_set_pos(bp, inner_w - 36, 32);
    lv_obj_set_size(bp, 36, 34);
    lv_obj_set_style_radius(bp, 8, 0);
    lv_obj_set_style_bg_color(bp, lv_color_hex(0x252D3D), 0);
    lv_obj_remove_flag(bp, LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_add_event_cb(bp, clim_temp_step_cb, LV_EVENT_CLICKED, (void *)((intptr_t)rt | 1));
    lv_obj_t *lp = lv_label_create(bp);
    lv_label_set_text(lp, "+");
    lv_obj_center(lp);

    /* 3. Mode & Fan Dropdowns side by side */
    int dd_w = (inner_w - 6) / 2;
    rt->clim_mode_dd = lv_dropdown_create(card);
    rt->clim_mode_lbl = setup_cjk_dropdown(rt->clim_mode_dd, 0, 76, dd_w, 36);
    const char *def_modes[5] = {"cool", "heat", "dry", "fan_only", "off"};
    rt->clim_mode_cnt = 5;
    for (int i = 0; i < 5; i++) {
        snprintf(rt->clim_mode_names[i], sizeof(rt->clim_mode_names[i]), "%s", def_modes[i]);
    }
    lv_dropdown_set_options(rt->clim_mode_dd, "制冷\n制热\n除湿\n送风\n关闭");
    lv_obj_add_event_cb(rt->clim_mode_dd, clim_mode_dd_cb, LV_EVENT_VALUE_CHANGED, rt);

    rt->clim_fan_dd = lv_dropdown_create(card);
    rt->clim_fan_lbl = setup_cjk_dropdown(rt->clim_fan_dd, dd_w + 6, 76, inner_w - dd_w - 6, 36);
    lv_dropdown_set_options(rt->clim_fan_dd, "--");
    lv_obj_add_event_cb(rt->clim_fan_dd, clim_fan_dd_cb, LV_EVENT_VALUE_CHANGED, rt);
}

void card_climate_click(card_rt_t *rt) {
    ha_climate_t cl;
    if (!ha_api_get_climate(rt->node->entity_id, &cl)) return;
    bool is_off = (strcmp(cl.state, "off") == 0);
    if (is_off) {
        const char *on_mode = rt->clim_last_on_mode[0] ? rt->clim_last_on_mode : "cool";
        ha_api_set_climate_optimistic(rt->node->entity_id, on_mode, -999.0f, NULL);
        ui_dashboard_refresh_states();
        ha_api_call_service("climate", "turn_on", rt->node->entity_id, NULL);
    } else {
        snprintf(rt->clim_last_on_mode, sizeof(rt->clim_last_on_mode), "%s", cl.state);
        ha_api_set_climate_optimistic(rt->node->entity_id, "off", -999.0f, NULL);
        ui_dashboard_refresh_states();
        ha_api_call_service("climate", "turn_off", rt->node->entity_id, NULL);
    }
}

void card_climate_update(card_rt_t *rt) {
    ha_climate_t cl;
    if (!ha_api_get_climate(rt->node->entity_id, &cl)) return;

    bool active = (strcmp(cl.state, "off") != 0 && strcmp(cl.state, "unavailable") != 0);
    if (active) {
        snprintf(rt->clim_last_on_mode, sizeof(rt->clim_last_on_mode), "%s", cl.state);
    }
    if (!ui_dashboard_get_edit_mode()) {
        lv_obj_set_style_border_color(rt->card_obj, lv_color_hex(hvac_mode_color(cl.state)), 0);
        lv_obj_set_style_border_width(rt->card_obj, active ? 2 : 1, 0);
    }

    if (cl.current_temp > -500.0f) {
        lv_label_set_text_fmt(rt->clim_cur_lbl, "%.0f°", cl.current_temp);
    } else {
        lv_label_set_text(rt->clim_cur_lbl, "--");
    }

    if (cl.target_temp > -500.0f) {
        lv_label_set_text_fmt(rt->state_lbl, "%.0f°", cl.target_temp);
        lv_obj_set_style_text_color(rt->state_lbl, lv_color_hex(active ? 0xF9FAFB : 0x9CA3AF), 0);
    } else {
        lv_label_set_text(rt->state_lbl, "--");
        lv_obj_set_style_text_color(rt->state_lbl, lv_color_hex(0x6B7280), 0);
    }

    if (cl.hvac_mode_count > 0 && !lv_dropdown_is_open(rt->clim_mode_dd)) {
        char opts[192] = "";
        size_t off = 0;
        int sel_idx = 0;
        for (int i = 0; i < cl.hvac_mode_count && i < 6; i++) {
            snprintf(rt->clim_mode_names[i], sizeof(rt->clim_mode_names[i]), "%s", cl.hvac_modes[i]);
            off += (size_t)snprintf(opts + off, sizeof(opts) - off, "%s%s",
                                    (i > 0) ? "\n" : "", hvac_mode_label(cl.hvac_modes[i]));
            if (strcmp(cl.hvac_modes[i], cl.state) == 0) sel_idx = i;
        }
        rt->clim_mode_cnt = (cl.hvac_mode_count < 6) ? cl.hvac_mode_count : 6;
        uint32_t msig = (uint32_t)rt->clim_mode_cnt * 131U + (uint32_t)sel_idx;
        for (const char *p = opts; *p; p++) msig = msig * 31U + (unsigned char)*p;
        if (msig != rt->last_mode_sig) {
            rt->last_mode_sig = msig;
            lv_dropdown_set_options(rt->clim_mode_dd, opts);
            lv_dropdown_set_selected(rt->clim_mode_dd, (uint32_t)sel_idx);
            if (rt->clim_mode_lbl) lv_label_set_text(rt->clim_mode_lbl, hvac_mode_label(cl.state));
        }
    }

    if (cl.fan_mode_count > 0 && !lv_dropdown_is_open(rt->clim_fan_dd)) {
        char opts[192] = "";
        size_t off = 0;
        int sel_idx = 0;
        for (int i = 0; i < cl.fan_mode_count; i++) {
            off += (size_t)snprintf(opts + off, sizeof(opts) - off, "%s%s",
                                    (i > 0) ? "\n" : "", cl.fan_modes[i]);
            if (strcmp(cl.fan_modes[i], cl.fan_mode) == 0) sel_idx = i;
        }
        uint32_t sig = (uint32_t)cl.fan_mode_count * 131U + (uint32_t)sel_idx;
        for (const char *p = opts; *p; p++) sig = sig * 31U + (unsigned char)*p;
        if (sig != rt->last_hist_sig) {
            rt->last_hist_sig = sig;
            lv_dropdown_set_options(rt->clim_fan_dd, opts);
            lv_dropdown_set_selected(rt->clim_fan_dd, (uint32_t)sel_idx);
            if (rt->clim_fan_lbl) lv_label_set_text(rt->clim_fan_lbl, cl.fan_mode[0] ? cl.fan_mode : "--");
        }
    }
}
