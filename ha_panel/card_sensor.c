#include "card_common.h"
#include "app_fonts.h"
#include "ha_api.h"
#include "mdi_icons.h"
#include <stdio.h>
#include <string.h>

static void chart_fill_draw_cb(lv_event_t *e) {
    card_rt_t *rt = (card_rt_t *)lv_event_get_user_data(e);
    if (!rt || !rt->chart || !rt->chart_ser) return;
    lv_layer_t *layer = lv_event_get_layer(e);
    if (!layer) return;

    uint32_t cnt = lv_chart_get_point_count(rt->chart);
    if (cnt < 2) return;

    lv_area_t coords;
    lv_obj_get_coords(rt->chart, &coords);
    int32_t bottom_y = coords.y2;
    uint32_t col = card_parse_hex_color(rt->node->chart_color, 0x38BDF8);

    lv_draw_triangle_dsc_t tri;
    lv_draw_triangle_dsc_init(&tri);
    tri.bg_color = lv_color_hex(col);
    tri.bg_opa = 64;

    lv_point_t p0, p1;
    lv_chart_get_point_pos_by_id(rt->chart, rt->chart_ser, 0, &p0);
    for (uint32_t i = 1; i < cnt; i++) {
        lv_chart_get_point_pos_by_id(rt->chart, rt->chart_ser, i, &p1);
        int32_t x0 = coords.x1 + p0.x;
        int32_t y0 = coords.y1 + p0.y;
        int32_t x1 = coords.x1 + p1.x;
        int32_t y1 = coords.y1 + p1.y;

        tri.p[0].x = (lv_value_precise_t)x0; tri.p[0].y = (lv_value_precise_t)y0;
        tri.p[1].x = (lv_value_precise_t)x1; tri.p[1].y = (lv_value_precise_t)y1;
        tri.p[2].x = (lv_value_precise_t)x1; tri.p[2].y = (lv_value_precise_t)bottom_y;
        lv_draw_triangle(layer, &tri);

        tri.p[0].x = (lv_value_precise_t)x0; tri.p[0].y = (lv_value_precise_t)y0;
        tri.p[1].x = (lv_value_precise_t)x1; tri.p[1].y = (lv_value_precise_t)bottom_y;
        tri.p[2].x = (lv_value_precise_t)x0; tri.p[2].y = (lv_value_precise_t)bottom_y;
        lv_draw_triangle(layer, &tri);

        p0 = p1;
    }
}

void card_sensor_build(card_rt_t *rt) {
    dash_node_t *n = rt->node;
    lv_obj_t *card = rt->card_obj;

    char icon_utf8[8];
    mdi_get_utf8(n->icon, icon_utf8, sizeof(icon_utf8));

    uint32_t col_row1 = card_parse_hex_color(n->title_color, 0x9CA3AF);
    uint32_t col_row2 = card_parse_hex_color(n->value_color, 0xF3F4F6);
    uint32_t col_row3 = card_parse_hex_color(n->chart_color, 0x38BDF8);

    if (strcmp(n->sensor_layout, "single") == 0) {
        lv_obj_set_style_pad_ver(card, 4, 0);
        lv_obj_set_style_pad_hor(card, 10, 0);
        lv_obj_set_style_pad_column(card, 8, 0);
        lv_obj_set_flex_flow(card, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

        rt->icon_lbl = lv_label_create(card);
        lv_obj_set_style_text_font(rt->icon_lbl, g_font_mdi_28, 0);
        lv_obj_set_style_text_color(rt->icon_lbl, lv_color_hex(col_row1), 0);
        lv_label_set_text(rt->icon_lbl, icon_utf8);

        lv_obj_t *tlbl = lv_label_create(card);
        lv_obj_set_style_text_font(tlbl, g_font_cjk_16, 0);
        lv_obj_set_style_text_color(tlbl, lv_color_hex(col_row1), 0);
        lv_obj_set_style_pad_top(tlbl, 4, 0);
        lv_label_set_text(tlbl, n->title);
        lv_label_set_long_mode(tlbl, LV_LABEL_LONG_DOT);
        lv_obj_set_flex_grow(tlbl, 1);

        rt->state_lbl = lv_label_create(card);
        lv_obj_set_style_text_font(rt->state_lbl, g_font_cjk_16, 0);
        lv_obj_set_style_text_color(rt->state_lbl, lv_color_hex(col_row2), 0);
        lv_obj_set_style_pad_top(rt->state_lbl, 4, 0);
        lv_label_set_text(rt->state_lbl, "--");
        return;
    }

    /* Multi-row sensor card: 1) Icon+Name, 2) Value+Unit, 3) Optional History Curve */
    lv_obj_set_style_pad_ver(card, 8, 0);
    lv_obj_set_style_pad_hor(card, 10, 0);
    lv_obj_set_style_pad_row(card, 4, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);

    lv_obj_t *row1 = lv_obj_create(card);
    lv_obj_set_size(row1, LV_PCT(100), 26);
    lv_obj_set_style_bg_opa(row1, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row1, 0, 0);
    lv_obj_set_style_pad_all(row1, 0, 0);
    lv_obj_set_style_pad_column(row1, 6, 0);
    lv_obj_set_flex_flow(row1, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row1, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(row1, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

    rt->icon_lbl = lv_label_create(row1);
    lv_obj_set_style_text_font(rt->icon_lbl, g_font_mdi_24, 0);
    lv_obj_set_style_text_color(rt->icon_lbl, lv_color_hex(col_row1), 0);
    lv_label_set_text(rt->icon_lbl, icon_utf8);

    lv_obj_t *tlbl = lv_label_create(row1);
    lv_obj_set_style_text_font(tlbl, g_font_cjk_16, 0);
    lv_obj_set_style_text_color(tlbl, lv_color_hex(col_row1), 0);
    lv_obj_set_style_pad_top(tlbl, 3, 0);
    lv_label_set_text(tlbl, n->title);
    lv_label_set_long_mode(tlbl, LV_LABEL_LONG_DOT);
    lv_obj_set_flex_grow(tlbl, 1);

    rt->state_lbl = lv_label_create(card);
    lv_obj_set_style_text_font(rt->state_lbl, g_font_cjk_24, 0);
    lv_obj_set_style_text_color(rt->state_lbl, lv_color_hex(col_row2), 0);
    lv_label_set_text(rt->state_lbl, "--");
    lv_obj_remove_flag(rt->state_lbl, LV_OBJ_FLAG_CLICKABLE);

    if (n->show_chart) {
        int ch_w = rt->pw - 20;
        int ch_h = rt->ph - 82;
        if (ch_h < 24) ch_h = 24;

        rt->chart = lv_chart_create(card);
        lv_obj_set_size(rt->chart, ch_w, ch_h);
        lv_chart_set_type(rt->chart, LV_CHART_TYPE_LINE);
        lv_chart_set_div_line_count(rt->chart, 0, 0);
        lv_chart_set_point_count(rt->chart, HA_HIST_PTS);
        lv_obj_set_style_bg_opa(rt->chart, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(rt->chart, 0, 0);
        lv_obj_set_style_pad_all(rt->chart, 0, 0);
        lv_obj_set_style_size(rt->chart, 0, 0, LV_PART_INDICATOR);
        lv_obj_set_style_line_width(rt->chart, 2, LV_PART_ITEMS);
        lv_obj_remove_flag(rt->chart, LV_OBJ_FLAG_CLICKABLE);
        rt->chart_ser = lv_chart_add_series(rt->chart, lv_color_hex(col_row3), LV_CHART_AXIS_PRIMARY_Y);
        if (strcmp(n->chart_style, "fill") == 0) {
            lv_obj_add_event_cb(rt->chart, chart_fill_draw_cb, LV_EVENT_DRAW_POST, rt);
        }
    }
}

void card_sensor_update(card_rt_t *rt) {
    dash_node_t *c = rt->node;
    ha_entity_t ent;
    if (ha_api_get_entity(c->entity_id, &ent)) {
        if (ent.unit[0]) {
            lv_label_set_text_fmt(rt->state_lbl, "%s %s", ent.state, ent.unit);
        } else {
            lv_label_set_text(rt->state_lbl, ent.state);
        }
        uint32_t col_row2 = card_parse_hex_color(c->value_color, 0xF3F4F6);
        lv_obj_set_style_text_color(rt->state_lbl, lv_color_hex(col_row2), 0);
    }

    if (rt->chart && rt->chart_ser) {
        float pts[HA_HIST_PTS];
        int hcnt = 0;
        if (ha_api_get_history(c->entity_id, pts, HA_HIST_PTS, &hcnt) && hcnt > 1) {
            uint32_t sig = (uint32_t)hcnt;
            float min_v = pts[0], max_v = pts[0];
            for (int k = 0; k < hcnt; k++) {
                if (pts[k] < min_v) min_v = pts[k];
                if (pts[k] > max_v) max_v = pts[k];
                sig = sig * 131U + (uint32_t)(int32_t)(pts[k] * 100.0f);
            }
            if (sig != rt->last_hist_sig) {
                rt->last_hist_sig = sig;
                int32_t ymin = (int32_t)(min_v * 100.0f);
                int32_t ymax = (int32_t)(max_v * 100.0f);
                int32_t span = ymax - ymin;
                int32_t pad = (span > 10) ? (span / 10) : 10;
                lv_chart_set_range(rt->chart, LV_CHART_AXIS_PRIMARY_Y, ymin - pad, ymax + pad);
                lv_chart_set_point_count(rt->chart, (uint32_t)hcnt);
                for (int k = 0; k < hcnt; k++) {
                    lv_chart_set_next_value(rt->chart, rt->chart_ser, (int32_t)(pts[k] * 100.0f));
                }
                lv_chart_refresh(rt->chart);
            }
        }
    }
}
