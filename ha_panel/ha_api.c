#include "ha_api.h"
#include "app_cfg.h"
#include "dash_cfg.h"
#include <ctype.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MAX_CACHED_ENTITIES 4096
#define MAX_HIST_ENTITIES   64
#define MAX_CLIMATE_ENTITIES 64

typedef struct {
    char entity_id[80];
    float pts[HA_HIST_PTS];
    int count;
} ha_hist_t;

static ha_entity_t g_cache[MAX_CACHED_ENTITIES];
static int g_cache_count = 0;
static pthread_mutex_t g_cache_mtx = PTHREAD_MUTEX_INITIALIZER;

static ha_climate_t g_clim_cache[MAX_CLIMATE_ENTITIES];
static int g_clim_count = 0;
static pthread_mutex_t g_clim_mtx = PTHREAD_MUTEX_INITIALIZER;

static ha_hist_t g_hist[MAX_HIST_ENTITIES];
static int g_hist_count = 0;
static pthread_mutex_t g_hist_mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_wake_mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_wake_cond = PTHREAD_COND_INITIALIZER;
static bool g_refresh_now = false;

static void parse_host_port(const char *url, char *host, size_t hlen, int *port) {
    bool is_https = (strncmp(url, "https://", 8) == 0);
    *port = is_https ? 443 : 80;
    const char *p = strstr(url, "://");
    p = p ? (p + 3) : url;
    const char *slash = strchr(p, '/');
    const char *colon = strchr(p, ':');
    if (colon && (!slash || colon < slash)) {
        size_t len = (size_t)(colon - p);
        if (len >= hlen) len = hlen - 1;
        memcpy(host, p, len);
        host[len] = '\0';
        int prt = atoi(colon + 1);
        if (prt > 0) *port = prt;
    } else {
        size_t len = slash ? (size_t)(slash - p) : strlen(p);
        if (len >= hlen) len = hlen - 1;
        memcpy(host, p, len);
        host[len] = '\0';
    }
}

static void build_resolve_opt(const char *url, const char *lan_ip, char *out, size_t out_len) {
    out[0] = '\0';
    if (!lan_ip || !lan_ip[0]) return;
    char host[128];
    int port = 443;
    parse_host_port(url, host, sizeof(host), &port);
    if (host[0]) {
        snprintf(out, out_len, "--resolve '%s:%d:%s'", host, port, lan_ip);
    }
}

void ha_api_test(const char *url, const char *token, const char *lan_ip,
                 bool insecure, char *out, size_t out_len) {
    char resolve_opt[160];
    build_resolve_opt(url, lan_ip, resolve_opt, sizeof(resolve_opt));
    const char *tls_opt = insecure ? "-k" : "--cacert /data/etc/ca-certificates.crt";

    char cmd[1280];
    snprintf(cmd, sizeof(cmd),
             "/bin/curl -sS -m 5 %s %s -w ' (HTTP %%{http_code})' -H 'Authorization: Bearer %s' '%s/api/' 2>&1",
             tls_opt, resolve_opt, token, url);
    FILE *fp = popen(cmd, "r");
    if (!fp) {
        snprintf(out, out_len, "Failed to invoke curl");
        return;
    }
    size_t n = fread(out, 1, out_len - 1, fp);
    out[n] = '\0';
    pclose(fp);
    if (n == 0) snprintf(out, out_len, "No response");
}

static const char *skip_ws(const char *p) {
    while (*p && isspace((unsigned char)*p)) p++;
    return p;
}

static const char *parse_json_str(const char *p, char *out, size_t out_len) {
    if (*p != '"') return NULL;
    p++;
    size_t i = 0;
    while (*p && *p != '"') {
        if (*p == '\\' && p[1]) p++;
        if (i + 1 < out_len) out[i++] = *p;
        p++;
    }
    out[i] = '\0';
    return (*p == '"') ? (p + 1) : p;
}

static const char *parse_str_array(const char *p, char dst[][24], int max_items,
                                   size_t item_sz, int *out_cnt) {
    *out_cnt = 0;
    if (*p != '[') return p;
    p++;
    while (*p) {
        p = skip_ws(p);
        if (*p == ']') { p++; break; }
        if (*p == ',') { p++; continue; }
        if (*p == '"') {
            char tmp[24];
            p = parse_json_str(p, tmp, sizeof(tmp));
            if (!p) break;
            if (*out_cnt < max_items) {
                snprintf((char *)dst + (*out_cnt) * item_sz, item_sz, "%s", tmp);
                (*out_cnt)++;
            }
        } else {
            p++;
        }
    }
    return p;
}

static void upsert_climate_cache(const ha_climate_t *clim) {
    pthread_mutex_lock(&g_clim_mtx);
    for (int i = 0; i < g_clim_count; i++) {
        if (strcmp(g_clim_cache[i].entity_id, clim->entity_id) == 0) {
            g_clim_cache[i] = *clim;
            pthread_mutex_unlock(&g_clim_mtx);
            return;
        }
    }
    if (g_clim_count < MAX_CLIMATE_ENTITIES) {
        g_clim_cache[g_clim_count++] = *clim;
    }
    pthread_mutex_unlock(&g_clim_mtx);
}

/* Lightweight single-pass extractor for HA /api/states JSON array */
static void parse_states_json(const char *json, ha_entity_t *dst, int *dst_cnt) {
    int cnt = 0;
    const char *p = skip_ws(json);
    if (*p != '[') {
        *dst_cnt = 0;
        return;
    }
    p++;
    while (*p && cnt < MAX_CACHED_ENTITIES) {
        p = skip_ws(p);
        if (*p == ']') break;
        if (*p == ',') { p++; continue; }
        if (*p != '{') { p++; continue; }

        /* Scan one entity object tracking brace depth */
        int depth = 0;
        ha_entity_t ent;
        memset(&ent, 0, sizeof(ent));
        ent.brightness = -1;
        ent.position = -1;
        ent.valid = true;

        ha_climate_t clim;
        memset(&clim, 0, sizeof(clim));
        clim.current_temp = -999.0f;
        clim.target_temp = -999.0f;
        clim.min_temp = 16.0f;
        clim.max_temp = 32.0f;
        clim.temp_step = 1.0f;
        clim.valid = true;

        while (*p) {
            if (*p == '"') {
                char key[64];
                const char *after = parse_json_str(p, key, sizeof(key));
                if (!after) break;
                p = skip_ws(after);
                if (*p == ':') {
                    p = skip_ws(p + 1);
                    if (depth == 1 && strcmp(key, "entity_id") == 0 && *p == '"') {
                        p = parse_json_str(p, ent.entity_id, sizeof(ent.entity_id));
                        continue;
                    } else if (depth == 1 && strcmp(key, "state") == 0 && *p == '"') {
                        p = parse_json_str(p, ent.state, sizeof(ent.state));
                        continue;
                    } else if (depth == 2 && strcmp(key, "unit_of_measurement") == 0 && *p == '"') {
                        p = parse_json_str(p, ent.unit, sizeof(ent.unit));
                        continue;
                    } else if (depth == 2 && strcmp(key, "brightness") == 0 && isdigit((unsigned char)*p)) {
                        ent.brightness = atoi(p);
                        while (isdigit((unsigned char)*p)) p++;
                        continue;
                    } else if (depth == 2 && (strcmp(key, "current_position") == 0 ||
                                              strcmp(key, "battery_level") == 0) &&
                               isdigit((unsigned char)*p)) {
                        ent.position = atoi(p);
                        while (isdigit((unsigned char)*p)) p++;
                        continue;
                    } else if (depth == 2 && strcmp(key, "current_temperature") == 0 &&
                               (isdigit((unsigned char)*p) || *p == '-')) {
                        clim.current_temp = (float)atof(p);
                    } else if (depth == 2 && strcmp(key, "temperature") == 0 &&
                               (isdigit((unsigned char)*p) || *p == '-')) {
                        clim.target_temp = (float)atof(p);
                    } else if (depth == 2 && strcmp(key, "min_temp") == 0 &&
                               (isdigit((unsigned char)*p) || *p == '-')) {
                        clim.min_temp = (float)atof(p);
                    } else if (depth == 2 && strcmp(key, "max_temp") == 0 &&
                               (isdigit((unsigned char)*p) || *p == '-')) {
                        clim.max_temp = (float)atof(p);
                    } else if (depth == 2 && strcmp(key, "target_temp_step") == 0 &&
                               isdigit((unsigned char)*p)) {
                        clim.temp_step = (float)atof(p);
                    } else if (depth == 2 && strcmp(key, "fan_mode") == 0 && *p == '"') {
                        p = parse_json_str(p, clim.fan_mode, sizeof(clim.fan_mode));
                        continue;
                    } else if (depth == 2 && strcmp(key, "hvac_modes") == 0 && *p == '[') {
                        p = parse_str_array(p, (char (*)[24])clim.hvac_modes, HA_MAX_MODES,
                                            sizeof(clim.hvac_modes[0]), &clim.hvac_mode_count);
                        continue;
                    } else if (depth == 2 && strcmp(key, "fan_modes") == 0 && *p == '[') {
                        p = parse_str_array(p, clim.fan_modes, HA_MAX_MODES,
                                            sizeof(clim.fan_modes[0]), &clim.fan_mode_count);
                        continue;
                    }
                }
                continue;
            } else if (*p == '{') {
                depth++;
            } else if (*p == '}') {
                depth--;
                if (depth == 0) {
                    p++;
                    break;
                }
            }
            p++;
        }
        if (ent.entity_id[0]) {
            dst[cnt++] = ent;
            if (strncmp(ent.entity_id, "climate.", 8) == 0) {
                snprintf(clim.entity_id, sizeof(clim.entity_id), "%s", ent.entity_id);
                snprintf(clim.state, sizeof(clim.state), "%s", ent.state);
                upsert_climate_cache(&clim);
            }
        }
    }
    *dst_cnt = cnt;
}

static void poll_once(void) {
    if (!g_cfg.ha_url[0] || !g_cfg.ha_token[0]) return;

    char resolve_opt[160];
    build_resolve_opt(g_cfg.ha_url, g_cfg.ha_lan_ip, resolve_opt, sizeof(resolve_opt));
    const char *tls_opt = g_cfg.ha_insecure ? "-k" : "--cacert /data/etc/ca-certificates.crt";

    char cmd[1280];
    snprintf(cmd, sizeof(cmd),
             "/bin/curl -s -m 10 %s %s -H 'Authorization: Bearer %s' '%s/api/states' 2>/dev/null",
             tls_opt, resolve_opt, g_cfg.ha_token, g_cfg.ha_url);
    FILE *fp = popen(cmd, "r");
    if (!fp) return;

    size_t cap = 131072;
    char *buf = malloc(cap);
    if (!buf) { pclose(fp); return; }
    size_t len = 0;
    while (!feof(fp)) {
        if (len + 8192 >= cap) {
            if (cap >= 4 * 1024 * 1024) break;
            cap *= 2;
            char *nb = realloc(buf, cap);
            if (!nb) break;
            buf = nb;
        }
        size_t n = fread(buf + len, 1, cap - len - 1, fp);
        if (n == 0) break;
        len += n;
    }
    buf[len] = '\0';
    pclose(fp);

    if (len > 2 && buf[0] == '[') {
        ha_entity_t *tmp = malloc(sizeof(ha_entity_t) * MAX_CACHED_ENTITIES);
        if (tmp) {
            int cnt = 0;
            parse_states_json(buf, tmp, &cnt);
            pthread_mutex_lock(&g_cache_mtx);
            memcpy(g_cache, tmp, sizeof(ha_entity_t) * (size_t)cnt);
            g_cache_count = cnt;
            pthread_mutex_unlock(&g_cache_mtx);
            free(tmp);
        }
    }
    free(buf);
}

static void collect_sensors_from_nodes(dash_node_t **items, int cnt,
                                       char eids[][80], int *out_cnt, int max_cnt) {
    for (int i = 0; i < cnt && *out_cnt < max_cnt; i++) {
        dash_node_t *n = items[i];
        if (strcmp(n->type, "panel") == 0) {
            collect_sensors_from_nodes(n->items, n->item_count, eids, out_cnt, max_cnt);
        } else if (strcmp(n->type, "sensor") == 0 && n->entity_id[0]) {
            bool dup = false;
            for (int j = 0; j < *out_cnt; j++) {
                if (strcmp(eids[j], n->entity_id) == 0) { dup = true; break; }
            }
            if (!dup) {
                snprintf(eids[*out_cnt], 80, "%s", n->entity_id);
                (*out_cnt)++;
            }
        }
    }
}

static void parse_history_batch(const char *json) {
    const char *p = skip_ws(json);
    if (*p != '[') return;
    p++;
    float *raw = malloc(sizeof(float) * 2048);
    if (!raw) return;

    while (*p) {
        p = skip_ws(p);
        if (*p == ']') break;
        if (*p == ',') { p++; continue; }
        if (*p != '[') { p++; continue; }
        p++; /* inside one entity's history array */

        char eid[80] = "";
        int raw_cnt = 0;
        int depth = 1;
        while (*p && depth > 0) {
            if (*p == '"') {
                char key[64];
                const char *after = parse_json_str(p, key, sizeof(key));
                if (!after) break;
                p = skip_ws(after);
                if (*p == ':') {
                    p = skip_ws(p + 1);
                    if (depth == 2 && !eid[0] && strcmp(key, "entity_id") == 0 && *p == '"') {
                        p = parse_json_str(p, eid, sizeof(eid));
                        continue;
                    } else if (depth == 2 && strcmp(key, "state") == 0 && *p == '"') {
                        char sval[48];
                        p = parse_json_str(p, sval, sizeof(sval));
                        char *endp = NULL;
                        float v = strtof(sval, &endp);
                        if (endp != sval && isfinite(v) && raw_cnt < 2048) {
                            raw[raw_cnt++] = v;
                        }
                        continue;
                    }
                }
                continue;
            } else if (*p == '[' || *p == '{') {
                depth++;
            } else if (*p == ']' || *p == '}') {
                depth--;
                if (depth == 0) { p++; break; }
            }
            p++;
        }

        if (eid[0] && raw_cnt > 0) {
            ha_hist_t h;
            memset(&h, 0, sizeof(h));
            snprintf(h.entity_id, sizeof(h.entity_id), "%s", eid);
            if (raw_cnt <= HA_HIST_PTS) {
                h.count = raw_cnt;
                for (int i = 0; i < raw_cnt; i++) h.pts[i] = raw[i];
            } else {
                h.count = HA_HIST_PTS;
                for (int i = 0; i < HA_HIST_PTS; i++) {
                    int idx = (i * (raw_cnt - 1)) / (HA_HIST_PTS - 1);
                    h.pts[i] = raw[idx];
                }
            }
            pthread_mutex_lock(&g_hist_mtx);
            int slot = -1;
            for (int i = 0; i < g_hist_count; i++) {
                if (strcmp(g_hist[i].entity_id, h.entity_id) == 0) { slot = i; break; }
            }
            if (slot < 0 && g_hist_count < MAX_HIST_ENTITIES) slot = g_hist_count++;
            if (slot >= 0) g_hist[slot] = h;
            pthread_mutex_unlock(&g_hist_mtx);
        }
    }
    free(raw);
}

static void poll_history_once(void) {
    if (!g_cfg.ha_url[0] || !g_cfg.ha_token[0]) {
        fprintf(stderr, "poll_history_once: missing url/token\n");
        return;
    }
    char eids[MAX_HIST_ENTITIES][80];
    int total = 0;
    for (int i = 0; i < g_dash.page_count; i++) {
        for (int j = 0; j < g_dash.pages[i].subpage_count; j++) {
            collect_sensors_from_nodes(g_dash.pages[i].subpages[j].items,
                                       g_dash.pages[i].subpages[j].item_count,
                                       eids, &total, MAX_HIST_ENTITIES);
        }
    }
    if (total == 0) {
        fprintf(stderr, "poll_history_once: total=0 (pages=%d)\n", g_dash.page_count);
        return;
    }

    char resolve_opt[160];
    build_resolve_opt(g_cfg.ha_url, g_cfg.ha_lan_ip, resolve_opt, sizeof(resolve_opt));
    const char *tls_opt = g_cfg.ha_insecure ? "-k" : "--cacert /data/etc/ca-certificates.crt";

    for (int start = 0; start < total; start += 6) {
        char filter[600] = "";
        size_t off = 0;
        for (int k = start; k < total && k < start + 6; k++) {
            off += (size_t)snprintf(filter + off, sizeof(filter) - off, "%s%s",
                                    (k > start) ? "," : "", eids[k]);
        }
        char cmd[2048];
        snprintf(cmd, sizeof(cmd),
                 "/bin/curl -s -m 10 %s %s -H 'Authorization: Bearer %s' "
                 "'%s/api/history/period?filter_entity_id=%s&minimal_response&no_attributes' 2>/dev/null",
                 tls_opt, resolve_opt, g_cfg.ha_token, g_cfg.ha_url, filter);
        FILE *fp = popen(cmd, "r");
        if (!fp) continue;
        size_t cap = 65536;
        char *buf = malloc(cap);
        if (!buf) { pclose(fp); continue; }
        size_t len = 0;
        while (!feof(fp)) {
            if (len + 8192 >= cap) {
                if (cap >= 2 * 1024 * 1024) break;
                cap *= 2;
                char *nb = realloc(buf, cap);
                if (!nb) break;
                buf = nb;
            }
            size_t n = fread(buf + len, 1, cap - len - 1, fp);
            if (n == 0) break;
            len += n;
        }
        buf[len] = '\0';
        pclose(fp);
        if (len > 2 && buf[0] == '[') parse_history_batch(buf);
        free(buf);
    }
    fprintf(stderr, "History poll done: %d sensors, cached=%d\n", total, g_hist_count);
}

static void *hist_thread_fn(void *arg) {
    (void)arg;
    sleep(2);
    for (;;) {
        poll_history_once();
        sleep(60);
    }
    return NULL;
}

static void *poll_thread_fn(void *arg) {
    (void)arg;
    for (;;) {
        poll_once();
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_sec += 5;
        pthread_mutex_lock(&g_wake_mtx);
        if (!g_refresh_now) {
            pthread_cond_timedwait(&g_wake_cond, &g_wake_mtx, &ts);
        }
        g_refresh_now = false;
        pthread_mutex_unlock(&g_wake_mtx);
    }
    return NULL;
}

void ha_api_start(void) {
    static bool started = false;
    if (started) return;
    started = true;
    pthread_t th, hth;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_create(&th, &attr, poll_thread_fn, NULL);
    pthread_create(&hth, &attr, hist_thread_fn, NULL);
    pthread_attr_destroy(&attr);
}

bool ha_api_get_history(const char *entity_id, float *pts_out, int max_pts, int *cnt_out) {
    if (!entity_id || !entity_id[0] || !pts_out || max_pts <= 0) return false;
    if (pthread_mutex_trylock(&g_hist_mtx) != 0) return false;
    bool found = false;
    for (int i = 0; i < g_hist_count; i++) {
        if (strcmp(g_hist[i].entity_id, entity_id) == 0) {
            int n = g_hist[i].count < max_pts ? g_hist[i].count : max_pts;
            for (int k = 0; k < n; k++) pts_out[k] = g_hist[i].pts[k];
            if (cnt_out) *cnt_out = n;
            found = (n > 0);
            break;
        }
    }
    pthread_mutex_unlock(&g_hist_mtx);
    return found;
}

void ha_api_request_refresh(void) {
    pthread_mutex_lock(&g_wake_mtx);
    g_refresh_now = true;
    pthread_cond_signal(&g_wake_cond);
    pthread_mutex_unlock(&g_wake_mtx);
}

bool ha_api_get_entity(const char *entity_id, ha_entity_t *out) {
    if (!entity_id || !entity_id[0]) return false;
    if (pthread_mutex_trylock(&g_cache_mtx) != 0) return false;
    bool found = false;
    for (int i = 0; i < g_cache_count; i++) {
        if (strcmp(g_cache[i].entity_id, entity_id) == 0) {
            if (out) *out = g_cache[i];
            found = true;
            break;
        }
    }
    pthread_mutex_unlock(&g_cache_mtx);
    return found;
}

bool ha_api_get_climate(const char *entity_id, ha_climate_t *out) {
    if (!entity_id || !entity_id[0]) return false;
    if (pthread_mutex_trylock(&g_clim_mtx) != 0) return false;
    bool found = false;
    for (int i = 0; i < g_clim_count; i++) {
        if (strcmp(g_clim_cache[i].entity_id, entity_id) == 0) {
            if (out) *out = g_clim_cache[i];
            found = true;
            break;
        }
    }
    pthread_mutex_unlock(&g_clim_mtx);
    return found;
}

void ha_api_set_climate_optimistic(const char *entity_id, const char *hvac_mode,
                                   float target_temp, const char *fan_mode) {
    if (!entity_id || !entity_id[0]) return;
    pthread_mutex_lock(&g_clim_mtx);
    for (int i = 0; i < g_clim_count; i++) {
        if (strcmp(g_clim_cache[i].entity_id, entity_id) == 0) {
            if (hvac_mode && hvac_mode[0]) {
                snprintf(g_clim_cache[i].state, sizeof(g_clim_cache[i].state), "%s", hvac_mode);
            }
            if (target_temp > -500.0f) g_clim_cache[i].target_temp = target_temp;
            if (fan_mode && fan_mode[0]) {
                snprintf(g_clim_cache[i].fan_mode, sizeof(g_clim_cache[i].fan_mode), "%s", fan_mode);
            }
            break;
        }
    }
    pthread_mutex_unlock(&g_clim_mtx);
}

void ha_api_set_cover_optimistic(const char *entity_id, const char *state, int position) {
    if (!entity_id || !entity_id[0]) return;
    pthread_mutex_lock(&g_cache_mtx);
    for (int i = 0; i < g_cache_count; i++) {
        if (strcmp(g_cache[i].entity_id, entity_id) == 0) {
            if (state && state[0]) snprintf(g_cache[i].state, sizeof(g_cache[i].state), "%s", state);
            if (position >= 0) g_cache[i].position = position;
            break;
        }
    }
    pthread_mutex_unlock(&g_cache_mtx);
}

void ha_api_set_optimistic_state(const char *entity_id, const char *state) {
    if (!entity_id || !entity_id[0] || !state) return;
    pthread_mutex_lock(&g_cache_mtx);
    for (int i = 0; i < g_cache_count; i++) {
        if (strcmp(g_cache[i].entity_id, entity_id) == 0) {
            snprintf(g_cache[i].state, sizeof(g_cache[i].state), "%s", state);
            pthread_mutex_unlock(&g_cache_mtx);
            return;
        }
    }
    if (g_cache_count < MAX_CACHED_ENTITIES) {
        ha_entity_t *e = &g_cache[g_cache_count++];
        memset(e, 0, sizeof(*e));
        snprintf(e->entity_id, sizeof(e->entity_id), "%s", entity_id);
        snprintf(e->state, sizeof(e->state), "%s", state);
        e->brightness = -1;
        e->valid = true;
    }
    pthread_mutex_unlock(&g_cache_mtx);
}

static void refresh_single_entity(const char *entity_id) {
    if (!g_cfg.ha_url[0] || !g_cfg.ha_token[0] || !entity_id || !entity_id[0]) return;
    char resolve_opt[160];
    build_resolve_opt(g_cfg.ha_url, g_cfg.ha_lan_ip, resolve_opt, sizeof(resolve_opt));
    const char *tls_opt = g_cfg.ha_insecure ? "-k" : "--cacert /data/etc/ca-certificates.crt";

    char cmd[1280];
    snprintf(cmd, sizeof(cmd),
             "/bin/curl -s -m 4 %s %s -H 'Authorization: Bearer %s' '%s/api/states/%s' 2>/dev/null",
             tls_opt, resolve_opt, g_cfg.ha_token, g_cfg.ha_url, entity_id);
    FILE *fp = popen(cmd, "r");
    if (!fp) return;
    char buf[4096];
    size_t n = fread(buf, 1, sizeof(buf) - 1, fp);
    buf[n] = '\0';
    pclose(fp);

    if (n > 2 && buf[0] == '{') {
        char wrapped[4104];
        snprintf(wrapped, sizeof(wrapped), "[%s]", buf);
        ha_entity_t ent;
        int cnt = 0;
        parse_states_json(wrapped, &ent, &cnt);
        if (cnt == 1) {
            pthread_mutex_lock(&g_cache_mtx);
            bool updated = false;
            for (int i = 0; i < g_cache_count; i++) {
                if (strcmp(g_cache[i].entity_id, ent.entity_id) == 0) {
                    g_cache[i] = ent;
                    updated = true;
                    break;
                }
            }
            if (!updated && g_cache_count < MAX_CACHED_ENTITIES) {
                g_cache[g_cache_count++] = ent;
            }
            pthread_mutex_unlock(&g_cache_mtx);
        }
    }
}

typedef struct {
    char domain[32];
    char service[32];
    char entity_id[80];
    char extra_json[128];
} svc_req_t;

static void *svc_thread_fn(void *arg) {
    svc_req_t *req = (svc_req_t *)arg;
    if (g_cfg.ha_url[0] && g_cfg.ha_token[0] && req->entity_id[0]) {
        char resolve_opt[160];
        build_resolve_opt(g_cfg.ha_url, g_cfg.ha_lan_ip, resolve_opt, sizeof(resolve_opt));
        const char *tls_opt = g_cfg.ha_insecure ? "-k" : "--cacert /data/etc/ca-certificates.crt";

        char body[256];
        if (req->extra_json[0]) {
            snprintf(body, sizeof(body), "{\"entity_id\":\"%s\",%s}", req->entity_id, req->extra_json);
        } else {
            snprintf(body, sizeof(body), "{\"entity_id\":\"%s\"}", req->entity_id);
        }

        char cmd[1536];
        snprintf(cmd, sizeof(cmd),
                 "/bin/curl -s -m 5 %s %s -X POST "
                 "-H 'Authorization: Bearer %s' "
                 "-H 'Content-Type: application/json' "
                 "-d '%s' '%s/api/services/%s/%s' >/dev/null 2>&1",
                 tls_opt, resolve_opt, g_cfg.ha_token, body,
                 g_cfg.ha_url, req->domain, req->service);
        system(cmd);
        usleep(120000);
        refresh_single_entity(req->entity_id);
    }
    free(req);
    return NULL;
}

void ha_api_call_service(const char *domain, const char *service,
                         const char *entity_id, const char *extra_json) {
    svc_req_t *req = calloc(1, sizeof(svc_req_t));
    if (!req) return;
    snprintf(req->domain, sizeof(req->domain), "%s", domain ? domain : "");
    snprintf(req->service, sizeof(req->service), "%s", service ? service : "");
    snprintf(req->entity_id, sizeof(req->entity_id), "%s", entity_id ? entity_id : "");
    if (extra_json && extra_json[0]) {
        snprintf(req->extra_json, sizeof(req->extra_json), "%s", extra_json);
    }
    pthread_t th;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&th, &attr, svc_thread_fn, req) != 0) {
        free(req);
    }
    pthread_attr_destroy(&attr);
}
