#include "net_mgr.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void run_capture(const char *cmd, char *buf, size_t len) {
    buf[0] = '\0';
    FILE *fp = popen(cmd, "r");
    if (!fp) return;
    size_t n = fread(buf, 1, len - 1, fp);
    buf[n] = '\0';
    pclose(fp);
}

static void extract_kv(const char *text, const char *key, char *out, size_t out_len) {
    out[0] = '\0';
    size_t klen = strlen(key);
    const char *p = text;
    while (p && *p) {
        if (strncmp(p, key, klen) == 0 && p[klen] == '=') {
            const char *v = p + klen + 1;
            const char *eol = strchr(v, '\n');
            size_t vlen = eol ? (size_t)(eol - v) : strlen(v);
            if (vlen > 0 && v[vlen - 1] == '\r') vlen--;
            if (vlen >= out_len) vlen = out_len - 1;
            memcpy(out, v, vlen);
            out[vlen] = '\0';
            return;
        }
        p = strchr(p, '\n');
        if (p) p++;
    }
}

void net_get_status(net_status_t *st) {
    memset(st, 0, sizeof(*st));
    char buf[1024];

    run_capture("/system/bin/wpa_cli -i wlan0 status 2>/dev/null", buf, sizeof(buf));
    extract_kv(buf, "ssid", st->wlan_ssid, sizeof(st->wlan_ssid));
    extract_kv(buf, "ip_address", st->wlan_ip, sizeof(st->wlan_ip));
    extract_kv(buf, "wpa_state", st->wlan_state, sizeof(st->wlan_state));
    if (!st->wlan_state[0]) snprintf(st->wlan_state, sizeof(st->wlan_state), "DISCONNECTED");

    run_capture("ifconfig eth0 2>/dev/null", buf, sizeof(buf));
    st->eth_up = (strstr(buf, "UP ") != NULL);
    const char *addr = strstr(buf, "inet addr:");
    if (addr) {
        addr += 10;
        const char *sp = strchr(addr, ' ');
        size_t len = sp ? (size_t)(sp - addr) : strlen(addr);
        if (len >= sizeof(st->eth_ip)) len = sizeof(st->eth_ip) - 1;
        memcpy(st->eth_ip, addr, len);
        st->eth_ip[len] = '\0';
    } else {
        snprintf(st->eth_ip, sizeof(st->eth_ip), "No IP");
    }
}

int net_wifi_scan(wifi_ap_t *aps, int max_aps) {
    system("/system/bin/wpa_cli -i wlan0 scan >/dev/null 2>&1");
    usleep(1200000);

    FILE *fp = popen("/system/bin/wpa_cli -i wlan0 scan_results 2>/dev/null", "r");
    if (!fp) return 0;

    char line[512];
    int count = 0;
    while (fgets(line, sizeof(line), fp) && count < max_aps) {
        if (strncmp(line, "bssid", 5) == 0) continue;
        char *bssid = strtok(line, "\t\n");
        char *freq = strtok(NULL, "\t\n");
        char *sig = strtok(NULL, "\t\n");
        char *flags = strtok(NULL, "\t\n");
        char *ssid = strtok(NULL, "\t\n");
        (void)freq;
        if (!bssid || !sig || !flags || !ssid || !ssid[0]) continue;

        /* Skip duplicate SSIDs */
        int dup = 0;
        for (int i = 0; i < count; i++) {
            if (strcmp(aps[i].ssid, ssid) == 0) {
                dup = 1;
                break;
            }
        }
        if (dup) continue;

        snprintf(aps[count].bssid, sizeof(aps[count].bssid), "%s", bssid);
        aps[count].signal = atoi(sig);
        snprintf(aps[count].flags, sizeof(aps[count].flags), "%s", flags);
        snprintf(aps[count].ssid, sizeof(aps[count].ssid), "%s", ssid);
        count++;
    }
    pclose(fp);
    return count;
}

bool net_wifi_connect(const char *ssid, const char *psk, char *err_buf, int err_len) {
    char cmd[512];
    char out[256];

    run_capture("/system/bin/wpa_cli -i wlan0 add_network 2>/dev/null", out, sizeof(out));
    int net_id = atoi(out);
    if (out[0] < '0' || out[0] > '9') {
        snprintf(err_buf, err_len, "add_network failed");
        return false;
    }

    snprintf(cmd, sizeof(cmd), "/system/bin/wpa_cli -i wlan0 set_network %d ssid '\"%s\"' >/dev/null 2>&1", net_id, ssid);
    if (system(cmd) != 0) {
        snprintf(err_buf, err_len, "set ssid failed");
        return false;
    }

    if (psk && psk[0]) {
        snprintf(cmd, sizeof(cmd), "/system/bin/wpa_cli -i wlan0 set_network %d psk '\"%s\"' >/dev/null 2>&1", net_id, psk);
    } else {
        snprintf(cmd, sizeof(cmd), "/system/bin/wpa_cli -i wlan0 set_network %d key_mgmt NONE >/dev/null 2>&1", net_id);
    }
    if (system(cmd) != 0) {
        snprintf(err_buf, err_len, "set password failed");
        return false;
    }

    snprintf(cmd, sizeof(cmd),
             "/system/bin/wpa_cli -i wlan0 select_network %d >/dev/null 2>&1 && "
             "/system/bin/wpa_cli -i wlan0 save_config >/dev/null 2>&1",
             net_id);
    system(cmd);
    system("udhcpc -i wlan0 -n -q >/dev/null 2>&1 &");
    snprintf(err_buf, err_len, "Connecting to %s...", ssid);
    return true;
}

bool net_eth_set_dhcp(void) {
    system("kill $(cat /tmp/udhcpc_eth0.pid 2>/dev/null) 2>/dev/null");
    system("ifconfig eth0 0.0.0.0 up");
    return system("udhcpc -i eth0 -p /tmp/udhcpc_eth0.pid -b >/dev/null 2>&1") == 0;
}

bool net_eth_set_static(const char *ip, const char *mask, const char *gw) {
    char cmd[256];
    system("kill $(cat /tmp/udhcpc_eth0.pid 2>/dev/null) 2>/dev/null");
    snprintf(cmd, sizeof(cmd), "ifconfig eth0 %s netmask %s up", ip, mask);
    if (system(cmd) != 0) return false;
    if (gw && gw[0]) {
        snprintf(cmd, sizeof(cmd), "route add default gw %s dev eth0 2>/dev/null", gw);
        system(cmd);
    }
    return true;
}

void net_ping_test(const char *host, char *out, int out_len) {
    char cmd[256];
    const char *target = (host && host[0]) ? host : "8.8.8.8";
    snprintf(cmd, sizeof(cmd), "ping -c 2 -W 2 %s 2>&1 | tail -n 2", target);
    run_capture(cmd, out, (size_t)out_len);
    if (!out[0]) snprintf(out, (size_t)out_len, "Ping failed");
}
