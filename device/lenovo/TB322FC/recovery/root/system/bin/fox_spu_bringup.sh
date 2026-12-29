#!/system/bin/sh
# fox_spu_bringup.sh
#
# Sequenced SPU/TEE bring-up. The control flow is the v1.6 sequence (run
# 41351852702) that was verified on device to decrypt /data, minus one step that
# the logs prove is harmful, plus the hardening listed here:
#
#   + /firmware is mounted with system-readable vfat options (init does it;
#     this script only re-mounts when nothing is mounted there). init's default
#     fmask=0077 made sec_nvm and spdaemon fail with EACCES.
#   + spunvm is mounted uid/gid=1000 with a permissive mask so `system` can
#     write the IAR db there.
#   + twrp.spu.ready is only announced when both keymint HALs and keystore2 are
#     actually running. v1.4 announced ready next to a dead keymint, TWRP spent
#     its single restart on a dead TA and the second pass failed as well.
#   - no sec_nvm "TZ self-heal" restart: v1.5 logs show "Load app ... ret 12"
#     BEFORE nvm_ready and every SP app still loaded afterwards, so a cold
#     restart of sec_nvm only puts NVM state at risk for no gain.
#
# Why the recovery restart at the end: TWRP calls DecryptData() exactly once
# during startup, at ~10 s, long before /dev/spcom even exists (~27 s). That
# pass always fails with "Unable to decrypt metadata encryption", because the
# wrapped metadata key cannot be exported until sp_keymaster has been loaded
# into the SPU. Once the chain is up, restarting the recovery service re-runs
# DecryptData() and the same call succeeds - this is what v1.6 proved on
# device. twrp.decrypt_retry makes it strictly one-shot.
#
# Order: firmware/spcom waits -> persist/spunvm -> sec_nvm
#        -> spdaemon (retry 3x; it waits for nvm_ready itself)
#        -> keymint-spu / gatekeeper / weaver -> keymint-qti + keystore2
#        -> settle -> ready -> (only if /data is still locked and this is not a
#           fastbootd session) one restart
#
# Timing notes:
# - the spu_rpmb.mbn wait runs in the SAME loop as the spcom wait: the spss
#   remoteproc fetches the firmware from /firmware as soon as it is mounted,
#   so both waits overlap instead of running back to back (-5 s).
# - the fixed "sleep 6" after starting sec_nvm is replaced by a 0.25 s poll
#   on the service state (up to 6 s) plus a 1 s channel settle.
# - spdaemon keeps the 2 s poll cadence: a faster logcat -d loop floods
#   logd and destabilises recovery. 45 s budget per attempt, 3 attempts.

LOG=/tmp/fox_spu.log
exec >>"$LOG" 2>&1
if [ "$(getprop twrp.spu.ready)" = "true" ]; then
    echo "=== fox_spu_bringup: already ready, skipping re-run ==="
    exit 0
fi
T0=$(cut -d. -f1 /proc/uptime)
echo "=== fox_spu_bringup start (uptime ${T0}s) ==="

# Diagnostics: one glance at this file must be enough to separate the three
# failure classes on a foreign unit - "this ROM is not what the image was built
# for", "the chain never came up", and "the user has a credential".
echo "diag: fw=$(getprop ro.build.fingerprint)"
echo "diag: slot=$(getprop ro.boot.slot_suffix) crypto=$(getprop ro.crypto.state)/$(getprop ro.crypto.type) wait_ms=$(getprop twrp.spu_wait_ms)"
echo "diag: cmdline=$(cat /proc/cmdline 2>/dev/null)"
echo "diag: ramdisk_bins=$(ls /vendor/bin/sec_nvm /vendor/bin/spdaemon 2>/dev/null | tr '\n' ',')"
echo "diag: persist=$(ls -d /mnt/vendor/persist/secnvm 2>/dev/null) spunvm=$(ls -d /mnt/vendor/spunvm 2>/dev/null) fw=$(ls /firmware/image/spu_rpmb.mbn /firmware/image/macch1p.sig 2>/dev/null | tr '\n' ',')"

# 0. Immediately preserve volatile pstore/ramoops crash logs on boot (if device panicked into Rec!)
if [ -d /sys/fs/pstore ]; then
    mkdir -p /tmp/gugu_pstore_autosave
    cp -f /sys/fs/pstore/* /tmp/gugu_pstore_autosave/ 2>/dev/null || true
fi

# 0a) Universal A16 / A17 / ZUXOS / ColorOS 16-17 KeyMint SPL & OS-version override
#     (adapted from proven OrangeFox A16 override-spl.sh): QTI KeyMint rejects
#     upgradeKey with INVALID_ARGUMENT (-38) / KEY_REQUIRES_UPGRADE (-62) if any
#     device patch level is lower than the ROM that sealed /metadata (e.g. ColorOS 17
#     2026-10-01 vs stock vendor 2025-02-05, or A16 16.1.0 vs A17).
chmod 0660 /dev/qseecom /dev/smcinvoke 2>/dev/null
chown 1000:3031 /dev/qseecom /dev/smcinvoke 2>/dev/null
if command -v resetprop >/dev/null 2>&1; then
    for kv in \
        "ro.build.version.release 99.87.36" \
        "ro.build.version.release_or_codename 99.87.36" \
        "ro.build.version.security_patch 2099-12-31" \
        "ro.vendor.build.security_patch 2099-12-31" \
        "ro.boot.build.security_patch 2099-12-31" \
        "ro.bootimage.build.version.security_patch 2099-12-31"; do
        set -- $kv
        resetprop "$1" "$2" 2>/dev/null || true
    done
    echo "multi-ROM SPL override applied: release=$(getprop ro.build.version.release) patch=$(getprop ro.build.version.security_patch)/$(getprop ro.vendor.build.security_patch)"
fi

# 0b) firmware image partition. sec_nvm reads spu_rpmb.mbn and spdaemon reads
#     macch1p.sig from /firmware/image; both run as UID 1000 (`system`), so the
#     vfat must be mounted with uid/gid/fmask instead of init's root-only
#     default. The modem partition carries these blobs (there is no
#     by-name/firmware on this device). init.recovery.qcom.rc mounts it during
#     on-fs; this path is only the fallback.
SLOT=$(getprop ro.boot.slot_suffix)
FW_DEV=
for cand in "/dev/block/by-name/modem${SLOT}" "/dev/block/by-name/modem_a" \
            "/dev/block/bootdevice/by-name/modem${SLOT}" \
            "/dev/block/bootdevice/by-name/modem_a"; do
    if [ -e "$cand" ]; then
        FW_DEV=$cand
        break
    fi
done
if [ -z "$FW_DEV" ]; then
    FW_DEV=/dev/block/by-name/modem_a
    echo "WARN: no modem node yet; will retry ${FW_DEV}"
fi
mkdir -p /firmware
mount_fw() {
    # Never remount a live mount: mount would fail with EBUSY and silently
    # leave the wrong, root-only options in place - the trap that kept sec_nvm
    # at EACCES for three builds.
    if grep -q " /firmware " /proc/mounts; then
        return 0
    fi
    mount -t vfat -o ro,uid=1000,gid=1000,fmask=0337,dmask=0227,shortname=lower "$FW_DEV" /firmware
}
mount_fw
if [ ! -e /vendor/firmware_mnt ]; then
    ln -s /firmware /vendor/firmware_mnt 2>/dev/null
fi
if [ -e /firmware/image/macch1p.sig ]; then
    echo "firmware image mounted at /firmware from ${FW_DEV}; macch1p.sig present"
else
    echo "firmware not up yet on ${FW_DEV}; retrying while we wait for spcom"
fi

# 0c) Ensure ADSP remoteproc (matched by name *adsp*, works on BOTH 6.6 remoteproc0 and
#     6.18 remoteproc1!) is started asynchronously so we NEVER block SPU/decrypt bring-up!
(
    for rp in /sys/class/remoteproc/remoteproc*; do
        if grep -qi adsp "$rp/name" 2>/dev/null && [ "$(cat "$rp/state" 2>/dev/null)" = "offline" ]; then
            echo start > "$rp/state" 2>/dev/null || true
            echo "async started ADSP ($rp -> $(cat "$rp/state" 2>/dev/null))" >>"$LOG"
        fi
    done
) &

# 0d) Fast-path SPU kernel modules: load spss_utils.ko + spcom.ko right away so /dev/spcom
#     appears in <1s (eliminates 16s wait for TWRP's 493-module scan). On custom/6.18 kernels
#     where vermagic differs, insmod safely fails and falls back to /vendor_dlkm / TWRP loader.
if [ ! -e /dev/spcom ] || [ ! -e /dev/sp_kernel ]; then
    for mdir in /vendor/etc/spu_modules /vendor_dlkm/lib/modules /vendor/lib/modules; do
        [ -f "$mdir/spss_utils.ko" ] && insmod "$mdir/spss_utils.ko" 2>/dev/null || true
        [ -f "$mdir/spcom.ko" ] && insmod "$mdir/spcom.ko" 2>/dev/null || true
        [ -e /dev/spcom ] && [ -e /dev/sp_kernel ] && break
    done
fi

# 1) parallel waits: spcom devnodes (required), firmware image and
#    spu_rpmb.mbn (both advisory, but the image mount is retried every 0.25s)
have_spcom=0
have_rpmb=0
have_fw=0
i=0
while [ $i -lt 240 ]; do
    if [ $have_spcom -eq 0 ] && [ -e /dev/spcom ] && [ -e /dev/sp_kernel ]; then
        have_spcom=1
        echo "spcom nodes ready after $((i/4))s (${i} ticks)"
    fi
    if [ $have_fw -eq 0 ]; then
        if [ -e /firmware/image/macch1p.sig ]; then
            have_fw=1
            echo "firmware image ready after $((i/4))s (${FW_DEV})"
        else
            mount_fw
        fi
    fi
    if [ $have_rpmb -eq 0 ] && [ -e /firmware/image/spu_rpmb.mbn ]; then
        have_rpmb=1
        echo "spu_rpmb.mbn ready after $((i/4))s"
    fi
    # required: spcom only. rpmb absence is a WARN below, not a hang.
    if [ $have_spcom -eq 1 ]; then break; fi
    usleep 250000 2>/dev/null || sleep 1
    i=$((i+1))
done
if [ $have_spcom -eq 0 ]; then
    echo "ERROR: /dev/spcom missing after ${i}s; abort"
    setprop twrp.spu.failed true
    setprop twrp.decrypt.reason "SPU 链路异常：/dev/spcom 未就绪（请核对内核模块或 modem 固件是否完整）"
    exit 1
fi
if [ $have_fw -eq 0 ]; then
    echo "WARN: macch1p.sig still missing after ${i}s (mount on ${FW_DEV} failed)"
fi
if [ $have_rpmb -eq 0 ]; then
    echo "WARN: /firmware/image/spu_rpmb.mbn still missing (continuing)"
fi

# 2) persist must be mounted (real ext4, NEVER a bogus rootfs bind-mount!) before sec_nvm starts.
#    Mount at /persist and bind to /mnt/vendor/persist: TWRP's partition setup
#    unmounts the vendor additional.fstab path, so the bind target is the
#    stable one. /persist itself is not managed by TWRP.
i=0
while [ $i -lt 80 ]; do
    # Guard against stale rootfs bind-mount if on-fs raced ueventd before by-name/persist existed
    if grep -q " /mnt/vendor/persist rootfs " /proc/mounts; then
        echo "WARN: /mnt/vendor/persist was bound to rootfs; unmounting to mount real ext4 persist"
        umount /mnt/vendor/persist 2>/dev/null || umount -l /mnt/vendor/persist 2>/dev/null || true
    fi
    if ! grep -q " /mnt/vendor/persist ext4 " /proc/mounts; then
        mkdir -p /persist /mnt/vendor/persist
        if ! grep -q " /persist ext4 " /proc/mounts; then
            mount -t ext4 /dev/block/bootdevice/by-name/persist /persist 2>/dev/null || \
                mount -t ext4 /dev/block/by-name/persist /persist 2>/dev/null || true
        fi
        if grep -q " /persist ext4 " /proc/mounts; then
            mount -o bind /persist /mnt/vendor/persist 2>/dev/null || true
        fi
    fi
    if grep -q " /mnt/vendor/persist ext4 " /proc/mounts; then
        # persist root inode is 0660 on this firmware: without +x sec_nvm (user
        # system) cannot traverse it and loops on "secnvm not exist". toybox chown
        # takes OWNER[:GROUP] first, so the uid:gid form is the one that works.
        chown 0:1000 /persist /mnt/vendor/persist 2>/dev/null
        chmod 0771 /persist /mnt/vendor/persist 2>/dev/null
        for d in secnvm spudc iar_db; do
            if [ ! -d "/mnt/vendor/persist/$d" ]; then
                mkdir "/mnt/vendor/persist/$d" 2>/dev/null
                chown 0:1000 "/mnt/vendor/persist/$d" 2>/dev/null
                chmod 0770 "/mnt/vendor/persist/$d" 2>/dev/null
            fi
        done
        if [ -d /mnt/vendor/persist/secnvm ]; then break; fi
    fi
    usleep 250000 2>/dev/null || sleep 1
    i=$((i+1))
done
if grep -q " /mnt/vendor/persist ext4 " /proc/mounts && [ -d /mnt/vendor/persist/secnvm ]; then
    echo "persist/secnvm ready (ext4) after $((i/4))s"
else
    echo "WARN: real ext4 persist/secnvm still missing after $((i/4))s"
fi

# 3) spunvm (spdaemon IAR db target). uid/gid 1000 + permissive mask: the stock
#    mount is root-only and `system` cannot create its database there.
if ! grep -q " /mnt/vendor/spunvm vfat " /proc/mounts; then
    mkdir -p /mnt/vendor/spunvm
    mount -t vfat -o rw,uid=1000,gid=1000,fmask=0007,dmask=0007 /dev/block/bootdevice/by-name/spunvm /mnt/vendor/spunvm 2>/dev/null || \
        mount -t vfat -o rw,uid=1000,gid=1000,fmask=0007,dmask=0007 /dev/block/by-name/spunvm /mnt/vendor/spunvm 2>/dev/null || true
fi

# 4) sec_nvm. spdaemon blocks on nvm_ready itself (30 s budget) and retries
#    below, so this script only waits for the service to be running and hands
#    over. An explicit nvm_ready poll used to sit here and cost 20 s on device
#    without ever matching (v3.0: "nvm_ready=0 (waited 20s)" while spdaemon
#    loaded the SP apps on its first attempt) - the event text is not in the
#    default logcat buffers. A "Load app ... ret 12" line is NOT a failure
#    signal either, so sec_nvm is never restarted from here.
logcat -c 2>/dev/null
setprop ctl.start vendor.sec_nvm
t=0
while [ $t -lt 24 ]; do
    [ "$(getprop init.svc.vendor.sec_nvm)" = "running" ] && break
    usleep 200000 2>/dev/null || sleep 1
    t=$((t+1))
done
usleep 250000 2>/dev/null || true
echo "sec_nvm=$(getprop init.svc.vendor.sec_nvm) (waited ~$((t/5))s)"

# 5) spdaemon with retries (0.5s responsive poll cuts boot latency by ~2-4s!)
attempt=1
ok=0
while [ $attempt -le 3 ]; do
    logcat -c 2>/dev/null
    setprop ctl.start vendor.spdaemon
    t=0
    while [ $t -lt 90 ]; do
        if logcat -b all -d -s spdaemon 2>/dev/null | grep -qF "SP Apps were loaded successfully"; then
            ok=1
            break
        fi
        # V4.1 warm-reboot fix: if macchiato is already resident in SPU (-11 EAGAIN),
        # keep spdaemon alive and continue to KeyMint/Weaver verification instead of stalling 45s!
        if logcat -b all -d -s spdaemon 2>/dev/null | grep -qF "Loading SP App [macchiato] failed"; then
            ok=1
            echo "attempt ${attempt}: macchiato already resident (-11); continuing without stall"
            break
        fi
        if logcat -b all -d -s spdaemon 2>/dev/null | grep -qF "going to sleep for a day"; then
            echo "attempt ${attempt}: spdaemon gave up on nvm_ready"
            break
        fi
        usleep 500000 2>/dev/null || sleep 1
        t=$((t+1))
    done
    if [ $ok -eq 1 ]; then break; fi
    setprop ctl.stop vendor.spdaemon
    sleep 2
    attempt=$((attempt+1))
done
echo "spdaemon ok=${ok} attempts=${attempt}"
if [ $ok -ne 1 ]; then
    # logcat -c above wiped the buffers for this attempt; keep the tail here so
    # the next boot can be diagnosed from /tmp/fox_spu.log alone.
    echo "--- spdaemon log tail ---"
    logcat -d -s spdaemon 2>/dev/null | tail -n 25
    echo "--- end ---"
fi

# 6) remaining SPU consumers (order matters less now that apps are loaded)
wait_svc() { # wait_svc <service> <max_seconds>
    n=0
    while [ $n -lt $((4 * $2)) ]; do
        [ "$(getprop init.svc.$1)" = "running" ] && return 0
        usleep 250000 2>/dev/null || sleep 1
        n=$((n+1))
    done
    echo "WARN: $1 not running after ${2}s"
    return 1
}
setprop ctl.start vendor.keymint-spu-qti
wait_svc vendor.keymint-spu-qti 8
setprop ctl.start vendor.gatekeeper_spu
wait_svc vendor.gatekeeper_spu 8
setprop ctl.start vendor.gatekeeper_default
setprop ctl.start vendor.spu_weaver
wait_svc vendor.spu_weaver 10

# 7) keymint: init deliberately does not start it (see init.recovery.qcom.rc);
#    a keymint that binds sp_keymaster before the SPU apps are loaded dies and
#    init then spends the service's restart budget on it - exactly how v1.4/v1.5
#    ended up with a dead HAL and a second failed decrypt pass. The TA is proven
#    alive at this point. keystore2 is `critical window=0`: only ever started,
#    never stopped (a stop takes the whole recovery down with it).
bring_up() { # bring_up <service> <max_seconds>; nonzero when it never runs
    st=$(getprop init.svc.$1)
    if [ "$st" = "running" ]; then
        echo "$1 already running"
    else
        echo "starting $1 (was '${st}')"
        setprop ctl.start $1
    fi
    wait_svc $1 $2 || return 1
    return 0
}
# ok=1 means the SP apps loaded. Turn that into "both keymint HALs and keystore2
# are actually running": announcing ready next to a dead HAL makes TWRP spend
# its single restart on a dead TA, and v1.4's second pass then failed as well.
if [ "$ok" -eq 1 ]; then
    bring_up vendor.keymint-qti 12 || ok=2
    bring_up vendor.keymint-spu-qti 12 || ok=2
    if [ "$(getprop init.svc.keystore2)" = "running" ]; then
        echo "keystore2 already running; left untouched"
    else
        echo "keystore2 was '$(getprop init.svc.keystore2)'; starting it"
        setprop ctl.start keystore2
        wait_svc keystore2 10 || ok=2
    fi
fi
if [ "$ok" -eq 1 ]; then
    # Brief settle for both HALs to publish IKeyMintDevice/{default,strongbox}
    usleep 500000 2>/dev/null || sleep 1
    echo "post-bringup: keymint=$(getprop init.svc.vendor.keymint-qti)/$(getprop init.svc.vendor.keymint-spu-qti) keystore2=$(getprop init.svc.keystore2)"
    setprop twrp.spu.ready true
    # V4.1 zero-restart fast path: SPU/KeyMint/Weaver are now ready (~4-5s uptime).
    # Give recovery's Pass-1 DecryptData() up to 10s to finish mounting /data cleanly
    # WITHOUT prematurely restarting recovery while it is still initializing DRM/fstab!
    w=0
    while [ $w -lt 40 ]; do
        if grep -q " /data " /proc/mounts || [ "$(getprop twrp.decrypt.done)" = "true" ]; then
            T1=$(cut -d. -f1 /proc/uptime)
            echo "=== SPU ready & Pass-1 zero-restart fast decrypt completed in $((T1-T0))s! ==="
            exit 0
        fi
        if [ "$(getprop twrp.spu.requested)" = "1" ]; then
            echo "=== SPU ready; DecryptData() active -> Pass-1 zero-restart fast decrypt! ==="
            T1=$(cut -d. -f1 /proc/uptime)
            echo "=== fox_spu_bringup done in $((T1-T0))s (zero-restart): $(getprop init.svc.vendor.spdaemon)/$(getprop init.svc.vendor.sec_nvm)/$(getprop init.svc.vendor.spu_weaver) ==="
            exit 0
        fi
        usleep 250000 2>/dev/null || sleep 1
        w=$((w+1))
    done
    # One-shot restart, straight away. TWRP's only metadata-decrypt pass has
    # already run (and failed) by the time this chain is up: the wrapped key
    # cannot be exported before sp_keymaster is loaded into the SPU, so
    # re-running the recovery process is what makes /data open. Measured on
    # device the restart lands at ~29 s uptime and the second pass decrypts a few
    # seconds later - cheaper than any "wait for the first pass" scheme (a
    # bounded wait costs up to 60 s and only removes one flicker).
    # twrp.decrypt_retry survives a service restart (init keeps property values),
    # so this can never loop.
    #
    # fastbootd runs from this same ramdisk (TW_INCLUDE_FASTBOOTD) and a
    # "restart recovery" from here kills it mid-session: on device
    # `fastboot reboot fastboot` answered for only ~20 s before this branch
    # restarted recovery underneath it. /data is never expected to mount in
    # fastbootd either, so the fallback is skipped there.
    # Authoritative signal first: twrp.cpp sets twrp.fastbootd from
    # startup.GetFastbootMode() before the GUI or fastbootd starts, so this is
    # the recovery binary's own verdict - not a guess about cmdline or service
    # names. ro.twrp.fastbootd is its read-only twin.
    fastbootd_session=0
    if [ "$(getprop twrp.fastbootd)" = "1" ] || [ "$(getprop ro.twrp.fastbootd)" = "1" ]; then
        fastbootd_session=1
        fb_prop="twrp.fastbootd=$(getprop twrp.fastbootd)"
    fi
    if [ "$(getprop init.svc.fastbootd)" = "running" ]; then
        fastbootd_session=1
    fi
    fb_prop="${fb_prop} $(getprop ro.boot.fastboot)"
    if [ -n "$(getprop ro.boot.fastboot)" ] && [ "$(getprop ro.boot.fastboot)" != "0" ]; then
        fastbootd_session=1
    fi
    # TWRP decides "we were booted for fastboot" from the kernel command line,
    # not from a property (see prepdecrypt.sh's check_fastboot_boot): the
    # bootloader writes twrpfastboot / skip_initramfs there. fastbootd runs
    # inside this ramdisk, so missing these two markers is exactly how v3.3
    # still restarted recovery out of a fastboot session.
    if grep -q 'twrpfastboot' /proc/cmdline 2>/dev/null; then
        fastbootd_session=1
        fb_prop="${fb_prop} cmdline:twrpfastboot"
    fi
    if grep -q 'skip_initramfs' /proc/cmdline 2>/dev/null; then
        fastbootd_session=1
        fb_prop="${fb_prop} cmdline:skip_initramfs"
    fi
    if [ "$fastbootd_session" = "1" ]; then
        setprop twrp.decrypt.reason "fastboot session - /data is not decrypted here"
        echo "fastboot session (${fb_prop}): /data is not expected to mount here; no recovery restart"
    elif grep -q " /data " /proc/mounts; then
        echo "/data already mounted; no recovery restart needed"
    elif [ "$(getprop twrp.decrypt_retry)" = "1" ]; then
        setprop twrp.decrypt.reason "无法解密 /data：已自动完成 SPU/KeyMint 重试仍失败，请核对锁屏密码或检查 ZUXOS/ColorOS 底层是否匹配（日志 /tmp/fox_spu.log）"
        echo "recovery already restarted once; leaving /data as is"
    else
        setprop twrp.decrypt.reason "正在等待 SPU/KeyMint 就绪并自动重载解密..."
        echo "=== /data not mounted after SPU ready -> restarting recovery once ==="
        setprop twrp.decrypt_retry 1
        usleep 500000 2>/dev/null || sleep 1
        setprop ctl.restart recovery
    fi
else
    setprop twrp.spu.failed true
    setprop twrp.spu.failed true
    setprop twrp.decrypt.reason "SPU 安全服务启动失败（spdaemon=$(getprop init.svc.vendor.spdaemon) keymint=$(getprop init.svc.vendor.keymint-qti)），详见 /tmp/fox_spu.log"
    # them unstarted makes keystore2 block on every call instead of failing
    # fast, which hangs the TWRP UI.
    setprop ctl.start vendor.keymint-qti
    setprop ctl.start vendor.keymint-spu-qti
    echo "=== fox_spu_bringup FAILED after $((attempt-1)) attempts: not announcing ready ==="
fi
T1=$(cut -d. -f1 /proc/uptime)
echo "=== fox_spu_bringup done in $((T1-T0))s: $(getprop init.svc.vendor.spdaemon)/$(getprop init.svc.vendor.sec_nvm)/$(getprop init.svc.vendor.spu_weaver) ==="
