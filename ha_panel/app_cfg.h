#ifndef APP_CFG_H
#define APP_CFG_H

#include <stdbool.h>

#define APP_CFG_PATH "/data/etc/ha_panel.json"

typedef struct {
    char ha_url[256];
    char ha_token[512];
    char ha_lan_ip[32];
    bool ha_insecure;
    int lcd_brightness;
    int rgb_r;
    int rgb_g;
    int rgb_b;
    bool rgb_breathe;
    bool key_leds[4];
    bool eth_dhcp;
    char eth_ip[32];
    char eth_mask[32];
    char eth_gw[32];
} app_cfg_t;

extern app_cfg_t g_cfg;

void app_cfg_load(void);
bool app_cfg_save(void);

#endif
