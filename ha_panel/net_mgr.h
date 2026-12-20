#ifndef NET_MGR_H
#define NET_MGR_H

#include <stdbool.h>

#define MAX_WIFI_APS 24

typedef struct {
    char ssid[64];
    char bssid[32];
    int signal;
    char flags[64];
} wifi_ap_t;

typedef struct {
    char wlan_ssid[64];
    char wlan_ip[32];
    char wlan_state[32];
    char eth_ip[32];
    bool eth_up;
} net_status_t;

void net_get_status(net_status_t *st);
int net_wifi_scan(wifi_ap_t *aps, int max_aps);
bool net_wifi_connect(const char *ssid, const char *psk, char *err_buf, int err_len);
bool net_eth_set_dhcp(void);
bool net_eth_set_static(const char *ip, const char *mask, const char *gw);
void net_ping_test(const char *host, char *out, int out_len);

#endif
