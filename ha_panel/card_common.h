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
} card_rt_t;

uint32_t card_parse_hex_color(const char *s, uint32_t def);

void card_switch_build(card_rt_t *rt, int rt_idx);
void card_switch_update(card_rt_t *rt);
void card_switch_click(card_rt_t *rt);

void card_sensor_build(card_rt_t *rt);
void card_sensor_update(card_rt_t *rt);

#endif
