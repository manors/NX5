#!/bin/bash
set -euo pipefail

# Provision an NX5 device (via passwordless SSH) with:
#  - CA root certificates (/data/etc/ca-certificates.crt)
#  - Boot hook (/data/bin/start_app.sh) for Dropbear, feeddog, Wi-Fi/eth0 DHCP,
#    stock aciga_* cleanup, and ha_panel startup.
#
# Usage: ./scripts/setup_device.sh [target_ip]

HOST="${1:-192.168.1.100}"
SSH_OPTS="-o BatchMode=yes -o StrictHostKeyChecking=no"
CA_FILE="${CA_FILE:-/etc/ssl/certs/ca-certificates.crt}"

if [ ! -f "$CA_FILE" ]; then
    echo "Error: CA bundle not found at $CA_FILE" >&2
    exit 1
fi

echo "[1/2] Uploading CA certificates to $HOST:/data/etc/ca-certificates.crt ..."
ssh $SSH_OPTS "root@$HOST" "mkdir -p /data/etc && cat > /data/etc/ca-certificates.crt && chmod 644 /data/etc/ca-certificates.crt" < "$CA_FILE"

echo "[2/2] Installing /data/bin/start_app.sh on $HOST ..."
ssh $SSH_OPTS "root@$HOST" "mkdir -p /data/bin && touch /data/bin/data_app.sh && cat << 'EOF' > /data/bin/start_app.sh
#!/bin/sh
export PATH=\$PATH:/system/bin:/system/user/bin
export LD_LIBRARY_PATH=\$LD_LIBRARY_PATH:/system/lib:/system/user/lib

# 1. Persistent writable /root on tmpfs + Dropbear SSH
mkdir -p /tmp/root_home/.ssh
cp -f /data/root/.ssh/authorized_keys /tmp/root_home/.ssh/authorized_keys 2>/dev/null
chmod 700 /tmp/root_home /tmp/root_home/.ssh
chmod 600 /tmp/root_home/.ssh/authorized_keys 2>/dev/null
umount /root 2>/dev/null
mount --bind /tmp/root_home /root
rm -f /nohup.out && ln -sf /tmp/nohup.out /nohup.out
rm -rf /etc/dropbear && ln -sf /data/dropbear/etc /etc/dropbear
[ -x /data/dropbear/start_dropbear.sh ] && /data/dropbear/start_dropbear.sh

# 2. Take over hardware watchdog
pidof feeddog >/dev/null || /system/user/bin/feeddog </dev/null >/dev/null 2>&1 &

# 3. Ensure Wi-Fi (wlan0) and Ethernet (eth0) DHCP are up
ifconfig wlan0 up 2>/dev/null
pidof wpa_supplicant >/dev/null || /system/bin/wpa_supplicant -B -D nl80211 -i wlan0 -c /data/etc/wpa_supplicant.config
ps | grep -q '[u]dhcpc -i wlan0' || udhcpc -i wlan0 -b
ps | grep -q '[u]dhcpc -i eth0' || udhcpc -i eth0 -p /tmp/udhcpc_eth0.pid -b

# 4. Kill stock aciga_* / mgw_bt / ota_module processes, then launch ha_panel
(
    for delay in 3 5 8; do
        sleep \$delay
        killall -9 aciga_ult_dg aciga_guardian ota_module aciga_lvgl aciga_client aciga_automation aciga_child_dev aciga_adaptor aciga_yeelight aciga_calllift aciga_z3gateway aciga_devinfo aciga_broker mgw_bt 2>/dev/null
        pidof wpa_supplicant >/dev/null || /system/bin/wpa_supplicant -B -D nl80211 -i wlan0 -c /data/etc/wpa_supplicant.config
        ps | grep -q '[u]dhcpc -i wlan0' || udhcpc -i wlan0 -b
    done
    [ -x /data/bin/ha_panel ] && (pidof ha_panel >/dev/null || /data/bin/ha_panel </dev/null >/tmp/ha_panel.log 2>&1 &)
) </dev/null >/dev/null 2>&1 &
EOF
chmod 755 /data/bin/start_app.sh"

echo "Device provisioning complete on $HOST."
