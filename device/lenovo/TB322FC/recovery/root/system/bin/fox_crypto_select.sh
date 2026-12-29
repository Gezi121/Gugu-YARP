#!/system/bin/sh
# Select only backends whose complete payload is shipped for TB322FC. A PIN
# failure must NEVER trigger a switch to unrelated hardware or a second verify.
fail() { echo "crypto-select: $*"; exit 1; }
override=$(getprop twrp.crypto.gatekeeper)
stock=$(getprop vendor.gatekeeper.is_security_level_spu)
base=/tmp/fox-vendor-probe
owned_mount=0
mkdir -p "$base" || exit 1
cleanup() { if [ "$owned_mount" = 1 ]; then umount "$base" 2>/dev/null || true; fi; }
trap cleanup EXIT
suffix=$(getprop ro.boot.slot_suffix)
if [ -z "$suffix" ]; then
    case "$(getprop ro.boot.slot)" in a) suffix=_a ;; b) suffix=_b ;; esac
fi
case "$suffix" in _a|_b|'') ;; *) fail 'invalid slot' ;; esac
# Active-slot vendor build.prop takes precedence over recovery defaults.
for dev in "/dev/block/mapper/vendor$suffix" /dev/block/mapper/vendor; do
    [ -b "$dev" ] || continue
    if mount -o ro "$dev" "$base" 2>/dev/null || \
       mount -t erofs -o ro "$dev" "$base" 2>/dev/null || \
       mount -t ext4 -o ro "$dev" "$base" 2>/dev/null; then
        owned_mount=1
        for propfile in "$base/build.prop" "$base/default.prop"; do
            if [ -r "$propfile" ]; then
                detected=$(awk -F= '$1 == "vendor.gatekeeper.is_security_level_spu" { sub(/\r$/, "", $2); print $2; exit }' "$propfile")
                if [ -n "$detected" ]; then
                    stock=$detected
                    break
                fi
            fi
        done
        break
    fi
done
case "$override" in
    ''|auto)
        case "$stock" in
            1|true) backend=spu ;;
            0|false) backend=tee ;;
            *) fail "Gatekeeper security level is unknown (stock=$stock)" ;;
        esac
        ;;
    spu|tee) backend=$override ;;
    *) fail 'unsupported Gatekeeper override' ;;
esac
case "$backend" in
    spu) binary=android.hardware.gatekeeper-service-spu-qti ;;
    tee) binary=android.hardware.gatekeeper-service-qti ;;
esac
[ -f "/vendor/bin/hw/$binary" ] || fail "missing $backend Gatekeeper payload"
for file in /vendor/bin/spdaemon /vendor/bin/sec_nvm \
    /vendor/bin/hw/android.hardware.security.keymint-service-qti \
    /vendor/bin/hw/android.hardware.security.keymint-service-spu-qti \
    /vendor/bin/hw/android.hardware.weaver-service-spu-qti; do
    [ -f "$file" ] || fail "incomplete QTI SPU payload: $file"
done
setprop twrp.crypto.profile qti-spu
setprop twrp.crypto.gatekeeper.selected "$backend"
case "$backend" in
    spu) setprop vendor.gatekeeper.is_security_level_spu 1 ;;
    tee) setprop vendor.gatekeeper.is_security_level_spu 0 ;;
esac
echo "crypto-select: profile=qti-spu gatekeeper=$backend (stock=$stock override=$override)"
