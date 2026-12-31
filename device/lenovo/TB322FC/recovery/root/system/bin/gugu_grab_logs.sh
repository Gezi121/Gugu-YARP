#!/system/bin/sh
# Gugu-YARP Developer & Crash Log Grabber (pstore / ramoops / dmesg / logcat / SPU / AVB)
# Captures kernel panic / watchdog / freeze logs after an unexpected reboot into Recovery,
# or normal system & recovery diagnostics for developers.

TS=$(date +"%Y%m%d_%H%M%S" 2>/dev/null || echo "00000000_000000")
OUT_BASE="/sdcard/Gugu-YARP/logs"
if [ ! -d "/sdcard" ] || ! mkdir -p "$OUT_BASE" 2>/dev/null; then
    OUT_BASE="/tmp/gugu_logs"
    mkdir -p "$OUT_BASE"
fi

STAGE="/tmp/gugu_log_stage_${TS}"
rm -rf "$STAGE" && mkdir -p "$STAGE/pstore" "$STAGE/recovery" "$STAGE/system" "$STAGE/avb"

echo "=== Gugu-YARP 开发者日志抓取 (${TS}) ===" > "$STAGE/SUMMARY.txt"
echo "bootreason=$(getprop ro.boot.bootreason)" >> "$STAGE/SUMMARY.txt"
echo "slot=$(getprop ro.boot.slot_suffix)" >> "$STAGE/SUMMARY.txt"
echo "crypto_state=$(getprop ro.crypto.state)" >> "$STAGE/SUMMARY.txt"
echo "decrypt_reason=$(getprop twrp.decrypt.reason)" >> "$STAGE/SUMMARY.txt"
echo "uptime=$(cat /proc/uptime 2>/dev/null)" >> "$STAGE/SUMMARY.txt"

# 1. pstore / ramoops (kernel panic / freeze / watchdog crash logs!)
PSTORE_CNT=0
for src_dir in /sys/fs/pstore /tmp/gugu_pstore_autosave; do
    if [ -d "$src_dir" ]; then
        for f in "$src_dir"/*; do
            [ -f "$f" ] || continue
            cp -f "$f" "$STAGE/pstore/$(basename "$f")" 2>/dev/null && PSTORE_CNT=$((PSTORE_CNT + 1))
        done
    fi
done
[ -r /proc/last_kmsg ] && cp -f /proc/last_kmsg "$STAGE/pstore/proc_last_kmsg.txt" 2>/dev/null && PSTORE_CNT=$((PSTORE_CNT + 1))
echo "pstore_files_captured=${PSTORE_CNT}" >> "$STAGE/SUMMARY.txt"

# 2. Kernel dmesg, cmdline, props, mounts, partitions
dmesg > "$STAGE/system/dmesg.txt" 2>/dev/null || true
cat /proc/cmdline > "$STAGE/system/cmdline.txt" 2>/dev/null || true
getprop > "$STAGE/system/getprop.txt" 2>/dev/null || true
cat /proc/mounts > "$STAGE/system/mounts.txt" 2>/dev/null || true
ls -la /dev/block/by-name > "$STAGE/system/by_name.txt" 2>/dev/null || true
logcat -d -b all > "$STAGE/system/logcat_all.txt" 2>/dev/null || true

# 3. Recovery & SPU decryption logs
for rf in /tmp/recovery.log /tmp/last.log /tmp/fox_spu.log /tmp/fox_spdaemon.current /tmp/fox_spu_hals /tmp/fox_spu_interfaces /tmp/gugu_adsp_bringup.log /tmp/gugu_wifi_bringup.log /cache/recovery/last_log /cache/recovery/last_kmsg /cache/recovery/last_install; do
    [ -f "$rf" ] && cp -f "$rf" "$STAGE/recovery/$(basename "$rf")" 2>/dev/null || true
done

# 4. Android crash tombstones / ANR / dropbox (if /data is decrypted & mounted)
if [ -d /data/tombstones ]; then
    mkdir -p "$STAGE/system/tombstones"
    for f in $(ls -t /data/tombstones/* 2>/dev/null | head -n 10); do
        [ -f "$f" ] && cp -f "$f" "$STAGE/system/tombstones/" 2>/dev/null || true
    done
fi
if [ -d /data/anr ]; then
    mkdir -p "$STAGE/system/anr"
    for f in $(ls -t /data/anr/* 2>/dev/null | head -n 5); do
        [ -f "$f" ] && cp -f "$f" "$STAGE/system/anr/" 2>/dev/null || true
    done
fi
if [ -d /data/system/dropbox ]; then
    mkdir -p "$STAGE/system/dropbox"
    for f in $(ls -t /data/system/dropbox/*panic* /data/system/dropbox/*watchdog* /data/system/dropbox/*crash* /data/system/dropbox/*SYSTEM_RESTART* 2>/dev/null | head -n 20); do
        [ -f "$f" ] && cp -f "$f" "$STAGE/system/dropbox/" 2>/dev/null || true
    done
fi

# 5. AVB & ARB diagnostic snapshot (zero personal SN exposed)
if [ -x /system/bin/gugu_avb ]; then
    SLOT=$(getprop ro.boot.slot_suffix)
    [ -z "$SLOT" ] && SLOT="_a"
    /system/bin/gugu_avb scan "$SLOT" > "$STAGE/avb/avb_scan.txt" 2>&1 || true
    /system/bin/gugu_avb arb-inspect "$SLOT" > "$STAGE/avb/arb_inspect.txt" 2>&1 || true
fi

ARCHIVE="${OUT_BASE}/GuguLog_${TS}.tar.gz"
tar -czf "$ARCHIVE" -C /tmp "gugu_log_stage_${TS}" 2>/dev/null
RET=$?
rm -rf "$STAGE"

if [ "$RET" -eq 0 ] && [ -f "$ARCHIVE" ]; then
    echo "GUGU_LOG_SAVED=${ARCHIVE} (pstore=${PSTORE_CNT})"
    exit 0
else
    echo "GUGU_LOG_FAILED"
    exit 1
fi
