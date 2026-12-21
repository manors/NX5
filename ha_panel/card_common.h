#ifndef CARD_COMMON_H
#define CARD_COMMON_H

#include "dash_cfg.h"
#include "lvgl.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    dash_node_t *node;
    dash_node_t *parent_panel;
    dash_subpage_t *parent_sp;
    int item_idx;
    int page_idx;
    int subpage_idx;
    int pw;
    int ph;
    lv_obj_t *card_obj;
    lv_obj_t *icon_lbl;
    lv_obj_t *state_lbl;
    lv_obj_t *slider;
    lv_obj_t *chart;
    lv_chart_series_t *chart_ser;
    uint32_t last_hist_sig;
    bool slider_dragging;
    /* Climate card widgets */
    lv_obj_t *clim_cur_lbl;
    lv_obj_t *clim_mode_dd;
    lv_obj_t *clim_mode_lbl;
    lv_obj_t *clim_fan_dd;
    lv_obj_t *clim_fan_lbl;
    char clim_mode_names[6][16];
    char clim_last_on_mode[16];
    int clim_mode_cnt;
    uint32_t last_mode_sig;
    /* Camera card widgets */
    lv_obj_t *cam_img;
    int cam_w;
    int cam_h;
} card_rt_t;

uint32_t card_parse_hex_color(const char *s, uint32_t def);

void card_switch_build(card_rt_t *rt, int rt_idx);
void card_switch_update(card_rt_t *rt);
void card_switch_click(card_rt_t *rt);

void card_sensor_build(card_rt_t *rt);
void card_sensor_update(card_rt_t *rt);

void card_climate_build(card_rt_t *rt, int rt_idx);
void card_climate_update(card_rt_t *rt);
void card_climate_click(card_rt_t *rt);

void card_cover_build(card_rt_t *rt);
void card_cover_update(card_rt_t *rt);

void card_vacuum_build(card_rt_t *rt);
void card_vacuum_update(card_rt_t *rt);

void card_camera_build(card_rt_t *rt);
void card_camera_click(card_rt_t *rt);

#endif
