#!/system/bin/sh
# Gugu-YARP Lenovo Legion Y700 Gen 4 (TB322FC) Qualcomm Peach v2 Wi-Fi Bring-Up
# Loads Peach v2 kernel modules dynamically from /vendor_dlkm & /system_dlkm (tolerates built-in
# modules on custom 6.18 kernels via -EEXIST), starts qrtr-ns + cnss-daemon, and prepares
# wpa_supplicant runtime sockets + DNS config for Gugu-YARP built-in UDP DNS resolver.

LOG="/tmp/gugu_wifi_bringup.log"
log() { echo "[gugu_wifi] $*" >> "$LOG"; }

log "Starting TB322FC Peach v2 Wi-Fi bring-up..."

mkdir -p /tmp/recovery/sockets /data/vendor/wifi/wpa/sockets /etc
chmod 0770 /tmp/recovery/sockets

# Ensure vendor_dlkm & system_dlkm are mounted read-only so we can insmod matching kernel modules
mount_dlkm() {
  local mp="$1"
  local part="$2"
  if [ ! -d "$mp/lib/modules" ]; then
    mkdir -p "$mp"
    for dev in "/dev/block/mapper/${part}$(getprop ro.boot.slot_suffix)" "/dev/block/mapper/${part}"; do
      if [ -e "$dev" ]; then
        mount -t ext4 -o ro "$dev" "$mp" 2>/dev/null || mount -t erofs -o ro "$dev" "$mp" 2>/dev/null && break
      fi
    done
  fi
}

mount_dlkm /system_dlkm system_dlkm
mount_dlkm /vendor_dlkm vendor_dlkm

# Ensure WCNSS_qcom_cfg.ini is discoverable in standard firmware search paths
mkdir -p /vendor/firmware_mnt/wlan/qca_cld/peach_v2 /vendor/firmware/wlan/qca_cld/peach_v2 2>/dev/null || true
if [ -f /vendor/etc/wifi/peach_v2/WCNSS_qcom_cfg.ini ]; then
  cp /vendor/etc/wifi/peach_v2/WCNSS_qcom_cfg.ini /vendor/firmware/wlan/qca_cld/peach_v2/WCNSS_qcom_cfg.ini 2>/dev/null || true
fi

# Start qrtr-ns & cnss-daemon before loading Peach v2 WLAN driver
if ! pgrep -x qrtr-ns >/dev/null 2>&1; then
  log "Starting qrtr-ns"
  start gugu_qrtr_ns 2>/dev/null || (/vendor/bin/qrtr-ns -f 1 >> "$LOG" 2>&1 &)
  sleep 0.3
fi
if ! pgrep -x cnss-daemon >/dev/null 2>&1; then
  log "Starting cnss-daemon"
  start gugu_cnss_daemon 2>/dev/null || (/vendor/bin/cnss-daemon -n -l >> "$LOG" 2>&1 &)
  sleep 0.5
fi

# Load dependency modules in exact order; tolerate built-in / already-loaded (-EEXIST)
load_mod() {
  local name="$1"
  for dir in /system_dlkm/lib/modules /vendor_dlkm/lib/modules /vendor/lib/modules; do
    if [ -f "$dir/$name" ]; then
      insmod "$dir/$name" 2>>"$LOG" || true
      return 0
    fi
  done
}

for m in \
  rfkill.ko libarc4.ko cfg80211.ko mac80211.ko \
  smem-mailbox.ko qcom_glink_smem.ko qrtr-smd.ko qrtr-mhi.ko \
  cnss_utils.ko cnss_prealloc.ko cnss_nl.ko wlan_firmware_service.ko \
  cnss_plat_ipc_qmi_svc.ko cnss2.ko qca_cld3_peach_v2.ko; do
  load_mod "$m"
done

# Wait up to 8s for wlan0 netdev to register
i=0
while [ "$i" -lt 40 ]; do
  if [ -d /sys/class/net/wlan0 ]; then
    ifconfig wlan0 up 2>>"$LOG" || ip link set wlan0 up 2>>"$LOG" || true
    log "wlan0 is UP!"
    break
  fi
  sleep 0.2
  i=$((i + 1))
done

# Write minimal wpa_supplicant.conf matching twrp_wifi_backend.cpp kControlDir=/tmp/recovery/sockets
if [ ! -f /tmp/recovery/wpa_supplicant.conf ]; then
  cat > /tmp/recovery/wpa_supplicant.conf <<'EOF'
ctrl_interface=/tmp/recovery/sockets
update_config=1
pmf=1
sae_pwe=2
EOF
  chmod 0660 /tmp/recovery/wpa_supplicant.conf
fi

# Default DNS config (updated again after dhcpcd acquires IP)
if [ ! -f /tmp/recovery/dns.conf ]; then
  printf "nameserver 223.5.5.5\nnameserver 119.29.29.29\nnameserver 1.1.1.1\nnameserver 8.8.8.8\n" > /tmp/recovery/dns.conf
  cp /tmp/recovery/dns.conf /etc/resolv.conf 2>/dev/null || true
fi

log "Peach v2 Wi-Fi bring-up finished (wlan0=$([ -d /sys/class/net/wlan0 ] && echo ready || echo pending))"
exit 0
