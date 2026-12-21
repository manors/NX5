#include "dash_cfg.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

dash_cfg_t g_dash;
static time_t g_dash_mtime = 0;
static off_t g_dash_size = 0;

dash_node_t *dash_node_create(const char *type) {
    dash_node_t *n = calloc(1, sizeof(dash_node_t));
    if (!n) return NULL;
    snprintf(n->type, sizeof(n->type), "%s", type ? type : "switch");
    n->column_span = 1;
    n->row_span = 1;
    n->gap = -1;
    n->radius = -1;
    n->keep_aspect = false;
    if (strcmp(n->type, "panel") == 0) {
        n->grid_columns = 2;
        n->grid_rows = 8;
        n->show_background = true;
        n->show_border = true;
    } else {
        snprintf(n->icon, sizeof(n->icon), "mdi:power");
        snprintf(n->sensor_layout, sizeof(n->sensor_layout), "multi");
        n->show_chart = true;
        snprintf(n->chart_style, sizeof(n->chart_style), "line");
    }
    return n;
}

void dash_node_free(dash_node_t *node) {
    if (!node) return;
    for (int i = 0; i < node->item_count; i++) {
        dash_node_free(node->items[i]);
    }
    free(node->items);
    free(node);
}

static void append_item(dash_node_t ***arr, int *cnt, int *cap, dash_node_t *child) {
    if (!child) return;
    if (*cnt >= *cap) {
        int ncap = (*cap == 0) ? 8 : (*cap * 2);
        dash_node_t **narr = realloc(*arr, (size_t)ncap * sizeof(dash_node_t *));
        if (!narr) return;
        *arr = narr;
        *cap = ncap;
    }
    (*arr)[(*cnt)++] = child;
}

void dash_node_add_child(dash_node_t *parent, dash_node_t *child) {
    if (!parent) return;
    append_item(&parent->items, &parent->item_count, &parent->item_cap, child);
}

void dash_node_remove_child(dash_node_t *parent, int idx) {
    if (!parent || idx < 0 || idx >= parent->item_count) return;
    dash_node_free(parent->items[idx]);
    for (int i = idx; i + 1 < parent->item_count; i++) {
        parent->items[i] = parent->items[i + 1];
    }
    parent->item_count--;
}

void dash_subpage_add_item(dash_subpage_t *sp, dash_node_t *item) {
    if (!sp) return;
    append_item(&sp->items, &sp->item_count, &sp->item_cap, item);
}

void dash_subpage_remove_item(dash_subpage_t *sp, int idx) {
    if (!sp || idx < 0 || idx >= sp->item_count) return;
    dash_node_free(sp->items[idx]);
    for (int i = idx; i + 1 < sp->item_count; i++) {
        sp->items[i] = sp->items[i + 1];
    }
    sp->item_count--;
}

static void cfg_clear(dash_cfg_t *cfg) {
    for (int i = 0; i < cfg->page_count; i++) {
        for (int j = 0; j < cfg->pages[i].subpage_count; j++) {
            dash_subpage_t *sp = &cfg->pages[i].subpages[j];
            for (int k = 0; k < sp->item_count; k++) {
                dash_node_free(sp->items[k]);
            }
            free(sp->items);
        }
    }
    memset(cfg, 0, sizeof(*cfg));
}

static dash_node_t *make_card(const char *type, const char *title, const char *icon,
                              const char *eid, int w, int h) {
    dash_node_t *c = dash_node_create(type);
    if (!c) return NULL;
    snprintf(c->title, sizeof(c->title), "%s", title);
    snprintf(c->icon, sizeof(c->icon), "%s", icon);
    snprintf(c->entity_id, sizeof(c->entity_id), "%s", eid);
    c->column_span = w;
    c->row_span = h;
    return c;
}

static void set_defaults(void) {
    cfg_clear(&g_dash);
    g_dash.grid_columns = DASH_GRID_COLS;
    g_dash.grid_rows = DASH_GRID_ROWS;
    g_dash.page_count = 1;

    dash_page_t *p0 = &g_dash.pages[0];
    snprintf(p0->title, sizeof(p0->title), "Home");
    snprintf(p0->icon, sizeof(p0->icon), "mdi:home");
    p0->subpage_count = 1;
    snprintf(p0->subpages[0].title, sizeof(p0->subpages[0].title), "Overview");

    dash_node_t *left = dash_node_create("panel");
    snprintf(left->title, sizeof(left->title), "Lights & Switches");
    left->column_span = 6; left->row_span = 8; left->grid_columns = 2; left->grid_rows = 8;
    dash_node_add_child(left, make_card("light", "Living Light", "mdi:ceiling-light", "light.living_room", 1, 1));
    dash_node_add_child(left, make_card("switch", "Ceiling Fan", "mdi:fan", "switch.fan", 1, 1));
    dash_subpage_add_item(&p0->subpages[0], left);

    dash_node_t *right = dash_node_create("panel");
    snprintf(right->title, sizeof(right->title), "Sensors");
    right->column_span = 6; right->row_span = 8; right->grid_columns = 2; right->grid_rows = 8;
    dash_node_add_child(right, make_card("sensor", "Temperature", "mdi:thermometer", "sensor.temperature", 2, 2));
    dash_node_add_child(right, make_card("button", "Leave Home", "mdi:bell", "button.leave_home", 2, 1));
    dash_subpage_add_item(&p0->subpages[0], right);
}

static const char *skip_ws(const char *p) {
    while (*p && isspace((unsigned char)*p)) p++;
    return p;
}

static const char *parse_str(const char *p, char *out, size_t out_len) {
    p = skip_ws(p);
    if (*p != '"') return NULL;
    p++;
    size_t i = 0;
    while (*p && *p != '"') {
        if (*p == '\\' && p[1]) p++;
        if (i + 1 < out_len) out[i++] = *p;
        p++;
    }
    out[i] = '\0';
    return (*p == '"') ? (p + 1) : NULL;
}

static const char *parse_int(const char *p, int *out) {
    p = skip_ws(p);
    char *end = NULL;
    long v = strtol(p, &end, 10);
    if (end == p) return NULL;
    *out = (int)v;
    return end;
}

static const char *parse_bool(const char *p, bool *out) {
    p = skip_ws(p);
    if (strncmp(p, "true", 4) == 0)  { *out = true;  return p + 4; }
    if (strncmp(p, "false", 5) == 0) { *out = false; return p + 5; }
    return NULL;
}

static const char *skip_val(const char *p) {
    p = skip_ws(p);
    if (*p == '"') {
        char tmp[8];
        return parse_str(p, tmp, sizeof(tmp));
    } else if (*p == '{' || *p == '[') {
        char open = *p, close = (*p == '{') ? '}' : ']';
        int depth = 0;
        while (*p) {
            if (*p == '"') {
                char tmp[8];
                p = parse_str(p, tmp, sizeof(tmp));
                if (!p) return NULL;
                continue;
            }
            if (*p == open) depth++;
            else if (*p == close) {
                depth--;
                if (depth == 0) return p + 1;
            }
            p++;
        }
        return NULL;
    } else {
        while (*p && *p != ',' && *p != '}' && *p != ']' && !isspace((unsigned char)*p)) p++;
        return p;
    }
}

static const char *parse_node(const char *p, dash_node_t **out_node, const char *default_type) {
    dash_node_t *n = dash_node_create(default_type);
    if (!n) return NULL;

    p = skip_ws(p);
    if (*p != '{') { dash_node_free(n); return NULL; }
    p++;
    while (*p) {
        p = skip_ws(p);
        if (*p == '}') { *out_node = n; return p + 1; }
        if (*p == ',') { p++; continue; }
        char key[32];
        p = parse_str(p, key, sizeof(key));
        if (!p) { dash_node_free(n); return NULL; }
        p = skip_ws(p);
        if (*p != ':') { dash_node_free(n); return NULL; }
        p = skip_ws(p + 1);

        if (strcmp(key, "type") == 0) {
            p = parse_str(p, n->type, sizeof(n->type));
            if (strcmp(n->type, "panel") == 0 && n->grid_columns == 0) {
                n->grid_columns = 2; n->grid_rows = 8;
                n->show_background = true; n->show_border = true;
            }
        }
        else if (strcmp(key, "title") == 0)     p = parse_str(p, n->title, sizeof(n->title));
        else if (strcmp(key, "icon") == 0)      p = parse_str(p, n->icon, sizeof(n->icon));
        else if (strcmp(key, "entity_id") == 0) p = parse_str(p, n->entity_id, sizeof(n->entity_id));
        else if (strcmp(key, "hd_url") == 0)    p = parse_str(p, n->hd_url, sizeof(n->hd_url));
        else if (strcmp(key, "column_span") == 0) p = parse_int(p, &n->column_span);
        else if (strcmp(key, "row_span") == 0)    p = parse_int(p, &n->row_span);
        else if (strcmp(key, "gap") == 0)         p = parse_int(p, &n->gap);
        else if (strcmp(key, "radius") == 0)      p = parse_int(p, &n->radius);
        else if (strcmp(key, "keep_aspect") == 0) p = parse_bool(p, &n->keep_aspect);
        else if (strcmp(key, "dimmable") == 0)  p = parse_bool(p, &n->dimmable);
        else if (strcmp(key, "title_color") == 0) p = parse_str(p, n->title_color, sizeof(n->title_color));
        else if (strcmp(key, "value_color") == 0) p = parse_str(p, n->value_color, sizeof(n->value_color));
        else if (strcmp(key, "chart_color") == 0) p = parse_str(p, n->chart_color, sizeof(n->chart_color));
        else if (strcmp(key, "sensor_layout") == 0) p = parse_str(p, n->sensor_layout, sizeof(n->sensor_layout));
        else if (strcmp(key, "show_chart") == 0)    p = parse_bool(p, &n->show_chart);
        else if (strcmp(key, "chart_style") == 0)   p = parse_str(p, n->chart_style, sizeof(n->chart_style));
        else if (strcmp(key, "grid_columns") == 0)    p = parse_int(p, &n->grid_columns);
        else if (strcmp(key, "grid_rows") == 0)       p = parse_int(p, &n->grid_rows);
        else if (strcmp(key, "show_background") == 0) p = parse_bool(p, &n->show_background);
        else if (strcmp(key, "show_border") == 0)     p = parse_bool(p, &n->show_border);
        else if (strcmp(key, "items") == 0 && *p == '[') {
            p++;
            while (*p) {
                p = skip_ws(p);
                if (*p == ']') { p++; break; }
                if (*p == ',') { p++; continue; }
                dash_node_t *child = NULL;
                p = parse_node(p, &child, "switch");
                if (!p) { dash_node_free(n); return NULL; }
                dash_node_add_child(n, child);
            }
        } else {
            p = skip_val(p);
        }
        if (!p) { dash_node_free(n); return NULL; }
    }
    dash_node_free(n);
    return NULL;
}

static const char *parse_subpage(const char *p, dash_subpage_t *sp) {
    memset(sp, 0, sizeof(*sp));
    p = skip_ws(p);
    if (*p != '{') return NULL;
    p++;
    while (*p) {
        p = skip_ws(p);
        if (*p == '}') return p + 1;
        if (*p == ',') { p++; continue; }
        char key[32];
        p = parse_str(p, key, sizeof(key));
        if (!p) return NULL;
        p = skip_ws(p);
        if (*p != ':') return NULL;
        p = skip_ws(p + 1);

        if (strcmp(key, "title") == 0) {
            p = parse_str(p, sp->title, sizeof(sp->title));
        } else if (strcmp(key, "items") == 0 && *p == '[') {
            p++;
            while (*p) {
                p = skip_ws(p);
                if (*p == ']') { p++; break; }
                if (*p == ',') { p++; continue; }
                dash_node_t *item = NULL;
                p = parse_node(p, &item, "panel");
                if (!p) return NULL;
                dash_subpage_add_item(sp, item);
            }
        } else {
            p = skip_val(p);
        }
        if (!p) return NULL;
    }
    return NULL;
}

static const char *parse_page(const char *p, dash_page_t *pg) {
    memset(pg, 0, sizeof(*pg));
    snprintf(pg->icon, sizeof(pg->icon), "mdi:home");
    p = skip_ws(p);
    if (*p != '{') return NULL;
    p++;
    while (*p) {
        p = skip_ws(p);
        if (*p == '}') return p + 1;
        if (*p == ',') { p++; continue; }
        char key[32];
        p = parse_str(p, key, sizeof(key));
        if (!p) return NULL;
        p = skip_ws(p);
        if (*p != ':') return NULL;
        p = skip_ws(p + 1);

        if (strcmp(key, "title") == 0) {
            p = parse_str(p, pg->title, sizeof(pg->title));
        } else if (strcmp(key, "icon") == 0) {
            p = parse_str(p, pg->icon, sizeof(pg->icon));
        } else if (strcmp(key, "subpages") == 0 && *p == '[') {
            p++;
            while (*p) {
                p = skip_ws(p);
                if (*p == ']') { p++; break; }
                if (*p == ',') { p++; continue; }
                if (pg->subpage_count < DASH_MAX_SUBPAGES) {
                    p = parse_subpage(p, &pg->subpages[pg->subpage_count]);
                    if (!p) return NULL;
                    pg->subpage_count++;
                } else {
                    p = skip_val(p);
                }
                if (!p) return NULL;
            }
        } else {
            p = skip_val(p);
        }
        if (!p) return NULL;
    }
    return NULL;
}

/* Returns 1 on valid parse, 0 if missing, -1 if invalid */
static int parse_file_into(const char *path, dash_cfg_t *parsed) {
    FILE *fp = fopen(path, "r");
    if (!fp) return 0;
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (sz <= 0 || sz > 262144) {
        fclose(fp);
        return -1;
    }
    char *buf = malloc((size_t)sz + 1);
    if (!buf) { fclose(fp); return -1; }
    size_t n = fread(buf, 1, (size_t)sz, fp);
    fclose(fp);
    buf[n] = '\0';

    memset(parsed, 0, sizeof(*parsed));
    parsed->grid_columns = DASH_GRID_COLS;
    parsed->grid_rows = DASH_GRID_ROWS;

    const char *p = skip_ws(buf);
    bool ok = false;
    bool closed = false;
    if (*p == '{') {
        p++;
        ok = true;
        while (*p) {
            p = skip_ws(p);
            if (*p == '}') { p++; closed = true; break; }
            if (*p == ',') { p++; continue; }
            char key[32];
            p = parse_str(p, key, sizeof(key));
            if (!p) { ok = false; break; }
            p = skip_ws(p);
            if (*p != ':') { ok = false; break; }
            p = skip_ws(p + 1);

            if (strcmp(key, "grid_columns") == 0) p = parse_int(p, &parsed->grid_columns);
            else if (strcmp(key, "grid_rows") == 0) p = parse_int(p, &parsed->grid_rows);
            else if (strcmp(key, "pages") == 0 && *p == '[') {
                p++;
                while (*p) {
                    p = skip_ws(p);
                    if (*p == ']') { p++; break; }
                    if (*p == ',') { p++; continue; }
                    if (parsed->page_count < DASH_MAX_PAGES) {
                        p = parse_page(p, &parsed->pages[parsed->page_count]);
                        if (!p) { ok = false; break; }
                        parsed->page_count++;
                    } else {
                        p = skip_val(p);
                    }
                    if (!p) { ok = false; break; }
                }
            } else {
                p = skip_val(p);
            }
            if (!p || !ok) { ok = false; break; }
        }
    }
    bool trailing_ok = (p && *skip_ws(p) == '\0');
    free(buf);

    if (ok && closed && trailing_ok && parsed->page_count > 0) {
        if (parsed->grid_columns < 1 || parsed->grid_columns > 16) parsed->grid_columns = DASH_GRID_COLS;
        if (parsed->grid_rows < 1 || parsed->grid_rows > 16) parsed->grid_rows = DASH_GRID_ROWS;
        return 1;
    }
    return -1;
}

static void record_file_stat(void) {
    struct stat st;
    if (stat(DASH_CFG_PATH, &st) == 0) {
        g_dash_mtime = st.st_mtime;
        g_dash_size = st.st_size;
    }
}

void dash_cfg_load(void) {
    set_defaults();
    dash_cfg_t *parsed = calloc(1, sizeof(dash_cfg_t));
    if (!parsed) return;
    int rc = parse_file_into(DASH_CFG_PATH, parsed);
    if (rc == 0) {
        free(parsed);
        dash_cfg_save();
        return;
    }
    if (rc == 1) {
        cfg_clear(&g_dash);
        g_dash = *parsed;
        free(parsed);
    } else {
        cfg_clear(parsed);
        free(parsed);
    }
    record_file_stat();
}

int dash_cfg_check_reload(void) {
    struct stat st;
    if (stat(DASH_CFG_PATH, &st) != 0) return 0;
    if (st.st_mtime == g_dash_mtime && st.st_size == g_dash_size) return 0;

    g_dash_mtime = st.st_mtime;
    g_dash_size = st.st_size;

    dash_cfg_t *parsed = calloc(1, sizeof(dash_cfg_t));
    if (!parsed) return -1;
    int rc = parse_file_into(DASH_CFG_PATH, parsed);
    if (rc == 1) {
        cfg_clear(&g_dash);
        g_dash = *parsed;
        free(parsed);
        return 1;
    }
    cfg_clear(parsed);
    free(parsed);
    return -1;
}

static void write_escaped(FILE *fp, const char *s) {
    fputc('"', fp);
    for (; *s; s++) {
        if (*s == '"' || *s == '\\') fputc('\\', fp);
        if (*s == '\n') { fputs("\\n", fp); continue; }
        if (*s == '\r') continue;
        fputc(*s, fp);
    }
    fputc('"', fp);
}

static void write_indent(FILE *fp, int depth) {
    for (int i = 0; i < depth; i++) fputs("  ", fp);
}

static void write_node(FILE *fp, const dash_node_t *n, int depth, bool comma) {
    write_indent(fp, depth);
    if (strcmp(n->type, "panel") == 0) {
        fprintf(fp, "{\n");
        write_indent(fp, depth + 1);
        fprintf(fp, "\"type\": \"panel\", \"title\": ");
        write_escaped(fp, n->title);
        fprintf(fp, ", \"column_span\": %d, \"row_span\": %d, \"grid_columns\": %d, \"grid_rows\": %d",
                n->column_span, n->row_span, n->grid_columns, n->grid_rows);
        if (n->gap >= 0)          fprintf(fp, ", \"gap\": %d", n->gap);
        if (!n->show_background) fprintf(fp, ", \"show_background\": false");
        if (!n->show_border)     fprintf(fp, ", \"show_border\": false");
        fprintf(fp, ",\n");
        write_indent(fp, depth + 1);
        fprintf(fp, "\"items\": [\n");
        for (int i = 0; i < n->item_count; i++) {
            write_node(fp, n->items[i], depth + 2, (i + 1 < n->item_count));
        }
        write_indent(fp, depth + 1);
        fprintf(fp, "]\n");
        write_indent(fp, depth);
        fprintf(fp, "}%s\n", comma ? "," : "");
    } else {
        fprintf(fp, "{\"type\": ");
        write_escaped(fp, n->type);
        fprintf(fp, ", \"title\": ");
        write_escaped(fp, n->title);
        fprintf(fp, ", \"icon\": ");
        write_escaped(fp, n->icon);
        fprintf(fp, ", \"entity_id\": ");
        write_escaped(fp, n->entity_id);
        if (n->hd_url[0]) { fprintf(fp, ", \"hd_url\": "); write_escaped(fp, n->hd_url); }
        if (n->column_span != 1) fprintf(fp, ", \"column_span\": %d", n->column_span);
        if (n->row_span != 1)    fprintf(fp, ", \"row_span\": %d", n->row_span);
        if (n->radius >= 0)      fprintf(fp, ", \"radius\": %d", n->radius);
        if (n->keep_aspect)      fprintf(fp, ", \"keep_aspect\": true");
        if (n->dimmable)       fprintf(fp, ", \"dimmable\": true");
        if (n->title_color[0]) { fprintf(fp, ", \"title_color\": "); write_escaped(fp, n->title_color); }
        if (n->value_color[0]) { fprintf(fp, ", \"value_color\": "); write_escaped(fp, n->value_color); }
        if (n->chart_color[0]) { fprintf(fp, ", \"chart_color\": "); write_escaped(fp, n->chart_color); }
        if (strcmp(n->sensor_layout, "single") == 0) fprintf(fp, ", \"sensor_layout\": \"single\"");
        if (!n->show_chart)                          fprintf(fp, ", \"show_chart\": false");
        if (strcmp(n->chart_style, "fill") == 0)     fprintf(fp, ", \"chart_style\": \"fill\"");
        fprintf(fp, "}%s\n", comma ? "," : "");
    }
}

bool dash_cfg_save(void) {
    FILE *fp = fopen(DASH_CFG_PATH, "w");
    if (!fp) return false;
    fprintf(fp, "{\n  \"grid_columns\": %d,\n  \"grid_rows\": %d,\n  \"pages\": [\n",
            g_dash.grid_columns, g_dash.grid_rows);
    for (int i = 0; i < g_dash.page_count; i++) {
        dash_page_t *pg = &g_dash.pages[i];
        fprintf(fp, "    {\n      \"title\": ");
        write_escaped(fp, pg->title);
        fprintf(fp, ",\n      \"icon\": ");
        write_escaped(fp, pg->icon);
        fprintf(fp, ",\n      \"subpages\": [\n");
        for (int j = 0; j < pg->subpage_count; j++) {
            dash_subpage_t *sp = &pg->subpages[j];
            fprintf(fp, "        {\n          \"title\": ");
            write_escaped(fp, sp->title);
            fprintf(fp, ",\n          \"items\": [\n");
            for (int k = 0; k < sp->item_count; k++) {
                write_node(fp, sp->items[k], 6, (k + 1 < sp->item_count));
            }
            fprintf(fp, "          ]\n        }%s\n",
                    (j + 1 < pg->subpage_count) ? "," : "");
        }
        fprintf(fp, "      ]\n    }%s\n",
                (i + 1 < g_dash.page_count) ? "," : "");
    }
    fprintf(fp, "  ]\n}\n");
    fclose(fp);
    record_file_stat();
    return true;
}
