#!/usr/bin/env python3
"""Verify the built Gugu-YARP recovery image, AVB footer, Wi-Fi stack, and native tools."""

import hashlib
import json
from pathlib import Path
import struct
import sys


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def main():
    product = Path(sys.argv[1])
    image = product / "recovery.img"
    data = image.read_bytes()
    require(len(data) >= 4096, "Recovery image is truncated")
    require(data[:8] == b"ANDROID!", "Missing Android boot image magic")
    kernel_size, ramdisk_size, os_version, header_size = struct.unpack_from("<4I", data, 8)
    header_version = struct.unpack_from("<I", data, 40)[0]
    require(header_version == 4, f"Unexpected boot header version: {header_version}")
    require(header_size == 1584, f"Unexpected v4 header size: {header_size}")
    require(kernel_size == 0, "Recovery is expected to be ramdisk-only")
    require(0 < ramdisk_size <= len(data) - 4096, "Invalid ramdisk size")
    require(len(data) <= 104857600, "Recovery exceeds the 100 MiB partition size")
    require(data[4096:4100] in (b"\x02\x21\x4c\x18", b"\x04\x22\x4d\x18"),
            "Expected an LZ4-compressed recovery ramdisk")

    # Verify AVB footer magic ("AVBf") at last 64 bytes
    has_avb_footer = (data[-64:-60] == b"AVBf")
    require(has_avb_footer, "Missing AVBf Verified Boot footer (required for Locked-BL TB322FC!)")

    root = product / "recovery/root"
    candidates = [root / "system/bin/recovery", root / "sbin/recovery"]
    executable = next((c for c in candidates if c.is_file()), None)
    require(executable is not None, "Missing staged recovery executable")
    binary = executable.read_bytes()
    require(binary[:4] == b"\x7fELF" and len(binary) > 20, "Recovery is not an ELF executable")
    require(struct.unpack_from("<H", binary, 18)[0] == 183, "Recovery is not AArch64")

    scanned = {executable: binary}
    for lib in sorted(root.rglob("libgui2*.so")):
        scanned[lib] = lib.read_bytes()
    all_blobs = b"\n".join(scanned.values())
    require(b"Gugu-YARP" in all_blobs, "Gugu-YARP branding marker missing from libgui2/recovery")

    # Fonts live in /res/fonts in modern twrp-16.0 (or /twres/fonts in older builds)
    fonts = ["wqy-microhei.ttf", "gugu-bold.ttf", "DroidSansMono.ttf"]
    font_dir = next((d for d in (root / "res/fonts", root / "twres/fonts") if d.is_dir()), None)
    require(font_dir is not None, "Missing GUI2 font directory (/res/fonts or /twres/fonts)")
    for font in fonts:
        p = font_dir / font
        require(p.is_file() and p.stat().st_size > 0, f"Missing GUI2 font: {p}")

    # Verify Gugu-YARP exclusive native binaries & Peach v2 Wi-Fi stack
    required_files = [
        "system/bin/gugu_avb",
        "system/bin/gugu_patcher",
        "system/bin/gugu_sn",
        "system/bin/gugu_edl",
        "system/bin/app_process",
        "system/bin/screencap",
        "system/bin/input",
        "system/bin/wm",
        "system/bin/wpa_supplicant",
        "system/bin/wpa_cli",
        "system/bin/dhcpcd",
        "system/bin/gugu_wifi_bringup.sh",
        "system/bin/gugu_grab_logs.sh",
        "system/etc/security/cacert.pem",
        "system/etc/gugu_avb/testkey_rsa4096.pem",
        "vendor/bin/qrtr-ns",
        "vendor/bin/cnss-daemon",
        "vendor/etc/wifi/peach_v2/WCNSS_qcom_cfg.ini",
        "vendor/etc/init/gugu_wifi.rc",
        "system/bin/fox_spu_bringup.sh",
        "system/bin/fox_crypto_select.sh",
        "system/bin/fox_spu_check",
    ]
    for rel in required_files:
        p = root / rel
        require(p.is_file() and p.stat().st_size > 0, f"Missing required staged file: {rel}")

    report = {
        "brand": "Gugu-YARP 2.0.2",
        "device": "TB322FC (Lenovo Legion Y700 Gen 4)",
        "sha256": hashlib.sha256(data).hexdigest(),
        "image_bytes": len(data),
        "header_version": header_version,
        "header_size": header_size,
        "kernel_bytes": kernel_size,
        "ramdisk_bytes": ramdisk_size,
        "ramdisk_compression": "lz4",
        "avb_footer_present": has_avb_footer,
        "encoded_os_version": os_version,
        "recovery_architecture": "aarch64",
        "gugu_tools_present": ["gugu_avb", "gugu_patcher", "gugu_sn", "gugu_edl", "app_process(scrcpy)", "screencap", "input", "wm"],
        "wifi_peach_v2_staged": True,
        "gui2_fonts": [str(font_dir.relative_to(root) / f) for f in fonts],
        "validation_scope": "Full offline build + static ELF/AVB/ramdisk checks; awaiting on-device test."
    }
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
