#ifndef DASH_CFG_H
#define DASH_CFG_H

#include <stdbool.h>

#define DASH_CFG_PATH "/data/etc/ha_dashboard.json"

#define DASH_GRID_COLS 12
#define DASH_GRID_ROWS 8

#define DASH_MAX_PAGES    8
#define DASH_MAX_SUBPAGES 8

typedef struct dash_node {
    char type[16];      /* "panel", "light", "switch", "button", "sensor" */
    char title[48];
    char icon[48];      /* e.g. "mdi:ceiling-light" */
    char entity_id[160];
    char hd_url[160];       /* Optional HD RTSP URL for camera */
    int column_span;
    int row_span;
    bool dimmable;
    int gap;                /* -1 = auto (1 for camera panel, INNER_GAP otherwise) */
    int radius;             /* -1 = auto (0 for camera card, 8 otherwise) */
    bool keep_aspect;       /* camera: false = stretch to fill, true = 16:9 */
    char title_color[16];   /* e.g. "#9CA3AF", empty = default */
    char value_color[16];   /* e.g. "#10B981", empty = default */
    char chart_color[16];   /* e.g. "#10B981", empty = default */
    char sensor_layout[16]; /* "multi" (default) or "single" */
    bool show_chart;        /* true (default) or false */
    char chart_style[16];   /* "line" (default) or "fill" */

    /* Panel-only properties */
    int grid_columns;
    int grid_rows;
    bool show_background;
    bool show_border;
    struct dash_node **items;
    int item_count;
    int item_cap;
} dash_node_t;

typedef struct {
    char title[32];
    dash_node_t **items;
    int item_count;
    int item_cap;
} dash_subpage_t;

typedef struct {
    char title[32];
    char icon[48];
    dash_subpage_t subpages[DASH_MAX_SUBPAGES];
    int subpage_count;
} dash_page_t;

typedef struct {
    int grid_columns;
    int grid_rows;
    dash_page_t pages[DASH_MAX_PAGES];
    int page_count;
} dash_cfg_t;

extern dash_cfg_t g_dash;

dash_node_t *dash_node_create(const char *type);
void dash_node_free(dash_node_t *node);
void dash_node_add_child(dash_node_t *parent, dash_node_t *child);
void dash_node_remove_child(dash_node_t *parent, int idx);
void dash_subpage_add_item(dash_subpage_t *sp, dash_node_t *item);
void dash_subpage_remove_item(dash_subpage_t *sp, int idx);

void dash_cfg_load(void);
bool dash_cfg_save(void);
/* Returns 1 if reloaded, -1 if file changed but invalid (reverted), 0 if unchanged */
int dash_cfg_check_reload(void);

#endif
