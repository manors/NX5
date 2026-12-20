#ifndef UI_EDITOR_H
#define UI_EDITOR_H

#include "dash_cfg.h"

void ui_editor_open_card(dash_node_t *parent_panel, dash_subpage_t *parent_sp,
                         int item_idx, dash_node_t *node);

void ui_editor_open_panel(dash_node_t *parent_panel, dash_subpage_t *parent_sp,
                          int item_idx, dash_node_t *node);

#endif
