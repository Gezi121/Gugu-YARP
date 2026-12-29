#!/system/bin/sh
# Select the KeyMint identity BEFORE starting either HAL. The recovery identity
# is the validated TB322FC default: keys sealed on a newer ROM (ZUXOS A16/A17 or
# ColorOS 16/17) can reject lower stock patch levels with KEY_REQUIRES_UPGRADE -> INVALID_ARGUMENT.
# Stock identity is explicit opt-in for diagnosis, not an automatic downgrade.
setprop crypto.ready 0
mode=$(getprop twrp.keymint.environment)
case "$mode" in
    ''|recovery)
        if command -v resetprop >/dev/null 2>&1; then
            for kv in \
                "ro.boot.build.security_patch 2099-12-31" \
                "ro.bootimage.build.version.security_patch 2099-12-31"; do
                set -- $kv
                [ -n "$(getprop "$1")" ] || resetprop "$1" "$2" 2>/dev/null || true
            done
        fi
        for prop in ro.build.version.release ro.build.version.security_patch ro.vendor.build.security_patch; do
            if [ -z "$(getprop "$prop")" ]; then
                echo "prepdecrypt: missing $prop" >> /tmp/fox_spu.log
                exit 2
            fi
        done
        echo "prepdecrypt: recovery identity $(getprop ro.build.version.release)/$(getprop ro.build.version.security_patch)/$(getprop ro.vendor.build.security_patch)" >> /tmp/fox_spu.log
        setprop crypto.ready 1
        exit 0
        ;;
    stock)
        for svc in vendor.keymint-qti vendor.keymint-spu-qti; do
            if [ "$(getprop init.svc."$svc")" = running ]; then
                echo 'prepdecrypt: reboot before changing a live KeyMint identity' >> /tmp/fox_spu.log
                exit 2
            fi
        done
        ;;
    *) echo 'prepdecrypt: unknown KeyMint environment' >> /tmp/fox_spu.log; exit 2 ;;
esac
base=/tmp/fox-keymint-props
mounted_system=0
mounted_vendor=0
mkdir -p "$base/system" "$base/vendor" || exit 2
cleanup() {
    [ "$mounted_system" = 1 ] && umount "$base/system" 2>/dev/null || true
    [ "$mounted_vendor" = 1 ] && umount "$base/vendor" 2>/dev/null || true
    :
}
trap cleanup EXIT
fail() { echo "prepdecrypt: $*" >> /tmp/fox_spu.log; exit 2; }
value() { awk -F= -v key="$1" '$1 == key { sub(/^[^=]*=/, ""); sub(/\r$/, ""); print; exit }' "$2"; }
mount_part() {
    part=$1
    # An unsuffixed mapper is valid only when no explicit slot mapper exists;
    # fs_mgr often exposes only the current slot under this canonical name.
    for dev in "/dev/block/mapper/$part$suffix" "/dev/block/mapper/$part" "/dev/block/by-name/$part$suffix"; do
        [ -b "$dev" ] || continue
        mount -o ro "$dev" "$base/$part" 2>/dev/null && return 0
    done
    return 1
}
suffix=$(getprop ro.boot.slot_suffix)
if [ -z "$suffix" ]; then
    case "$(getprop ro.boot.slot)" in a) suffix=_a ;; b) suffix=_b ;; esac
fi
case "$suffix" in _a|_b|'') ;; *) fail 'invalid slot' ;; esac
mount_part system || fail 'cannot read active system'
mounted_system=1
mount_part vendor || fail 'cannot read active vendor'
mounted_vendor=1
system_prop=
for file in "$base/system/system/build.prop" "$base/system/build.prop"; do
    [ -r "$file" ] && system_prop=$file && break
done
[ -n "$system_prop" ] || fail 'system build.prop is missing'
vendor_prop=$base/vendor/build.prop
[ -r "$vendor_prop" ] || fail 'vendor build.prop is missing'
release=$(value ro.build.version.release "$system_prop")
patch=$(value ro.build.version.security_patch "$system_prop")
vendor_patch=$(value ro.vendor.build.security_patch "$vendor_prop")
if [ -z "$release" ] || [ -z "$patch" ] || [ -z "$vendor_patch" ]; then
    fail 'stock KeyMint properties are incomplete'
fi
command -v resetprop >/dev/null || fail 'resetprop is missing'
set_checked() {
    resetprop "$1" "$2" || fail "cannot set $1"
    [ "$(getprop "$1")" = "$2" ] || fail "verification failed for $1"
}
set_checked ro.build.version.release "$release"
set_checked ro.build.version.security_patch "$patch"
set_checked ro.vendor.build.security_patch "$vendor_patch"
echo "prepdecrypt: OS=$release system=$patch vendor=$vendor_patch" >> /tmp/fox_spu.log
setprop crypto.ready 1
