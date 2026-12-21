#include "ui_editor.h"
#include "app_fonts.h"
#include "ui_dashboard.h"
#include "lvgl.h"
#include <stdio.h>
#include <string.h>

#define MAX_GRID_DIM 16

/* Shared helper for hiding/showing an object */
static void set_visible(lv_obj_t *obj, bool vis) {
    if (!obj) return;
    if (vis) lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

/* ==================== Card Editor Modal ==================== */
static lv_obj_t *g_ed_modal = NULL;
static lv_obj_t *g_ed_dd_type = NULL;
static lv_obj_t *g_ed_ta_icon = NULL;
static lv_obj_t *g_ed_ta_title = NULL;
static lv_obj_t *g_ed_ta_eid = NULL;
static lv_obj_t *g_ed_cb_dim = NULL;

/* Sensor-specific widgets (grouped for dynamic visibility) */
static lv_obj_t *g_ed_lbl_c[3];
static lv_obj_t *g_ed_ta_c[3];
static lv_obj_t *g_ed_lbl_sl = NULL;
static lv_obj_t *g_ed_dd_slayout = NULL;
static lv_obj_t *g_ed_cb_schart = NULL;
static lv_obj_t *g_ed_lbl_cs = NULL;
static lv_obj_t *g_ed_dd_cstyle = NULL;

static lv_obj_t *g_ed_lbl_pos[2];
static lv_obj_t *g_ed_kb = NULL;
static dash_node_t *g_ed_parent_panel = NULL;
static dash_subpage_t *g_ed_parent_sp = NULL;
static dash_node_t *g_ed_node = NULL;
static int g_ed_item_idx = -1;
static int g_ed_vals[2] = {1, 1};

static const char *g_type_opts = "light\nswitch\nbutton\nsensor\nclimate\ncover\nvacuum\ncamera";

static int find_type_idx(const char *type) {
    if (strcmp(type, "light") == 0)   return 0;
    if (strcmp(type, "switch") == 0)  return 1;
    if (strcmp(type, "button") == 0)  return 2;
    if (strcmp(type, "sensor") == 0)  return 3;
    if (strcmp(type, "climate") == 0) return 4;
    if (strcmp(type, "cover") == 0)   return 5;
    if (strcmp(type, "vacuum") == 0)  return 6;
    if (strcmp(type, "camera") == 0)  return 7;
    return 1;
}

static void sync_card_editor_visibility(void) {
    char type[16] = "";
    lv_dropdown_get_selected_str(g_ed_dd_type, type, sizeof(type));
    bool is_light  = (strcmp(type, "light") == 0);
    bool is_sensor = (strcmp(type, "sensor") == 0);

    set_visible(g_ed_cb_dim, is_light);

    char slayout[16] = "";
    lv_dropdown_get_selected_str(g_ed_dd_slayout, slayout, sizeof(slayout));
    bool is_multi = (strcmp(slayout, "single") != 0);
    bool show_chart = lv_obj_has_state(g_ed_cb_schart, LV_STATE_CHECKED);

    set_visible(g_ed_lbl_c[0], is_sensor);
    set_visible(g_ed_ta_c[0], is_sensor);
    set_visible(g_ed_lbl_c[1], is_sensor);
    set_visible(g_ed_ta_c[1], is_sensor);
    set_visible(g_ed_lbl_c[2], is_sensor && is_multi && show_chart);
    set_visible(g_ed_ta_c[2], is_sensor && is_multi && show_chart);

    set_visible(g_ed_lbl_sl, is_sensor);
    set_visible(g_ed_dd_slayout, is_sensor);
    set_visible(g_ed_cb_schart, is_sensor && is_multi);
    set_visible(g_ed_lbl_cs, is_sensor && is_multi && show_chart);
    set_visible(g_ed_dd_cstyle, is_sensor && is_multi && show_chart);
}

static void ed_field_change_cb(lv_event_t *e) {
    (void)e;
    sync_card_editor_visibility();
}

static void ed_kb_cb(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_READY || code == LV_EVENT_CANCEL) {
        lv_obj_add_flag(g_ed_kb, LV_OBJ_FLAG_HIDDEN);
    }
}

static void ed_ta_focus_cb(lv_event_t *e) {
    if (lv_event_get_code(e) == LV_EVENT_FOCUSED && g_ed_kb) {
        lv_keyboard_set_textarea(g_ed_kb, lv_event_get_target(e));
        lv_obj_remove_flag(g_ed_kb, LV_OBJ_FLAG_HIDDEN);
    }
}

static void update_pos_label(int idx) {
    int gc = g_ed_parent_panel ? g_ed_parent_panel->grid_columns : g_dash.grid_columns;
    int gr = g_ed_parent_panel ? g_ed_parent_panel->grid_rows : g_dash.grid_rows;
    if (gc <= 0) gc = 2;
    if (gr <= 0) gr = 8;
    lv_label_set_text_fmt(g_ed_lbl_pos[idx], "%d / %d", g_ed_vals[idx], idx == 0 ? gc : gr);
}

static void ed_step_cb(lv_event_t *e) {
    int packed = (int)(intptr_t)lv_event_get_user_data(e);
    int idx = (packed >> 8) & 0xF;
    int delta = (packed & 0xFF) ? 1 : -1;
    int gc = g_ed_parent_panel ? g_ed_parent_panel->grid_columns : g_dash.grid_columns;
    int gr = g_ed_parent_panel ? g_ed_parent_panel->grid_rows : g_dash.grid_rows;
    if (gc <= 0) gc = 2;
    if (gr <= 0) gr = 8;
    int maxv = (idx == 0) ? gc : gr;
    g_ed_vals[idx] += delta;
    if (g_ed_vals[idx] < 1) g_ed_vals[idx] = 1;
    if (g_ed_vals[idx] > maxv) g_ed_vals[idx] = maxv;
    update_pos_label(idx);
}

static void ed_save_cb(lv_event_t *e) {
    (void)e;
    dash_node_t *c = g_ed_node;
    if (!c) {
        c = dash_node_create("light");
        if (c) {
            if (g_ed_parent_panel) dash_node_add_child(g_ed_parent_panel, c);
            else if (g_ed_parent_sp) dash_subpage_add_item(g_ed_parent_sp, c);
        }
    }
    if (c) {
        lv_dropdown_get_selected_str(g_ed_dd_type, c->type, sizeof(c->type));
        snprintf(c->icon, sizeof(c->icon), "%s", lv_textarea_get_text(g_ed_ta_icon));
        snprintf(c->title, sizeof(c->title), "%s", lv_textarea_get_text(g_ed_ta_title));
        snprintf(c->entity_id, sizeof(c->entity_id), "%s", lv_textarea_get_text(g_ed_ta_eid));
        c->column_span = g_ed_vals[0];
        c->row_span    = g_ed_vals[1];
        c->dimmable = (g_ed_cb_dim && lv_obj_has_state(g_ed_cb_dim, LV_STATE_CHECKED));
        snprintf(c->title_color, sizeof(c->title_color), "%s", lv_textarea_get_text(g_ed_ta_c[0]));
        snprintf(c->value_color, sizeof(c->value_color), "%s", lv_textarea_get_text(g_ed_ta_c[1]));
        snprintf(c->chart_color, sizeof(c->chart_color), "%s", lv_textarea_get_text(g_ed_ta_c[2]));
        lv_dropdown_get_selected_str(g_ed_dd_slayout, c->sensor_layout, sizeof(c->sensor_layout));
        c->show_chart = (g_ed_cb_schart && lv_obj_has_state(g_ed_cb_schart, LV_STATE_CHECKED));
        lv_dropdown_get_selected_str(g_ed_dd_cstyle, c->chart_style, sizeof(c->chart_style));
        dash_cfg_save();
    }
    lv_obj_add_flag(g_ed_kb, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(g_ed_modal, LV_OBJ_FLAG_HIDDEN);
    ui_dashboard_rebuild();
}

static void ed_delete_cb(lv_event_t *e) {
    (void)e;
    if (g_ed_item_idx >= 0) {
        if (g_ed_parent_panel) dash_node_remove_child(g_ed_parent_panel, g_ed_item_idx);
        else if (g_ed_parent_sp) dash_subpage_remove_item(g_ed_parent_sp, g_ed_item_idx);
        dash_cfg_save();
    }
    lv_obj_add_flag(g_ed_kb, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(g_ed_modal, LV_OBJ_FLAG_HIDDEN);
    ui_dashboard_rebuild();
}

static void ed_cancel_cb(lv_event_t *e) {
    (void)e;
    lv_obj_add_flag(g_ed_kb, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(g_ed_modal, LV_OBJ_FLAG_HIDDEN);
}

static void build_card_editor_modal(void) {
    if (g_ed_modal) return;
    g_ed_modal = lv_obj_create(lv_screen_active());
    lv_obj_set_size(g_ed_modal, 1024, 600);
    lv_obj_set_style_bg_color(g_ed_modal, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(g_ed_modal, LV_OPA_80, 0);
    lv_obj_set_style_border_width(g_ed_modal, 0, 0);
    lv_obj_add_flag(g_ed_modal, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *box = lv_obj_create(g_ed_modal);
    lv_obj_set_size(box, 920, 520);
    lv_obj_align(box, LV_ALIGN_TOP_MID, 0, 20);
    lv_obj_set_style_bg_color(box, lv_color_hex(0x1E2430), 0);
    lv_obj_set_style_radius(box, 14, 0);
    lv_obj_set_style_pad_all(box, 18, 0);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *hdr = lv_label_create(box);
    lv_obj_set_style_text_font(hdr, &lv_font_montserrat_20, 0);
    lv_label_set_text(hdr, "Edit Card (ha_dashboard.json)");
    lv_obj_set_pos(hdr, 0, 0);

    lv_obj_t *lt = lv_label_create(box);
    lv_obj_set_pos(lt, 0, 48);
    lv_label_set_text(lt, "Type:");
    g_ed_dd_type = lv_dropdown_create(box);
    lv_dropdown_set_options(g_ed_dd_type, g_type_opts);
    lv_obj_set_pos(g_ed_dd_type, 76, 40);
    lv_obj_set_size(g_ed_dd_type, 180, 40);
    lv_obj_add_event_cb(g_ed_dd_type, ed_field_change_cb, LV_EVENT_VALUE_CHANGED, NULL);

    lv_obj_t *li = lv_label_create(box);
    lv_obj_set_pos(li, 286, 48);
    lv_label_set_text(li, "Icon:");
    g_ed_ta_icon = lv_textarea_create(box);
    lv_obj_set_pos(g_ed_ta_icon, 346, 40);
    lv_obj_set_size(g_ed_ta_icon, 340, 40);
    lv_textarea_set_one_line(g_ed_ta_icon, true);
    lv_obj_add_event_cb(g_ed_ta_icon, ed_ta_focus_cb, LV_EVENT_ALL, NULL);

    g_ed_cb_dim = lv_checkbox_create(box);
    lv_checkbox_set_text(g_ed_cb_dim, "Dimmable");
    lv_obj_set_pos(g_ed_cb_dim, 710, 48);

    lv_obj_t *ltt = lv_label_create(box);
    lv_obj_set_pos(ltt, 0, 102);
    lv_label_set_text(ltt, "Title:");
    g_ed_ta_title = lv_textarea_create(box);
    lv_obj_set_pos(g_ed_ta_title, 76, 94);
    lv_obj_set_size(g_ed_ta_title, 320, 40);
    lv_obj_set_style_text_font(g_ed_ta_title, g_font_cjk_16, 0);
    lv_textarea_set_one_line(g_ed_ta_title, true);
    lv_obj_add_event_cb(g_ed_ta_title, ed_ta_focus_cb, LV_EVENT_ALL, NULL);

    lv_obj_t *le = lv_label_create(box);
    lv_obj_set_pos(le, 426, 102);
    lv_label_set_text(le, "Entity:");
    g_ed_ta_eid = lv_textarea_create(box);
    lv_obj_set_pos(g_ed_ta_eid, 496, 94);
    lv_obj_set_size(g_ed_ta_eid, 384, 40);
    lv_textarea_set_one_line(g_ed_ta_eid, true);
    lv_obj_add_event_cb(g_ed_ta_eid, ed_ta_focus_cb, LV_EVENT_ALL, NULL);

    /* Sensor-only options */
    const char *cnames[3] = {"Row1 Color", "Row2 Color", "Row3 Color"};
    for (int i = 0; i < 3; i++) {
        int bx = i * 300;
        g_ed_lbl_c[i] = lv_label_create(box);
        lv_obj_set_pos(g_ed_lbl_c[i], bx, 158);
        lv_label_set_text(g_ed_lbl_c[i], cnames[i]);
        g_ed_ta_c[i] = lv_textarea_create(box);
        lv_obj_set_pos(g_ed_ta_c[i], bx + 104, 150);
        lv_obj_set_size(g_ed_ta_c[i], 166, 40);
        lv_textarea_set_one_line(g_ed_ta_c[i], true);
        lv_textarea_set_placeholder_text(g_ed_ta_c[i], "#10B981");
        lv_obj_add_event_cb(g_ed_ta_c[i], ed_ta_focus_cb, LV_EVENT_ALL, NULL);
    }

    g_ed_lbl_sl = lv_label_create(box);
    lv_obj_set_pos(g_ed_lbl_sl, 0, 218);
    lv_label_set_text(g_ed_lbl_sl, "Sensor Layout:");
    g_ed_dd_slayout = lv_dropdown_create(box);
    lv_dropdown_set_options(g_ed_dd_slayout, "multi\nsingle");
    lv_obj_set_pos(g_ed_dd_slayout, 132, 210);
    lv_obj_set_size(g_ed_dd_slayout, 140, 40);
    lv_obj_add_event_cb(g_ed_dd_slayout, ed_field_change_cb, LV_EVENT_VALUE_CHANGED, NULL);

    g_ed_cb_schart = lv_checkbox_create(box);
    lv_checkbox_set_text(g_ed_cb_schart, "Show Chart");
    lv_obj_set_pos(g_ed_cb_schart, 310, 218);
    lv_obj_add_event_cb(g_ed_cb_schart, ed_field_change_cb, LV_EVENT_VALUE_CHANGED, NULL);

    g_ed_lbl_cs = lv_label_create(box);
    lv_obj_set_pos(g_ed_lbl_cs, 480, 218);
    lv_label_set_text(g_ed_lbl_cs, "Chart Style:");
    g_ed_dd_cstyle = lv_dropdown_create(box);
    lv_dropdown_set_options(g_ed_dd_cstyle, "line\nfill");
    lv_obj_set_pos(g_ed_dd_cstyle, 590, 210);
    lv_obj_set_size(g_ed_dd_cstyle, 140, 40);

    const char *pnames[2] = {"Column Span", "Row Span"};
    for (int i = 0; i < 2; i++) {
        int bx = i * 280;
        lv_obj_t *pl = lv_label_create(box);
        lv_obj_set_pos(pl, bx, 278);
        lv_label_set_text(pl, pnames[i]);

        lv_obj_t *bm = lv_button_create(box);
        lv_obj_set_pos(bm, bx, 306);
        lv_obj_set_size(bm, 48, 40);
        lv_obj_add_event_cb(bm, ed_step_cb, LV_EVENT_CLICKED, (void *)(intptr_t)((i << 8) | 0));
        lv_obj_t *lm = lv_label_create(bm);
        lv_label_set_text(lm, "-");
        lv_obj_center(lm);

        g_ed_lbl_pos[i] = lv_label_create(box);
        lv_obj_set_pos(g_ed_lbl_pos[i], bx + 60, 316);
        lv_label_set_text(g_ed_lbl_pos[i], "1 / 2");

        lv_obj_t *bp = lv_button_create(box);
        lv_obj_set_pos(bp, bx + 130, 306);
        lv_obj_set_size(bp, 48, 40);
        lv_obj_add_event_cb(bp, ed_step_cb, LV_EVENT_CLICKED, (void *)(intptr_t)((i << 8) | 1));
        lv_obj_t *lp = lv_label_create(bp);
        lv_label_set_text(lp, "+");
        lv_obj_center(lp);
    }

    lv_obj_t *bsave = lv_button_create(box);
    lv_obj_set_pos(bsave, 0, 420);
    lv_obj_set_size(bsave, 180, 48);
    lv_obj_set_style_bg_color(bsave, lv_color_hex(0x2563EB), 0);
    lv_obj_add_event_cb(bsave, ed_save_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *ls = lv_label_create(bsave);
    lv_label_set_text(ls, "Save");
    lv_obj_center(ls);

    lv_obj_t *bdel = lv_button_create(box);
    lv_obj_set_pos(bdel, 210, 420);
    lv_obj_set_size(bdel, 180, 48);
    lv_obj_set_style_bg_color(bdel, lv_color_hex(0xDC2626), 0);
    lv_obj_add_event_cb(bdel, ed_delete_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *ld = lv_label_create(bdel);
    lv_label_set_text(ld, "Delete");
    lv_obj_center(ld);

    lv_obj_t *bcan = lv_button_create(box);
    lv_obj_set_pos(bcan, 420, 420);
    lv_obj_set_size(bcan, 180, 48);
    lv_obj_set_style_bg_color(bcan, lv_color_hex(0x4B5563), 0);
    lv_obj_add_event_cb(bcan, ed_cancel_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *lc = lv_label_create(bcan);
    lv_label_set_text(lc, "Cancel");
    lv_obj_center(lc);

    g_ed_kb = lv_keyboard_create(g_ed_modal);
    lv_obj_set_size(g_ed_kb, 1024, 240);
    lv_obj_align(g_ed_kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_add_flag(g_ed_kb, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(g_ed_kb, ed_kb_cb, LV_EVENT_ALL, NULL);
}

void ui_editor_open_card(dash_node_t *parent_panel, dash_subpage_t *parent_sp,
                         int item_idx, dash_node_t *node) {
    build_card_editor_modal();
    g_ed_parent_panel = parent_panel;
    g_ed_parent_sp = parent_sp;
    g_ed_item_idx = item_idx;
    g_ed_node = node;

    if (node) {
        lv_dropdown_set_selected(g_ed_dd_type, (uint32_t)find_type_idx(node->type));
        lv_textarea_set_text(g_ed_ta_icon, node->icon);
        lv_textarea_set_text(g_ed_ta_title, node->title);
        lv_textarea_set_text(g_ed_ta_eid, node->entity_id);
        lv_textarea_set_text(g_ed_ta_c[0], node->title_color);
        lv_textarea_set_text(g_ed_ta_c[1], node->value_color);
        lv_textarea_set_text(g_ed_ta_c[2], node->chart_color);
        if (node->dimmable) lv_obj_add_state(g_ed_cb_dim, LV_STATE_CHECKED);
        else lv_obj_remove_state(g_ed_cb_dim, LV_STATE_CHECKED);
        lv_dropdown_set_selected(g_ed_dd_slayout, (strcmp(node->sensor_layout, "single") == 0) ? 1 : 0);
        if (node->show_chart) lv_obj_add_state(g_ed_cb_schart, LV_STATE_CHECKED);
        else lv_obj_remove_state(g_ed_cb_schart, LV_STATE_CHECKED);
        lv_dropdown_set_selected(g_ed_dd_cstyle, (strcmp(node->chart_style, "fill") == 0) ? 1 : 0);
        g_ed_vals[0] = node->column_span;
        g_ed_vals[1] = node->row_span;
    } else {
        lv_dropdown_set_selected(g_ed_dd_type, 0);
        lv_textarea_set_text(g_ed_ta_icon, "mdi:ceiling-light");
        lv_textarea_set_text(g_ed_ta_title, "New Card");
        lv_textarea_set_text(g_ed_ta_eid, "switch.new");
        lv_textarea_set_text(g_ed_ta_c[0], "");
        lv_textarea_set_text(g_ed_ta_c[1], "");
        lv_textarea_set_text(g_ed_ta_c[2], "");
        lv_obj_remove_state(g_ed_cb_dim, LV_STATE_CHECKED);
        lv_dropdown_set_selected(g_ed_dd_slayout, 0);
        lv_obj_add_state(g_ed_cb_schart, LV_STATE_CHECKED);
        lv_dropdown_set_selected(g_ed_dd_cstyle, 0);
        g_ed_vals[0] = 1; g_ed_vals[1] = 1;
    }
    for (int i = 0; i < 2; i++) update_pos_label(i);
    sync_card_editor_visibility();
    lv_obj_remove_flag(g_ed_modal, LV_OBJ_FLAG_HIDDEN);
}

/* ==================== Panel Editor Modal ==================== */
static lv_obj_t *g_pe_modal = NULL;
static lv_obj_t *g_pe_ta_title = NULL;
static lv_obj_t *g_pe_cb_bg = NULL;
static lv_obj_t *g_pe_cb_border = NULL;
static lv_obj_t *g_pe_lbl_vals[4];
static lv_obj_t *g_pe_kb = NULL;
static dash_node_t *g_pe_parent_panel = NULL;
static dash_subpage_t *g_pe_parent_sp = NULL;
static dash_node_t *g_pe_node = NULL;
static int g_pe_item_idx = -1;
static int g_pe_vals[4] = {6, 8, 2, 8};

static void pe_kb_cb(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_READY || code == LV_EVENT_CANCEL) {
        lv_obj_add_flag(g_pe_kb, LV_OBJ_FLAG_HIDDEN);
    }
}

static void pe_ta_focus_cb(lv_event_t *e) {
    if (lv_event_get_code(e) == LV_EVENT_FOCUSED && g_pe_kb) {
        lv_keyboard_set_textarea(g_pe_kb, lv_event_get_target(e));
        lv_obj_remove_flag(g_pe_kb, LV_OBJ_FLAG_HIDDEN);
    }
}

static void pe_update_lbl(int idx) {
    if (idx < 2) {
        int pgc = g_pe_parent_panel ? g_pe_parent_panel->grid_columns : g_dash.grid_columns;
        int pgr = g_pe_parent_panel ? g_pe_parent_panel->grid_rows : g_dash.grid_rows;
        if (pgc <= 0) pgc = DASH_GRID_COLS;
        if (pgr <= 0) pgr = DASH_GRID_ROWS;
        lv_label_set_text_fmt(g_pe_lbl_vals[idx], "%d / %d", g_pe_vals[idx], idx == 0 ? pgc : pgr);
    } else {
        lv_label_set_text_fmt(g_pe_lbl_vals[idx], "%d", g_pe_vals[idx]);
    }
}

static void pe_step_cb(lv_event_t *e) {
    int packed = (int)(intptr_t)lv_event_get_user_data(e);
    int idx = (packed >> 8) & 0xF;
    int delta = (packed & 0xFF) ? 1 : -1;
    int pgc = g_pe_parent_panel ? g_pe_parent_panel->grid_columns : g_dash.grid_columns;
    int pgr = g_pe_parent_panel ? g_pe_parent_panel->grid_rows : g_dash.grid_rows;
    if (pgc <= 0) pgc = DASH_GRID_COLS;
    if (pgr <= 0) pgr = DASH_GRID_ROWS;
    int maxv[4] = {pgc, pgr, MAX_GRID_DIM, MAX_GRID_DIM};
    g_pe_vals[idx] += delta;
    if (g_pe_vals[idx] < 1) g_pe_vals[idx] = 1;
    if (g_pe_vals[idx] > maxv[idx]) g_pe_vals[idx] = maxv[idx];
    pe_update_lbl(idx);
}

static void pe_save_cb(lv_event_t *e) {
    (void)e;
    dash_node_t *pn = g_pe_node;
    if (!pn) {
        pn = dash_node_create("panel");
        if (pn) {
            if (g_pe_parent_panel) dash_node_add_child(g_pe_parent_panel, pn);
            else if (g_pe_parent_sp) dash_subpage_add_item(g_pe_parent_sp, pn);
        }
    }
    if (pn) {
        snprintf(pn->title, sizeof(pn->title), "%s", lv_textarea_get_text(g_pe_ta_title));
        pn->show_background = lv_obj_has_state(g_pe_cb_bg, LV_STATE_CHECKED);
        pn->show_border = lv_obj_has_state(g_pe_cb_border, LV_STATE_CHECKED);
        pn->column_span = g_pe_vals[0];
        pn->row_span = g_pe_vals[1];
        pn->grid_columns = g_pe_vals[2];
        pn->grid_rows = g_pe_vals[3];
        dash_cfg_save();
    }
    lv_obj_add_flag(g_pe_kb, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(g_pe_modal, LV_OBJ_FLAG_HIDDEN);
    ui_dashboard_rebuild();
}

static void pe_delete_cb(lv_event_t *e) {
    (void)e;
    if (g_pe_item_idx >= 0) {
        if (g_pe_parent_panel) dash_node_remove_child(g_pe_parent_panel, g_pe_item_idx);
        else if (g_pe_parent_sp) dash_subpage_remove_item(g_pe_parent_sp, g_pe_item_idx);
        dash_cfg_save();
    }
    lv_obj_add_flag(g_pe_kb, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(g_pe_modal, LV_OBJ_FLAG_HIDDEN);
    ui_dashboard_rebuild();
}

static void pe_cancel_cb(lv_event_t *e) {
    (void)e;
    lv_obj_add_flag(g_pe_kb, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(g_pe_modal, LV_OBJ_FLAG_HIDDEN);
}

static void build_panel_editor_modal(void) {
    if (g_pe_modal) return;
    g_pe_modal = lv_obj_create(lv_screen_active());
    lv_obj_set_size(g_pe_modal, 1024, 600);
    lv_obj_set_style_bg_color(g_pe_modal, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(g_pe_modal, LV_OPA_80, 0);
    lv_obj_set_style_border_width(g_pe_modal, 0, 0);
    lv_obj_add_flag(g_pe_modal, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *box = lv_obj_create(g_pe_modal);
    lv_obj_set_size(box, 860, 420);
    lv_obj_align(box, LV_ALIGN_TOP_MID, 0, 30);
    lv_obj_set_style_bg_color(box, lv_color_hex(0x1E2430), 0);
    lv_obj_set_style_radius(box, 14, 0);
    lv_obj_set_style_pad_all(box, 18, 0);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *hdr = lv_label_create(box);
    lv_obj_set_style_text_font(hdr, &lv_font_montserrat_20, 0);
    lv_label_set_text(hdr, "Edit Panel (ha_dashboard.json)");
    lv_obj_set_pos(hdr, 0, 0);

    lv_obj_t *lt = lv_label_create(box);
    lv_obj_set_pos(lt, 0, 50);
    lv_label_set_text(lt, "Title:");
    g_pe_ta_title = lv_textarea_create(box);
    lv_obj_set_pos(g_pe_ta_title, 76, 42);
    lv_obj_set_size(g_pe_ta_title, 340, 40);
    lv_obj_set_style_text_font(g_pe_ta_title, g_font_cjk_16, 0);
    lv_textarea_set_one_line(g_pe_ta_title, true);
    lv_obj_add_event_cb(g_pe_ta_title, pe_ta_focus_cb, LV_EVENT_ALL, NULL);

    g_pe_cb_bg = lv_checkbox_create(box);
    lv_checkbox_set_text(g_pe_cb_bg, "Background");
    lv_obj_set_pos(g_pe_cb_bg, 450, 50);

    g_pe_cb_border = lv_checkbox_create(box);
    lv_checkbox_set_text(g_pe_cb_border, "Border");
    lv_obj_set_pos(g_pe_cb_border, 640, 50);

    const char *pnames[4] = {"Column Span", "Row Span", "Grid Cols", "Grid Rows"};
    for (int i = 0; i < 4; i++) {
        int col_i = i % 2;
        int row_i = i / 2;
        int bx = col_i * 360;
        int by = 110 + row_i * 90;
        lv_obj_t *pl = lv_label_create(box);
        lv_obj_set_pos(pl, bx, by);
        lv_label_set_text(pl, pnames[i]);

        lv_obj_t *bm = lv_button_create(box);
        lv_obj_set_pos(bm, bx, by + 28);
        lv_obj_set_size(bm, 48, 40);
        lv_obj_add_event_cb(bm, pe_step_cb, LV_EVENT_CLICKED, (void *)(intptr_t)((i << 8) | 0));
        lv_obj_t *lm = lv_label_create(bm);
        lv_label_set_text(lm, "-");
        lv_obj_center(lm);

        g_pe_lbl_vals[i] = lv_label_create(box);
        lv_obj_set_pos(g_pe_lbl_vals[i], bx + 60, by + 38);
        lv_label_set_text(g_pe_lbl_vals[i], "1");

        lv_obj_t *bp = lv_button_create(box);
        lv_obj_set_pos(bp, bx + 130, by + 28);
        lv_obj_set_size(bp, 48, 40);
        lv_obj_add_event_cb(bp, pe_step_cb, LV_EVENT_CLICKED, (void *)(intptr_t)((i << 8) | 1));
        lv_obj_t *lp = lv_label_create(bp);
        lv_label_set_text(lp, "+");
        lv_obj_center(lp);
    }

    lv_obj_t *bsave = lv_button_create(box);
    lv_obj_set_pos(bsave, 0, 320);
    lv_obj_set_size(bsave, 180, 48);
    lv_obj_set_style_bg_color(bsave, lv_color_hex(0x2563EB), 0);
    lv_obj_add_event_cb(bsave, pe_save_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *ls = lv_label_create(bsave);
    lv_label_set_text(ls, "Save");
    lv_obj_center(ls);

    lv_obj_t *bdel = lv_button_create(box);
    lv_obj_set_pos(bdel, 210, 320);
    lv_obj_set_size(bdel, 180, 48);
    lv_obj_set_style_bg_color(bdel, lv_color_hex(0xDC2626), 0);
    lv_obj_add_event_cb(bdel, pe_delete_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *ld = lv_label_create(bdel);
    lv_label_set_text(ld, "Delete");
    lv_obj_center(ld);

    lv_obj_t *bcan = lv_button_create(box);
    lv_obj_set_pos(bcan, 420, 320);
    lv_obj_set_size(bcan, 180, 48);
    lv_obj_set_style_bg_color(bcan, lv_color_hex(0x4B5563), 0);
    lv_obj_add_event_cb(bcan, pe_cancel_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *lc = lv_label_create(bcan);
    lv_label_set_text(lc, "Cancel");
    lv_obj_center(lc);

    g_pe_kb = lv_keyboard_create(g_pe_modal);
    lv_obj_set_size(g_pe_kb, 1024, 240);
    lv_obj_align(g_pe_kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_add_flag(g_pe_kb, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(g_pe_kb, pe_kb_cb, LV_EVENT_ALL, NULL);
}

void ui_editor_open_panel(dash_node_t *parent_panel, dash_subpage_t *parent_sp,
                          int item_idx, dash_node_t *node) {
    build_panel_editor_modal();
    g_pe_parent_panel = parent_panel;
    g_pe_parent_sp = parent_sp;
    g_pe_item_idx = item_idx;
    g_pe_node = node;

    if (node) {
        lv_textarea_set_text(g_pe_ta_title, node->title);
        if (node->show_background) lv_obj_add_state(g_pe_cb_bg, LV_STATE_CHECKED);
        else lv_obj_remove_state(g_pe_cb_bg, LV_STATE_CHECKED);
        if (node->show_border) lv_obj_add_state(g_pe_cb_border, LV_STATE_CHECKED);
        else lv_obj_remove_state(g_pe_cb_border, LV_STATE_CHECKED);
        g_pe_vals[0] = node->column_span;
        g_pe_vals[1] = node->row_span;
        g_pe_vals[2] = node->grid_columns;
        g_pe_vals[3] = node->grid_rows;
    } else {
        lv_textarea_set_text(g_pe_ta_title, "New Panel");
        lv_obj_add_state(g_pe_cb_bg, LV_STATE_CHECKED);
        lv_obj_add_state(g_pe_cb_border, LV_STATE_CHECKED);
        g_pe_vals[0] = parent_panel ? 1 : 6;
        g_pe_vals[1] = parent_panel ? 1 : 8;
        g_pe_vals[2] = 2; g_pe_vals[3] = 4;
    }
    for (int i = 0; i < 4; i++) pe_update_lbl(i);
    lv_obj_remove_flag(g_pe_modal, LV_OBJ_FLAG_HIDDEN);
}
