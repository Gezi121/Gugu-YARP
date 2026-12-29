#!/system/bin/sh
# Gugu-YARP Lenovo Legion Y700 Gen 4 (TB322FC) Qualcomm Peach v2 Wi-Fi Bring-Up
# Live-hardware verified:
#   1. Ensure /tmp is 1777 (so wpa_cli dropping to UID 1010 wifi can bind /tmp/wpa_ctrl_*)
#      and /tmp/recovery/sockets is owned by 1010:1010 (so wpa_supplicant dropping to wifi
#      can chmod/lchown its control interface cleanly without EPERM).
#   2. Enable ICMP ping_group_range + /data/misc/dhcp for dhcpcd & connectivity test.
#   3. Load exact /vendor_dlkm modules.dep IPA + CNSS2 + qca_cld3_peach_v2.ko order,
#      start qrtr-ns + cnss-daemon, and trigger cnss-peach/fs_ready=1 for BDF/calibration.

LOG="/tmp/gugu_wifi_bringup.log"
log() { echo "[gugu_wifi] $*" >> "$LOG"; }

chmod 1777 /tmp 2>/dev/null || true
echo "0 2147483647" > /proc/sys/net/ipv4/ping_group_range 2>/dev/null || true

mkdir -p /tmp/recovery /tmp/recovery/sockets /data/vendor/wifi/wpa/sockets /data/misc/dhcp /etc
chown 1010:1010 /tmp/recovery /tmp/recovery/sockets 2>/dev/null || true
chmod 0775 /tmp/recovery /tmp/recovery/sockets 2>/dev/null || true

# Ensure wpa_supplicant.conf exists (matching twrp_wifi_backend.cpp kControlDir=/tmp/recovery/sockets)
if [ ! -f /tmp/recovery/wpa_supplicant.conf ]; then
  cat > /tmp/recovery/wpa_supplicant.conf <<'EOF'
ctrl_interface=/tmp/recovery/sockets
ctrl_interface_group=1010
update_config=1
pmf=1
sae_pwe=2
EOF
fi
chown 1010:1010 /tmp/recovery/wpa_supplicant.conf 2>/dev/null || true
chmod 0666 /tmp/recovery/wpa_supplicant.conf 2>/dev/null || true

# Clear stale DHCP leases from Android OS / previous sessions so dhcpcd never wastes
# 4-5s getting deferred NAKs from the router before soliciting a fresh IPv4 lease.
rm -f /data/misc/dhcp/dhcpcd-*.lease* 2>/dev/null || true

# Default DNS config (0666 so reduced-privilege dhcpcd-run-hooks UID 1014 can prepend router DNS)
if [ ! -f /tmp/recovery/dns.conf ]; then
  printf "nameserver 223.5.5.5\nnameserver 119.29.29.29\nnameserver 1.1.1.1\nnameserver 8.8.8.8\n" > /tmp/recovery/dns.conf
fi
chmod 0666 /tmp/recovery/dns.conf 2>/dev/null || true
cp /tmp/recovery/dns.conf /etc/resolv.conf 2>/dev/null || true
chmod 0666 /etc/resolv.conf 2>/dev/null || true

# Fast-path: if wlan0 is already registered (from boot bring-up), bring link up & return instantly!
if [ -d /sys/class/net/wlan0 ]; then
  ifconfig wlan0 up 2>>"$LOG" || ip link set wlan0 up 2>>"$LOG" || true
  log "Fast-path: wlan0 already ready!"
  exit 0
fi

log "Starting TB322FC Peach v2 Wi-Fi bring-up..."

# Temporarily mount system_dlkm & vendor_dlkm read-only on private /tmp mountpoints ONLY for
# insmod, and ALWAYS unmount them on exit! Leaving /dev/block/mapper/*_dlkm mounted causes
# TWRP FormatData() -> UnmapSuperDevices() to hit EBUSY ("Unable to unmap dynamic partitions")!
TMP_SYS_DLKM="/tmp/gugu_wifi_sys_dlkm"
TMP_VND_DLKM="/tmp/gugu_wifi_vnd_dlkm"
cleanup_dlkm() {
  for mp in "$TMP_VND_DLKM" "$TMP_SYS_DLKM"; do
    if awk -v d="$mp" '$2 == d { found=1 } END { exit !found }' /proc/mounts 2>/dev/null; then
      umount "$mp" 2>/dev/null || umount -l "$mp" 2>/dev/null || true
    fi
    rmdir "$mp" 2>/dev/null || true
  done
}
trap cleanup_dlkm EXIT

mount_dlkm_tmp() {
  local mp="$1"
  local part="$2"
  mkdir -p "$mp" 2>/dev/null || true
  if [ ! -d "$mp/lib/modules" ]; then
    for dev in "/dev/block/mapper/${part}$(getprop ro.boot.slot_suffix)" "/dev/block/mapper/${part}"; do
      if [ -e "$dev" ]; then
        (mount -t erofs -o ro "$dev" "$mp" 2>/dev/null || mount -t ext4 -o ro "$dev" "$mp" 2>/dev/null) && break
      fi
    done
  fi
}

mount_dlkm_tmp "$TMP_SYS_DLKM" system_dlkm
mount_dlkm_tmp "$TMP_VND_DLKM" vendor_dlkm

# Ensure WCNSS_qcom_cfg.ini is discoverable in writable /vendor/firmware search path
# (Never attempt mkdir inside read-only /vendor/firmware_mnt -> /firmware!)
mkdir -p /vendor/firmware/wlan/qca_cld/peach_v2 2>/dev/null || true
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

# Load dependency modules in exact TB322FC modules.dep order (including IPA deps for qca_cld3_peach_v2.ko!)
load_mod() {
  local name="$1"
  for dir in "$TMP_SYS_DLKM/lib/modules" "$TMP_VND_DLKM/lib/modules" /system_dlkm/lib/modules /vendor_dlkm/lib/modules /vendor/lib/modules; do
    if [ -f "$dir/$name" ]; then
      insmod "$dir/$name" 2>>"$LOG" || true
      return 0
    fi
  done
}

for m in \
  rfkill.ko libarc4.ko cfg80211.ko mac80211.ko \
  qcom_va_minidump.ko qcom_ramdump.ko rmnet_mem.ko gsim.ko \
  redriver.ko repeater.ko dwc3-msm.ko usb_f_rndis.ko usb_f_gsi.ko ipam.ko \
  smem-mailbox.ko qcom_glink_smem.ko qrtr-smd.ko qrtr-mhi.ko \
  cnss_utils.ko cnss_prealloc.ko cnss_nl.ko cnss_plat_ipc_qmi_svc.ko \
  wlan_firmware_service.ko cnss2.ko qca_cld3_peach_v2.ko; do
  load_mod "$m"
done

# Immediately unmount temp dlkm mountpoints right after insmod (modules live in kernel RAM!)
cleanup_dlkm

# Trigger CNSS Peach v2 calibration/BDF load ONCE (required in Recovery where vendor init doesn't write fs_ready)
for fsr in /sys/devices/platform/soc/b0000000.qcom,cnss-peach/fs_ready /sys/devices/platform/soc/*.qcom,cnss*/fs_ready; do
  if [ -w "$fsr" ]; then
    echo 1 > "$fsr" 2>>"$LOG" || true
    log "Wrote 1 -> $fsr"
    break
  fi
done

# Wait up to 22s for wlan0 netdev to register: first cold Peach v2 RF calibration takes ~8.3s +
# mission-mode re-probe ~1.3s + module load ~1.5s = ~11.1s total on TB322FC!
i=0
while [ "$i" -lt 110 ]; do
  if [ -d /sys/class/net/wlan0 ]; then
    u=0
    while [ "$u" -lt 5 ]; do
      if ifconfig wlan0 up 2>>"$LOG" || ip link set wlan0 up 2>>"$LOG"; then
        break
      fi
      sleep 0.2
      u=$((u + 1))
    done
    log "wlan0 is UP after $((i * 200))ms!"
    break
  fi
  sleep 0.2
  i=$((i + 1))
done

log "Peach v2 Wi-Fi bring-up finished (wlan0=$([ -d /sys/class/net/wlan0 ] && echo ready || echo pending))"
exit 0
