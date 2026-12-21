#include "app_cfg.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

app_cfg_t g_cfg;

static void set_defaults(void) {
    memset(&g_cfg, 0, sizeof(g_cfg));
    snprintf(g_cfg.ha_url, sizeof(g_cfg.ha_url), "http://192.168.0.100:8123");
    g_cfg.lcd_brightness = 10;
    g_cfg.eth_dhcp = true;
    snprintf(g_cfg.eth_ip, sizeof(g_cfg.eth_ip), "192.168.0.10");
    snprintf(g_cfg.eth_mask, sizeof(g_cfg.eth_mask), "255.255.255.0");
    snprintf(g_cfg.eth_gw, sizeof(g_cfg.eth_gw), "192.168.0.1");
}

static const char *find_key(const char *json, const char *key) {
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(json, pat);
    if (!p) return NULL;
    p = strchr(p + strlen(pat), ':');
    if (!p) return NULL;
    p++;
    while (*p && isspace((unsigned char)*p)) p++;
    return p;
}

static void read_str(const char *json, const char *key, char *out, size_t out_len) {
    const char *p = find_key(json, key);
    if (!p || *p != '"') return;
    p++;
    size_t i = 0;
    while (*p && *p != '"' && i + 1 < out_len) {
        if (*p == '\\' && p[1]) p++;
        out[i++] = *p++;
    }
    out[i] = '\0';
}

static int read_int(const char *json, const char *key, int def) {
    const char *p = find_key(json, key);
    if (!p) return def;
    return atoi(p);
}

static bool read_bool(const char *json, const char *key, bool def) {
    const char *p = find_key(json, key);
    if (!p) return def;
    if (strncmp(p, "true", 4) == 0) return true;
    if (strncmp(p, "false", 5) == 0) return false;
    return def;
}

void app_cfg_load(void) {
    set_defaults();
    FILE *fp = fopen(APP_CFG_PATH, "r");
    if (!fp) return;
    char buf[4096];
    size_t n = fread(buf, 1, sizeof(buf) - 1, fp);
    fclose(fp);
    buf[n] = '\0';

    read_str(buf, "ha_url", g_cfg.ha_url, sizeof(g_cfg.ha_url));
    read_str(buf, "ha_token", g_cfg.ha_token, sizeof(g_cfg.ha_token));
    read_str(buf, "ha_lan_ip", g_cfg.ha_lan_ip, sizeof(g_cfg.ha_lan_ip));
    g_cfg.ha_insecure = read_bool(buf, "ha_insecure", false);
    g_cfg.lcd_brightness = read_int(buf, "lcd_brightness", 10);
    g_cfg.rgb_r = read_int(buf, "rgb_r", 0);
    g_cfg.rgb_g = read_int(buf, "rgb_g", 0);
    g_cfg.rgb_b = read_int(buf, "rgb_b", 0);
    g_cfg.rgb_breathe = read_bool(buf, "rgb_breathe", false);

    const char *kl = find_key(buf, "key_leds");
    if (kl && *kl == '[') {
        kl++;
        for (int i = 0; i < 4; i++) {
            while (*kl && (isspace((unsigned char)*kl) || *kl == ',')) kl++;
            if (strncmp(kl, "true", 4) == 0) { g_cfg.key_leds[i] = true; kl += 4; }
            else if (strncmp(kl, "false", 5) == 0) { g_cfg.key_leds[i] = false; kl += 5; }
        }
    }

    g_cfg.eth_dhcp = read_bool(buf, "eth_dhcp", true);
    read_str(buf, "eth_ip", g_cfg.eth_ip, sizeof(g_cfg.eth_ip));
    read_str(buf, "eth_mask", g_cfg.eth_mask, sizeof(g_cfg.eth_mask));
    read_str(buf, "eth_gw", g_cfg.eth_gw, sizeof(g_cfg.eth_gw));
    g_cfg.debug_log = read_bool(buf, "debug_log", false);
    const char *env_dbg = getenv("HA_PANEL_DEBUG");
    if (env_dbg && atoi(env_dbg) > 0) g_cfg.debug_log = true;
}

bool app_cfg_save(void) {
    FILE *fp = fopen(APP_CFG_PATH, "w");
    if (!fp) return false;
    fprintf(fp,
            "{\n"
            "  \"ha_url\": \"%s\",\n"
            "  \"ha_token\": \"%s\",\n"
            "  \"ha_lan_ip\": \"%s\",\n"
            "  \"ha_insecure\": %s,\n"
            "  \"lcd_brightness\": %d,\n"
            "  \"rgb_r\": %d,\n"
            "  \"rgb_g\": %d,\n"
            "  \"rgb_b\": %d,\n"
            "  \"rgb_breathe\": %s,\n"
            "  \"key_leds\": [%s, %s, %s, %s],\n"
            "  \"eth_dhcp\": %s,\n"
            "  \"eth_ip\": \"%s\",\n"
            "  \"eth_mask\": \"%s\",\n"
            "  \"eth_gw\": \"%s\",\n"
            "  \"debug_log\": %s\n"
            "}\n",
            g_cfg.ha_url,
            g_cfg.ha_token,
            g_cfg.ha_lan_ip,
            g_cfg.ha_insecure ? "true" : "false",
            g_cfg.lcd_brightness,
            g_cfg.rgb_r,
            g_cfg.rgb_g,
            g_cfg.rgb_b,
            g_cfg.rgb_breathe ? "true" : "false",
            g_cfg.key_leds[0] ? "true" : "false",
            g_cfg.key_leds[1] ? "true" : "false",
            g_cfg.key_leds[2] ? "true" : "false",
            g_cfg.key_leds[3] ? "true" : "false",
            g_cfg.eth_dhcp ? "true" : "false",
            g_cfg.eth_ip,
            g_cfg.eth_mask,
            g_cfg.eth_gw,
            g_cfg.debug_log ? "true" : "false");
    fclose(fp);
    return true;
}
