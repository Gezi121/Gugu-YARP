#!/system/bin/sh
# Gugu-YARP non-blocking ADSP bring-up (compatible with both Linux 6.6 remoteproc0
# and Linux 6.18 remoteproc1). Runs as an async oneshot service AFTER `on fs` finishes
# so `init` never deadlocks `ueventd` loading adsp.mdt (eliminates the 66.7s freeze on
# 6.6 kernels while still bringing up PMIC / battery % / dual-cell MM8013 nodes!).

LOG=/tmp/gugu_adsp_bringup.log
exec >>"$LOG" 2>&1
echo "[gugu_adsp] start at uptime $(cat /proc/uptime 2>/dev/null)"

# Wait briefly for /firmware/image/adsp.mdt (mounted in `on fs`) and let init finish on-fs
i=0
while [ $i -lt 50 ]; do
    [ -e /firmware/image/adsp.mdt ] && break
    sleep 0.1
    i=$((i + 1))
done

if [ ! -e /firmware/image/adsp.mdt ]; then
    echo "[gugu_adsp] /firmware/image/adsp.mdt not present after 5s, aborting"
    exit 0
fi

# Give init a brief tick to exit `on fs` so ueventd handles adsp.mdt in 0ms
sleep 0.2

for rp in /sys/class/remoteproc/remoteproc*; do
    [ -r "$rp/name" ] || continue
    name=$(cat "$rp/name" 2>/dev/null)
    case "$name" in
        *adsp*|*ADSP*)
            st=$(cat "$rp/state" 2>/dev/null)
            echo "[gugu_adsp] found $rp ($name) state=$st"
            if [ "$st" = "offline" ]; then
                echo start > "$rp/state" 2>&1 || true
                echo "[gugu_adsp] after start: $rp state=$(cat "$rp/state" 2>/dev/null) uptime=$(cat /proc/uptime 2>/dev/null)"
            fi
            ;;
    esac
done
echo "[gugu_adsp] done at uptime $(cat /proc/uptime 2>/dev/null)"
exit 0
