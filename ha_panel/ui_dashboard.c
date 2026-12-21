#include "ui_dashboard.h"
#include "app_fonts.h"
#include "cam_mgr.h"
#include "card_common.h"
#include "dash_cfg.h"
#include "ha_api.h"
#include "mdi_icons.h"
#include "ui_editor.h"
#include "ui_settings.h"
#include <stdio.h>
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
} panel_ctx_t;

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

#define MAX_PANEL_CTXS 128
static panel_ctx_t g_panel_ctxs[MAX_PANEL_CTXS];
static int g_panel_ctx_cnt = 0;
static lv_obj_t *g_page_tvs[DASH_MAX_PAGES];
static int g_build_page_idx = 0;
static int g_build_subpage_idx = 0;

card_rt_t *ui_dashboard_get_rt_cards(void) { return g_cards_rt; }
int ui_dashboard_get_rt_count(void) { return g_cards_rt_cnt; }

static void select_primary_tab(int idx) {
    int prev_tab = g_active_tab;
    if (prev_tab == -1 && idx != -1) {
        ui_settings_on_leave();
    }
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
        cam_mgr_set_active_subpage(-1, 0);
    } else {
        lv_obj_add_flag(g_settings_page, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_bg_color(g_settings_btn, lv_color_hex(0x151922), 0);
        int sp = (idx >= 0 && idx < DASH_MAX_PAGES && g_page_tvs[idx]) ?
                 (int)lv_tabview_get_tab_active(g_page_tvs[idx]) : 0;
        cam_mgr_set_active_subpage(idx, sp);
    }
}

static void subpage_tab_cb(lv_event_t *e) {
    int page_idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (page_idx == g_active_tab && g_page_tvs[page_idx]) {
        cam_mgr_set_active_subpage(page_idx, (int)lv_tabview_get_tab_active(g_page_tvs[page_idx]));
    }
}

static void nav_btn_cb(lv_event_t *e) {
    select_primary_tab((int)(intptr_t)lv_event_get_user_data(e));
}

static void card_click_cb(lv_event_t *e) {
    card_rt_t *rt = (card_rt_t *)lv_event_get_user_data(e);
    if (!rt || !rt->node) return;

    lv_indev_t *indev = lv_indev_active();
    if (indev) {
        lv_point_t pt;
        lv_area_t area;
        lv_indev_get_point(indev, &pt);
        lv_obj_get_coords(rt->card_obj, &area);
        if (pt.x < area.x1 || pt.x > area.x2 || pt.y < area.y1 || pt.y > area.y2) return;
    }

    if (g_edit_mode) {
        ui_editor_open_card(rt->parent_panel, rt->parent_sp, rt->item_idx, rt->node);
        return;
    }

    if (strcmp(rt->node->type, "sensor") == 0 || strcmp(rt->node->type, "cover") == 0 ||
        strcmp(rt->node->type, "vacuum") == 0) {
        ha_api_request_refresh();
    } else if (strcmp(rt->node->type, "climate") == 0) {
        card_climate_click(rt);
    } else if (strcmp(rt->node->type, "camera") == 0) {
        card_camera_click(rt);
    } else {
        card_switch_click(rt);
    }
}

static void edit_panel_btn_cb(lv_event_t *e) {
    panel_ctx_t *ctx = (panel_ctx_t *)lv_event_get_user_data(e);
    if (ctx) ui_editor_open_panel(ctx->parent_panel, ctx->parent_sp, ctx->item_idx, ctx->node);
}

static void add_panel_btn_cb(lv_event_t *e) {
    panel_ctx_t *ctx = (panel_ctx_t *)lv_event_get_user_data(e);
    if (ctx) ui_editor_open_panel(ctx->node, ctx->parent_sp, -1, NULL);
}

static void add_card_btn_cb(lv_event_t *e) {
    panel_ctx_t *ctx = (panel_ctx_t *)lv_event_get_user_data(e);
    if (ctx) ui_editor_open_card(ctx->node, ctx->parent_sp, -1, NULL);
}

static void grid_place_item(bool occ[MAX_GRID_DIM][MAX_GRID_DIM], int cols, int rows,
                            const dash_node_t *n, int *out_c, int *out_r, int *out_w, int *out_h) {
    int w = n->column_span > 0 ? n->column_span : 1;
    int h = n->row_span > 0 ? n->row_span : 1;
    if (w > cols) w = cols;
    if (h > rows) h = rows;

    int placed_c = 0, placed_r = 0;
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
    for (int rr = placed_r; rr < placed_r + h && rr < MAX_GRID_DIM; rr++) {
        for (int cc = placed_c; cc < placed_c + w && cc < MAX_GRID_DIM; cc++) {
            occ[rr][cc] = true;
        }
    }
    *out_c = placed_c; *out_r = placed_r; *out_w = w; *out_h = h;
}

static lv_obj_t *make_mini_btn(lv_obj_t *parent, const char *txt, int w, int x_off,
                               uint32_t bg_hex, lv_event_cb_t cb, void *user_data) {
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_size(b, w, 24);
    lv_obj_align(b, LV_ALIGN_TOP_RIGHT, x_off, -2);
    lv_obj_set_style_bg_color(b, lv_color_hex(bg_hex), 0);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user_data);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_obj_center(l);
    return b;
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

            int child_gap = (n->gap >= 0) ? n->gap :
                ((n->item_count > 0 && strcmp(n->items[0]->type, "camera") == 0) ? 1 : INNER_GAP);
            render_items(panel_obj, pw - 2 * pad, ph - 2 * pad - hdr_h, hdr_h, child_gap,
                         n->grid_columns, n->grid_rows, n->items, n->item_count,
                         n, parent_sp);

            if (g_edit_mode && g_panel_ctx_cnt < MAX_PANEL_CTXS) {
                panel_ctx_t *pctx = &g_panel_ctxs[g_panel_ctx_cnt++];
                pctx->node = n;
                pctx->parent_panel = parent_panel;
                pctx->parent_sp = parent_sp;
                pctx->item_idx = k;
                make_mini_btn(panel_obj, "Edit",   56, -148, 0x2563EB, edit_panel_btn_cb, pctx);
                make_mini_btn(panel_obj, "+Panel", 72,  -72, 0x059669, add_panel_btn_cb,  pctx);
                make_mini_btn(panel_obj, "+Card",  68,    0, 0xD97706, add_card_btn_cb,   pctx);
            }
        } else if (g_cards_rt_cnt < MAX_RT_CARDS) {
            lv_obj_t *card = lv_obj_create(parent_lv);
            lv_obj_set_pos(card, px, py);
            lv_obj_set_size(card, pw, ph);
            lv_obj_set_style_bg_color(card, lv_color_hex(0x1D232F), 0);
            bool is_cam = (strcmp(n->type, "camera") == 0);
            int rad = (n->radius >= 0) ? n->radius : (is_cam ? 0 : 8);
            lv_obj_set_style_border_color(card, lv_color_hex(g_edit_mode ? 0xF59E0B : 0x2A3242), 0);
            lv_obj_set_style_border_width(card, g_edit_mode ? 2 : (is_cam ? 0 : 1), 0);
            lv_obj_set_style_radius(card, rad, 0);
            lv_obj_set_style_pad_all(card, is_cam ? 0 : 8, 0);
            lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);
            lv_obj_remove_flag(card, LV_OBJ_FLAG_PRESS_LOCK);

            int rt_idx = g_cards_rt_cnt++;
            card_rt_t *rt = &g_cards_rt[rt_idx];
            memset(rt, 0, sizeof(*rt));
            rt->node = n;
            rt->parent_panel = parent_panel;
            rt->parent_sp = parent_sp;
            rt->item_idx = k;
            rt->page_idx = g_build_page_idx;
            rt->subpage_idx = g_build_subpage_idx;
            rt->pw = pw;
            rt->ph = ph;
            rt->card_obj = card;

            lv_obj_add_event_cb(card, card_click_cb, LV_EVENT_CLICKED, rt);

            if (strcmp(n->type, "sensor") == 0) {
                card_sensor_build(rt);
            } else if (strcmp(n->type, "climate") == 0) {
                card_climate_build(rt, rt_idx);
            } else if (strcmp(n->type, "cover") == 0) {
                card_cover_build(rt);
            } else if (strcmp(n->type, "vacuum") == 0) {
                card_vacuum_build(rt);
            } else if (strcmp(n->type, "camera") == 0) {
                card_camera_build(rt);
            } else {
                card_switch_build(rt, rt_idx);
            }
        }
    }
}

void ui_dashboard_rebuild(void) {
    for (int i = 0; i < DASH_MAX_PAGES; i++) {
        if (g_nav_btns[i]) { lv_obj_delete(g_nav_btns[i]); g_nav_btns[i] = NULL; }
        if (g_pages[i])    { lv_obj_delete(g_pages[i]);    g_pages[i] = NULL; }
        g_page_tvs[i] = NULL;
    }
    g_cards_rt_cnt = 0;
    g_panel_ctx_cnt = 0;

    int nav_h = (g_dash.page_count > 6) ? 62 : 72;
    for (int i = 0; i < g_dash.page_count; i++) {
        dash_page_t *pg = &g_dash.pages[i];

        lv_obj_t *btn = lv_button_create(g_sidebar);
        lv_obj_set_pos(btn, 0, i * (nav_h + 4));
        lv_obj_set_size(btn, SIDEBAR_W, nav_h);
        lv_obj_set_style_radius(btn, 0, 0);
        lv_obj_remove_flag(btn, LV_OBJ_FLAG_PRESS_LOCK);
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

        bool hide_tab_bar = (pg->subpage_count == 1 && pg->subpages[0].title[0] == '\0');
        lv_obj_t *tv = lv_tabview_create(page);
        g_page_tvs[i] = tv;
        lv_tabview_set_tab_bar_size(tv, hide_tab_bar ? 0 : 48);
        lv_obj_set_size(tv, CONTENT_W, 600);
        lv_obj_set_style_bg_opa(tv, LV_OPA_TRANSP, 0);
        lv_obj_set_style_text_font(lv_tabview_get_tab_bar(tv), g_font_cjk_16, 0);
        lv_obj_add_event_cb(tv, subpage_tab_cb, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)i);

        for (int j = 0; j < pg->subpage_count; j++) {
            dash_subpage_t *sp = &pg->subpages[j];
            lv_obj_t *tab = lv_tabview_add_tab(tv, sp->title[0] ? sp->title : "Tab");
            lv_obj_set_style_pad_all(tab, 12, 0);
            lv_obj_remove_flag(tab, LV_OBJ_FLAG_SCROLLABLE);

            g_build_page_idx = i;
            g_build_subpage_idx = j;
            render_items(tab, 928, hide_tab_bar ? 576 : 528, 0, OUTER_GAP,
                         g_dash.grid_columns, g_dash.grid_rows,
                         sp->items, sp->item_count, NULL, sp);

            if (g_edit_mode && g_panel_ctx_cnt < MAX_PANEL_CTXS) {
                panel_ctx_t *pctx = &g_panel_ctxs[g_panel_ctx_cnt++];
                pctx->node = NULL;
                pctx->parent_panel = NULL;
                pctx->parent_sp = sp;
                pctx->item_idx = -1;
                lv_obj_t *ap = make_mini_btn(tab, "+ Panel", 92, 0, 0x059669, add_panel_btn_cb, pctx);
                lv_obj_set_size(ap, 92, 30);
                lv_obj_align(ap, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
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
    lv_obj_remove_flag(g_settings_btn, LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_add_event_cb(g_settings_btn, nav_btn_cb, LV_EVENT_CLICKED, (void *)(intptr_t)-1);

    dash_cfg_load();
    g_active_tab = (g_dash.page_count > 0) ? 0 : -1;
    ui_dashboard_rebuild();
}

void ui_dashboard_refresh_states(void) {
    for (int i = 0; i < g_cards_rt_cnt; i++) {
        card_rt_t *rt = &g_cards_rt[i];
        if (strcmp(rt->node->type, "sensor") == 0) {
            card_sensor_update(rt);
        } else if (strcmp(rt->node->type, "climate") == 0) {
            card_climate_update(rt);
        } else if (strcmp(rt->node->type, "cover") == 0) {
            card_cover_update(rt);
        } else if (strcmp(rt->node->type, "vacuum") == 0) {
            card_vacuum_update(rt);
        } else if (strcmp(rt->node->type, "camera") != 0) {
            card_switch_update(rt);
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
