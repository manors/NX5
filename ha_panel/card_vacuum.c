#include "card_common.h"
#include "app_fonts.h"
#include "ha_api.h"
#include "mdi_icons.h"
#include "ui_dashboard.h"
#include <stdio.h>
#include <string.h>

static uint32_t vacuum_state_color(const char *st) {
    if (strcmp(st, "cleaning") == 0)  return 0x10B981;
    if (strcmp(st, "returning") == 0) return 0x38BDF8;
    if (strcmp(st, "docked") == 0)    return 0x60A5FA;
    if (strcmp(st, "paused") == 0)    return 0xF59E0B;
    if (strcmp(st, "error") == 0)     return 0xEF4444;
    return 0x6B7280;
}

static void vacuum_action_cb(lv_event_t *e) {
    if (ui_dashboard_get_edit_mode()) return;
    intptr_t packed = (intptr_t)lv_event_get_user_data(e);
    int act = (int)(packed & 0x3);
    card_rt_t *rt = (card_rt_t *)(packed & ~(intptr_t)0x3);
    if (!rt) return;

    ha_entity_t ent;
    bool has = ha_api_get_entity(rt->node->entity_id, &ent);

    if (act == 0) {
        const char *next = (has && strcmp(ent.state, "cleaning") == 0) ? "paused" : "cleaning";
        ha_api_set_optimistic_state(rt->node->entity_id, next);
        ui_dashboard_refresh_states();
        ha_api_call_service("vacuum", "start_pause", rt->node->entity_id, NULL);
    } else if (act == 1) {
        ha_api_set_optimistic_state(rt->node->entity_id, "idle");
        ui_dashboard_refresh_states();
        ha_api_call_service("vacuum", "stop", rt->node->entity_id, NULL);
    } else {
        ha_api_set_optimistic_state(rt->node->entity_id, "returning");
        ui_dashboard_refresh_states();
        ha_api_call_service("vacuum", "return_to_base", rt->node->entity_id, NULL);
    }
}

void card_vacuum_build(card_rt_t *rt) {
    dash_node_t *n = rt->node;
    lv_obj_t *card = rt->card_obj;
    lv_obj_set_style_pad_ver(card, 14, 0);
    lv_obj_set_style_pad_hor(card, 18, 0);

    int inner_w = rt->pw - 36;

    /* 1. Header Row: icon + title + state */
    char icon_utf8[8];
    mdi_get_utf8(n->icon[0] ? n->icon : "mdi:robot-vacuum", icon_utf8, sizeof(icon_utf8));
    rt->icon_lbl = lv_label_create(card);
    lv_obj_set_pos(rt->icon_lbl, 0, 2);
    lv_obj_set_style_text_font(rt->icon_lbl, g_font_mdi_28, 0);
    lv_obj_set_style_text_color(rt->icon_lbl, lv_color_hex(0x6B7280), 0);
    lv_label_set_text(rt->icon_lbl, icon_utf8);

    lv_obj_t *tlbl = lv_label_create(card);
    lv_obj_set_pos(tlbl, 38, 6);
    lv_obj_set_width(tlbl, inner_w - 180);
    lv_obj_set_style_text_font(tlbl, g_font_cjk_24, 0);
    lv_obj_set_style_text_color(tlbl, lv_color_hex(0xE5E7EB), 0);
    lv_label_set_long_mode(tlbl, LV_LABEL_LONG_DOT);
    lv_label_set_text(tlbl, n->title);

    rt->state_lbl = lv_label_create(card);
    lv_obj_set_style_text_font(rt->state_lbl, g_font_cjk_16, 0);
    lv_obj_set_style_text_color(rt->state_lbl, lv_color_hex(0x9CA3AF), 0);
    lv_label_set_text(rt->state_lbl, "--");
    lv_obj_align(rt->state_lbl, LV_ALIGN_TOP_RIGHT, 0, 10);

    /* 2. Action Buttons: Start/Pause, Stop, Return Home */
    const char *icons[3] = {"mdi:play-pause", "mdi:stop", "mdi:home"};
    const char *labels[3] = {"Start / Pause", "Stop", "Home"};
    int gap = 14;
    int bw = (inner_w - 2 * gap) / 3;
    int bh = (rt->ph >= 160) ? 54 : 42;
    int by = rt->ph - 28 - bh;

    for (int i = 0; i < 3; i++) {
        lv_obj_t *b = lv_button_create(card);
        lv_obj_set_pos(b, i * (bw + gap), by);
        lv_obj_set_size(b, bw, bh);
        lv_obj_set_style_radius(b, 10, 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(0x252D3D), 0);
        lv_obj_remove_flag(b, LV_OBJ_FLAG_PRESS_LOCK);
        lv_obj_add_event_cb(b, vacuum_action_cb, LV_EVENT_CLICKED,
                            (void *)((intptr_t)rt | (intptr_t)i));

        lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(b, 8, 0);

        char mu[8];
        mdi_get_utf8(icons[i], mu, sizeof(mu));
        lv_obj_t *ml = lv_label_create(b);
        lv_obj_set_style_text_font(ml, g_font_mdi_24, 0);
        lv_label_set_text(ml, mu);

        if (bw >= 140) {
            lv_obj_t *tl = lv_label_create(b);
            lv_label_set_text(tl, labels[i]);
        }
    }
}

void card_vacuum_update(card_rt_t *rt) {
    ha_entity_t ent;
    if (!ha_api_get_entity(rt->node->entity_id, &ent)) return;

    uint32_t col = vacuum_state_color(ent.state);
    lv_obj_set_style_text_color(rt->icon_lbl, lv_color_hex(col), 0);
    if (!ui_dashboard_get_edit_mode()) {
        bool active = (strcmp(ent.state, "cleaning") == 0 || strcmp(ent.state, "returning") == 0 ||
                       strcmp(ent.state, "paused") == 0);
        lv_obj_set_style_border_color(rt->card_obj, lv_color_hex(active ? col : 0x2A3242), 0);
    }

    if (ent.position >= 0) {
        lv_label_set_text_fmt(rt->state_lbl, "%s · %d%%", ent.state, ent.position);
    } else {
        lv_label_set_text(rt->state_lbl, ent.state);
    }
    lv_obj_set_style_text_color(rt->state_lbl, lv_color_hex(col), 0);
}
