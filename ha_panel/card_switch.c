#include "card_common.h"
#include "app_fonts.h"
#include "ha_api.h"
#include "mdi_icons.h"
#include "ui_dashboard.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint32_t card_parse_hex_color(const char *s, uint32_t def) {
    if (!s || !s[0]) return def;
    if (s[0] == '#') s++;
    char *end = NULL;
    unsigned long v = strtoul(s, &end, 16);
    if (end == s) return def;
    return (uint32_t)v;
}

static void light_slider_cb(lv_event_t *e) {
    card_rt_t *rt = (card_rt_t *)lv_event_get_user_data(e);
    if (!rt || !rt->node || !rt->slider) return;
    dash_node_t *c = rt->node;
    lv_event_code_t code = lv_event_get_code(e);
    int pct = lv_slider_get_value(rt->slider);

    if (code == LV_EVENT_PRESSING) {
        rt->slider_dragging = true;
        lv_label_set_text_fmt(rt->state_lbl, "ON  %d%%", pct);
    } else if (code == LV_EVENT_RELEASED) {
        rt->slider_dragging = false;
        if (ui_dashboard_get_edit_mode()) return;
        ha_api_set_optimistic_state(c->entity_id, pct <= 0 ? "off" : "on");
        ui_dashboard_refresh_states();
        if (pct <= 0) {
            ha_api_call_service("light", "turn_off", c->entity_id, NULL);
        } else {
            char extra[48];
            snprintf(extra, sizeof(extra), "\"brightness_pct\":%d", pct);
            ha_api_call_service("light", "turn_on", c->entity_id, extra);
        }
    }
}

void card_switch_build(card_rt_t *rt, int rt_idx) {
    (void)rt_idx;
    dash_node_t *n = rt->node;
    lv_obj_t *card = rt->card_obj;
    bool compact = (rt->ph < 90);

    char icon_utf8[8];
    mdi_get_utf8(n->icon, icon_utf8, sizeof(icon_utf8));

    rt->icon_lbl = lv_label_create(card);
    lv_obj_set_style_text_font(rt->icon_lbl, g_font_mdi_28, 0);
    lv_obj_set_style_text_color(rt->icon_lbl, lv_color_hex(0x6B7280), 0);
    lv_label_set_text(rt->icon_lbl, icon_utf8);

    lv_obj_t *tlbl = lv_label_create(card);
    lv_obj_set_style_text_font(tlbl, g_font_cjk_16, 0);
    lv_obj_set_style_text_color(tlbl, lv_color_hex(0xE5E7EB), 0);
    lv_label_set_text(tlbl, n->title);
    lv_label_set_long_mode(tlbl, LV_LABEL_LONG_DOT);

    rt->state_lbl = lv_label_create(card);
    lv_obj_set_style_text_color(rt->state_lbl, lv_color_hex(0x6B7280), 0);
    lv_label_set_text(rt->state_lbl, strcmp(n->type, "button") == 0 ? "Press" : "--");

    if (compact) {
        lv_obj_set_style_pad_ver(card, 4, 0);
        lv_obj_set_style_pad_hor(card, 10, 0);
        lv_obj_set_style_pad_column(card, 8, 0);
        lv_obj_set_flex_flow(card, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_flex_grow(tlbl, 1);
        lv_obj_set_style_pad_top(tlbl, 4, 0);
        lv_obj_set_style_text_font(rt->state_lbl, g_font_cjk_16, 0);
        lv_obj_set_style_pad_top(rt->state_lbl, 4, 0);
    } else {
        lv_obj_set_pos(rt->icon_lbl, 0, 0);
        lv_obj_set_pos(tlbl, 34, 4);
        lv_obj_set_width(tlbl, rt->pw - 56);
        lv_obj_set_style_text_font(rt->state_lbl, g_font_cjk_16, 0);
        lv_obj_set_pos(rt->state_lbl, 2, (rt->ph >= 160) ? 46 : 38);

        if (strcmp(n->type, "light") == 0 && n->dimmable && rt->ph >= 160) {
            rt->slider = lv_slider_create(card);
            lv_obj_set_size(rt->slider, rt->pw - 28, 16);
            lv_obj_align(rt->slider, LV_ALIGN_BOTTOM_MID, 0, -4);
            lv_slider_set_range(rt->slider, 0, 100);
            lv_obj_add_event_cb(rt->slider, light_slider_cb, LV_EVENT_PRESSING, rt);
            lv_obj_add_event_cb(rt->slider, light_slider_cb, LV_EVENT_RELEASED, rt);
        }
    }
}

void card_switch_click(card_rt_t *rt) {
    dash_node_t *c = rt->node;
    if (strcmp(c->type, "light") == 0 || strcmp(c->type, "switch") == 0) {
        ha_entity_t ent;
        bool was_on = (ha_api_get_entity(c->entity_id, &ent) && strcmp(ent.state, "on") == 0);
        ha_api_set_optimistic_state(c->entity_id, was_on ? "off" : "on");
        ui_dashboard_refresh_states();
        ha_api_call_service("homeassistant", "toggle", c->entity_id, NULL);
    } else if (strcmp(c->type, "button") == 0) {
        if (strncmp(c->entity_id, "script.", 7) == 0) {
            ha_api_call_service("script", "turn_on", c->entity_id, NULL);
        } else if (strncmp(c->entity_id, "scene.", 6) == 0) {
            ha_api_call_service("scene", "turn_on", c->entity_id, NULL);
        } else {
            ha_api_call_service("button", "press", c->entity_id, NULL);
        }
        lv_label_set_text(rt->state_lbl, "Triggered");
    }
}

void card_switch_update(card_rt_t *rt) {
    dash_node_t *c = rt->node;
    ha_entity_t ent;
    if (!ha_api_get_entity(c->entity_id, &ent)) return;

    bool is_on = (strcmp(ent.state, "on") == 0);
    bool edit = ui_dashboard_get_edit_mode();

    if (strcmp(c->type, "light") == 0) {
        if (is_on && c->dimmable && ent.brightness >= 0) {
            int pct = (ent.brightness * 100 + 127) / 255;
            lv_label_set_text_fmt(rt->state_lbl, "ON  %d%%", pct);
            if (rt->slider && !rt->slider_dragging) {
                lv_slider_set_value(rt->slider, pct, LV_ANIM_OFF);
            }
        } else {
            lv_label_set_text(rt->state_lbl, is_on ? "ON" : "OFF");
            if (rt->slider && !rt->slider_dragging) {
                lv_slider_set_value(rt->slider, is_on ? 100 : 0, LV_ANIM_OFF);
            }
        }
        lv_obj_set_style_bg_color(rt->card_obj, lv_color_hex(is_on ? 0x222B3A : 0x1D232F), 0);
        if (!edit) {
            lv_obj_set_style_border_color(rt->card_obj, lv_color_hex(is_on ? 0x3B475E : 0x2A3242), 0);
        }
        lv_obj_set_style_text_color(rt->icon_lbl, lv_color_hex(is_on ? 0xFBBF24 : 0x4B5563), 0);
        lv_obj_set_style_text_color(rt->state_lbl, lv_color_hex(is_on ? 0xE5E7EB : 0x6B7280), 0);
    } else if (strcmp(c->type, "switch") == 0) {
        lv_label_set_text(rt->state_lbl, is_on ? "ON" : "OFF");
        lv_obj_set_style_bg_color(rt->card_obj, lv_color_hex(is_on ? 0x222B3A : 0x1D232F), 0);
        if (!edit) {
            lv_obj_set_style_border_color(rt->card_obj, lv_color_hex(is_on ? 0x3B475E : 0x2A3242), 0);
        }
        lv_obj_set_style_text_color(rt->icon_lbl, lv_color_hex(is_on ? 0x10B981 : 0x4B5563), 0);
        lv_obj_set_style_text_color(rt->state_lbl, lv_color_hex(is_on ? 0xE5E7EB : 0x6B7280), 0);
    }
}
