#!/system/bin/sh
# Requested by DecryptData AFTER module loading and startup mount cleanup.
# Never restart recovery, clear logcat, or create/replace encryption keys.
# Unified V4.1 + Gugu-YARP 2.0.2 universal decryption engine for TB322FC
# (ZUXOS & ColorOS, A16 & A17, Linux 6.6 & 6.18, Slot A & B, SPU & TEE Gatekeeper).

LOG=/tmp/fox_spu.log
exec >>"$LOG" 2>&1

uptime_s() { cut -d. -f1 /proc/uptime; }
log() { echo "[$(uptime_s)s] $*"; }
fail() {
    log "ERROR: $*"
    setprop twrp.decrypt.reason "$*"
    setprop twrp.spu.ready false
    setprop twrp.spu.failed true
    exit 1
}
stage() {
    log "$*"
    setprop twrp.decrypt.reason "$*"
}
wait_svc() {
    svc=$1
    end=$(($(uptime_s) + $2))
    while [ "$(getprop init.svc."$svc")" != running ]; do
        [ "$(uptime_s)" -ge "$end" ] && return 1
        sleep 0.25
    done
}
start_svc() {
    setprop ctl.start "$1"
    wait_svc "$1" "${2:-5}" || fail "SPU: $1 did not start"
}
blockdev() {
    for dev in "/dev/block/by-name/$1" "/dev/block/bootdevice/by-name/$1"; do
        if [ -b "$dev" ]; then
            echo "$dev"
            return 0
        fi
    done
    return 1
}
mounted() { awk -v dst="$1" '$2 == dst { found=1 } END { exit !found }' /proc/mounts; }
mount_matches() {
    expected=$(readlink -f "$1")
    actual=$(awk -v dst="$2" -v type="$3" '$2 == dst && $3 == type { print $1; exit }' /proc/mounts)
    [ -n "$actual" ] && [ "$(readlink -f "$actual")" = "$expected" ]
}
ensure_mount() {
    if mounted "$2" && ! mount_matches "$1" "$2" "$3"; then
        log "WARN: unmounting mismatched mount on $2 before mounting $1 ($3)"
        umount "$2" 2>/dev/null || umount -l "$2" 2>/dev/null || true
    fi
    if ! mounted "$2"; then
        mkdir -p "$2" || fail "SPU: cannot create mount point $2"
        mount -t "$3" -o "$4" "$1" "$2" || fail "SPU: cannot mount $2 ($3)"
    fi
    # A directory on the ramdisk is NOT a mounted persist/spunvm partition.
    mount_matches "$1" "$2" "$3" || fail "SPU: wrong device or filesystem mounted on $2"
}

# Preserve volatile pstore/ramoops crash logs immediately (for Developer log capture)
if [ -d /sys/fs/pstore ] && [ ! -d /tmp/gugu_pstore_autosave ]; then
    mkdir -p /tmp/gugu_pstore_autosave
    cp -f /sys/fs/pstore/* /tmp/gugu_pstore_autosave/ 2>/dev/null || true
fi

# mkdir is atomic. init normally serializes this oneshot service; the lock
# also protects manual invocations. A failed invocation can be retried.
mkdir /tmp/fox_spu.lock 2>/dev/null || exit 0
trap 'rmdir /tmp/fox_spu.lock' EXIT
[ "$(getprop twrp.spu.ready)" = true ] && exit 0
if [ "$(getprop ro.twrp.fastbootd)" = 1 ] || \
   [ "$(getprop twrp.fastbootd)" = 1 ] || \
   grep -qE 'twrpfastboot|skip_initramfs' /proc/cmdline 2>/dev/null; then
    log "fastbootd: skipping decryption services"
    exit 0
fi
[ "$(getprop twrp.storage.ready)" = 1 ] || fail "SPU: storage cleanup is incomplete"
setprop twrp.spu.failed false
setprop twrp.spu.ready false
log "bring-up requested; slot=$(getprop ro.boot.slot_suffix), modules=$(getprop twrp.modules.loaded)"

stage "SPU: preparing firmware and persistent storage"
slot=$(getprop ro.boot.slot_suffix)
if [ -z "$slot" ]; then
    case "$(getprop ro.boot.slot)" in a) slot=_a ;; b) slot=_b ;; esac
fi
case "$slot" in
    _a|_b) ;;
    '') blockdev modem >/dev/null || fail "SPU: active slot is unknown" ;;
    *) fail "SPU: invalid active slot" ;;
esac
# Never silently use modem_a when the active slot is B.
fw=$(blockdev "modem$slot") || fail "SPU: active-slot modem partition is missing"
ensure_mount "$fw" /firmware vfat ro,uid=1000,gid=1000,fmask=0337,dmask=0227,shortname=lower
for file in macch1p.sig spu_rpmb.mbn; do
    [ -r "/firmware/image/$file" ] || fail "SPU: active-slot firmware is missing $file"
done
if [ ! -e /vendor/firmware_mnt ]; then
    ln -s /firmware /vendor/firmware_mnt || fail "SPU: firmware symlink failed"
fi

persist=$(blockdev persist) || fail "SPU: persist partition is missing"
ensure_mount "$persist" /persist ext4 rw
mkdir -p /mnt/vendor/persist
# Guard against any bogus rootfs bind-mount on /mnt/vendor/persist
if mounted /mnt/vendor/persist && ! mount_matches "$persist" /mnt/vendor/persist ext4; then
    log "WARN: /mnt/vendor/persist had wrong backing mount; unmounting to bind real ext4 persist"
    umount /mnt/vendor/persist 2>/dev/null || umount -l /mnt/vendor/persist 2>/dev/null || true
fi
if ! mounted /mnt/vendor/persist; then
    mount -o bind /persist /mnt/vendor/persist || fail "SPU: persist bind mount failed"
fi
mount_matches "$persist" /mnt/vendor/persist ext4 || fail "SPU: persist bind has wrong backing device"
chown 0:1000 /persist
chmod 0771 /persist
for dir in secnvm spudc iar_db; do
    if [ ! -d "/persist/$dir" ]; then
        if ! mkdir "/persist/$dir" || ! chown 1000:1000 "/persist/$dir" || ! chmod 0770 "/persist/$dir"; then
            fail "SPU: cannot create persist/$dir"
        fi
    fi
done
spunvm=$(blockdev spunvm) || fail "SPU: spunvm partition is missing"
ensure_mount "$spunvm" /mnt/vendor/spunvm vfat rw,uid=1000,gid=1000,fmask=0007,dmask=0007

# ueventd owns durable permissions (0660); repair already-created nodes as well.
for heap in /dev/dma_heap/qcom,* /dev/dma_heap/system /dev/dma_heap/system-uncached /dev/dma_heap/system-secure; do
    [ -e "$heap" ] || continue
    if ! chown 1000:1000 "$heap" || ! chmod 0660 "$heap"; then
        fail "SPU: dma_heap permissions failed"
    fi
done
chmod 0660 /dev/qseecom /dev/smcinvoke 2>/dev/null || true
chown 1000:3031 /dev/qseecom /dev/smcinvoke 2>/dev/null || true

# Optional fast-path: if spcom/spss_utils aren't loaded yet, try bundled/dlkm modules safely.
if [ ! -c /dev/spcom ] || [ ! -c /dev/sp_kernel ]; then
    for mdir in /vendor/etc/spu_modules /vendor_dlkm/lib/modules /vendor/lib/modules; do
        [ -f "$mdir/spss_utils.ko" ] && insmod "$mdir/spss_utils.ko" 2>/dev/null || true
        [ -f "$mdir/spcom.ko" ] && insmod "$mdir/spcom.ko" 2>/dev/null || true
        [ -c /dev/spcom ] && [ -c /dev/sp_kernel ] && break
    done
fi

stage "SPU: waiting for kernel channels"
end=$(($(uptime_s) + 30))
while [ ! -c /dev/spcom ] || [ ! -c /dev/sp_kernel ]; do
    [ "$(uptime_s)" -ge "$end" ] && fail "SPU: spcom channels missing after module loading"
    sleep 0.25
done

# Select the environment BEFORE either KeyMint or Gatekeeper instance starts. Default keeps
# the future identity validated on TB322FC; stock is an explicit diagnostic mode.
stage "SPU: preparing KeyMint OS and patch levels"
setprop crypto.ready 0
/system/bin/sh /system/bin/fox_crypto_select.sh || fail "SPU: crypto backend selection failed"
/system/bin/sh /vendor/bin/prepdecrypt.sh || fail "SPU: KeyMint properties unavailable"
[ "$(getprop crypto.ready)" = 1 ] || fail "SPU: KeyMint property preparation incomplete"
start_svc vendor.qseecomd
start_svc vendor.minkdaemon
start_svc vendor.sec_nvm

# Snapshot only this daemon PID's logs, from all buffers. No logcat -c:
# older success messages cannot satisfy a new process, and evidence survives.
stage "SPU: loading secure applications"
ok=0
macchiato_rejected=0
attempt=1
while [ "$attempt" -le 2 ]; do
    start_svc vendor.spdaemon
    end=$(($(uptime_s) + 35))
    while [ "$(uptime_s)" -lt "$end" ]; do
        pid=$(pidof spdaemon)
        if [ -n "$pid" ]; then
            logcat -b all -d -v brief --pid="$pid" -s spdaemon '*:S' > /tmp/fox_spdaemon.current 2>/dev/null
            if grep -qF 'SP Apps were loaded successfully' /tmp/fox_spdaemon.current; then
                ok=1
                break
            fi
            # V4.1: 当 SP 里已经有该应用时，加载请求会以 -11 (EAGAIN) 应答。
            # 这不等价于失败：保持 spdaemon 运行，继续启动 HAL，由下面的 Binder
            # 发布检查最终判定能否解密。曾经这里直接 fail，导致可用设备被误判。
            if grep -qF 'Loading SP App [macchiato] failed' /tmp/fox_spdaemon.current; then
                macchiato_rejected=1
                break
            fi
            if grep -qF 'going to sleep for a day' /tmp/fox_spdaemon.current; then break; fi
        fi
        sleep 1
    done
    cat /tmp/fox_spdaemon.current 2>/dev/null
    [ "$ok" = 1 ] && break
    [ "$macchiato_rejected" = 1 ] && break
    setprop ctl.stop vendor.spdaemon
    end=$(($(uptime_s) + 5))
    while [ "$(getprop init.svc.vendor.spdaemon)" != stopped ]; do
        [ "$(uptime_s)" -ge "$end" ] && fail "SPU: spdaemon did not stop for retry"
        sleep 0.25
    done
    attempt=$((attempt + 1))
done
if [ "$ok" = 1 ]; then
    setprop twrp.spu.macchiato loaded
elif [ "$macchiato_rejected" = 1 ]; then
    setprop twrp.spu.macchiato rejected
    log "SPU: macchiato load answered -11; assuming it is already resident, continuing"
else
    setprop twrp.spu.macchiato missing
    fail "SPU: secure applications did not load (see fox_spu.log)"
fi

stage "SPU: registering KeyMint, Gatekeeper and Weaver"
case "$(getprop twrp.crypto.gatekeeper.selected)" in
    spu) gatekeeper=vendor.gatekeeper_spu; other_gatekeeper=vendor.gatekeeper_default ;;
    tee) gatekeeper=vendor.gatekeeper_default; other_gatekeeper=vendor.gatekeeper_spu ;;
    *) fail "SPU: no selected Gatekeeper" ;;
esac
[ "$(getprop init.svc."$other_gatekeeper")" != running ] \
    || fail "SPU: another Gatekeeper is already registered; reboot before switching"
for svc in vendor.keymint-spu-qti "$gatekeeper" vendor.spu_weaver vendor.keymint-qti keystore2; do
    start_svc "$svc" 10
done
# init.svc=running only means the process was forked. Verify actual AIDL
# publication without making a potentially blocking secure TA call.
# Allow up to 35s so keystore2's exponential retry backoff always settles cleanly.
end=$(($(uptime_s) + 35))
while ! /system/bin/fox_spu_check > /tmp/fox_spu_interfaces 2>&1; do
    [ "$(uptime_s)" -ge "$end" ] && {
        cat /tmp/fox_spu_interfaces
        fail "SPU: AIDL registration incomplete (macchiato=$(getprop twrp.spu.macchiato); see fox_spu_interfaces)"
    }
    sleep 0.25
done
setprop twrp.decrypt.reason ""
setprop twrp.spu.failed false
setprop twrp.spu.ready true
log "SPU ready (macchiato=$(getprop twrp.spu.macchiato), gatekeeper=$(getprop twrp.crypto.gatekeeper.selected)); waiting DecryptData can continue without restarting recovery"
