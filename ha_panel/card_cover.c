#include "card_common.h"
#include "app_fonts.h"
#include "ha_api.h"
#include "mdi_icons.h"
#include "ui_dashboard.h"
#include <stdio.h>
#include <string.h>

static void cover_slider_cb(lv_event_t *e) {
    if (ui_dashboard_get_edit_mode()) return;
    card_rt_t *rt = (card_rt_t *)lv_event_get_user_data(e);
    if (!rt || !rt->slider) return;
    lv_event_code_t code = lv_event_get_code(e);
    int val = lv_slider_get_value(rt->slider);

    if (code == LV_EVENT_PRESSING || code == LV_EVENT_VALUE_CHANGED) {
        rt->slider_dragging = true;
        lv_label_set_text_fmt(rt->state_lbl, "%d%%", val);
    } else if (code == LV_EVENT_RELEASED) {
        rt->slider_dragging = false;
        ha_api_set_cover_optimistic(rt->node->entity_id, (val > 0) ? "open" : "closed", val);
        ui_dashboard_refresh_states();

        char extra[64];
        snprintf(extra, sizeof(extra), "\"position\": %d", val);
        ha_api_call_service("cover", "set_cover_position", rt->node->entity_id, extra);
    }
}

static void cover_action_cb(lv_event_t *e) {
    if (ui_dashboard_get_edit_mode()) return;
    intptr_t packed = (intptr_t)lv_event_get_user_data(e);
    int act = (int)(packed & 0x3);
    card_rt_t *rt = (card_rt_t *)(packed & ~(intptr_t)0x3);
    if (!rt) return;

    if (act == 0) {
        ha_api_set_cover_optimistic(rt->node->entity_id, "open", 100);
        ui_dashboard_refresh_states();
        ha_api_call_service("cover", "open_cover", rt->node->entity_id, NULL);
    } else if (act == 1) {
        ha_api_call_service("cover", "stop_cover", rt->node->entity_id, NULL);
    } else {
        ha_api_set_cover_optimistic(rt->node->entity_id, "closed", 0);
        ui_dashboard_refresh_states();
        ha_api_call_service("cover", "close_cover", rt->node->entity_id, NULL);
    }
}

void card_cover_build(card_rt_t *rt) {
    dash_node_t *n = rt->node;
    lv_obj_t *card = rt->card_obj;
    lv_obj_set_style_pad_ver(card, 14, 0);
    lv_obj_set_style_pad_hor(card, 16, 0);

    int inner_w = rt->pw - 32;

    /* 1. Header Row: icon + title + state/position */
    char icon_utf8[8];
    mdi_get_utf8(n->icon[0] ? n->icon : "mdi:curtains", icon_utf8, sizeof(icon_utf8));
    rt->icon_lbl = lv_label_create(card);
    lv_obj_set_pos(rt->icon_lbl, 0, 0);
    lv_obj_set_style_text_font(rt->icon_lbl, g_font_mdi_28, 0);
    lv_obj_set_style_text_color(rt->icon_lbl, lv_color_hex(0x6B7280), 0);
    lv_label_set_text(rt->icon_lbl, icon_utf8);

    lv_obj_t *tlbl = lv_label_create(card);
    lv_obj_set_pos(tlbl, 36, 4);
    lv_obj_set_width(tlbl, inner_w - 140);
    lv_obj_set_style_text_font(tlbl, g_font_cjk_24, 0);
    lv_obj_set_style_text_color(tlbl, lv_color_hex(0xE5E7EB), 0);
    lv_label_set_long_mode(tlbl, LV_LABEL_LONG_DOT);
    lv_label_set_text(tlbl, n->title);

    rt->state_lbl = lv_label_create(card);
    lv_obj_set_style_text_font(rt->state_lbl, g_font_cjk_16, 0);
    lv_obj_set_style_text_color(rt->state_lbl, lv_color_hex(0x9CA3AF), 0);
    lv_label_set_text(rt->state_lbl, "--");
    lv_obj_align(rt->state_lbl, LV_ALIGN_TOP_RIGHT, 0, 8);

    /* 2. Position Slider */
    rt->slider = lv_slider_create(card);
    lv_obj_set_pos(rt->slider, 4, (rt->ph >= 200) ? 74 : 52);
    lv_obj_set_size(rt->slider, inner_w - 8, 22);
    lv_slider_set_range(rt->slider, 0, 100);
    lv_obj_set_style_bg_color(rt->slider, lv_color_hex(0x252D3D), LV_PART_MAIN);
    lv_obj_set_style_bg_color(rt->slider, lv_color_hex(0x38BDF8), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(rt->slider, lv_color_hex(0xF9FAFB), LV_PART_KNOB);
    lv_obj_add_event_cb(rt->slider, cover_slider_cb, LV_EVENT_PRESSING, rt);
    lv_obj_add_event_cb(rt->slider, cover_slider_cb, LV_EVENT_VALUE_CHANGED, rt);
    lv_obj_add_event_cb(rt->slider, cover_slider_cb, LV_EVENT_RELEASED, rt);

    /* 3. Bottom Action Buttons: Open / Stop / Close */
    const char *icons[3] = {"mdi:arrow-expand-horizontal", "mdi:stop", "mdi:arrow-collapse-horizontal"};
    int gap = 12;
    int bw = (inner_w - 2 * gap) / 3;
    int bh = (rt->ph >= 200) ? 54 : 40;
    int by = rt->ph - 28 - bh;
    for (int i = 0; i < 3; i++) {
        lv_obj_t *b = lv_button_create(card);
        lv_obj_set_pos(b, i * (bw + gap), by);
        lv_obj_set_size(b, bw, bh);
        lv_obj_set_style_radius(b, 10, 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(0x252D3D), 0);
        lv_obj_remove_flag(b, LV_OBJ_FLAG_PRESS_LOCK);
        lv_obj_add_event_cb(b, cover_action_cb, LV_EVENT_CLICKED,
                            (void *)((intptr_t)rt | (intptr_t)i));
        char mu[8];
        mdi_get_utf8(icons[i], mu, sizeof(mu));
        lv_obj_t *ml = lv_label_create(b);
        lv_obj_set_style_text_font(ml, g_font_mdi_28, 0);
        lv_label_set_text(ml, mu);
        lv_obj_center(ml);
    }
}

void card_cover_update(card_rt_t *rt) {
    ha_entity_t ent;
    if (!ha_api_get_entity(rt->node->entity_id, &ent)) return;

    bool is_open = (strcmp(ent.state, "open") == 0 || strcmp(ent.state, "opening") == 0);
    if (!ui_dashboard_get_edit_mode()) {
        lv_obj_set_style_border_color(rt->card_obj,
                                      lv_color_hex(is_open ? 0x38BDF8 : 0x2A3242), 0);
    }

    char icon_utf8[8];
    mdi_get_utf8(is_open ? "mdi:curtains" : "mdi:curtains-closed", icon_utf8, sizeof(icon_utf8));
    lv_label_set_text(rt->icon_lbl, icon_utf8);
    lv_obj_set_style_text_color(rt->icon_lbl, lv_color_hex(is_open ? 0x38BDF8 : 0x6B7280), 0);

    if (!rt->slider_dragging) {
        if (ent.position >= 0) {
            lv_slider_set_value(rt->slider, ent.position, LV_ANIM_OFF);
            lv_label_set_text_fmt(rt->state_lbl, "%s · %d%%",
                                  is_open ? "Open" : "Closed", ent.position);
        } else {
            lv_label_set_text(rt->state_lbl, ent.state);
        }
    }
}
