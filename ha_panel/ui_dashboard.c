#include "ui_dashboard.h"
#include "app_fonts.h"
#include "dash_cfg.h"
#include "ha_api.h"
#include "mdi_icons.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SIDEBAR_W 72
#define CONTENT_W (1024 - SIDEBAR_W)
#define OUTER_GAP 12
#define INNER_GAP 6
#define MAX_GRID_DIM 16

typedef struct {
    dash_node_t *node;
    dash_node_t *parent_panel;
    dash_subpage_t *parent_sp;
    int item_idx;
    lv_obj_t *card_obj;
    lv_obj_t *icon_lbl;
    lv_obj_t *state_lbl;
    lv_obj_t *slider;
    bool slider_dragging;
} card_rt_t;

typedef struct {
    dash_node_t *panel;
    dash_subpage_t *sp;
} add_ctx_t;

static lv_obj_t *g_sidebar = NULL;
static lv_obj_t *g_content = NULL;
static lv_obj_t *g_settings_btn = NULL;
static lv_obj_t *g_settings_page = NULL;

static lv_obj_t *g_nav_btns[DASH_MAX_PAGES];
static lv_obj_t *g_pages[DASH_MAX_PAGES];
static int g_active_tab = 0;
static bool g_edit_mode = false;

#define MAX_RT_CARDS 512
static card_rt_t g_cards_rt[MAX_RT_CARDS];
static int g_cards_rt_cnt = 0;

#define MAX_ADD_CTXS 128
static add_ctx_t g_add_ctxs[MAX_ADD_CTXS];
static int g_add_ctx_cnt = 0;

typedef struct {
    dash_node_t *node;
    dash_node_t *parent_panel;
    dash_subpage_t *parent_sp;
    int item_idx;
} panel_ctx_t;

#define MAX_PANEL_CTXS 128
static panel_ctx_t g_panel_ctxs[MAX_PANEL_CTXS];
static int g_panel_ctx_cnt = 0;

/* Panel Editor Modal */
static lv_obj_t *g_pe_modal = NULL;
static lv_obj_t *g_pe_ta_title = NULL;
static lv_obj_t *g_pe_cb_bg = NULL;
static lv_obj_t *g_pe_cb_border = NULL;
static lv_obj_t *g_pe_lbl_vals[6];
static lv_obj_t *g_pe_kb = NULL;
static dash_node_t *g_pe_parent_panel = NULL;
static dash_subpage_t *g_pe_parent_sp = NULL;
static dash_node_t *g_pe_node = NULL;
static int g_pe_item_idx = -1;
static int g_pe_vals[6] = {-1, -1, 3, 4, 2, 8}; /* column, row, width, height, grid_columns, grid_rows */

/* Card Editor Modal */
static lv_obj_t *g_ed_modal = NULL;
static lv_obj_t *g_ed_dd_type = NULL;
static lv_obj_t *g_ed_ta_icon = NULL;
static lv_obj_t *g_ed_ta_title = NULL;
static lv_obj_t *g_ed_ta_eid = NULL;
static lv_obj_t *g_ed_cb_dim = NULL;
static lv_obj_t *g_ed_lbl_pos[4];
static lv_obj_t *g_ed_kb = NULL;
static dash_node_t *g_ed_parent_panel = NULL;
static dash_subpage_t *g_ed_parent_sp = NULL;
static dash_node_t *g_ed_node = NULL;
static int g_ed_item_idx = -1;
static int g_ed_vals[4] = {-1, -1, 1, 1}; /* column (-1=auto), row (-1=auto), width, height */

static const char *g_type_opts = "light\nswitch\nbutton\nsensor";

static int find_type_idx(const char *type) {
    if (strcmp(type, "light") == 0)  return 0;
    if (strcmp(type, "switch") == 0) return 1;
    if (strcmp(type, "button") == 0) return 2;
    if (strcmp(type, "sensor") == 0) return 3;
    return 1;
}

static void select_primary_tab(int idx) {
    g_active_tab = idx;
    for (int i = 0; i < g_dash.page_count; i++) {
        if (i == idx) {
            lv_obj_remove_flag(g_pages[i], LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_style_bg_color(g_nav_btns[i], lv_color_hex(0x2563EB), 0);
        } else {
            lv_obj_add_flag(g_pages[i], LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_style_bg_color(g_nav_btns[i], lv_color_hex(0x151922), 0);
        }
    }
    if (idx == -1) {
        lv_obj_remove_flag(g_settings_page, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_bg_color(g_settings_btn, lv_color_hex(0x2563EB), 0);
    } else {
        lv_obj_add_flag(g_settings_page, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_bg_color(g_settings_btn, lv_color_hex(0x151922), 0);
    }
}

static void nav_btn_cb(lv_event_t *e) {
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    select_primary_tab(idx);
}

static void open_editor_modal(dash_node_t *parent_panel, dash_subpage_t *parent_sp,
                              int item_idx, dash_node_t *node);

static void card_click_cb(lv_event_t *e) {
    int rt_idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (rt_idx < 0 || rt_idx >= g_cards_rt_cnt) return;
    card_rt_t *rt = &g_cards_rt[rt_idx];

    lv_indev_t *indev = lv_indev_active();
    if (indev) {
        lv_point_t pt;
        lv_area_t area;
        lv_indev_get_point(indev, &pt);
        lv_obj_get_coords(rt->card_obj, &area);
        if (pt.x < area.x1 || pt.x > area.x2 || pt.y < area.y1 || pt.y > area.y2) {
            return;
        }
    }

    dash_node_t *c = rt->node;
    if (g_edit_mode) {
        open_editor_modal(rt->parent_panel, rt->parent_sp, rt->item_idx, c);
        return;
    }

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
    } else if (strcmp(c->type, "sensor") == 0) {
        ha_api_request_refresh();
    }
}

static void light_slider_cb(lv_event_t *e) {
    int rt_idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (rt_idx < 0 || rt_idx >= g_cards_rt_cnt) return;
    card_rt_t *rt = &g_cards_rt[rt_idx];
    dash_node_t *c = rt->node;
    lv_event_code_t code = lv_event_get_code(e);
    int pct = lv_slider_get_value(rt->slider);

    if (code == LV_EVENT_PRESSING) {
        rt->slider_dragging = true;
        lv_label_set_text_fmt(rt->state_lbl, "ON  %d%%", pct);
    } else if (code == LV_EVENT_RELEASED) {
        rt->slider_dragging = false;
        if (g_edit_mode) return;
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

static void add_card_btn_cb(lv_event_t *e) {
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= g_add_ctx_cnt) return;
    open_editor_modal(g_add_ctxs[idx].panel, g_add_ctxs[idx].sp, -1, NULL);
}

static void open_panel_editor_modal(dash_node_t *parent_panel, dash_subpage_t *parent_sp,
                                    int item_idx, dash_node_t *node);

static void edit_panel_btn_cb(lv_event_t *e) {
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= g_panel_ctx_cnt) return;
    panel_ctx_t *ctx = &g_panel_ctxs[idx];
    open_panel_editor_modal(ctx->parent_panel, ctx->parent_sp, ctx->item_idx, ctx->node);
}

static void add_panel_btn_cb(lv_event_t *e) {
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= g_add_ctx_cnt) return;
    open_panel_editor_modal(g_add_ctxs[idx].panel, g_add_ctxs[idx].sp, -1, NULL);
}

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
    if (idx < 2 && g_pe_vals[idx] < 0) {
        lv_label_set_text(g_pe_lbl_vals[idx], "Auto");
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
    if (pgc <= 0) pgc = 6;
    if (pgr <= 0) pgr = 4;
    int minv[6] = {-1, -1, 1, 1, 1, 1};
    int maxv[6] = {pgc - 1, pgr - 1, pgc, pgr, MAX_GRID_DIM, MAX_GRID_DIM};
    g_pe_vals[idx] += delta;
    if (g_pe_vals[idx] < minv[idx]) g_pe_vals[idx] = minv[idx];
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
        pn->column = g_pe_vals[0];
        pn->row = g_pe_vals[1];
        pn->width = g_pe_vals[2];
        pn->height = g_pe_vals[3];
        pn->grid_columns = g_pe_vals[4];
        pn->grid_rows = g_pe_vals[5];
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
    lv_obj_set_size(box, 720, 336);
    lv_obj_align(box, LV_ALIGN_TOP_MID, 0, 12);
    lv_obj_set_style_bg_color(box, lv_color_hex(0x1E2430), 0);
    lv_obj_set_style_radius(box, 14, 0);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *hdr = lv_label_create(box);
    lv_obj_set_style_text_font(hdr, &lv_font_montserrat_20, 0);
    lv_label_set_text(hdr, "Edit Panel (ha_dashboard.json)");
    lv_obj_set_pos(hdr, 0, 0);

    lv_obj_t *lt = lv_label_create(box);
    lv_obj_set_pos(lt, 0, 42);
    lv_label_set_text(lt, "Title:");
    g_pe_ta_title = lv_textarea_create(box);
    lv_obj_set_pos(g_pe_ta_title, 70, 34);
    lv_obj_set_size(g_pe_ta_title, 280, 38);
    lv_obj_set_style_text_font(g_pe_ta_title, g_font_cjk_16, 0);
    lv_textarea_set_one_line(g_pe_ta_title, true);
    lv_obj_add_event_cb(g_pe_ta_title, pe_ta_focus_cb, LV_EVENT_ALL, NULL);

    g_pe_cb_bg = lv_checkbox_create(box);
    lv_checkbox_set_text(g_pe_cb_bg, "Background");
    lv_obj_set_pos(g_pe_cb_bg, 370, 42);

    g_pe_cb_border = lv_checkbox_create(box);
    lv_checkbox_set_text(g_pe_cb_border, "Border");
    lv_obj_set_pos(g_pe_cb_border, 535, 42);

    const char *pnames[6] = {"Column", "Row", "Width", "Height", "Grid Cols", "Grid Rows"};
    for (int i = 0; i < 6; i++) {
        int col_i = i % 3;
        int row_i = i / 3;
        int bx = col_i * 226;
        int by = 86 + row_i * 74;
        lv_obj_t *pl = lv_label_create(box);
        lv_obj_set_pos(pl, bx, by);
        lv_label_set_text(pl, pnames[i]);

        lv_obj_t *bm = lv_button_create(box);
        lv_obj_set_pos(bm, bx, by + 26);
        lv_obj_set_size(bm, 42, 34);
        lv_obj_add_event_cb(bm, pe_step_cb, LV_EVENT_CLICKED, (void *)(intptr_t)((i << 8) | 0));
        lv_obj_t *lm = lv_label_create(bm);
        lv_label_set_text(lm, "-");
        lv_obj_center(lm);

        g_pe_lbl_vals[i] = lv_label_create(box);
        lv_obj_set_pos(g_pe_lbl_vals[i], bx + 50, by + 34);
        lv_label_set_text(g_pe_lbl_vals[i], "Auto");

        lv_obj_t *bp = lv_button_create(box);
        lv_obj_set_pos(bp, bx + 98, by + 26);
        lv_obj_set_size(bp, 42, 34);
        lv_obj_add_event_cb(bp, pe_step_cb, LV_EVENT_CLICKED, (void *)(intptr_t)((i << 8) | 1));
        lv_obj_t *lp = lv_label_create(bp);
        lv_label_set_text(lp, "+");
        lv_obj_center(lp);
    }

    lv_obj_t *bsave = lv_button_create(box);
    lv_obj_set_pos(bsave, 0, 248);
    lv_obj_set_size(bsave, 150, 44);
    lv_obj_set_style_bg_color(bsave, lv_color_hex(0x2563EB), 0);
    lv_obj_add_event_cb(bsave, pe_save_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *ls = lv_label_create(bsave);
    lv_label_set_text(ls, "Save");
    lv_obj_center(ls);

    lv_obj_t *bdel = lv_button_create(box);
    lv_obj_set_pos(bdel, 170, 248);
    lv_obj_set_size(bdel, 150, 44);
    lv_obj_set_style_bg_color(bdel, lv_color_hex(0xDC2626), 0);
    lv_obj_add_event_cb(bdel, pe_delete_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *ld = lv_label_create(bdel);
    lv_label_set_text(ld, "Delete");
    lv_obj_center(ld);

    lv_obj_t *bcan = lv_button_create(box);
    lv_obj_set_pos(bcan, 340, 248);
    lv_obj_set_size(bcan, 150, 44);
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

static void open_panel_editor_modal(dash_node_t *parent_panel, dash_subpage_t *parent_sp,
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
        g_pe_vals[0] = node->column;
        g_pe_vals[1] = node->row;
        g_pe_vals[2] = node->width;
        g_pe_vals[3] = node->height;
        g_pe_vals[4] = node->grid_columns;
        g_pe_vals[5] = node->grid_rows;
    } else {
        lv_textarea_set_text(g_pe_ta_title, "New Panel");
        lv_obj_add_state(g_pe_cb_bg, LV_STATE_CHECKED);
        lv_obj_add_state(g_pe_cb_border, LV_STATE_CHECKED);
        g_pe_vals[0] = -1; g_pe_vals[1] = -1;
        g_pe_vals[2] = parent_panel ? 1 : 3;
        g_pe_vals[3] = parent_panel ? 1 : 4;
        g_pe_vals[4] = 2; g_pe_vals[5] = 4;
    }
    for (int i = 0; i < 6; i++) pe_update_lbl(i);
    lv_obj_remove_flag(g_pe_modal, LV_OBJ_FLAG_HIDDEN);
}

static void build_editor_modal(void);

static void ed_kb_cb(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_READY || code == LV_EVENT_CANCEL) {
        lv_obj_add_flag(g_ed_kb, LV_OBJ_FLAG_HIDDEN);
    }
}

static void ed_ta_focus_cb(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *ta = lv_event_get_target(e);
    if (code == LV_EVENT_FOCUSED && g_ed_kb) {
        lv_keyboard_set_textarea(g_ed_kb, ta);
        lv_obj_remove_flag(g_ed_kb, LV_OBJ_FLAG_HIDDEN);
    }
}

static void update_pos_label(int idx) {
    if (idx < 2 && g_ed_vals[idx] < 0) {
        lv_label_set_text(g_ed_lbl_pos[idx], "Auto");
    } else {
        lv_label_set_text_fmt(g_ed_lbl_pos[idx], "%d", g_ed_vals[idx]);
    }
}

static void ed_step_cb(lv_event_t *e) {
    int packed = (int)(intptr_t)lv_event_get_user_data(e);
    int idx = (packed >> 8) & 0xF;
    int delta = (packed & 0xFF) ? 1 : -1;
    int gc = g_ed_parent_panel ? g_ed_parent_panel->grid_columns : g_dash.grid_columns;
    int gr = g_ed_parent_panel ? g_ed_parent_panel->grid_rows : g_dash.grid_rows;
    if (gc <= 0) gc = 2;
    if (gr <= 0) gr = 8;
    int maxv[4] = {gc - 1, gr - 1, gc, gr};
    int minv[4] = {-1, -1, 1, 1};
    g_ed_vals[idx] += delta;
    if (g_ed_vals[idx] < minv[idx]) g_ed_vals[idx] = minv[idx];
    if (g_ed_vals[idx] > maxv[idx]) g_ed_vals[idx] = maxv[idx];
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
        c->column = g_ed_vals[0];
        c->row    = g_ed_vals[1];
        c->width  = g_ed_vals[2];
        c->height = g_ed_vals[3];
        c->dimmable = (g_ed_cb_dim && lv_obj_has_state(g_ed_cb_dim, LV_STATE_CHECKED));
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

static void build_editor_modal(void) {
    if (g_ed_modal) return;
    g_ed_modal = lv_obj_create(lv_screen_active());
    lv_obj_set_size(g_ed_modal, 1024, 600);
    lv_obj_set_style_bg_color(g_ed_modal, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(g_ed_modal, LV_OPA_80, 0);
    lv_obj_set_style_border_width(g_ed_modal, 0, 0);
    lv_obj_add_flag(g_ed_modal, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *box = lv_obj_create(g_ed_modal);
    lv_obj_set_size(box, 700, 316);
    lv_obj_align(box, LV_ALIGN_TOP_MID, 0, 14);
    lv_obj_set_style_bg_color(box, lv_color_hex(0x1E2430), 0);
    lv_obj_set_style_radius(box, 14, 0);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *hdr = lv_label_create(box);
    lv_obj_set_style_text_font(hdr, &lv_font_montserrat_20, 0);
    lv_label_set_text(hdr, "Edit Card (ha_dashboard.json)");
    lv_obj_set_pos(hdr, 0, 0);

    lv_obj_t *lt = lv_label_create(box);
    lv_obj_set_pos(lt, 0, 42);
    lv_label_set_text(lt, "Type:");
    g_ed_dd_type = lv_dropdown_create(box);
    lv_dropdown_set_options(g_ed_dd_type, g_type_opts);
    lv_obj_set_pos(g_ed_dd_type, 70, 34);
    lv_obj_set_size(g_ed_dd_type, 160, 38);

    lv_obj_t *li = lv_label_create(box);
    lv_obj_set_pos(li, 240, 42);
    lv_label_set_text(li, "Icon:");
    g_ed_ta_icon = lv_textarea_create(box);
    lv_obj_set_pos(g_ed_ta_icon, 295, 34);
    lv_obj_set_size(g_ed_ta_icon, 220, 38);
    lv_textarea_set_one_line(g_ed_ta_icon, true);
    lv_obj_add_event_cb(g_ed_ta_icon, ed_ta_focus_cb, LV_EVENT_ALL, NULL);

    g_ed_cb_dim = lv_checkbox_create(box);
    lv_checkbox_set_text(g_ed_cb_dim, "Dimmable");
    lv_obj_set_pos(g_ed_cb_dim, 535, 42);

    lv_obj_t *ltt = lv_label_create(box);
    lv_obj_set_pos(ltt, 0, 90);
    lv_label_set_text(ltt, "Title:");
    g_ed_ta_title = lv_textarea_create(box);
    lv_obj_set_pos(g_ed_ta_title, 90, 82);
    lv_obj_set_size(g_ed_ta_title, 240, 38);
    lv_obj_set_style_text_font(g_ed_ta_title, g_font_cjk_16, 0);
    lv_textarea_set_one_line(g_ed_ta_title, true);
    lv_obj_add_event_cb(g_ed_ta_title, ed_ta_focus_cb, LV_EVENT_ALL, NULL);

    lv_obj_t *le = lv_label_create(box);
    lv_obj_set_pos(le, 350, 90);
    lv_label_set_text(le, "Entity:");
    g_ed_ta_eid = lv_textarea_create(box);
    lv_obj_set_pos(g_ed_ta_eid, 415, 82);
    lv_obj_set_size(g_ed_ta_eid, 245, 38);
    lv_textarea_set_one_line(g_ed_ta_eid, true);
    lv_obj_add_event_cb(g_ed_ta_eid, ed_ta_focus_cb, LV_EVENT_ALL, NULL);

    const char *pnames[4] = {"Column", "Row", "Width", "Height"};
    for (int i = 0; i < 4; i++) {
        int bx = i * 165;
        lv_obj_t *pl = lv_label_create(box);
        lv_obj_set_pos(pl, bx, 142);
        lv_label_set_text(pl, pnames[i]);

        lv_obj_t *bm = lv_button_create(box);
        lv_obj_set_pos(bm, bx, 168);
        lv_obj_set_size(bm, 42, 36);
        lv_obj_add_event_cb(bm, ed_step_cb, LV_EVENT_CLICKED, (void *)(intptr_t)((i << 8) | 0));
        lv_obj_t *lm = lv_label_create(bm);
        lv_label_set_text(lm, "-");
        lv_obj_center(lm);

        g_ed_lbl_pos[i] = lv_label_create(box);
        lv_obj_set_pos(g_ed_lbl_pos[i], bx + 48, 176);
        lv_label_set_text(g_ed_lbl_pos[i], "Auto");

        lv_obj_t *bp = lv_button_create(box);
        lv_obj_set_pos(bp, bx + 92, 168);
        lv_obj_set_size(bp, 42, 36);
        lv_obj_add_event_cb(bp, ed_step_cb, LV_EVENT_CLICKED, (void *)(intptr_t)((i << 8) | 1));
        lv_obj_t *lp = lv_label_create(bp);
        lv_label_set_text(lp, "+");
        lv_obj_center(lp);
    }

    lv_obj_t *bsave = lv_button_create(box);
    lv_obj_set_pos(bsave, 0, 228);
    lv_obj_set_size(bsave, 150, 44);
    lv_obj_set_style_bg_color(bsave, lv_color_hex(0x2563EB), 0);
    lv_obj_add_event_cb(bsave, ed_save_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *ls = lv_label_create(bsave);
    lv_label_set_text(ls, "Save");
    lv_obj_center(ls);

    lv_obj_t *bdel = lv_button_create(box);
    lv_obj_set_pos(bdel, 170, 228);
    lv_obj_set_size(bdel, 150, 44);
    lv_obj_set_style_bg_color(bdel, lv_color_hex(0xDC2626), 0);
    lv_obj_add_event_cb(bdel, ed_delete_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *ld = lv_label_create(bdel);
    lv_label_set_text(ld, "Delete");
    lv_obj_center(ld);

    lv_obj_t *bcan = lv_button_create(box);
    lv_obj_set_pos(bcan, 340, 228);
    lv_obj_set_size(bcan, 150, 44);
    lv_obj_set_style_bg_color(bcan, lv_color_hex(0x4B5563), 0);
    lv_obj_add_event_cb(bcan, ed_cancel_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *lc = lv_label_create(bcan);
    lv_label_set_text(lc, "Cancel");
    lv_obj_center(lc);

    g_ed_kb = lv_keyboard_create(g_ed_modal);
    lv_obj_set_size(g_ed_kb, 1024, 250);
    lv_obj_align(g_ed_kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_add_flag(g_ed_kb, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(g_ed_kb, ed_kb_cb, LV_EVENT_ALL, NULL);
}

static void open_editor_modal(dash_node_t *parent_panel, dash_subpage_t *parent_sp,
                              int item_idx, dash_node_t *node) {
    build_editor_modal();
    g_ed_parent_panel = parent_panel;
    g_ed_parent_sp = parent_sp;
    g_ed_item_idx = item_idx;
    g_ed_node = node;

    if (node) {
        lv_dropdown_set_selected(g_ed_dd_type, (uint32_t)find_type_idx(node->type));
        lv_textarea_set_text(g_ed_ta_icon, node->icon);
        lv_textarea_set_text(g_ed_ta_title, node->title);
        lv_textarea_set_text(g_ed_ta_eid, node->entity_id);
        if (node->dimmable) lv_obj_add_state(g_ed_cb_dim, LV_STATE_CHECKED);
        else lv_obj_remove_state(g_ed_cb_dim, LV_STATE_CHECKED);
        g_ed_vals[0] = node->column;
        g_ed_vals[1] = node->row;
        g_ed_vals[2] = node->width;
        g_ed_vals[3] = node->height;
    } else {
        lv_dropdown_set_selected(g_ed_dd_type, 0);
        lv_textarea_set_text(g_ed_ta_icon, "mdi:ceiling-light");
        lv_textarea_set_text(g_ed_ta_title, "New Card");
        lv_textarea_set_text(g_ed_ta_eid, "switch.new");
        lv_obj_remove_state(g_ed_cb_dim, LV_STATE_CHECKED);
        g_ed_vals[0] = -1; g_ed_vals[1] = -1; g_ed_vals[2] = 1; g_ed_vals[3] = 1;
    }
    for (int i = 0; i < 4; i++) update_pos_label(i);
    lv_obj_remove_flag(g_ed_modal, LV_OBJ_FLAG_HIDDEN);
}

static void grid_place_item(bool occ[MAX_GRID_DIM][MAX_GRID_DIM], int cols, int rows,
                            const dash_node_t *n, int *out_c, int *out_r, int *out_w, int *out_h) {
    int w = n->width > 0 ? n->width : 1;
    int h = n->height > 0 ? n->height : 1;
    if (w > cols) w = cols;
    if (h > rows) h = rows;

    int placed_c = 0, placed_r = 0;
    if (n->column >= 0 && n->row >= 0) {
        placed_c = (n->column < cols) ? n->column : (cols - 1);
        placed_r = (n->row < rows) ? n->row : (rows - 1);
        if (placed_c + w > cols) w = cols - placed_c;
        if (placed_r + h > rows) h = rows - placed_r;
    } else {
        bool found = false;
        for (int r = 0; r <= rows - h && !found; r++) {
            for (int c = 0; c <= cols - w && !found; c++) {
                bool free_blk = true;
                for (int rr = r; rr < r + h && free_blk; rr++) {
                    for (int cc = c; cc < c + w; cc++) {
                        if (occ[rr][cc]) { free_blk = false; break; }
                    }
                }
                if (free_blk) {
                    placed_c = c;
                    placed_r = r;
                    found = true;
                }
            }
        }
    }
    for (int rr = placed_r; rr < placed_r + h && rr < MAX_GRID_DIM; rr++) {
        for (int cc = placed_c; cc < placed_c + w && cc < MAX_GRID_DIM; cc++) {
            occ[rr][cc] = true;
        }
    }
    *out_c = placed_c; *out_r = placed_r; *out_w = w; *out_h = h;
}

static void render_items(lv_obj_t *parent_lv, int area_w, int area_h, int y_off, int gap,
                         int gcols, int grows, dash_node_t **items, int count,
                         dash_node_t *parent_panel, dash_subpage_t *parent_sp) {
    if (gcols < 1) gcols = 1;
    if (grows < 1) grows = 1;
    if (gcols > MAX_GRID_DIM) gcols = MAX_GRID_DIM;
    if (grows > MAX_GRID_DIM) grows = MAX_GRID_DIM;

    int cell_w = (area_w - (gcols - 1) * gap) / gcols;
    int cell_h = (area_h - (grows - 1) * gap) / grows;

    bool occ[MAX_GRID_DIM][MAX_GRID_DIM];
    memset(occ, 0, sizeof(occ));

    for (int k = 0; k < count; k++) {
        dash_node_t *n = items[k];
        int gc = 0, gr = 0, gw = 1, gh = 1;
        grid_place_item(occ, gcols, grows, n, &gc, &gr, &gw, &gh);

        int px = gc * (cell_w + gap);
        int py = y_off + gr * (cell_h + gap);
        int pw = gw * cell_w + (gw - 1) * gap;
        int ph = gh * cell_h + (gh - 1) * gap;

        if (strcmp(n->type, "panel") == 0) {
            bool has_chrome = (n->show_background || n->show_border);
            int pad = has_chrome ? 10 : (g_edit_mode ? 4 : 0);
            lv_obj_t *panel_obj = lv_obj_create(parent_lv);
            lv_obj_set_pos(panel_obj, px, py);
            lv_obj_set_size(panel_obj, pw, ph);
            lv_obj_set_style_bg_color(panel_obj, lv_color_hex(0x161B24), 0);
            lv_obj_set_style_bg_opa(panel_obj, n->show_background ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
            lv_obj_set_style_border_color(panel_obj, lv_color_hex(g_edit_mode ? 0x38BDF8 : 0x232B38), 0);
            lv_obj_set_style_border_width(panel_obj, g_edit_mode ? 1 : (n->show_border ? 1 : 0), 0);
            lv_obj_set_style_radius(panel_obj, has_chrome ? 12 : 0, 0);
            lv_obj_set_style_pad_all(panel_obj, pad, 0);
            lv_obj_remove_flag(panel_obj, LV_OBJ_FLAG_SCROLLABLE);

            int hdr_h = 0;
            if (n->title[0]) {
                lv_obj_t *plbl = lv_label_create(panel_obj);
                lv_obj_set_style_text_font(plbl, g_font_cjk_16, 0);
                lv_obj_set_style_text_color(plbl, lv_color_hex(0x9CA3AF), 0);
                lv_label_set_text(plbl, n->title);
                lv_obj_set_pos(plbl, 2, 0);
                hdr_h = 26;
            } else if (g_edit_mode) {
                hdr_h = 28;
            }

            int inner_w = pw - 2 * pad;
            int inner_h = ph - 2 * pad - hdr_h;
            render_items(panel_obj, inner_w, inner_h, hdr_h, INNER_GAP,
                         n->grid_columns, n->grid_rows, n->items, n->item_count,
                         n, parent_sp);

            if (g_edit_mode) {
                if (g_panel_ctx_cnt < MAX_PANEL_CTXS) {
                    int pctx = g_panel_ctx_cnt++;
                    g_panel_ctxs[pctx].node = n;
                    g_panel_ctxs[pctx].parent_panel = parent_panel;
                    g_panel_ctxs[pctx].parent_sp = parent_sp;
                    g_panel_ctxs[pctx].item_idx = k;

                    lv_obj_t *ebtn = lv_button_create(panel_obj);
                    lv_obj_set_size(ebtn, 56, 24);
                    lv_obj_align(ebtn, LV_ALIGN_TOP_RIGHT, -148, -2);
                    lv_obj_set_style_bg_color(ebtn, lv_color_hex(0x2563EB), 0);
                    lv_obj_add_event_cb(ebtn, edit_panel_btn_cb, LV_EVENT_CLICKED, (void *)(intptr_t)pctx);
                    lv_obj_t *el = lv_label_create(ebtn);
                    lv_label_set_text(el, "Edit");
                    lv_obj_center(el);
                }
                if (g_add_ctx_cnt < MAX_ADD_CTXS) {
                    int ctx_idx = g_add_ctx_cnt++;
                    g_add_ctxs[ctx_idx].panel = n;
                    g_add_ctxs[ctx_idx].sp = parent_sp;

                    lv_obj_t *ap_btn = lv_button_create(panel_obj);
                    lv_obj_set_size(ap_btn, 72, 24);
                    lv_obj_align(ap_btn, LV_ALIGN_TOP_RIGHT, -72, -2);
                    lv_obj_set_style_bg_color(ap_btn, lv_color_hex(0x059669), 0);
                    lv_obj_add_event_cb(ap_btn, add_panel_btn_cb, LV_EVENT_CLICKED, (void *)(intptr_t)ctx_idx);
                    lv_obj_t *apl = lv_label_create(ap_btn);
                    lv_label_set_text(apl, "+Panel");
                    lv_obj_center(apl);

                    lv_obj_t *add_btn = lv_button_create(panel_obj);
                    lv_obj_set_size(add_btn, 68, 24);
                    lv_obj_align(add_btn, LV_ALIGN_TOP_RIGHT, 0, -2);
                    lv_obj_set_style_bg_color(add_btn, lv_color_hex(0xD97706), 0);
                    lv_obj_add_event_cb(add_btn, add_card_btn_cb, LV_EVENT_CLICKED, (void *)(intptr_t)ctx_idx);
                    lv_obj_t *al = lv_label_create(add_btn);
                    lv_label_set_text(al, "+Card");
                    lv_obj_center(al);
                }
            }
        } else if (g_cards_rt_cnt < MAX_RT_CARDS) {
            lv_obj_t *card = lv_obj_create(parent_lv);
            lv_obj_set_pos(card, px, py);
            lv_obj_set_size(card, pw, ph);
            lv_obj_set_style_bg_color(card, lv_color_hex(0x1D232F), 0);
            lv_obj_set_style_border_color(card, lv_color_hex(g_edit_mode ? 0xF59E0B : 0x2A3242), 0);
            lv_obj_set_style_border_width(card, g_edit_mode ? 2 : 1, 0);
            lv_obj_set_style_radius(card, 8, 0);
            lv_obj_set_style_pad_all(card, 8, 0);
            lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);
            lv_obj_remove_flag(card, LV_OBJ_FLAG_PRESS_LOCK);

            int rt_idx = g_cards_rt_cnt++;
            card_rt_t *rt = &g_cards_rt[rt_idx];
            memset(rt, 0, sizeof(*rt));
            rt->node = n;
            rt->parent_panel = parent_panel;
            rt->parent_sp = parent_sp;
            rt->item_idx = k;
            rt->card_obj = card;

            lv_obj_add_event_cb(card, card_click_cb, LV_EVENT_CLICKED, (void *)(intptr_t)rt_idx);

            bool compact = (ph < 90);
            rt->icon_lbl = lv_label_create(card);
            char card_icon_utf8[8];
            mdi_get_utf8(n->icon, card_icon_utf8, sizeof(card_icon_utf8));
            lv_obj_set_style_text_font(rt->icon_lbl, g_font_mdi_28, 0);
            lv_obj_set_style_text_color(rt->icon_lbl, lv_color_hex(0x6B7280), 0);
            lv_label_set_text(rt->icon_lbl, card_icon_utf8);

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
                lv_obj_set_width(tlbl, pw - 56);
                lv_obj_set_style_text_font(rt->state_lbl,
                    strcmp(n->type, "sensor") == 0 ? g_font_cjk_24 : g_font_cjk_16, 0);
                lv_obj_set_pos(rt->state_lbl, 2, (ph >= 160) ? 46 : 38);

                if (strcmp(n->type, "light") == 0 && n->dimmable && ph >= 160) {
                    rt->slider = lv_slider_create(card);
                    lv_obj_set_size(rt->slider, pw - 28, 16);
                    lv_obj_align(rt->slider, LV_ALIGN_BOTTOM_MID, 0, -4);
                    lv_slider_set_range(rt->slider, 0, 100);
                    lv_obj_add_event_cb(rt->slider, light_slider_cb, LV_EVENT_PRESSING, (void *)(intptr_t)rt_idx);
                    lv_obj_add_event_cb(rt->slider, light_slider_cb, LV_EVENT_RELEASED, (void *)(intptr_t)rt_idx);
                }
            }
        }
    }
}

void ui_dashboard_rebuild(void) {
    for (int i = 0; i < DASH_MAX_PAGES; i++) {
        if (g_nav_btns[i]) { lv_obj_delete(g_nav_btns[i]); g_nav_btns[i] = NULL; }
        if (g_pages[i])    { lv_obj_delete(g_pages[i]);    g_pages[i] = NULL; }
    }
    g_cards_rt_cnt = 0;
    g_add_ctx_cnt = 0;
    g_panel_ctx_cnt = 0;

    for (int i = 0; i < g_dash.page_count; i++) {
        dash_page_t *pg = &g_dash.pages[i];

        lv_obj_t *btn = lv_button_create(g_sidebar);
        lv_obj_set_pos(btn, 0, i * 76);
        lv_obj_set_size(btn, SIDEBAR_W, 72);
        lv_obj_set_style_radius(btn, 0, 0);
        lv_obj_add_event_cb(btn, nav_btn_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_t *blbl = lv_label_create(btn);
        char icon_utf8[8];
        mdi_get_utf8(pg->icon, icon_utf8, sizeof(icon_utf8));
        lv_obj_set_style_text_font(blbl, g_font_mdi_24, 0);
        lv_label_set_text(blbl, icon_utf8);
        lv_obj_center(blbl);
        g_nav_btns[i] = btn;

        lv_obj_t *page = lv_obj_create(g_content);
        lv_obj_set_pos(page, 0, 0);
        lv_obj_set_size(page, CONTENT_W, 600);
        lv_obj_set_style_bg_opa(page, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(page, 0, 0);
        lv_obj_set_style_pad_all(page, 0, 0);
        lv_obj_remove_flag(page, LV_OBJ_FLAG_SCROLLABLE);
        g_pages[i] = page;

        lv_obj_t *tv = lv_tabview_create(page);
        lv_tabview_set_tab_bar_size(tv, 48);
        lv_obj_set_size(tv, CONTENT_W, 600);
        lv_obj_set_style_bg_opa(tv, LV_OPA_TRANSP, 0);
        lv_obj_set_style_text_font(lv_tabview_get_tab_bar(tv), g_font_cjk_16, 0);

        for (int j = 0; j < pg->subpage_count; j++) {
            dash_subpage_t *sp = &pg->subpages[j];
            lv_obj_t *tab = lv_tabview_add_tab(tv, sp->title[0] ? sp->title : "Tab");
            lv_obj_set_style_pad_all(tab, 12, 0);
            lv_obj_remove_flag(tab, LV_OBJ_FLAG_SCROLLABLE);

            render_items(tab, 928, 528, 0, OUTER_GAP,
                         g_dash.grid_columns, g_dash.grid_rows,
                         sp->items, sp->item_count, NULL, sp);

            if (g_edit_mode && g_add_ctx_cnt < MAX_ADD_CTXS) {
                int ctx_idx = g_add_ctx_cnt++;
                g_add_ctxs[ctx_idx].panel = NULL;
                g_add_ctxs[ctx_idx].sp = sp;
                lv_obj_t *ap_btn = lv_button_create(tab);
                lv_obj_set_size(ap_btn, 92, 30);
                lv_obj_align(ap_btn, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
                lv_obj_set_style_bg_color(ap_btn, lv_color_hex(0x059669), 0);
                lv_obj_add_event_cb(ap_btn, add_panel_btn_cb, LV_EVENT_CLICKED, (void *)(intptr_t)ctx_idx);
                lv_obj_t *apl = lv_label_create(ap_btn);
                lv_label_set_text(apl, "+ Panel");
                lv_obj_center(apl);
            }
        }
    }

    if (g_active_tab >= g_dash.page_count) g_active_tab = 0;
    select_primary_tab(g_active_tab);
    ui_dashboard_refresh_states();
}

void ui_dashboard_init(lv_obj_t *sidebar, lv_obj_t *content,
                       lv_obj_t *settings_btn, lv_obj_t *settings_page) {
    g_sidebar = sidebar;
    g_content = content;
    g_settings_btn = settings_btn;
    g_settings_page = settings_page;
    lv_obj_add_event_cb(g_settings_btn, nav_btn_cb, LV_EVENT_CLICKED, (void *)(intptr_t)-1);

    dash_cfg_load();
    g_active_tab = (g_dash.page_count > 0) ? 0 : -1;
    ui_dashboard_rebuild();
}

void ui_dashboard_refresh_states(void) {
    for (int i = 0; i < g_cards_rt_cnt; i++) {
        card_rt_t *rt = &g_cards_rt[i];
        dash_node_t *c = rt->node;
        ha_entity_t ent;
        if (!ha_api_get_entity(c->entity_id, &ent)) continue;

        bool is_on = (strcmp(ent.state, "on") == 0);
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
            if (!g_edit_mode) {
                lv_obj_set_style_border_color(rt->card_obj, lv_color_hex(is_on ? 0x3B475E : 0x2A3242), 0);
            }
            lv_obj_set_style_text_color(rt->icon_lbl, lv_color_hex(is_on ? 0xFBBF24 : 0x4B5563), 0);
            lv_obj_set_style_text_color(rt->state_lbl, lv_color_hex(is_on ? 0xE5E7EB : 0x6B7280), 0);
        } else if (strcmp(c->type, "switch") == 0) {
            lv_label_set_text(rt->state_lbl, is_on ? "ON" : "OFF");
            lv_obj_set_style_bg_color(rt->card_obj, lv_color_hex(is_on ? 0x222B3A : 0x1D232F), 0);
            if (!g_edit_mode) {
                lv_obj_set_style_border_color(rt->card_obj, lv_color_hex(is_on ? 0x3B475E : 0x2A3242), 0);
            }
            lv_obj_set_style_text_color(rt->icon_lbl, lv_color_hex(is_on ? 0x10B981 : 0x4B5563), 0);
            lv_obj_set_style_text_color(rt->state_lbl, lv_color_hex(is_on ? 0xE5E7EB : 0x6B7280), 0);
        } else if (strcmp(c->type, "sensor") == 0) {
            if (ent.unit[0]) {
                lv_label_set_text_fmt(rt->state_lbl, "%s %s", ent.state, ent.unit);
            } else {
                lv_label_set_text(rt->state_lbl, ent.state);
            }
            lv_obj_set_style_text_color(rt->state_lbl, lv_color_hex(0xF3F4F6), 0);
        }
    }
}

void ui_dashboard_set_edit_mode(bool enabled) {
    if (g_edit_mode == enabled) return;
    g_edit_mode = enabled;
    ui_dashboard_rebuild();
}

bool ui_dashboard_get_edit_mode(void) {
    return g_edit_mode;
}
