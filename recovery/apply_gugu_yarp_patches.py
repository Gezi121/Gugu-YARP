#!/usr/bin/env python3
"""
Apply all Gugu-YARP v2.0.6 ("Aurora Bento Glass" Flagship UI + A16/17 Decrypt + Locked-BL AVB +
Wi-Fi Peach v2 + GitHub Patcher + Y700 SN Rescue + 9008->Recovery Converter) patches onto
TWRP-Test/YARP (twrp-16.0).

Idempotent and fail-fast: every anchor is strictly verified so nothing silently drifts.
"""

from __future__ import annotations

import argparse
from pathlib import Path
import shutil
import sys


def replace_once(path: Path, old: str, new: str, marker: str, label: str) -> None:
    text = path.read_text(encoding="utf-8").replace("\r\n", "\n")
    if marker in text:
        print(f"  [skip] {label} (already applied)")
        return
    if old not in text:
        raise RuntimeError(f"Anchor NOT found for [{label}] in {path}")
    if text.count(old) > 1:
        raise RuntimeError(f"Anchor matched multiple times for [{label}] in {path}")
    path.write_text(text.replace(old, new, 1), encoding="utf-8", newline="\n")
    print(f"  [ok]   {label}")


def copy_tree_clean(src: Path, dst: Path) -> None:
    if dst.exists():
        shutil.rmtree(dst)
    shutil.copytree(src, dst, ignore=shutil.ignore_patterns("*_host", "*.o", ".git"))


def patch_tools_and_additions(repo_root: Path, rec_dir: Path) -> None:
    print("==> Step 1: Install gugu_avb, gugu_patcher, gugu_sn, gugu_edl + GUI2 additions + modern font")
    tools_dst = rec_dir / "gugu_tools"
    tools_dst.mkdir(parents=True, exist_ok=True)
    for mod in ("gugu_avb", "gugu_patcher", "gugu_sn", "gugu_edl", "gugu_cast_tools", "fox_spu_check"):
        copy_tree_clean(repo_root / "tools" / mod, tools_dst / mod)
    print(f"  [ok]   copied gugu_avb, gugu_patcher, gugu_sn, gugu_edl, gugu_cast_tools, fox_spu_check -> {tools_dst}")

    add_root = repo_root / "recovery" / "gui2_additions"
    gui2_dir = rec_dir / "gui2"
    for sub in ("image", "pages", "backend"):
        sdir = add_root / sub
        ddir = gui2_dir / sub
        ddir.mkdir(parents=True, exist_ok=True)
        for item in sorted(sdir.iterdir()):
            if item.is_file():
                shutil.copy2(item, ddir / item.name)

    # Upgrade dated 2009 wqy-microhei.ttf to flagship multi-weight HarmonyOS Sans SC (Medium + Bold)!
    med_font = add_root / "fonts" / "HarmonyOS_Sans_SC_Medium.ttf"
    bold_font = add_root / "fonts" / "HarmonyOS_Sans_SC_Bold.ttf"
    if med_font.is_file():
        dst_font = gui2_dir / "resources" / "fonts" / "wqy-microhei.ttf"
        if dst_font.parent.is_dir():
            shutil.copy2(med_font, dst_font)
            print(f"  [ok]   upgraded body font to HarmonyOS Sans SC Medium ({med_font.stat().st_size} B)")
    if bold_font.is_file():
        dst_bold = gui2_dir / "resources" / "fonts" / "gugu-bold.ttf"
        if dst_bold.parent.is_dir():
            shutil.copy2(bold_font, dst_bold)
            print(f"  [ok]   installed headline/title font HarmonyOS Sans SC Bold ({bold_font.stat().st_size} B)")
    print("  [ok]   copied Gugu-YARP SVG icons, 5 pages, and gugu_services backend")


def patch_gui2_android_bp(rec_dir: Path) -> None:
    print("==> Step 2: Wire Gugu-YARP pages & native libs into gui2/Android.bp")
    bp = rec_dir / "gui2" / "Android.bp"
    replace_once(
        bp,
        '    required: ["gui2_fonts"],',
        '    required: ["gui2_fonts", "gugu_avb", "gugu_patcher", "gugu_sn", "gugu_edl", "gugu_scrcpy_app_process", "gugu_screencap", "gugu_input", "fox_spu_check", "wpa_supplicant_recovery", "wpa_cli_recovery"],',
        '"fox_spu_check"',
        "gui2/Android.bp required gugu & recovery wifi binaries",
    )
    replace_once(
        bp,
        '        "bootable/recovery/twrpperf/include",\n    ],',
        '        "bootable/recovery/twrpperf/include",\n'
        '        "bootable/recovery/gugu_tools/gugu_avb",\n'
        '        "bootable/recovery/gugu_tools/gugu_patcher",\n'
        '        "bootable/recovery/gugu_tools/gugu_sn",\n'
        '        "bootable/recovery/gugu_tools/gugu_edl",\n    ],',
        'bootable/recovery/gugu_tools/gugu_edl',
        "gui2/Android.bp include_dirs",
    )
    replace_once(
        bp,
        '        "backend/status_backend.cpp",\n',
        '        "backend/status_backend.cpp",\n'
        '        "backend/gugu_services.cpp",\n'
        '        "backend/gugu_adb_cast.cpp",\n',
        'backend/gugu_adb_cast.cpp',
        "gui2/Android.bp gugu_services.cpp & gugu_adb_cast.cpp",
    )
    replace_once(
        bp,
        '        "pages/wifi_page.cpp",\n',
        '        "pages/wifi_page.cpp",\n'
        '        "pages/gugu_avb_page.cpp",\n'
        '        "pages/gugu_patch_page.cpp",\n'
        '        "pages/gugu_sn_page.cpp",\n'
        '        "pages/gugu_edl_page.cpp",\n'
        '        "pages/gugu_pack_page.cpp",\n'
        '        "pages/gugu_modules_page.cpp",\n'
        '        "pages/gugu_about_page.cpp",\n'
        '        "pages/gugu_battery_page.cpp",\n',
        'pages/gugu_battery_page.cpp',
        "gui2/Android.bp 8 Gugu-YARP pages",
    )
    replace_once(
        bp,
        '    static_libs: [\n        "librecovery_utils",\n    ],',
        '    static_libs: [\n        "librecovery_utils",\n        "libgugu_avb",\n'
        '        "libgugu_patcher",\n        "libgugu_sn",\n        "libgugu_edl",\n    ],',
        '"libgugu_edl"',
        "gui2/Android.bp static_libs",
    )
    replace_once(
        bp,
        '        "libwebm_mkvmuxer",\n    ],',
        '        "libwebm_mkvmuxer",\n        "libcrypto",\n        "libssl",\n        "libz",\n    ],',
        '"libz"',
        "gui2/Android.bp shared_libs libcrypto/libssl/libz",
    )


def patch_aurora_glass_theme(rec_dir: Path) -> None:
    print("==> Step 3: Apply Flagship OEM Theme (Obsidian Titanium & Porcelain + Multi-Weight HarmonyOS Sans)")
    gui2 = rec_dir / "gui2"

    # 3.0a Unlock true 120Hz LVGL rendering cadence (8ms refresh period & 8ms idle wakeup)
    replace_once(
        gui2 / "lv_conf.h",
        "#if defined(TW_FRAMERATE) && TW_FRAMERATE > 0\n"
        "#define LV_DEF_REFR_PERIOD (1000 / TW_FRAMERATE)\n"
        "#else\n"
        "#define LV_DEF_REFR_PERIOD 16\n"
        "#endif",
        "#if defined(TW_FRAMERATE) && TW_FRAMERATE > 0\n"
        "#define LV_DEF_REFR_PERIOD (1000 / TW_FRAMERATE)\n"
        "#else\n"
        "#define LV_DEF_REFR_PERIOD 8\n"
        "#endif",
        "#define LV_DEF_REFR_PERIOD 8",
        "lv_conf.h 120Hz default LV_DEF_REFR_PERIOD (8ms)",
    )
    replace_once(
        gui2 / "app" / "gui2_loop.cpp",
        "if (delay_ms == LV_NO_TIMER_READY || delay_ms > 50) delay_ms = 10;",
        "if (delay_ms == LV_NO_TIMER_READY || delay_ms > 50) delay_ms = 8;",
        "delay_ms = 8;",
        "gui2_loop.cpp 120Hz 8ms frame wakeup cap",
    )

    # 3.0b Boost TinyTTF glyph & kerning cache 8x (256 -> 2048/1024) to eliminate CJK raster stall!
    replace_once(
        gui2 / "lv_conf.h",
        "#define LV_TINY_TTF_CACHE_GLYPH_CNT 256\n#define LV_TINY_TTF_CACHE_KERNING_CNT 256",
        "#define LV_TINY_TTF_CACHE_GLYPH_CNT 2048\n#define LV_TINY_TTF_CACHE_KERNING_CNT 1024",
        "LV_TINY_TTF_CACHE_GLYPH_CNT 2048",
        "lv_conf.h 8x TinyTTF CJK glyph cache",
    )
    # 3.0c Snappier page transition duration (110ms slide / 140ms fade) for crisp 1904x3040 responsiveness
    replace_once(
        gui2 / "shell" / "page_host.cpp",
        "lv_anim_set_duration(&animation, transition_ == gui2_core::page_transition::FADE ? 300 : 220);",
        "lv_anim_set_duration(&animation, transition_ == gui2_core::page_transition::FADE ? 140 : 110);",
        "FADE ? 140 : 110",
        "page_host.cpp crisp 110ms page transition",
    )

    # 3.0 Dual-weight HarmonyOS Sans SC (Medium + Bold) typography across font_manager & ui_metrics
    replace_once(
        gui2 / "theme" / "font_manager.h",
        """  lv_font_t* brand() const {
    return brand_;
  }""",
        """  lv_font_t* brand() const {
    return brand_;
  }
  lv_font_t* bold() const {
    return bold_;
  }""",
        "lv_font_t* bold() const",
        "font_manager.h bold() accessor",
    )
    replace_once(
        gui2 / "theme" / "font_manager.h",
        """  void* ui_data_ = nullptr;
  size_t ui_data_size_ = 0;""",
        """  void* ui_data_ = nullptr;
  size_t ui_data_size_ = 0;
  void* bold_data_ = nullptr;
  size_t bold_data_size_ = 0;""",
        "void* bold_data_",
        "font_manager.h bold_data_ buffer",
    )
    replace_once(
        gui2 / "theme" / "font_manager.h",
        """  lv_font_t* brand_ = nullptr;""",
        """  lv_font_t* brand_ = nullptr;
  lv_font_t* bold_ = nullptr;""",
        "lv_font_t* bold_ =",
        "font_manager.h bold_ field",
    )
    replace_once(
        gui2 / "theme" / "font_manager.cpp",
        """#ifdef GUI2_HOST_PREVIEW
const std::string kTerminalFontPath =
    std::string(kUiFontPath).substr(0, std::string(kUiFontPath).find_last_of('/') + 1) +
    "DroidSansMono.ttf";
#else
constexpr const char* kTerminalFontPath = "/res/fonts/DroidSansMono.ttf";
#endif""",
        """#ifdef GUI2_HOST_PREVIEW
const std::string kBoldFontPath =
    std::string(kUiFontPath).substr(0, std::string(kUiFontPath).find_last_of('/') + 1) +
    "gugu-bold.ttf";
const std::string kTerminalFontPath =
    std::string(kUiFontPath).substr(0, std::string(kUiFontPath).find_last_of('/') + 1) +
    "DroidSansMono.ttf";
#else
constexpr const char* kBoldFontPath = "/res/fonts/gugu-bold.ttf";
constexpr const char* kTerminalFontPath = "/res/fonts/DroidSansMono.ttf";
#endif""",
        "kBoldFontPath",
        "font_manager.cpp kBoldFontPath",
    )
    replace_once(
        gui2 / "theme" / "font_manager.cpp",
        """  text_ = lv_tiny_ttf_create_data(ui_data_, ui_data_size_, scaled_size(scale, 50));
  status_ = lv_tiny_ttf_create_data(ui_data_, ui_data_size_, scaled_size(scale, 42));
  brand_ = lv_tiny_ttf_create_data(ui_data_, ui_data_size_, scaled_size(scale, 104));
  keyboard_ = lv_tiny_ttf_create_data(ui_data_, ui_data_size_, scaled_size(scale, 68));""",
        """#ifdef GUI2_HOST_PREVIEW
  const char* bold_path = kBoldFontPath.c_str();
#else
  const char* bold_path = kBoldFontPath;
#endif
  const bool has_bold = map_font(bold_path, &bold_data_, &bold_data_size_);
  void* bdata = has_bold ? bold_data_ : ui_data_;
  size_t bsize = has_bold ? bold_data_size_ : ui_data_size_;
  text_ = lv_tiny_ttf_create_data(ui_data_, ui_data_size_, scaled_size(scale, 46));
  status_ = lv_tiny_ttf_create_data(ui_data_, ui_data_size_, scaled_size(scale, 36));
  brand_ = lv_tiny_ttf_create_data(bdata, bsize, scaled_size(scale, 90));
  bold_ = lv_tiny_ttf_create_data(bdata, bsize, scaled_size(scale, 48));
  keyboard_ = lv_tiny_ttf_create_data(ui_data_, ui_data_size_, scaled_size(scale, 66));""",
        "has_bold ? bold_data_ : ui_data_",
        "font_manager.cpp dual-weight HarmonyOS Sans SC",
    )
    replace_once(
        gui2 / "theme" / "font_manager.cpp",
        """  if (brand_ != nullptr) lv_tiny_ttf_destroy(brand_);""",
        """  if (brand_ != nullptr) lv_tiny_ttf_destroy(brand_);
  if (bold_ != nullptr) lv_tiny_ttf_destroy(bold_);""",
        "lv_tiny_ttf_destroy(bold_)",
        "font_manager.cpp destroy bold_",
    )
    replace_once(
        gui2 / "theme" / "font_manager.cpp",
        """  brand_ = nullptr;
  keyboard_ = nullptr;
  if (ui_data_ != nullptr) munmap(ui_data_, ui_data_size_);
  if (terminal_data_ != nullptr) munmap(terminal_data_, terminal_data_size_);
  ui_data_ = terminal_data_ = nullptr;
  ui_data_size_ = terminal_data_size_ = 0;""",
        """  brand_ = nullptr;
  bold_ = nullptr;
  keyboard_ = nullptr;
  if (ui_data_ != nullptr) munmap(ui_data_, ui_data_size_);
  if (bold_data_ != nullptr) munmap(bold_data_, bold_data_size_);
  if (terminal_data_ != nullptr) munmap(terminal_data_, terminal_data_size_);
  ui_data_ = bold_data_ = terminal_data_ = nullptr;
  ui_data_size_ = bold_data_size_ = terminal_data_size_ = 0;""",
        "munmap(bold_data_",
        "font_manager.cpp unmap bold_data_",
    )
    replace_once(
        gui2 / "core" / "ui_metrics.h",
        """  const lv_font_t* brand_font = nullptr;
  const lv_font_t* keyboard_font = nullptr;""",
        """  const lv_font_t* brand_font = nullptr;
  const lv_font_t* keyboard_font = nullptr;
  const lv_font_t* bold_font = nullptr;""",
        "const lv_font_t* bold_font",
        "ui_metrics.h bold_font",
    )
    replace_once(
        gui2 / "shell" / "gui_shell_base.h",
        """  const lv_font_t* brand_font = nullptr;
  const lv_font_t* keyboard_font = nullptr;""",
        """  const lv_font_t* brand_font = nullptr;
  const lv_font_t* keyboard_font = nullptr;
  const lv_font_t* bold_font = nullptr;""",
        "const lv_font_t* bold_font",
        "gui_shell_base.h bold_font",
    )
    replace_once(
        gui2 / "shell" / "gui_shell_base.cpp",
        """    options.brand_font,
    options.keyboard_font,
  };""",
        """    options.brand_font,
    options.keyboard_font,
    options.bold_font != nullptr ? options.bold_font : options.text_font,
  };""",
        "options.bold_font != nullptr",
        "gui_shell_base.cpp wire bold_font",
    )
    replace_once(
        gui2 / "app" / "gui2_lifecycle.h",
        """  lv_font_t* brand_font = nullptr;
  lv_font_t* keyboard_font = nullptr;""",
        """  lv_font_t* brand_font = nullptr;
  lv_font_t* bold_font = nullptr;
  lv_font_t* keyboard_font = nullptr;""",
        "lv_font_t* bold_font",
        "gui2_lifecycle.h bold_font",
    )
    replace_once(
        gui2 / "app" / "gui2_lifecycle.cpp",
        """  state->brand_font = state->fonts.brand();
  state->keyboard_font = state->fonts.keyboard();""",
        """  state->brand_font = state->fonts.brand();
  state->bold_font = state->fonts.bold();
  state->keyboard_font = state->fonts.keyboard();""",
        "state->bold_font = state->fonts.bold();",
        "gui2_lifecycle.cpp assign bold_font",
    )
    replace_once(
        gui2 / "app" / "gui2_lifecycle.cpp",
        """  state->brand_font = nullptr;
  state->keyboard_font = nullptr;""",
        """  state->brand_font = nullptr;
  state->bold_font = nullptr;
  state->keyboard_font = nullptr;""",
        "state->bold_font = nullptr;",
        "gui2_lifecycle.cpp clear bold_font",
    )

    # 3a. ui_metrics.cpp — Apple/ColorOS 15 Obsidian Titanium Dark & Porcelain Silk Light
    replace_once(
        gui2 / "core" / "ui_metrics.cpp",
        "int grid_columns() {\n"
        "  return ui.large_screen && ui.content_width >= ui_px(1900) ? 2 : 1;\n"
        "}",
        "int grid_columns() {\n"
        "  // Flagship tablet grid: Y700 Gen 4 (8.8\", 1904x3040) gets balanced 2-column Bento layout.\n"
        "  return ui.large_screen && ui.content_width >= ui_px(1300) ? 2 : 1;\n"
        "}",
        "Flagship tablet grid",
        "ui_metrics.cpp 2-column tablet grid",
    )
    replace_once(
        gui2 / "core" / "ui_metrics.cpp",
        """  if (dark) {
    p.background = lv_color_hex(0x000000);
    p.card_color = lv_color_hex(0x252525);
    p.nav_color = lv_color_hex(0x252525);
    p.primary_text = lv_color_hex(0xFFFFFF);
    p.secondary_text = lv_color_hex(0x898989);
    p.tint = lv_color_hex(0xFFFFFF);
    p.outline = lv_color_hex(0x3B3B3B);
    p.accent_soft = lv_color_hex(0x9BC5E9);
    p.accent_surface = lv_color_hex(0x0E1B2E);
    p.danger_soft = lv_color_hex(0xFF8A80);
    p.danger_surface = lv_color_hex(0x2A1010);
    p.danger_surface_soft = lv_color_hex(0x2E1414);
    p.warning = lv_color_hex(0xFFC46B);
    p.warning_surface = lv_color_hex(0x2E2412);
    p.control_track = lv_color_hex(0x454545);
    p.control_text = lv_color_hex(0xBDBDBD);
    p.idle_dot = lv_color_hex(0x6A6A6A);
    p.key_panel = lv_color_hex(0x141414);
    p.key_fill = lv_color_hex(0x3C3C3C);
    p.key_pressed = lv_color_hex(0x585858);
    p.key_subdued = lv_color_hex(0x2E2E2E);
  } else {
    // Light mode follows the miuix light scheme: a F7F7F7 page and white cards,
    // 3482FF primary. The tip and warning surfaces are a shade deeper than the
    // page so a card reads as a card without a border.
    p.background = lv_color_hex(0xF7F7F7);
    p.card_color = lv_color_hex(0xFFFFFF);
    p.nav_color = lv_color_hex(0xFFFFFF);
    p.primary_text = lv_color_hex(0x000000);
    p.secondary_text = lv_color_hex(0x959595);
    p.tint = lv_color_hex(0x000000);
    p.outline = lv_color_hex(0xD9D9D9);
    p.accent_soft = lv_color_hex(0x3482FF);
    p.accent_surface = lv_color_hex(0xE2ECFF);
    p.danger_soft = lv_color_hex(0xE94634);
    p.danger_surface = lv_color_hex(0xFBECEA);
    p.danger_surface_soft = lv_color_hex(0xFBECEA);
    p.warning = lv_color_hex(0xA86A00);
    p.warning_surface = lv_color_hex(0xFDEBD0);
    p.control_track = lv_color_hex(0xE0E0E0);
    p.control_text = lv_color_hex(0x959595);
    p.idle_dot = lv_color_hex(0xB2B2B2);
    p.key_panel = lv_color_hex(0xE8E8E8);
    p.key_fill = lv_color_hex(0xFFFFFF);
    p.key_pressed = lv_color_hex(0xCFCFCF);
    p.key_subdued = lv_color_hex(0xD9D9D9);
  }
  p.scrim = lv_color_hex(0x000000);
  p.accent = lv_color_hex(dark ? 0x347FF1 : 0x3482FF);
  p.on_accent = lv_color_hex(0xFFFFFF);
  p.danger = lv_color_hex(0xF0443E);
  p.success = lv_color_hex(0x18C935);""",
        """  if (dark) {
    // Gugu-YARP ColorOS 15 / iOS 18 True OLED Borderless Dark palette
    p.background = lv_color_hex(0x000000);
    p.card_color = lv_color_hex(0x16171B);
    p.nav_color = lv_color_hex(0x18191E);
    p.primary_text = lv_color_hex(0xF5F6F8);
    p.secondary_text = lv_color_hex(0x8A8E99);
    p.tint = lv_color_hex(0xFFFFFF);
    p.outline = lv_color_hex(0x272930);
    p.accent_soft = lv_color_hex(0x529BFF);
    p.accent_surface = lv_color_hex(0x112038);
    p.danger_soft = lv_color_hex(0xFCA5A5);
    p.danger_surface = lv_color_hex(0x2A1416);
    p.danger_surface_soft = lv_color_hex(0x32181A);
    p.warning = lv_color_hex(0xF59E0B);
    p.warning_surface = lv_color_hex(0x2A2010);
    p.control_track = lv_color_hex(0x2B2D35);
    p.control_text = lv_color_hex(0xC5C9D4);
    p.idle_dot = lv_color_hex(0x5A5E6A);
    p.key_panel = lv_color_hex(0x0D0E12);
    p.key_fill = lv_color_hex(0x1F2026);
    p.key_pressed = lv_color_hex(0x32343E);
    p.key_subdued = lv_color_hex(0x17181D);
  } else {
    // Gugu-YARP ColorOS 15 / iOS 18 Pure Porcelain Light palette
    p.background = lv_color_hex(0xF5F6F8);
    p.card_color = lv_color_hex(0xFFFFFF);
    p.nav_color = lv_color_hex(0xFFFFFF);
    p.primary_text = lv_color_hex(0x111318);
    p.secondary_text = lv_color_hex(0x767B87);
    p.tint = lv_color_hex(0x111318);
    p.outline = lv_color_hex(0xE8EBF0);
    p.accent_soft = lv_color_hex(0x1677FF);
    p.accent_surface = lv_color_hex(0xEBF3FF);
    p.danger_soft = lv_color_hex(0xE11D48);
    p.danger_surface = lv_color_hex(0xFEF2F2);
    p.danger_surface_soft = lv_color_hex(0xFEE2E2);
    p.warning = lv_color_hex(0xD97706);
    p.warning_surface = lv_color_hex(0xFFFBEB);
    p.control_track = lv_color_hex(0xD8DCE4);
    p.control_text = lv_color_hex(0x767B87);
    p.idle_dot = lv_color_hex(0xA0A6B4);
    p.key_panel = lv_color_hex(0xECEFF4);
    p.key_fill = lv_color_hex(0xFFFFFF);
    p.key_pressed = lv_color_hex(0xD6DCE6);
    p.key_subdued = lv_color_hex(0xE4E8F0);
  }
  p.scrim = lv_color_hex(0x000000);
  p.accent = lv_color_hex(dark ? 0x2B7FFF : 0x1677FF);
  p.on_accent = lv_color_hex(0xFFFFFF);
  p.danger = lv_color_hex(dark ? 0xF87171 : 0xDC2626);
  p.success = lv_color_hex(dark ? 0x34D399 : 0x00B578);""",
        "True OLED Borderless Dark",
        "ui_metrics.cpp ColorOS 15 / iOS 18 Borderless palettes",
    )

    # 3b. ui_helpers.cpp — Borderless flagship tonal elevation (ZERO ugly grey wireframe boxes!)
    replace_once(
        gui2 / "core" / "ui_helpers.cpp",
        """void set_card_shadow(lv_obj_t* card) {
  if (card == nullptr || !ui.dark) return;
  lv_obj_set_style_shadow_width(card, ui_px(10), LV_PART_MAIN);
  lv_obj_set_style_shadow_opa(card, 45, LV_PART_MAIN);
  lv_obj_set_style_shadow_offset_y(card, ui_px(3), LV_PART_MAIN);
}""",
        """void set_card_shadow(lv_obj_t* card) {
  if (card == nullptr) return;
  lv_obj_set_style_border_width(card, 0, LV_PART_MAIN);
  if (ui.dark) {
    lv_obj_set_style_shadow_width(card, 0, LV_PART_MAIN);
    lv_obj_set_style_shadow_opa(card, 0, LV_PART_MAIN);
  } else {
    lv_obj_set_style_shadow_width(card, ui_px(18), LV_PART_MAIN);
    lv_obj_set_style_shadow_color(card, lv_color_hex(0x0F172A), LV_PART_MAIN);
    lv_obj_set_style_shadow_opa(card, 9, LV_PART_MAIN);
    lv_obj_set_style_shadow_offset_y(card, ui_px(4), LV_PART_MAIN);
  }
}""",
        "lv_obj_set_style_border_width(card, 0",
        "ui_helpers.cpp borderless ColorOS 15 / iOS 18 surface lift",
    )

    # 3c. icon_card.cpp — Restrained tinted squircle badge
    replace_once(
        gui2 / "components" / "icon_card.cpp",
        """  lv_obj_t* icon = lv_obj_create(card);
  lv_obj_set_size(icon, options.icon_size, options.icon_size);
  lv_obj_align(icon, LV_ALIGN_LEFT_MID, side_padding, 0);
  lv_obj_set_style_radius(icon, options.icon_size / 4, LV_PART_MAIN);
  gui2_core::set_surface_style(icon, lv_color_hex(options.icon_color));
  lv_obj_set_clickable(icon, false);
  gui2_core::disable_scrolling(icon);

  if (options.icon != nullptr) {
    const int art_size =
        options.art_size > 0 ? options.art_size : action_icon_art_size(options.icon_size);
    lv_obj_t* art = create_svg_image(icon, options.icon, art_size, art_size);
    lv_obj_center(art);
  }""",
        """  lv_obj_t* icon = lv_obj_create(card);
  lv_obj_set_size(icon, options.icon_size, options.icon_size);
  lv_obj_align(icon, LV_ALIGN_LEFT_MID, side_padding, 0);
  lv_obj_set_style_radius(icon, options.icon_size * 3 / 10, LV_PART_MAIN);
  const lv_color_t badge_tint = lv_color_hex(options.icon_color);
  const lv_color_t badge_bg =
      lv_color_mix(badge_tint, metrics.card_color, metrics.dark ? 45 : 26);
  gui2_core::set_surface_style(icon, badge_bg);
  lv_obj_set_clickable(icon, false);
  gui2_core::disable_scrolling(icon);

  if (options.icon != nullptr) {
    const int art_size =
        options.art_size > 0 ? options.art_size : action_icon_art_size(options.icon_size);
    lv_obj_t* art = create_svg_image(icon, options.icon, art_size, art_size);
    lv_obj_set_style_image_recolor(art, badge_tint, LV_PART_MAIN);
    lv_obj_set_style_image_recolor_opa(art, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_center(art);
  }""",
        "lv_color_mix(badge_tint",
        "icon_card.cpp restrained tinted squircle badge",
    )

    # 3d. page_scaffold.{h,cpp} & page_host.{h,cpp} — Gugu-YARP 2.0.6 + top-left subpage Back button!
    replace_once(
        gui2 / "shell" / "page_scaffold.h",
        "page_scaffold_result build_page_scaffold(lv_obj_t* page_layer, const gui2_core::ui_metrics& metrics,\n"
        "                                         const char* title, const char* summary,\n"
        "                                         int bottom_reserved = 0);",
        "page_scaffold_result build_page_scaffold(lv_obj_t* page_layer, const gui2_core::ui_metrics& metrics,\n"
        "                                         const char* title, const char* summary,\n"
        "                                         int bottom_reserved = 0,\n"
        "                                         lv_event_cb_t back_callback = nullptr,\n"
        "                                         lv_event_cb_t press_guard_callback = nullptr);",
        "lv_event_cb_t back_callback = nullptr",
        "page_scaffold.h optional top-left back_callback",
    )
    replace_once(
        gui2 / "shell" / "page_scaffold.cpp",
        '#include "core/ui_helpers.h"',
        '#include "components/icon.h"\n#include "core/ui_helpers.h"\n#include "gui2_svg_assets.h"',
        "gui2_svg_assets.h",
        "page_scaffold.cpp include icon & svg assets",
    )
    replace_once(
        gui2 / "shell" / "page_scaffold.cpp",
        'constexpr const char* kVersionText = "4.0.0";',
        'constexpr const char* kVersionText = "Gugu-YARP 2.0.6";',
        "Gugu-YARP 2.0.6",
        "page_scaffold.cpp version branding",
    )
    replace_once(
        gui2 / "shell" / "page_scaffold.cpp",
        """page_scaffold_result build_page_scaffold(lv_obj_t* page_layer, const gui2_core::ui_metrics& metrics,
                                         const char* title, const char* summary,
                                         int bottom_reserved) {
  page_scaffold_result result;
  if (page_layer == nullptr) return result;

  result.heading = lv_obj_create(page_layer);
  lv_obj_set_pos(result.heading, metrics.content_left, metrics.heading_top);
  const int heading_height = summary != nullptr ? metrics.heading_height :
      metrics.brand_font->line_height + gui2_core::ui_px(14);
  lv_obj_set_size(result.heading, metrics.content_width, heading_height);
  gui2_core::set_surface_style(result.heading, metrics.background, LV_OPA_TRANSP);
  const int heading_pad_left = gui2_core::ui_px(10);
  lv_obj_set_style_pad_all(result.heading, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_left(result.heading, heading_pad_left, LV_PART_MAIN);
  gui2_core::disable_scrolling(result.heading);

  lv_obj_t* title_label = lv_label_create(result.heading);
  lv_label_set_text(title_label, title);
  lv_obj_align(title_label, LV_ALIGN_TOP_LEFT, 0, gui2_core::ui_px(2));
  lv_obj_set_style_text_color(title_label, metrics.primary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(title_label, metrics.brand_font, LV_PART_MAIN);

  if (summary != nullptr) {
    result.summary = lv_label_create(result.heading);
    lv_label_set_text(result.summary, summary);
    lv_obj_align(result.summary, LV_ALIGN_BOTTOM_LEFT, 0, -gui2_core::ui_px(6));
    lv_obj_set_style_text_color(result.summary, metrics.secondary_text, LV_PART_MAIN);
    lv_obj_set_style_text_font(result.summary, metrics.status_font, LV_PART_MAIN);
  }""",
        """page_scaffold_result build_page_scaffold(lv_obj_t* page_layer, const gui2_core::ui_metrics& metrics,
                                         const char* title, const char* summary,
                                         int bottom_reserved, lv_event_cb_t back_callback,
                                         lv_event_cb_t press_guard_callback) {
  page_scaffold_result result;
  if (page_layer == nullptr) return result;

  result.heading = lv_obj_create(page_layer);
  lv_obj_set_pos(result.heading, metrics.content_left, metrics.heading_top);
  const int heading_height = summary != nullptr ? metrics.heading_height :
      metrics.brand_font->line_height + gui2_core::ui_px(14);
  lv_obj_set_size(result.heading, metrics.content_width, heading_height);
  gui2_core::set_surface_style(result.heading, metrics.background, LV_OPA_TRANSP);
  const int heading_pad_left = back_callback != nullptr ? 0 : gui2_core::ui_px(10);
  lv_obj_set_style_pad_all(result.heading, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_left(result.heading, heading_pad_left, LV_PART_MAIN);
  gui2_core::disable_scrolling(result.heading);

  int title_left = 0;
  if (back_callback != nullptr) {
    const int btn_sz = std::clamp(metrics.brand_font->line_height, gui2_core::ui_px(80),
                                  gui2_core::ui_px(104));
    const int btn_top = std::max(0, (metrics.brand_font->line_height - btn_sz) / 2 + gui2_core::ui_px(2));
    lv_obj_t* back_btn = lv_obj_create(result.heading);
    lv_obj_set_size(back_btn, btn_sz, btn_sz);
    lv_obj_set_pos(back_btn, 0, btn_top);
    lv_obj_set_clickable(back_btn, true);
    lv_obj_set_style_radius(back_btn, btn_sz / 2, LV_PART_MAIN);
    gui2_core::set_surface_style(back_btn, metrics.card_color);
    lv_obj_set_style_bg_color(back_btn, gui2_core::tinted(metrics.card_color, 24), LV_STATE_PRESSED);
    gui2_core::set_card_shadow(back_btn);
    gui2_core::disable_scrolling(back_btn);
    if (press_guard_callback != nullptr)
      lv_obj_add_event_cb(back_btn, press_guard_callback, LV_EVENT_ALL, nullptr);
    lv_obj_add_event_cb(back_btn, back_callback, LV_EVENT_CLICKED, nullptr);

    const int icon_sz = btn_sz * 54 / 100;
    lv_obj_t* art = gui2_components::create_svg_image(back_btn, &kGui2IconBack, icon_sz, icon_sz);
    gui2_components::tint_on_surface(art, metrics.primary_text);
    lv_obj_center(art);
    title_left = btn_sz + gui2_core::ui_px(24);
  }

  const int title_w = std::max(1, metrics.content_width - heading_pad_left - title_left);
  lv_obj_t* title_label = lv_label_create(result.heading);
  lv_label_set_text(title_label, title);
  lv_label_set_long_mode(title_label, LV_LABEL_LONG_CLIP);
  lv_obj_set_width(title_label, title_w);
  lv_obj_align(title_label, LV_ALIGN_TOP_LEFT, title_left, gui2_core::ui_px(2));
  lv_obj_set_style_text_color(title_label, metrics.primary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(title_label, metrics.brand_font, LV_PART_MAIN);

  if (summary != nullptr) {
    result.summary = lv_label_create(result.heading);
    lv_label_set_text(result.summary, summary);
    lv_label_set_long_mode(result.summary, LV_LABEL_LONG_CLIP);
    lv_obj_set_width(result.summary, title_w);
    lv_obj_align(result.summary, LV_ALIGN_BOTTOM_LEFT, title_left, -gui2_core::ui_px(6));
    lv_obj_set_style_text_color(result.summary, metrics.secondary_text, LV_PART_MAIN);
    lv_obj_set_style_text_font(result.summary, metrics.status_font, LV_PART_MAIN);
  }""",
        "lv_obj_t* back_btn = lv_obj_create(result.heading);",
        "page_scaffold.cpp top-left circular subpage Back button",
    )
    replace_once(
        gui2 / "shell" / "page_host.h",
        "  page_scaffold_result build(\n"
        "      const char* title, const char* summary, int bottom_reserved = 0,\n"
        "      gui2_core::page_transition transition = gui2_core::page_transition::NONE,\n"
        "      bool with_fade = true);",
        "  page_scaffold_result build(\n"
        "      const char* title, const char* summary, int bottom_reserved = 0,\n"
        "      gui2_core::page_transition transition = gui2_core::page_transition::NONE,\n"
        "      bool with_fade = true, lv_event_cb_t back_callback = nullptr,\n"
        "      lv_event_cb_t press_guard_callback = nullptr);",
        "lv_event_cb_t back_callback = nullptr",
        "page_host.h forward top-left back_callback",
    )
    replace_once(
        gui2 / "shell" / "page_host.cpp",
        "page_scaffold_result page_host::build(const char* title, const char* summary, int bottom_reserved,\n"
        "                                      gui2_core::page_transition transition, bool with_fade) {",
        "page_scaffold_result page_host::build(const char* title, const char* summary, int bottom_reserved,\n"
        "                                      gui2_core::page_transition transition, bool with_fade,\n"
        "                                      lv_event_cb_t back_callback,\n"
        "                                      lv_event_cb_t press_guard_callback) {",
        "lv_event_cb_t back_callback,",
        "page_host.cpp build signature with back_callback",
    )
    replace_once(
        gui2 / "shell" / "page_host.cpp",
        "  result = build_page_scaffold(new_page, *metrics_, title, summary, bottom_reserved);",
        "  result = build_page_scaffold(new_page, *metrics_, title, summary, bottom_reserved,\n"
        "                               back_callback, press_guard_callback);",
        "back_callback, press_guard_callback);",
        "page_host.cpp pass back_callback to build_page_scaffold",
    )
    replace_once(
        gui2 / "shell" / "page_scaffold.cpp",
        "  gui2_core::set_surface_style(result.content, metrics.background);",
        "  gui2_core::set_surface_style(result.content, metrics.background, LV_OPA_TRANSP);",
        "result.content, metrics.background, LV_OPA_TRANSP",
        "page_scaffold.cpp transparent scroll surface",
    )

    # 3e. gui_shell_base.cpp — Calm subtle obsidian/porcelain top whisper + Y700 8.8" width
    replace_once(
        gui2 / "shell" / "gui_shell_base.cpp",
        "available_width >= ui_px(1900) ? ui_px(2400) : ui_px(1400));",
        "available_width >= ui_px(1300) ? ui_px(2400) : ui_px(1400));",
        "available_width >= ui_px(1300)",
        "gui_shell_base.cpp Y700 8.8-inch tablet content_width",
    )
    replace_once(
        gui2 / "shell" / "gui_shell_base.cpp",
        "  lv_obj_set_style_bg_color(options.screen, ui.background, LV_PART_MAIN);\n"
        "  lv_obj_set_style_bg_opa(options.screen, LV_OPA_COVER, LV_PART_MAIN);",
        "  // Pure clean ColorOS 15 / iOS 18 OLED/Porcelain canvas (no muddy gradient wash)\n"
        "  lv_obj_set_style_bg_color(options.screen, ui.background, LV_PART_MAIN);\n"
        "  lv_obj_set_style_bg_opa(options.screen, LV_OPA_COVER, LV_PART_MAIN);",
        "Pure clean ColorOS 15 / iOS 18 OLED/Porcelain canvas",
        "gui_shell_base.cpp pure OLED/Porcelain canvas",
    )

    # 3f. bottom_navigation.{h,cpp} — Add About (i) button + dynamic active tab color & pill highlight
    replace_once(
        gui2 / "shell" / "bottom_navigation.h",
        "  LOG,\n  POWER,\n};",
        "  LOG,\n  ABOUT,\n  POWER,\n  NONE,\n};",
        "  ABOUT,",
        "bottom_navigation.h navigation_action::ABOUT & NONE",
    )
    replace_once(
        gui2 / "shell" / "bottom_navigation.h",
        "  lv_obj_t* console_icon = nullptr;\n  lv_obj_t* power_icon = nullptr;",
        "  lv_obj_t* console_icon = nullptr;\n  lv_obj_t* about_icon = nullptr;\n  lv_obj_t* power_icon = nullptr;",
        "about_icon",
        "bottom_navigation.h about_icon view field",
    )
    replace_once(
        gui2 / "shell" / "bottom_navigation.h",
        "void refresh_bottom_navigation(const bottom_navigation_view& view, bool home_active);",
        "void refresh_bottom_navigation(const bottom_navigation_view& view, bool home_active);\n"
        "void set_bottom_navigation_active(const bottom_navigation_view& view,\n"
        "                                  const gui2_core::ui_metrics& metrics,\n"
        "                                  navigation_action active);",
        "set_bottom_navigation_active",
        "bottom_navigation.h set_bottom_navigation_active declaration",
    )
    replace_once(
        gui2 / "shell" / "bottom_navigation.cpp",
        "constexpr navigation_action kLogAction = navigation_action::LOG;\n"
        "constexpr navigation_action kPowerAction = navigation_action::POWER;",
        "constexpr navigation_action kLogAction = navigation_action::LOG;\n"
        "constexpr navigation_action kAboutAction = navigation_action::ABOUT;\n"
        "constexpr navigation_action kPowerAction = navigation_action::POWER;\n\n"
        "void apply_nav_icon_state(lv_obj_t* icon, const gui2_core::ui_metrics& metrics, bool active) {\n"
        "  if (icon == nullptr) return;\n"
        "  if (active) {\n"
        "    lv_obj_set_style_image_recolor(icon, metrics.accent, LV_PART_MAIN);\n"
        "    lv_obj_set_style_image_recolor_opa(icon, LV_OPA_COVER, LV_PART_MAIN);\n"
        "  } else if (metrics.dark) {\n"
        "    lv_obj_set_style_image_recolor_opa(icon, LV_OPA_TRANSP, LV_PART_MAIN);\n"
        "  } else {\n"
        "    lv_obj_set_style_image_recolor(icon, metrics.primary_text, LV_PART_MAIN);\n"
        "    lv_obj_set_style_image_recolor_opa(icon, LV_OPA_COVER, LV_PART_MAIN);\n"
        "  }\n"
        "  lv_obj_t* btn = lv_obj_get_parent(icon);\n"
        "  if (btn != nullptr) {\n"
        "    lv_obj_set_style_bg_color(btn, metrics.accent_surface, LV_PART_MAIN);\n"
        "    lv_obj_set_style_bg_opa(btn, active ? (metrics.dark ? LV_OPA_60 : LV_OPA_80) : LV_OPA_TRANSP,\n"
        "                            LV_PART_MAIN);\n"
        "  }\n"
        "}",
        "apply_nav_icon_state",
        "bottom_navigation.cpp kAboutAction & apply_nav_icon_state helper",
    )
    replace_once(
        gui2 / "shell" / "bottom_navigation.cpp",
        "  if (embedded) {\n"
        "    lv_obj_set_style_radius(button, 0, LV_PART_MAIN);\n"
        "    lv_obj_set_style_bg_opa(button, LV_OPA_TRANSP, LV_PART_MAIN);\n"
        "    lv_obj_set_style_bg_opa(button, LV_OPA_TRANSP, LV_PART_MAIN | LV_STATE_PRESSED);\n"
        "    lv_obj_set_style_border_width(button, 0, LV_PART_MAIN);\n"
        "  }",
        "  if (embedded) {\n"
        "    lv_obj_set_style_radius(button, button_height / 2, LV_PART_MAIN);\n"
        "    lv_obj_set_style_bg_color(button, metrics.accent_surface, LV_PART_MAIN);\n"
        "    lv_obj_set_style_bg_opa(button, LV_OPA_TRANSP, LV_PART_MAIN);\n"
        "    lv_obj_set_style_bg_color(button, metrics.accent_surface, LV_PART_MAIN | LV_STATE_PRESSED);\n"
        "    lv_obj_set_style_bg_opa(button, LV_OPA_70, LV_PART_MAIN | LV_STATE_PRESSED);\n"
        "    lv_obj_set_style_border_width(button, 0, LV_PART_MAIN);\n"
        "  }",
        "LV_OPA_70, LV_PART_MAIN | LV_STATE_PRESSED",
        "bottom_navigation.cpp rounded press & active highlight for dock slots",
    )
    replace_once(
        gui2 / "shell" / "bottom_navigation.cpp",
        "  const int pill_width = std::clamp(landscape ? metrics.width * 44 / 100 : metrics.width * 64 / 100,\n"
        "                                    gui2_core::ui_px(270), gui2_core::ui_px(700));",
        "  const int pill_width = std::clamp(landscape ? metrics.width * 50 / 100 : metrics.width * 72 / 100,\n"
        "                                    gui2_core::ui_px(320), gui2_core::ui_px(840));",
        "gui2_core::ui_px(840)",
        "bottom_navigation.cpp widen pill for 4 icons",
    )
    replace_once(
        gui2 / "shell" / "bottom_navigation.cpp",
        "  const int item_width = pill_width / (show_console ? 3 : 2);\n"
        "  const int icon_size = std::min(pill_height - gui2_core::ui_px(12), gui2_core::ui_px(108));\n"
        "  lv_obj_t* home = create_button(pill, home_active ? &kGui2IconHomeFilled : &kGui2IconHomeOutlined,\n"
        "                                 icon_size, metrics, kHomeAction, event_callback,\n"
        "                                 press_guard_callback, item_width, pill_height, true);\n"
        "  lv_obj_t* console =\n"
        "      show_console ? create_button(pill, &kGui2IconConsoleOutline, icon_size, metrics, kLogAction,\n"
        "                                   event_callback, press_guard_callback, item_width, pill_height,\n"
        "                                   true)\n"
        "                   : nullptr;\n"
        "  lv_obj_t* power = create_button(pill, &kGui2IconPower, icon_size, metrics, kPowerAction,\n"
        "                                  event_callback, press_guard_callback,\n"
        "                                  pill_width - item_width * (show_console ? 2 : 1), pill_height,\n"
        "                                  true);\n"
        "  view.back = back;\n"
        "  view.pill = pill;\n"
        "  view.home_icon = lv_obj_get_child(home, 0);\n"
        "  view.console_icon = console == nullptr ? nullptr : lv_obj_get_child(console, 0);\n"
        "  view.power_icon = lv_obj_get_child(power, 0);",
        "  const int slot_count = show_console ? 4 : 3;\n"
        "  const int item_width = pill_width / slot_count;\n"
        "  const int icon_size = std::min(pill_height - gui2_core::ui_px(12), gui2_core::ui_px(108));\n"
        "  lv_obj_t* home = create_button(pill, home_active ? &kGui2IconHomeFilled : &kGui2IconHomeOutlined,\n"
        "                                 icon_size, metrics, kHomeAction, event_callback,\n"
        "                                 press_guard_callback, item_width, pill_height, true);\n"
        "  lv_obj_t* console =\n"
        "      show_console ? create_button(pill, &kGui2IconConsoleOutline, icon_size, metrics, kLogAction,\n"
        "                                   event_callback, press_guard_callback, item_width, pill_height,\n"
        "                                   true)\n"
        "                   : nullptr;\n"
        "  lv_obj_t* about = create_button(pill, &kGui2IconAbout, icon_size, metrics, kAboutAction,\n"
        "                                  event_callback, press_guard_callback, item_width, pill_height,\n"
        "                                  true);\n"
        "  lv_obj_t* power = create_button(pill, &kGui2IconPower, icon_size, metrics, kPowerAction,\n"
        "                                  event_callback, press_guard_callback,\n"
        "                                  pill_width - item_width * (slot_count - 1), pill_height, true);\n"
        "  view.back = back;\n"
        "  view.pill = pill;\n"
        "  view.home_icon = lv_obj_get_child(home, 0);\n"
        "  view.console_icon = console == nullptr ? nullptr : lv_obj_get_child(console, 0);\n"
        "  view.about_icon = lv_obj_get_child(about, 0);\n"
        "  view.power_icon = lv_obj_get_child(power, 0);\n"
        "  apply_nav_icon_state(view.home_icon, metrics, home_active);\n"
        "  apply_nav_icon_state(view.console_icon, metrics, false);\n"
        "  apply_nav_icon_state(view.about_icon, metrics, false);\n"
        "  apply_nav_icon_state(view.power_icon, metrics, false);",
        "apply_nav_icon_state(view.home_icon",
        "bottom_navigation.cpp About icon & initial dock highlight",
    )
    replace_once(
        gui2 / "shell" / "bottom_navigation.cpp",
        "  if (view.power_icon != nullptr)\n"
        "    lv_image_set_src(view.power_icon,\n"
        "                     gui2_svg_get_raster(&kGui2IconPower, lv_obj_get_width(view.power_icon),\n"
        "                                         lv_obj_get_height(view.power_icon)));\n"
        "}",
        "  if (view.about_icon != nullptr)\n"
        "    lv_image_set_src(view.about_icon,\n"
        "                     gui2_svg_get_raster(&kGui2IconAbout, lv_obj_get_width(view.about_icon),\n"
        "                                         lv_obj_get_height(view.about_icon)));\n"
        "  if (view.power_icon != nullptr)\n"
        "    lv_image_set_src(view.power_icon,\n"
        "                     gui2_svg_get_raster(&kGui2IconPower, lv_obj_get_width(view.power_icon),\n"
        "                                         lv_obj_get_height(view.power_icon)));\n"
        "}\n\n"
        "void set_bottom_navigation_active(const bottom_navigation_view& view,\n"
        "                                  const gui2_core::ui_metrics& metrics,\n"
        "                                  navigation_action active) {\n"
        "  const bool home_active = (active == navigation_action::HOME);\n"
        "  if (view.home_icon != nullptr) {\n"
        "    const int w = lv_obj_get_width(view.home_icon);\n"
        "    const int h = lv_obj_get_height(view.home_icon);\n"
        "    if (w > 0 && h > 0) {\n"
        "      lv_image_set_src(\n"
        "          view.home_icon,\n"
        "          gui2_svg_get_raster(home_active ? &kGui2IconHomeFilled : &kGui2IconHomeOutlined, w, h));\n"
        "    }\n"
        "    apply_nav_icon_state(view.home_icon, metrics, home_active);\n"
        "  }\n"
        "  apply_nav_icon_state(view.console_icon, metrics, active == navigation_action::LOG);\n"
        "  apply_nav_icon_state(view.about_icon, metrics, active == navigation_action::ABOUT);\n"
        "  apply_nav_icon_state(view.power_icon, metrics, active == navigation_action::POWER);\n"
        "}",
        "void set_bottom_navigation_active(",
        "bottom_navigation.cpp refresh about_icon & set_bottom_navigation_active",
    )

    # 3g. splash.cpp — Obsidian Titanium background & cobalt bar
    replace_once(
        gui2 / "shell" / "splash.cpp",
        "constexpr uint32_t kTrack = 0x1E1E21;\nconstexpr uint32_t kFill = 0x8E8E93;",
        "constexpr uint32_t kTrack = 0x1E222B;\nconstexpr uint32_t kFill = 0x2B7FFF;",
        "0x2B7FFF",
        "splash.cpp Cobalt progress bar",
    )
    replace_once(
        gui2 / "shell" / "splash.cpp",
        "gui2_core::set_surface_style(view.root, lv_color_hex(0x000000), LV_OPA_COVER);",
        "gui2_core::set_surface_style(view.root, lv_color_hex(0x090A0D), LV_OPA_COVER);",
        "0x090A0D",
        "splash.cpp Obsidian backdrop",
    )

    # 3i. Wire default-on ADB Screen Mirroring & Remote Touch (GuguCast 127.0.0.1:27183)
    replace_once(
        gui2 / "gui2_input.h",
        "bool gui2_input_take_key(int* key_code);",
        "bool gui2_input_take_key(int* key_code);\n"
        "void gui2_input_inject_remote_touch(int x, int y, bool pressed);\n"
        "void gui2_input_inject_remote_key(gui2_key_action action);",
        "gui2_input_inject_remote_touch",
        "gui2_input.h remote ADB touch/key injection API",
    )
    replace_once(
        gui2 / "gui2_input.cpp",
        "#include <set>\n",
        "#include <mutex>\n#include <set>\n",
        "#include <mutex>",
        "gui2_input.cpp mutex header",
    )
    replace_once(
        gui2 / "gui2_input.cpp",
        "static input_state pointer_state;",
        "static input_state pointer_state;\n"
        "struct remote_touch_ev { int x; int y; bool pressed; };\n"
        "static std::mutex g_remote_mu;\n"
        "static std::deque<remote_touch_ev> g_remote_touches;\n"
        "static std::deque<gui2_key_action> g_remote_keys;",
        "g_remote_touches",
        "gui2_input.cpp remote ADB event queues",
    )
    replace_once(
        gui2 / "gui2_input.cpp",
        "  if (consume_touch_frame()) {\n    goto finish;\n  }",
        "  {\n"
        "    std::lock_guard<std::mutex> rlk(g_remote_mu);\n"
        "    while (!g_remote_keys.empty()) {\n"
        "      queue_key_action(g_remote_keys.front());\n"
        "      g_remote_keys.pop_front();\n"
        "      input_activity = true;\n"
        "    }\n"
        "    if (!g_remote_touches.empty()) {\n"
        "      auto ev = g_remote_touches.front();\n"
        "      g_remote_touches.pop_front();\n"
        "      pointer_is_mouse = false;\n"
        "      pointer_state.point.x = clamp_pointer_x(ev.x);\n"
        "      pointer_state.point.y = clamp_pointer_y(ev.y);\n"
        "      pointer_state.state = ev.pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;\n"
        "      input_activity = true;\n"
        "      goto finish;\n"
        "    }\n"
        "  }\n"
        "  if (consume_touch_frame()) {\n    goto finish;\n  }",
        "g_remote_touches.empty()",
        "gui2_input.cpp drain remote ADB touch/key events",
    )
    replace_once(
        gui2 / "gui2_input.cpp",
        "bool gui2_input_take_key(int* key_code) {\n"
        "  if (key_code == nullptr || typed_keys.empty()) return false;\n"
        "  *key_code = typed_keys.front();\n"
        "  typed_keys.pop_front();\n"
        "  return true;\n"
        "}",
        "bool gui2_input_take_key(int* key_code) {\n"
        "  if (key_code == nullptr || typed_keys.empty()) return false;\n"
        "  *key_code = typed_keys.front();\n"
        "  typed_keys.pop_front();\n"
        "  return true;\n"
        "}\n\n"
        "void gui2_input_inject_remote_touch(int x, int y, bool pressed) {\n"
        "  std::lock_guard<std::mutex> lk(g_remote_mu);\n"
        "  if (g_remote_touches.size() > 64) g_remote_touches.pop_front();\n"
        "  g_remote_touches.push_back({x, y, pressed});\n"
        "}\n\n"
        "void gui2_input_inject_remote_key(gui2_key_action action) {\n"
        "  std::lock_guard<std::mutex> lk(g_remote_mu);\n"
        "  g_remote_keys.push_back(action);\n"
        "}",
        "void gui2_input_inject_remote_touch",
        "gui2_input.cpp implement remote ADB injection",
    )
    replace_once(
        gui2 / "gui2_display.cpp",
        '#include "twrpminui/minui.h"',
        '#include "backend/gugu_adb_cast.h"\n#include "twrpminui/minui.h"',
        "backend/gugu_adb_cast.h",
        "gui2_display.cpp include gugu_adb_cast.h",
    )
    replace_once(
        gui2 / "gui2_display.cpp",
        "  submit_recording_frame(screen, monotonic_ms);\n  return presented;",
        "  submit_recording_frame(screen, monotonic_ms);\n"
        "  if (!recording_shadow_buffer.empty() && recording_shadow_width > 0 &&\n"
        "      recording_shadow_height > 0) {\n"
        "    gui2_backend::gugu_adb_cast_submit_bgra(recording_shadow_buffer.data(),\n"
        "                                            recording_shadow_width,\n"
        "                                            recording_shadow_height);\n"
        "  }\n"
        "  return presented;",
        "gugu_adb_cast_submit_bgra",
        "gui2_display.cpp stream live frames to GuguCast",
    )
    replace_once(
        gui2 / "gui2_display.cpp",
        "void gui2_display_deinit(void) {\n  free(display_buffer);",
        "void gui2_display_deinit(void) {\n  gui2_backend::gugu_adb_cast_stop();\n  free(display_buffer);",
        "gugu_adb_cast_stop()",
        "gui2_display.cpp stop GuguCast on deinit",
    )
    replace_once(
        gui2 / "gui2_display.cpp",
        "  recording_shadow_buffer.assign(static_cast<size_t>(width) * height * 4, 0);\n  return display;",
        "  recording_shadow_buffer.assign(static_cast<size_t>(width) * height * 4, 0);\n"
        "  gui2_backend::gugu_adb_cast_start(width, height);\n"
        "  return display;",
        "gugu_adb_cast_start(width, height)",
        "gui2_display.cpp auto-start GuguCast on init",
    )

    # 3h. quick_panel.cpp — allow up to 4 Quick Action buttons
    replace_once(
        gui2 / "shell" / "quick_panel.cpp",
        "const int action_count = std::min<int>(3, options.action_count);",
        "const int action_count = std::min<int>(4, options.action_count);",
        "std::min<int>(4,",
        "quick_panel.cpp support 4 Quick Tiles",
    )


def patch_home_and_actions(rec_dir: Path) -> None:
    print("==> Step 4: Build Flagship Aurora Bento Dashboard Home Page (Hero + 2x2 Bento + 4x2 Dock)")
    gui2 = rec_dir / "gui2"

    replace_once(
        gui2 / "pages" / "action_definitions.h",
        """enum class action_id {
  INSTALL,
  WIPE,
  BACKUP,
  RESTORE,
  MOUNT,
  ADVANCED,
  SETTINGS,
};""",
        """enum class action_id {
  INSTALL,
  GUGU_AVB,
  GUGU_EDL,
  GUGU_PATCH,
  GUGU_SN,
  WIFI,
  WIPE,
  BACKUP,
  RESTORE,
  MOUNT,
  ADVANCED,
  SETTINGS,
};""",
        "GUGU_EDL",
        "action_definitions.h 12 balanced Bento home actions",
    )

    replace_once(
        gui2 / "pages" / "action_definitions.cpp",
        """  static const action_definition actions[] = {
      { action_id::INSTALL, &kGui2IconInstall, 0x347FF1 },
      { action_id::WIPE, &kGui2IconWipe, 0xF0443E },
      { action_id::BACKUP, &kGui2IconBackup, 0xFFAA20 },
      { action_id::RESTORE, &kGui2IconRestore, 0x18C935 },
      { action_id::MOUNT, &kGui2IconMount, 0x6754E8 },
      { action_id::ADVANCED, &kGui2IconAdvanced, 0x9AA7B0 },
      { action_id::SETTINGS, &kGui2IconSettings, 0x405A6C },
  };
  return actions;
}

size_t action_definition_count() {
  return 7;
}""",
        """  static const action_definition actions[] = {
      // Top 2x2 Featured Luminous Gradient Bento Tiles (indices 0..3)
      { action_id::INSTALL, &kGui2IconInstall, 0x1D63FF },
      { action_id::GUGU_AVB, &kGui2IconAvbShield, 0x059669 },
      { action_id::GUGU_EDL, &kGui2IconEdlConvert, 0x0284C7 },
      { action_id::GUGU_PATCH, &kGui2IconGithubPatch, 0x7C3AED },
      // Bottom 4x2 Symmetrical Control-Center Glass Dock Tiles (indices 4..11)
      { action_id::GUGU_SN, &kGui2IconSnRescue, 0xEA580C },
      { action_id::WIFI, &kGui2IconWifi, 0x0EA5E9 },
      { action_id::WIPE, &kGui2IconWipe, 0xF43F5E },
      { action_id::BACKUP, &kGui2IconBackup, 0xF59E0B },
      { action_id::RESTORE, &kGui2IconRestore, 0x10B981 },
      { action_id::MOUNT, &kGui2IconMount, 0x6366F1 },
      { action_id::ADVANCED, &kGui2IconAdvanced, 0x14B8A6 },
      { action_id::SETTINGS, &kGui2IconSettings, 0x64748B },
  };
  return actions;
}

size_t action_definition_count() {
  return 12;
}""",
        "kGui2IconEdlConvert",
        "action_definitions.cpp 12 Aurora Bento actions",
    )

    replace_once(
        gui2 / "pages" / "home_page.h",
        """  const char* notice_text = nullptr;
  lv_event_cb_t notice_event_callback = nullptr;
};""",
        """  const char* notice_text = nullptr;
  lv_event_cb_t notice_event_callback = nullptr;
  const char* hero_device_title = nullptr;
  const char* hero_device_subtitle = nullptr;
  const char* hero_slot_text = nullptr;
  const char* hero_avb_text = nullptr;
  bool hero_avb_safe = true;
  const char* hero_decrypt_text = nullptr;
  bool hero_decrypted = true;
  const char* hero_wifi_text = nullptr;
  bool hero_wifi_connected = false;
  const char* hero_sn_text = nullptr;
  bool hero_sn_ok = true;
  lv_event_cb_t hero_avb_callback = nullptr;
  lv_event_cb_t hero_wifi_callback = nullptr;
  lv_event_cb_t hero_sn_callback = nullptr;
  lv_event_cb_t pack_callback = nullptr;
  lv_event_cb_t about_callback = nullptr;
  lv_event_cb_t battery_callback = nullptr;
};""",
        "battery_callback",
        "home_page.h Aurora Hero, Pack, About & Battery options",
    )

    # Replace home_page.cpp with authentic ColorOS 15 / iPadOS 18 Borderless Studio UI!
    home_cpp = """#include "pages/home_page.h"

#include <algorithm>

#include "components/icon.h"
#include "components/section_label.h"
#include "core/ui_helpers.h"
#include "gui2_svg_assets.h"

namespace gui2_pages {

namespace {

const lv_font_t* bold_or_text(const gui2_core::ui_metrics& m) {
  return m.bold_font != nullptr ? m.bold_font : m.text_font;
}

// Sculpted ColorOS 15 / iPadOS 18 compact 2x2 feature tile (zero dead space, borderless!)
void build_core_feature_card(const home_page_options& options, lv_obj_t* parent,
                             const action_definition& def, int width, int height) {
  const auto& metrics = *options.metrics;
  const auto& text = options.strings->actions[static_cast<int>(def.id)];
  const int pad = gui2_core::ui_px(32);
  const lv_color_t tint = lv_color_hex(def.color);

  lv_obj_t* card = lv_obj_create(parent);
  lv_obj_set_size(card, width, height);
  lv_obj_set_clickable(card, true);
  gui2_core::set_surface_style(card, metrics.card_color);
  lv_obj_set_style_bg_color(card, gui2_core::tinted(metrics.card_color, 16), LV_STATE_PRESSED);
  lv_obj_set_style_radius(card, gui2_core::ui_px(34), LV_PART_MAIN);
  lv_obj_set_style_pad_all(card, pad, LV_PART_MAIN);
  gui2_core::set_card_shadow(card);
  gui2_core::disable_scrolling(card);
  if (options.press_guard_callback != nullptr)
    lv_obj_add_event_cb(card, options.press_guard_callback, LV_EVENT_ALL, nullptr);
  if (options.action_event_callback != nullptr)
    lv_obj_add_event_cb(card, options.action_event_callback, LV_EVENT_CLICKED,
                        const_cast<action_definition*>(&def));

  // Crisp ColorOS/iOS squircle app icon (top-left)
  const int orb_sz = gui2_core::ui_px(76);
  lv_obj_t* orb = lv_obj_create(card);
  lv_obj_set_size(orb, orb_sz, orb_sz);
  lv_obj_align(orb, LV_ALIGN_TOP_LEFT, 0, 0);
  lv_obj_set_style_radius(orb, orb_sz * 30 / 100, LV_PART_MAIN);
  gui2_core::set_surface_style(orb, tint);
  lv_obj_set_clickable(orb, false);
  gui2_core::disable_scrolling(orb);

  if (def.icon != nullptr) {
    const int art_sz = orb_sz * 56 / 100;
    lv_obj_t* art = gui2_components::create_svg_image(orb, def.icon, art_sz, art_sz);
    lv_obj_set_style_image_recolor(art, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
    lv_obj_set_style_image_recolor_opa(art, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_center(art);
  }

  // Whisper chevron (top-right)
  lv_obj_t* arr = gui2_components::create_svg_image(card, &kGui2IconArrowRight,
                                                    gui2_core::ui_px(34), gui2_core::ui_px(34));
  lv_obj_set_style_image_recolor(arr, metrics.secondary_text, LV_PART_MAIN);
  lv_obj_set_style_image_recolor_opa(arr, 115, LV_PART_MAIN);
  lv_obj_align(arr, LV_ALIGN_TOP_RIGHT, 0, gui2_core::ui_px(6));

  // Bold title + clean muted caption (bottom-left, tight vertical rhythm)
  lv_obj_t* txt_col = lv_obj_create(card);
  lv_obj_set_width(txt_col, std::max(1, width - pad * 2));
  lv_obj_set_height(txt_col, LV_SIZE_CONTENT);
  lv_obj_align(txt_col, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  gui2_core::set_surface_style(txt_col, lv_color_hex(0x000000), LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(txt_col, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_row(txt_col, gui2_core::ui_px(6), LV_PART_MAIN);
  lv_obj_set_layout(txt_col, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(txt_col, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_clickable(txt_col, false);
  gui2_core::disable_scrolling(txt_col);

  lv_obj_t* title = lv_label_create(txt_col);
  lv_label_set_text(title, text.title == nullptr ? "" : text.title);
  lv_label_set_long_mode(title, LV_LABEL_LONG_CLIP);
  lv_obj_set_width(title, lv_pct(100));
  lv_obj_set_style_text_color(title, metrics.primary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(title, bold_or_text(metrics), LV_PART_MAIN);

  lv_obj_t* sub = lv_label_create(txt_col);
  lv_label_set_text(sub, text.summary == nullptr ? "" : text.summary);
  lv_label_set_long_mode(sub, LV_LABEL_LONG_CLIP);
  lv_obj_set_width(sub, lv_pct(100));
  lv_obj_set_style_text_color(sub, metrics.secondary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(sub, metrics.status_font, LV_PART_MAIN);
}

// Authentic ColorOS 15 / iOS 18 grouped settings list row with generous airy spacing
void build_grouped_list_card(const home_page_options& options, lv_obj_t* parent,
                             const action_definition* defs, size_t count, int width) {
  const auto& metrics = *options.metrics;
  const int row_h = gui2_core::ui_px(154);
  const int pad_x = gui2_core::ui_px(28);
  const int icon_sz = gui2_core::ui_px(68);

  lv_obj_t* group = lv_obj_create(parent);
  lv_obj_set_width(group, width);
  lv_obj_set_height(group, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(group, metrics.card_color);
  lv_obj_set_style_radius(group, gui2_core::ui_px(34), LV_PART_MAIN);
  lv_obj_set_style_pad_all(group, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_ver(group, gui2_core::ui_px(14), LV_PART_MAIN);
  lv_obj_set_style_pad_row(group, 0, LV_PART_MAIN);
  gui2_core::set_card_shadow(group);
  lv_obj_set_layout(group, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(group, LV_FLEX_FLOW_COLUMN);
  gui2_core::disable_scrolling(group);

  for (size_t i = 0; i < count; ++i) {
    const auto& def = defs[i];
    const auto& text = options.strings->actions[static_cast<int>(def.id)];
    const lv_color_t tint = lv_color_hex(def.color);

    lv_obj_t* row = lv_obj_create(group);
    lv_obj_set_size(row, width, row_h);
    lv_obj_set_clickable(row, true);
    gui2_core::set_surface_style(row, metrics.card_color, LV_OPA_TRANSP);
    lv_obj_set_style_bg_color(row, gui2_core::tinted(metrics.card_color, 14), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_radius(row, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_hor(row, pad_x, LV_PART_MAIN);
    lv_obj_set_style_pad_ver(row, 0, LV_PART_MAIN);
    gui2_core::disable_scrolling(row);
    if (options.press_guard_callback != nullptr)
      lv_obj_add_event_cb(row, options.press_guard_callback, LV_EVENT_ALL, nullptr);
    if (options.action_event_callback != nullptr)
      lv_obj_add_event_cb(row, options.action_event_callback, LV_EVENT_CLICKED,
                          const_cast<action_definition*>(&def));

    // Clean iOS / ColorOS squircle icon
    lv_obj_t* badge = lv_obj_create(row);
    lv_obj_set_size(badge, icon_sz, icon_sz);
    lv_obj_align(badge, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_set_style_radius(badge, icon_sz * 30 / 100, LV_PART_MAIN);
    gui2_core::set_surface_style(badge, lv_color_mix(tint, metrics.card_color, metrics.dark ? 40 : 24));
    lv_obj_set_clickable(badge, false);
    gui2_core::disable_scrolling(badge);

    if (def.icon != nullptr) {
      const int art_sz = icon_sz * 56 / 100;
      lv_obj_t* art = gui2_components::create_svg_image(badge, def.icon, art_sz, art_sz);
      lv_obj_set_style_image_recolor(art, metrics.dark ? lv_color_mix(lv_color_hex(0xFFFFFF), tint, 75)
                                                       : tint,
                                     LV_PART_MAIN);
      lv_obj_set_style_image_recolor_opa(art, LV_OPA_COVER, LV_PART_MAIN);
      lv_obj_center(art);
    }

    // Chevron right
    lv_obj_t* arr = gui2_components::create_svg_image(row, &kGui2IconArrowRight,
                                                      gui2_core::ui_px(32), gui2_core::ui_px(32));
    lv_obj_set_style_image_recolor(arr, metrics.secondary_text, LV_PART_MAIN);
    lv_obj_set_style_image_recolor_opa(arr, 105, LV_PART_MAIN);
    lv_obj_align(arr, LV_ALIGN_RIGHT_MID, 0, 0);

    // Title + muted 1-line subtitle
    const int text_left = icon_sz + gui2_core::ui_px(24);
    const int text_w = std::max(1, width - pad_x * 2 - text_left - gui2_core::ui_px(44));
    lv_obj_t* tcol = lv_obj_create(row);
    lv_obj_set_width(tcol, text_w);
    lv_obj_set_height(tcol, LV_SIZE_CONTENT);
    lv_obj_align(tcol, LV_ALIGN_LEFT_MID, text_left, 0);
    gui2_core::set_surface_style(tcol, lv_color_hex(0x000000), LV_OPA_TRANSP);
    lv_obj_set_style_pad_all(tcol, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_row(tcol, gui2_core::ui_px(4), LV_PART_MAIN);
    lv_obj_set_layout(tcol, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(tcol, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_clickable(tcol, false);
    gui2_core::disable_scrolling(tcol);

    lv_obj_t* tlbl = lv_label_create(tcol);
    lv_label_set_text(tlbl, text.title == nullptr ? "" : text.title);
    lv_label_set_long_mode(tlbl, LV_LABEL_LONG_CLIP);
    lv_obj_set_width(tlbl, lv_pct(100));
    lv_obj_set_style_text_color(tlbl, metrics.primary_text, LV_PART_MAIN);
    lv_obj_set_style_text_font(tlbl, metrics.text_font, LV_PART_MAIN);

    lv_obj_t* slbl = lv_label_create(tcol);
    lv_label_set_text(slbl, text.summary == nullptr ? "" : text.summary);
    lv_label_set_long_mode(slbl, LV_LABEL_LONG_CLIP);
    lv_obj_set_width(slbl, lv_pct(100));
    lv_obj_set_style_text_color(slbl, metrics.secondary_text, LV_PART_MAIN);
    lv_obj_set_style_text_font(slbl, metrics.status_font, LV_PART_MAIN);

    // Whisper-thin iOS / ColorOS inset hairline divider between rows
    if (i + 1 < count) {
      lv_obj_t* sep = lv_obj_create(group);
      lv_obj_set_size(sep, std::max(1, width - pad_x - text_left - pad_x), 1);
      lv_obj_set_style_margin_left(sep, pad_x + text_left, LV_PART_MAIN);
      gui2_core::set_surface_style(sep, metrics.outline, metrics.dark ? 115 : 170);
      gui2_core::disable_scrolling(sep);
    }
  }
}

}  // namespace

void build_home_page(const home_page_options& options) {
  if (options.content == nullptr || options.metrics == nullptr || options.strings == nullptr ||
      options.actions == nullptr)
    return;

  const auto& metrics = *options.metrics;
  const int gap = metrics.card_gap;
  const int pad = gui2_core::card_inner_padding();

  lv_obj_t* root = lv_obj_create(options.content);
  lv_obj_set_pos(root, metrics.content_left, 0);
  lv_obj_set_width(root, metrics.content_width);
  lv_obj_set_height(root, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(root, metrics.background, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(root, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_row(root, gap + gui2_core::ui_px(8), LV_PART_MAIN);
  lv_obj_set_style_pad_bottom(root, gui2_core::ui_px(220), LV_PART_MAIN);
  lv_obj_set_layout(root, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_overflow_visible(root, true);
  gui2_core::disable_scrolling(root);

  // 0. Sculpted Free Open-Source Anti-Resale Strip (with RED bold "申诉退款差评")
  {
    lv_obj_t* strip = lv_obj_create(root);
    lv_obj_set_width(strip, metrics.content_width);
    lv_obj_set_height(strip, LV_SIZE_CONTENT);
    gui2_core::set_surface_style(strip, lv_color_hex(metrics.dark ? 0x181316 : 0xFFF5F5));
    lv_obj_set_style_radius(strip, gui2_core::ui_px(26), LV_PART_MAIN);
    lv_obj_set_style_pad_hor(strip, gui2_core::ui_px(26), LV_PART_MAIN);
    lv_obj_set_style_pad_ver(strip, gui2_core::ui_px(16), LV_PART_MAIN);
    lv_obj_set_style_pad_column(strip, gui2_core::ui_px(12), LV_PART_MAIN);
    lv_obj_set_layout(strip, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(strip, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(strip, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    gui2_core::disable_scrolling(strip);

    lv_obj_t* badge = lv_obj_create(strip);
    lv_obj_set_size(badge, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    gui2_core::set_surface_style(badge, lv_color_hex(metrics.dark ? 0x059669 : 0x00B578));
    lv_obj_set_style_radius(badge, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_set_style_pad_hor(badge, gui2_core::ui_px(18), LV_PART_MAIN);
    lv_obj_set_style_pad_ver(badge, gui2_core::ui_px(5), LV_PART_MAIN);
    gui2_core::disable_scrolling(badge);
    lv_obj_t* bl = lv_label_create(badge);
    lv_label_set_text(bl, "公益免费");
    lv_obj_set_style_text_color(bl, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
    lv_obj_set_style_text_font(bl, metrics.status_font, LV_PART_MAIN);

    lv_obj_t* t1 = lv_label_create(strip);
    lv_label_set_text(t1, "本REC为公益开源免费 · 如付费购买请进行");
    lv_obj_set_style_text_color(t1, metrics.primary_text, LV_PART_MAIN);
    lv_obj_set_style_text_font(t1, metrics.status_font, LV_PART_MAIN);

    lv_obj_t* t2 = lv_label_create(strip);
    lv_label_set_text(t2, "申诉退款差评");
    lv_obj_set_style_text_color(t2, lv_color_hex(metrics.dark ? 0xFF5A5F : 0xDC2626), LV_PART_MAIN);
    lv_obj_set_style_text_font(t2, bold_or_text(metrics), LV_PART_MAIN);
  }

  // 1. Editorial ColorOS 15 "关于本机" Borderless Device Card (ZERO ugly nested boxes!)
  if (options.hero_device_title != nullptr) {
    lv_obj_t* hero = lv_obj_create(root);
    lv_obj_set_width(hero, metrics.content_width);
    lv_obj_set_height(hero, LV_SIZE_CONTENT);
    gui2_core::set_surface_style(hero, metrics.card_color);
    lv_obj_set_style_radius(hero, gui2_core::ui_px(36), LV_PART_MAIN);
    lv_obj_set_style_pad_hor(hero, pad, LV_PART_MAIN);
    lv_obj_set_style_pad_ver(hero, gui2_core::ui_px(30), LV_PART_MAIN);
    lv_obj_set_style_pad_row(hero, gui2_core::ui_px(24), LV_PART_MAIN);
    gui2_core::set_card_shadow(hero);
    lv_obj_set_layout(hero, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(hero, LV_FLEX_FLOW_COLUMN);
    gui2_core::disable_scrolling(hero);

    const int inner_w = std::max(1, metrics.content_width - pad * 2);
    lv_obj_t* top_row = lv_obj_create(hero);
    lv_obj_set_width(top_row, inner_w);
    lv_obj_set_height(top_row, LV_SIZE_CONTENT);
    gui2_core::set_surface_style(top_row, metrics.card_color, LV_OPA_TRANSP);
    lv_obj_set_style_pad_all(top_row, 0, LV_PART_MAIN);
    lv_obj_set_layout(top_row, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(top_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    gui2_core::disable_scrolling(top_row);

    lv_obj_t* title_col = lv_obj_create(top_row);
    lv_obj_set_size(title_col, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    gui2_core::set_surface_style(title_col, metrics.card_color, LV_OPA_TRANSP);
    lv_obj_set_style_pad_all(title_col, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_row(title_col, gui2_core::ui_px(6), LV_PART_MAIN);
    lv_obj_set_layout(title_col, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(title_col, LV_FLEX_FLOW_COLUMN);
    gui2_core::disable_scrolling(title_col);

    lv_obj_t* dev_lbl = lv_label_create(title_col);
    lv_label_set_text(dev_lbl, options.hero_device_title);
    lv_obj_set_style_text_color(dev_lbl, metrics.primary_text, LV_PART_MAIN);
    lv_obj_set_style_text_font(dev_lbl, bold_or_text(metrics), LV_PART_MAIN);

    lv_obj_t* sub_lbl = lv_label_create(title_col);
    lv_label_set_text(sub_lbl, options.hero_device_subtitle != nullptr
                                   ? options.hero_device_subtitle
                                   : "TB322FC · SM8750P · Android 16 / 17");
    lv_obj_set_style_text_color(sub_lbl, metrics.secondary_text, LV_PART_MAIN);
    lv_obj_set_style_text_font(sub_lbl, metrics.status_font, LV_PART_MAIN);

    if (options.hero_slot_text != nullptr) {
      lv_obj_t* slot_pill = lv_obj_create(top_row);
      lv_obj_set_size(slot_pill, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
      gui2_core::set_surface_style(slot_pill,
                                   lv_color_hex(metrics.dark ? 0x23252C : 0xF0F2F5));
      lv_obj_set_style_radius(slot_pill, LV_RADIUS_CIRCLE, LV_PART_MAIN);
      lv_obj_set_style_pad_hor(slot_pill, gui2_core::ui_px(24), LV_PART_MAIN);
      lv_obj_set_style_pad_ver(slot_pill, gui2_core::ui_px(10), LV_PART_MAIN);
      gui2_core::disable_scrolling(slot_pill);
      lv_obj_t* sl = lv_label_create(slot_pill);
      lv_label_set_text(sl, options.hero_slot_text);
      lv_obj_set_style_text_color(sl, metrics.primary_text, LV_PART_MAIN);
      lv_obj_set_style_text_font(sl, metrics.status_font, LV_PART_MAIN);
    }

    // Whisper-thin horizontal hairline
    lv_obj_t* hdiv = lv_obj_create(hero);
    lv_obj_set_size(hdiv, inner_w, 1);
    gui2_core::set_surface_style(hdiv, metrics.outline, metrics.dark ? 110 : 165);
    gui2_core::disable_scrolling(hdiv);

    // Borderless 4-column editorial spec strip (ColorOS 15 "关于本机" style — ZERO inner boxes!)
    const int col_w = std::max(1, (inner_w - 6) / 4);
    lv_obj_t* srow = lv_obj_create(hero);
    lv_obj_set_width(srow, inner_w);
    lv_obj_set_height(srow, LV_SIZE_CONTENT);
    gui2_core::set_surface_style(srow, metrics.card_color, LV_OPA_TRANSP);
    lv_obj_set_style_pad_all(srow, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_column(srow, 0, LV_PART_MAIN);
    lv_obj_set_layout(srow, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(srow, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(srow, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    gui2_core::disable_scrolling(srow);

    auto add_spec = [&](const char* k, const char* v, lv_color_t vc, lv_event_cb_t cb, bool sep) {
      lv_obj_t* cell = lv_obj_create(srow);
      lv_obj_set_width(cell, col_w);
      lv_obj_set_height(cell, LV_SIZE_CONTENT);
      gui2_core::set_surface_style(cell, metrics.card_color, LV_OPA_TRANSP);
      lv_obj_set_style_pad_hor(cell, gui2_core::ui_px(10), LV_PART_MAIN);
      lv_obj_set_style_pad_ver(cell, gui2_core::ui_px(4), LV_PART_MAIN);
      lv_obj_set_style_pad_row(cell, gui2_core::ui_px(6), LV_PART_MAIN);
      lv_obj_set_layout(cell, LV_LAYOUT_FLEX);
      lv_obj_set_flex_flow(cell, LV_FLEX_FLOW_COLUMN);
      lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
      gui2_core::disable_scrolling(cell);
      if (cb != nullptr) {
        lv_obj_set_clickable(cell, true);
        if (options.press_guard_callback != nullptr)
          lv_obj_add_event_cb(cell, options.press_guard_callback, LV_EVENT_ALL, nullptr);
        lv_obj_add_event_cb(cell, cb, LV_EVENT_CLICKED, nullptr);
      }

      lv_obj_t* vl = lv_label_create(cell);
      lv_label_set_text(vl, v != nullptr ? v : "--");
      lv_label_set_long_mode(vl, LV_LABEL_LONG_CLIP);
      lv_obj_set_style_text_align(vl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
      lv_obj_set_width(vl, lv_pct(100));
      lv_obj_set_style_text_color(vl, vc, LV_PART_MAIN);
      lv_obj_set_style_text_font(vl, bold_or_text(metrics), LV_PART_MAIN);

      lv_obj_t* kl = lv_label_create(cell);
      lv_label_set_text(kl, k);
      lv_obj_set_style_text_align(kl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
      lv_obj_set_style_text_color(kl, metrics.secondary_text, LV_PART_MAIN);
      lv_obj_set_style_text_font(kl, metrics.status_font, LV_PART_MAIN);

      if (sep) {
        lv_obj_t* vsep = lv_obj_create(srow);
        lv_obj_set_size(vsep, 1, gui2_core::ui_px(56));
        gui2_core::set_surface_style(vsep, metrics.outline, metrics.dark ? 115 : 170);
        gui2_core::disable_scrolling(vsep);
      }
    };

    add_spec("引导校验", options.hero_avb_text,
             options.hero_avb_safe ? metrics.primary_text : metrics.danger,
             options.hero_avb_callback, true);
    add_spec("用户数据", options.hero_decrypt_text,
             options.hero_decrypted ? metrics.primary_text : metrics.warning,
             options.hero_decrypted ? nullptr : options.notice_event_callback, true);
    add_spec("无线网络", options.hero_wifi_text, metrics.primary_text,
             options.hero_wifi_callback, true);
    add_spec("序列号", options.hero_sn_text,
             options.hero_sn_ok ? metrics.primary_text : metrics.danger,
             options.hero_sn_callback, false);
  }

  // Optional encrypted notice banner
  if (options.notice_text != nullptr) {
    const int npad = gui2_core::card_inner_padding();
    lv_obj_t* notice = lv_obj_create(root);
    lv_obj_set_width(notice, metrics.content_width);
    lv_obj_set_height(notice, LV_SIZE_CONTENT);
    gui2_core::set_surface_style(notice, metrics.danger_surface);
    lv_obj_set_style_radius(notice, gui2_core::ui_px(28), LV_PART_MAIN);
    lv_obj_set_style_pad_all(notice, npad, LV_PART_MAIN);
    lv_obj_set_clickable(notice, true);
    gui2_core::disable_scrolling(notice);
    if (options.press_guard_callback != nullptr)
      lv_obj_add_event_cb(notice, options.press_guard_callback, LV_EVENT_ALL, nullptr);
    if (options.notice_event_callback != nullptr)
      lv_obj_add_event_cb(notice, options.notice_event_callback, LV_EVENT_CLICKED, nullptr);
    lv_obj_t* nl = lv_label_create(notice);
    lv_label_set_text(nl, options.notice_text);
    lv_label_set_long_mode(nl, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(nl, std::max(1, metrics.content_width - npad * 2));
    lv_obj_set_style_text_color(nl, metrics.danger, LV_PART_MAIN);
    lv_obj_set_style_text_font(nl, metrics.status_font, LV_PART_MAIN);
  }

  // 2. Tight Sculpted 2x2 Primary Feature Bento Cards (crisp 26px breathing gap, zero overlap!)
  const size_t featured_count = std::min<size_t>(4, options.action_count);
  const int b_w = (metrics.content_width - gap) / 2;
  const int b_h = gui2_core::ui_px(272);

  lv_obj_t* bento = lv_obj_create(root);
  lv_obj_set_width(bento, metrics.content_width);
  lv_obj_set_height(bento, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(bento, metrics.background, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(bento, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_row(bento, gap, LV_PART_MAIN);
  lv_obj_set_style_pad_column(bento, gap, LV_PART_MAIN);
  lv_obj_set_layout(bento, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(bento, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_overflow_visible(bento, true);
  gui2_core::disable_scrolling(bento);

  for (size_t i = 0; i < featured_count; ++i) {
    build_core_feature_card(options, bento, options.actions[i], b_w, b_h);
  }

  // 3. Symmetrical 2-Column ColorOS 15 / iPadOS 18 Grouped Settings Lists (fills canvas cleanly!)
  if (options.action_count > featured_count) {
    const size_t rem = options.action_count - featured_count;
    const size_t left_n = (rem + 1) / 2;
    const size_t right_n = rem - left_n;

    lv_obj_t* list_row = lv_obj_create(root);
    lv_obj_set_width(list_row, metrics.content_width);
    lv_obj_set_height(list_row, LV_SIZE_CONTENT);
    gui2_core::set_surface_style(list_row, metrics.background, LV_OPA_TRANSP);
    lv_obj_set_style_pad_all(list_row, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_column(list_row, gap, LV_PART_MAIN);
    lv_obj_set_layout(list_row, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(list_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_overflow_visible(list_row, true);
    gui2_core::disable_scrolling(list_row);

    const int col_w = (metrics.content_width - gap) / 2;
    build_grouped_list_card(options, list_row, options.actions + featured_count, left_n, col_w);
    if (right_n > 0) {
      build_grouped_list_card(options, list_row, options.actions + featured_count + left_n, right_n,
                              metrics.content_width - col_w - gap);
    }
  }

  // 4. Standalone Full-Width "制作分区卡刷包" Row + Independent 2-Col Bottom Row ("关于 Gugu-YARP" | "电池信息检测")
  {
    const int row_h = gui2_core::ui_px(138);
    const int pad_x = gui2_core::ui_px(28);
    const int icon_sz = gui2_core::ui_px(64);
    const int col_w = (metrics.content_width - gap) / 2;

    auto add_util_card = [&](lv_obj_t* parent, int w, const lv_image_dsc_t* icon_dsc,
                             uint32_t tint_hex, const char* title_txt, const char* sub_txt,
                             lv_event_cb_t cb) {
      const lv_color_t tint = lv_color_hex(tint_hex);
      lv_obj_t* acard = lv_obj_create(parent);
      lv_obj_set_size(acard, w, row_h);
      lv_obj_set_clickable(acard, true);
      gui2_core::set_surface_style(acard, metrics.card_color);
      lv_obj_set_style_bg_color(acard, gui2_core::tinted(metrics.card_color, 14), LV_STATE_PRESSED);
      lv_obj_set_style_radius(acard, gui2_core::ui_px(32), LV_PART_MAIN);
      lv_obj_set_style_pad_hor(acard, pad_x, LV_PART_MAIN);
      lv_obj_set_style_pad_ver(acard, 0, LV_PART_MAIN);
      gui2_core::set_card_shadow(acard);
      gui2_core::disable_scrolling(acard);
      if (options.press_guard_callback != nullptr)
        lv_obj_add_event_cb(acard, options.press_guard_callback, LV_EVENT_ALL, nullptr);
      if (cb != nullptr) lv_obj_add_event_cb(acard, cb, LV_EVENT_CLICKED, nullptr);

      lv_obj_t* badge = lv_obj_create(acard);
      lv_obj_set_size(badge, icon_sz, icon_sz);
      lv_obj_align(badge, LV_ALIGN_LEFT_MID, 0, 0);
      lv_obj_set_style_radius(badge, icon_sz * 30 / 100, LV_PART_MAIN);
      gui2_core::set_surface_style(badge,
                                   lv_color_mix(tint, metrics.card_color, metrics.dark ? 42 : 24));
      lv_obj_set_clickable(badge, false);
      gui2_core::disable_scrolling(badge);

      lv_obj_t* art = gui2_components::create_svg_image(badge, icon_dsc, icon_sz * 58 / 100,
                                                        icon_sz * 58 / 100);
      lv_obj_set_style_image_recolor(
          art, metrics.dark ? lv_color_mix(lv_color_hex(0xFFFFFF), tint, 75) : tint, LV_PART_MAIN);
      lv_obj_set_style_image_recolor_opa(art, LV_OPA_COVER, LV_PART_MAIN);
      lv_obj_center(art);

      lv_obj_t* arr = gui2_components::create_svg_image(acard, &kGui2IconArrowRight,
                                                        gui2_core::ui_px(30), gui2_core::ui_px(30));
      lv_obj_set_style_image_recolor(arr, metrics.secondary_text, LV_PART_MAIN);
      lv_obj_set_style_image_recolor_opa(arr, 110, LV_PART_MAIN);
      lv_obj_align(arr, LV_ALIGN_RIGHT_MID, 0, 0);

      const int text_left = icon_sz + gui2_core::ui_px(22);
      const int text_w = std::max(1, w - pad_x * 2 - text_left - gui2_core::ui_px(38));
      lv_obj_t* tcol = lv_obj_create(acard);
      lv_obj_set_width(tcol, text_w);
      lv_obj_set_height(tcol, LV_SIZE_CONTENT);
      lv_obj_align(tcol, LV_ALIGN_LEFT_MID, text_left, 0);
      gui2_core::set_surface_style(tcol, lv_color_hex(0x000000), LV_OPA_TRANSP);
      lv_obj_set_style_pad_all(tcol, 0, LV_PART_MAIN);
      lv_obj_set_style_pad_row(tcol, gui2_core::ui_px(4), LV_PART_MAIN);
      lv_obj_set_layout(tcol, LV_LAYOUT_FLEX);
      lv_obj_set_flex_flow(tcol, LV_FLEX_FLOW_COLUMN);
      lv_obj_set_clickable(tcol, false);
      gui2_core::disable_scrolling(tcol);

      lv_obj_t* tlbl = lv_label_create(tcol);
      lv_label_set_text(tlbl, title_txt);
      lv_label_set_long_mode(tlbl, LV_LABEL_LONG_CLIP);
      lv_obj_set_width(tlbl, lv_pct(100));
      lv_obj_set_style_text_color(tlbl, metrics.primary_text, LV_PART_MAIN);
      lv_obj_set_style_text_font(tlbl, bold_or_text(metrics), LV_PART_MAIN);

      lv_obj_t* slbl = lv_label_create(tcol);
      lv_label_set_text(slbl, sub_txt);
      lv_label_set_long_mode(slbl, LV_LABEL_LONG_CLIP);
      lv_obj_set_width(slbl, lv_pct(100));
      lv_obj_set_style_text_color(slbl, metrics.secondary_text, LV_PART_MAIN);
      lv_obj_set_style_text_font(slbl, metrics.status_font, LV_PART_MAIN);
    };

    // Dedicated row for Partition Flashable ZIP Creator
    add_util_card(root, metrics.content_width, &kGui2IconPackZip, 0x6366F1, "制作分区卡刷包",
                  "一键制作 boot / init_boot+vbmeta 或自选本机分区卡刷包，内置 AVB 签名校验",
                  options.pack_callback);

    // Independent bottom row: "关于 Gugu-YARP" (Left) | "电池信息检测" (Right)
    lv_obj_t* brow = lv_obj_create(root);
    lv_obj_set_width(brow, metrics.content_width);
    lv_obj_set_height(brow, LV_SIZE_CONTENT);
    gui2_core::set_surface_style(brow, metrics.background, LV_OPA_TRANSP);
    lv_obj_set_style_pad_all(brow, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_column(brow, gap, LV_PART_MAIN);
    lv_obj_set_layout(brow, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(brow, LV_FLEX_FLOW_ROW);
    lv_obj_set_overflow_visible(brow, true);
    gui2_core::disable_scrolling(brow);

    add_util_card(brow, col_w, &kGui2IconAbout, 0x2B7FFF, "关于 Gugu-YARP",
                  "作者 Ge_zi · 群 811503622", options.about_callback);
    add_util_card(brow, metrics.content_width - col_w - gap, &kGui2IconBattery, 0x10B981,
                  "电池信息检测", "健康度 · 双电芯与熔断自检", options.battery_callback);
  }
}

}  // namespace gui2_pages
"""
    (gui2 / "pages" / "home_page.cpp").write_text(home_cpp, encoding="utf-8", newline="\n")
    print("  [ok]   home_page.cpp ColorOS 15 / iPadOS 18 Borderless Studio Dashboard")


def patch_install_confirm_avb_guard(rec_dir: Path) -> None:
    print("==> Step 5: Add Flagship Gradient Pre-Flash AVB Shield Card to install_confirm_page")
    gui2 = rec_dir / "gui2"
    replace_once(
        gui2 / "pages" / "install_confirm_page.h",
        """  lv_event_cb_t clear_queue_callback = nullptr;
  lv_event_cb_t press_guard_callback = nullptr;
};""",
        """  lv_event_cb_t clear_queue_callback = nullptr;
  lv_event_cb_t press_guard_callback = nullptr;
  const char* avb_guard_text = nullptr;
  bool avb_guard_safe = true;
};""",
        "avb_guard_text",
        "install_confirm_page.h AVB pre-flash guard fields",
    )
    replace_once(
        gui2 / "pages" / "install_confirm_page.cpp",
        """  if (!options.image)
    gui2_components::create_tip_card(body, metrics, strings.install_warning, metrics.warning,
                                     metrics.warning_surface);""",
        """  if (!options.image)
    gui2_components::create_tip_card(body, metrics, strings.install_warning, metrics.warning,
                                     metrics.warning_surface);
  if (options.image && options.avb_guard_text != nullptr && options.avb_guard_text[0] != '\\0') {
    const int apad = gui2_core::card_inner_padding();
    lv_obj_t* acard = lv_obj_create(body);
    lv_obj_set_width(acard, metrics.content_width);
    lv_obj_set_height(acard, LV_SIZE_CONTENT);
    const uint32_t c1 = options.avb_guard_safe ? 0x059669 : 0xDC2626;
    const uint32_t c2 = options.avb_guard_safe ? 0x0D9488 : 0x991B1B;
    lv_obj_set_style_bg_color(acard, lv_color_hex(c1), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_color(acard, lv_color_hex(c2), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_dir(acard, LV_GRAD_DIR_HOR, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(acard, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(acard, gui2_core::ui_px(36), LV_PART_MAIN);
    lv_obj_set_style_pad_all(acard, apad, LV_PART_MAIN);
    lv_obj_set_style_border_width(acard, std::max(1, gui2_core::ui_px(2)), LV_PART_MAIN);
    lv_obj_set_style_border_color(acard, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
    lv_obj_set_style_border_opa(acard, 56, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(acard, gui2_core::ui_px(26), LV_PART_MAIN);
    lv_obj_set_style_shadow_color(acard, lv_color_hex(c1), LV_PART_MAIN);
    lv_obj_set_style_shadow_opa(acard, 72, LV_PART_MAIN);
    lv_obj_set_style_shadow_offset_y(acard, gui2_core::ui_px(8), LV_PART_MAIN);
    gui2_core::disable_scrolling(acard);
    lv_obj_t* al = lv_label_create(acard);
    lv_label_set_text(al, options.avb_guard_text);
    lv_label_set_long_mode(al, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(al, std::max(1, metrics.content_width - apad * 2));
    lv_obj_set_style_text_color(al, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
    lv_obj_set_style_text_font(al, metrics.status_font, LV_PART_MAIN);
  }""",
        "options.avb_guard_text",
        "install_confirm_page.cpp luminous gradient AVB guard alert card",
    )


def patch_advanced_page(rec_dir: Path) -> None:
    print("==> Step 6: Add Modules Anti-Bootloop & Developer Crash Log Grabber to Advanced page")
    gui2 = rec_dir / "gui2"
    replace_once(
        gui2 / "pages" / "advanced_page.h",
        "  const void* file_manager_target = nullptr;",
        "  const void* file_manager_target = nullptr;\n"
        "  const void* modules_target = nullptr;\n"
        "  const void* pack_parts_target = nullptr;\n"
        "  const void* grab_logs_target = nullptr;",
        "grab_logs_target",
        "advanced_page.h modules, pack parts & crash log grabber targets",
    )
    replace_once(
        gui2 / "pages" / "advanced_page.cpp",
        "  if (options.wifi_target != nullptr)",
        "  if (options.modules_target != nullptr)\n"
        "    gui2_components::create_setting_card(options.content, *options.metrics,\n"
        "                                         options.strings->gugu_modules_title,\n"
        "                                         options.strings->gugu_modules_summary,\n"
        "                                         options.option_event_callback,\n"
        "                                         options.modules_target,\n"
        "                                         options.press_guard_callback);\n"
        "  if (options.pack_parts_target != nullptr)\n"
        "    gui2_components::create_setting_card(options.content, *options.metrics,\n"
        "                                         \"制作分区卡刷包\",\n"
        "                                         \"一键制作 boot / init_boot+vbmeta 或自选分区卡刷包，内置 AVB 签名校验\",\n"
        "                                         options.option_event_callback,\n"
        "                                         options.pack_parts_target,\n"
        "                                         options.press_guard_callback);\n"
        "  if (options.grab_logs_target != nullptr)\n"
        "    gui2_components::create_setting_card(options.content, *options.metrics,\n"
        "                                         \"开发者崩溃与系统日志抓取\",\n"
        "                                         \"保存 pstore/ramoops 死机日志、dmesg、logcat、SPU 与 AVB 报告\",\n"
        "                                         options.option_event_callback,\n"
        "                                         options.grab_logs_target,\n"
        "                                         options.press_guard_callback);\n"
        "  if (options.wifi_target != nullptr)",
        "options.grab_logs_target",
        "advanced_page.cpp render Modules, Partition Packer & Crash Log Grabber rows",
    )


def patch_router_and_state(rec_dir: Path) -> None:
    print("==> Step 7: Register 5 Gugu-YARP pages in page_router.h & page_state.h")
    gui2 = rec_dir / "gui2"
    replace_once(
        gui2 / "pages" / "page_router.h",
        "  TOOL_INPUT,\n};",
        "  TOOL_INPUT,\n  GUGU_AVB,\n  GUGU_PATCH,\n  GUGU_SN,\n  GUGU_EDL,\n  GUGU_PACK,\n  GUGU_MODULES,\n  GUGU_ABOUT,\n  GUGU_BATTERY,\n};",
        "GUGU_BATTERY",
        "page_router.h 8 new Gugu-YARP page IDs",
    )
    replace_once(
        gui2 / "pages" / "page_state.h",
        "#include <string>\n#include <vector>",
        "#include <array>\n#include <string>\n#include <vector>",
        "#include <array>",
        "page_state.h include <array>",
    )
    replace_once(
        gui2 / "pages" / "page_state.h",
        "  reboot_page_state reboot;\n};",
        "  reboot_page_state reboot;\n"
        "  int gugu_avb_tab = 0;\n"
        "  uint32_t gugu_avb_part_mask = (1u << 1);\n"
        "  std::array<bool, 8> gugu_avb_use_dev = {false, false, false, false, false, true, false, false};\n"
        "  std::array<std::string, 8> gugu_avb_part_imgs;\n"
        "  int gugu_avb_manual_scheme = 1;\n"
        "  int gugu_avb_pick_part = -1;\n"
        "  bool gugu_avb_chained = false;\n"
        "  bool gugu_avb_block_unsafe = true;\n"
        "  bool gugu_avb_auto_sign = true;\n"
        "  int gugu_patch_repo = 0;\n"
        "  int gugu_patch_mirror = 1;\n"
        "  int gugu_patch_source_mode = 0;\n"
        "  std::string gugu_patch_custom_img;\n"
        "  bool gugu_patch_picking_img = false;\n"
        "  bool gugu_patch_chained = false;\n"
        "  int gugu_sn_edition = 0;\n"
        "  int gugu_sn_gen_mode = 0;\n"
        "  std::string gugu_sn_custom_text;\n"
        "  lv_obj_t* gugu_sn_input = nullptr;\n"
        "  gui2_components::keyboard gugu_sn_keyboard;\n"
        "  int gugu_edl_pkg = 0;\n"
        "  bool gugu_edl_picking_pkg = false;\n"
        "  bool gugu_edl_include_fw = false;\n"
        "  bool gugu_edl_include_rec = false;\n"
        "  bool gugu_edl_replace_rec_gugu = false;\n"
        "  bool gugu_edl_protect_rec = true;\n"
        "  bool gugu_edl_auto_reflash_gugu = false;\n"
        "  bool gugu_edl_both_slots = false;\n"
        "  bool gugu_edl_auto_avb = true;\n"
        "  uint32_t gugu_pack_part_mask = (1u << 0) | (1u << 1) | (1u << 5);\n"
        "  bool gugu_pack_auto_fix = false;\n"
        "  bool gugu_pack_both_slots = false;\n"
        "  bool install_avb_auto_sign = true;\n"
        "  bool install_avb_chained = false;\n};",
        "gugu_edl_auto_avb",
        "page_state.h Gugu-YARP state fields",
    )


def patch_i18n(rec_dir: Path) -> None:
    print("==> Step 8: Add 4-language Gugu-YARP i18n strings (en, zh_CN, zh_TW, ru)")
    i18n_dir = rec_dir / "gui2" / "i18n"

    replace_once(
        i18n_dir / "i18n.h",
        "  action_text actions[7];",
        "  action_text actions[12];",
        "action_text actions[12];",
        "i18n.h actions[12]",
    )
    new_fields = """  const char* swap_navigation;
  const char* gugu_working;
  const char* gugu_refresh;
  const char* gugu_wifi_disconnected;
  const char* gugu_log_section;
  const char* gugu_quick_tools_section;
  const char* gugu_avb_title;
  const char* gugu_avb_mode_section;
  const char* gugu_avb_mode_nonchained;
  const char* gugu_avb_mode_chained;
  const char* gugu_avb_guard_section;
  const char* gugu_avb_block_unsafe;
  const char* gugu_avb_auto_sign;
  const char* gugu_avb_resign_all;
  const char* gugu_avb_partitions_section;
  const char* gugu_install_auto_sign;
  const char* gugu_install_chained_mode;
  const char* gugu_patch_title;
  const char* gugu_patch_repos_section;
  const char* gugu_patch_mirror_section;
  const char* gugu_mirror_direct;
  const char* gugu_patch_check_latest;
  const char* gugu_patch_run_now;
  const char* gugu_sn_title;
  const char* gugu_sn_backups_count;
  const char* gugu_sn_backup_section;
  const char* gugu_sn_backup_now;
  const char* gugu_sn_restore_latest;
  const char* gugu_sn_edition_section;
  const char* gugu_sn_edition_normal;
  const char* gugu_sn_edition_unicorn;
  const char* gugu_sn_gen_mode_section;
  const char* gugu_sn_mode_random;
  const char* gugu_sn_mode_custom;
  const char* gugu_sn_export_img;
  const char* gugu_sn_apply_rescue;
  const char* gugu_edl_title;
  const char* gugu_edl_hero_title;
  const char* gugu_edl_hero_sub;
  const char* gugu_edl_pkgs_section;
  const char* gugu_edl_empty;
  const char* gugu_edl_opts_section;
  const char* gugu_edl_auto_avb;
  const char* gugu_edl_include_fw;
  const char* gugu_edl_both_slots;
  const char* gugu_edl_convert_btn;
  const char* gugu_edl_direct_btn;
  const char* gugu_modules_title;
  const char* gugu_modules_summary;
  const char* gugu_modules_hint;
  const char* gugu_modules_disable_all;
  const char* gugu_modules_list_section;
  const char* gugu_modules_empty;
  const char* gugu_hero_decrypted;
  const char* gugu_hero_encrypted;"""
    replace_once(
        i18n_dir / "i18n.h",
        "  const char* swap_navigation;",
        new_fields,
        "gugu_edl_convert_btn",
        "i18n.h Gugu-YARP 54 UI string fields",
    )

    lang_specs = {
        "en.cpp": {
            "home_old": '  "Yet Another Recovery Project",',
            "home_new": '  "Free & open-source Recovery — if you paid for this, demand a refund!",',
            "act_anchor": '      { "Install", "Install Package", "Select a ZIP package and confirm the installation." },\n',
            "act_insert": (
                '      { "Install", "ZIP / IMG · Pre-Flash Guard", "Select a ZIP or IMG with automatic Locked-BL AVB verification." },\n'
                '      { "AVB Sign Studio", "Sign · Chain / Hash / Custom", "Sign boot/init_boot/vendor_boot/dtbo/rec/vbmeta with live monitor." },\n'
                '      { "9008 -> ZIP", "EDL Auto-Convert & Flash", "Convert Qualcomm 9008 packages into flashable ZIP or flash directly." },\n'
                '      { "GitHub Patch", "KSU · SukiSU · BakaSU · AK3", "Pull latest Root/Kernel releases over Wi-Fi and auto AVB-sign." },\n'
                '      { "SN Rescue", "Y700 SN Backup & Repair", "Inspect devinfo & persist SN, backup with SHA-256, and rescue." },\n'
                '      { "Wi-Fi", "Wireless Network", "Connect to WPA2/WPA3 Wi-Fi for online GitHub patching." },\n'
            ),
            "swap_anchor": '  "Swap back button and navigation bar",',
            "strings": [
                "Working...",
                "Refresh",
                "Not connected (tap to setup)",
                "Execution log",
                "Quick Tools",
                "AVB Sign Studio",
                "AVB Signing Mode (Locked BL)",
                "Non-Chained (vbmeta inline)",
                "Chained (Chain Descriptor)",
                "Pre-Flash Anti-Red-State Guard",
                "Block unsigned critical images",
                "Auto AVB-sign before flashing",
                "Re-sign All Risky",
                "Critical Partitions (Tap to Sign)",
                "Auto AVB-sign before flashing (Prevent Red State)",
                "Use Chained AVB Signing Mode",
                "GitHub Patch + Sign",
                "Select GitHub Repository",
                "Download Mirror",
                "Direct GitHub",
                "Check Latest",
                "Patch + Sign Now",
                "Y700 SN Rescue",
                "Saved Backups",
                "SN Backup & Restore",
                "Backup Device SN",
                "Restore Latest",
                "Target Edition (Y700 Gen 4)",
                "Standard Edition",
                "Platinum Unicorn",
                "SN Generation Mode",
                "Random (HA + 6 chars)",
                "Custom (HA + 6 chars)",
                "Export to /sdcard",
                "Rescue Device SN",
                "9008 -> Recovery Flasher",
                "Qualcomm 9008 Auto-Converter",
                "Supports rawprogram*.xml folders & unextracted .zip/.7z/.tar.gz · Protects GPT/SN/persist · Auto AVB-sign",
                "Detected 9008 Packages (/sdcard/Download)",
                "No 9008 package found yet. Tap the button above to pick a folder, rawprogram*.xml or .zip/.7z/.tar.gz archive.",
                "Safety & Conversion Options",
                "Auto AVB-sign boot/init_boot (Locked BL safe)",
                "Include low-level firmware (xbl/abl/tz/uefi)",
                "Flash both A/B slots",
                "Convert to Flashable ZIP",
                "Direct Flash 9008",
                "Root Modules (Anti-Bootloop)",
                "Disable or manage /data/adb/modules to fix bootloops",
                "Toggle modules off to recover from a KSU / Magisk / APatch bootloop.",
                "Disable All Modules",
                "Installed Modules (/data/adb/modules)",
                "No modules found (ensure /data is decrypted and mounted).",
                "Decrypted",
                "Encrypted",
            ],
        },
        "zh_cn.cpp": {
            "home_old": '  "Yet Another Recovery Project",',
            "home_new": '  "本REC为公益开源免费 如付费购买请进行申诉退款差评",',
            "act_anchor": '      { "安装", "安装刷机包", "选择 ZIP 刷机包并确认安装。" },\n',
            "act_insert": (
                '      { "安装刷入", "ZIP / IMG · 刷前防爆红", "选择卡刷包或分区镜像，自动执行免解 BL 防爆红校验。" },\n'
                '      { "AVB 签名中心", "自由签名 · 链式 / 非链 / 自定义", "支持全分区自由签名（链式/非链/AOSP/自定义）与实时状态监控。" },\n'
                '      { "9008 转卡刷", "线刷包自动转 ZIP / 直刷", "解析 rawprogram.xml 自动转卡刷包或免二次空间直刷，保护 SN。" },\n'
                '      { "GitHub 修补", "KSU · SukiSU · BakaSU · AK3", "联网一键拉取最新 Root / 内核自动修补并完成 AVB 签名。" },\n'
                '      { "序列号自救", "Y700 序列号检测与修复", "检测 devinfo 与 persist 序列号，SHA-256 备份与原地自救。" },\n'
                '      { "Wi-Fi", "无线网络", "连接 WPA2/WPA3 无线网络以支持在线拉取与修补。" },\n'
            ),
            "swap_anchor": '  "交换返回键与导航栏位置",',
            "strings": [
                "处理中...",
                "刷新状态",
                "未连接（点击配置 Wi-Fi）",
                "运行日志",
                "快捷工具",
                "AVB 签名中心",
                "AVB 签名模式（Y700 四代免解 BL）",
                "非链式签名（同步 vbmeta）",
                "链式签名（独立 Chain 分区）",
                "刷入前防爆红保护开关",
                "拦截未签名关键分区镜像刷入",
                "刷入前自动执行 AVB 签名",
                "一键修复异常分区",
                "关键分区实时状态（点击单分区签名）",
                "刷入前自动 AVB 签名（预防免解 BL 爆红）",
                "启用链式 AVB 签名模式",
                "GitHub 一键修补与签名",
                "选择 GitHub 仓库",
                "下载镜像源",
                "GitHub 直连",
                "查询最新版本",
                "拉取修补并签名",
                "序列号检测与自救",
                "已有安全备份",
                "本机序列号备份与恢复",
                "一键备份本机 SN",
                "恢复最近备份",
                "目标版本（Y700 四代）",
                "普通版",
                "白金独角兽版",
                "SN 生成方式",
                "随机生成（HA 后 6 位）",
                "自定义输入（HA 后 6 位）",
                "导出镜像到存储",
                "一键自救写入本机",
                "9008 线刷包转卡刷",
                "9008 线刷包智能引擎",
                "支持已解压目录与未解压 .zip / .7z / .tar.gz 压缩包 · 自动保护 GPT/SN/persist · Sparse 流式直刷与 AVB 签名",
                "已识别的 9008 线刷包（目录 / 压缩包）",
                "未自动扫描到 9008 线刷包，请点击上方「自选 9008 包 / 压缩包」选择目录、rawprogram*.xml 或 .zip/.7z/.tar.gz。",
                "转换与直刷安全选项",
                "自动对 boot/init_boot 执行 AVB 防爆红签名",
                "包含底层固件分区（xbl / abl / tz / uefi）",
                "同时刷入 A/B 双槽位",
                "一键转为卡刷 ZIP",
                "免转换直接刷入",
                "模块救砖管理",
                "禁用或管理 /data/adb/modules 解决卡米无限重启",
                "一键关闭异常 KSU / Magisk / APatch 模块即可快速救砖。",
                "一键禁用全部模块",
                "已安装模块（/data/adb/modules）",
                "未检测到模块（请先确认 /data 已解密并挂载）。",
                "已解密",
                "未解密",
            ],
        },
        "zh_tw.cpp": {
            "home_old": '  "Yet Another Recovery Project",',
            "home_new": '  "本REC為公益開源免費 如付費購買請進行申訴退款差評",',
            "act_anchor": '      { "安裝", "安裝刷機包", "選擇 ZIP 刷機包並確認安裝。" },\n',
            "act_insert": (
                '      { "安裝刷入", "ZIP / IMG · 刷前防爆紅", "選擇卡刷包或分割區映像，自動執行免解 BL 防爆紅校驗。" },\n'
                '      { "AVB 簽名中心", "自由簽名 · 鏈式 / 非鏈 / 自訂", "支援全分割區自由簽名（鏈式/非鏈/AOSP/自訂）與即時狀態監控。" },\n'
                '      { "9008 轉卡刷", "線刷包自動轉 ZIP / 直刷", "解析 rawprogram.xml 自動轉卡刷包或免二次空間直刷，保護 SN。" },\n'
                '      { "GitHub 修補", "KSU · SukiSU · BakaSU · AK3", "連網一鍵拉取最新 Root / 核心自動修補並完成 AVB 簽名。" },\n'
                '      { "序號自救", "Y700 序號檢測與修復", "檢測 devinfo 與 persist 序號，SHA-256 備份與原地自救。" },\n'
                '      { "Wi-Fi", "無線網路", "連線 WPA2/WPA3 無線網路以支援線上拉取與修補。" },\n'
            ),
            "swap_anchor": '  "交換返回鍵與導覽列位置",',
            "strings": [
                "處理中...",
                "重新整理",
                "未連線（點擊設定 Wi-Fi）",
                "執行日誌",
                "快捷工具",
                "AVB 簽名中心",
                "AVB 簽名模式（Y700 四代免解 BL）",
                "非鏈式簽名（同步 vbmeta）",
                "鏈式簽名（獨立 Chain 分割區）",
                "刷入前防爆紅保護開關",
                "攔截未簽名關鍵分割區映像刷入",
                "刷入前自動執行 AVB 簽名",
                "一鍵修復異常分割區",
                "關鍵分割區即時狀態（點擊單分割區簽名）",
                "刷入前自動 AVB 簽名（預防免解 BL 爆紅）",
                "啟用鏈式 AVB 簽名模式",
                "GitHub 一鍵修補與簽名",
                "選擇 GitHub 倉庫",
                "下載鏡像源",
                "GitHub 直連",
                "查詢最新版本",
                "拉取修補並簽名",
                "序號檢測與自救",
                "已有安全備份",
                "本機序號備份與還原",
                "一鍵備份本機 SN",
                "還原最近備份",
                "目標版本（Y700 四代）",
                "普通版",
                "白金獨角獸版",
                "SN 產生方式",
                "隨機產生（HA 後 6 碼）",
                "自訂輸入（HA 後 6 碼）",
                "匯出映像至儲存空間",
                "一鍵自救寫入本機",
                "9008 線刷包轉卡刷",
                "9008 線刷包智慧引擎",
                "支援已解壓目錄與未解壓 .zip / .7z / .tar.gz 壓縮包 · 自動保護 GPT/SN/persist · Sparse 直刷與 AVB 簽名",
                "已偵測的 9008 線刷包（目錄 / 壓縮包）",
                "未自動掃描到 9008 線刷包，請點擊上方「自選 9008 包 / 壓縮包」選擇目錄、rawprogram*.xml 或 .zip/.7z/.tar.gz。",
                "轉換與直刷安全選項",
                "自動對 boot/init_boot 執行 AVB 防爆紅簽名",
                "包含底層韌體分割區（xbl / abl / tz / uefi）",
                "同時刷入 A/B 雙槽位",
                "一鍵轉為卡刷 ZIP",
                "免轉換直接刷入",
                "模組救磚管理",
                "停用或管理 /data/adb/modules 解決開機循環",
                "一鍵關閉異常 KSU / Magisk / APatch 模組即可快速救磚。",
                "一鍵停用全部模組",
                "已安裝模組（/data/adb/modules）",
                "未偵測到模組（請先確認 /data 已解密並掛載）。",
                "已解密",
                "未解密",
            ],
        },
        "ru.cpp": {
            "home_old": '  "Yet Another Recovery Project",',
            "home_new": '  "Бесплатный open-source Recovery — если вы купили его, требуйте возврат!",',
            "act_anchor": '      { "Установка", "Установить пакет", "Выберите ZIP-пакет и подтвердите установку." },\n',
            "act_insert": (
                '      { "Установка", "ZIP / IMG · Защита AVB", "Установка ZIP/IMG с автоматической проверкой AVB перед прошивкой." },\n'
                '      { "Центр AVB", "Подпись · Chain / Hash / Свой", "Подпись разделов (Chain/Non-Chain/AOSP/Свой) и мониторинг AVB." },\n'
                '      { "9008 -> ZIP", "Конвертер и прошивка EDL", "Преобразование 9008-прошивки в ZIP для Recovery или прямая прошивка." },\n'
                '      { "GitHub Патч", "KSU · SukiSU · BakaSU · AK3", "Онлайн-загрузка Root/Ядра по Wi-Fi с автоподписью AVB." },\n'
                '      { "SN Спасение", "Бэкап и ремонт SN Y700", "Проверка devinfo/persist SN, бэкап SHA-256 и восстановление." },\n'
                '      { "Wi-Fi", "Беспроводная сеть", "Подключение к Wi-Fi WPA2/WPA3 для онлайн-патчинга." },\n'
            ),
            "swap_anchor": '  "Поменять местами кнопку «Назад» и панель навигации",',
            "strings": [
                "Выполняется...",
                "Обновить",
                "Нет подключения (нажмите для Wi-Fi)",
                "Журнал выполнения",
                "Быстрые инструменты",
                "Центр AVB",
                "Режим подписи AVB (Locked BL)",
                "Non-Chained (в vbmeta)",
                "Chained (Chain-дескриптор)",
                "Защита от Red State перед прошивкой",
                "Блокировать неподписанные образы",
                "Автоподпись AVB перед прошивкой",
                "Переподписать все с риском",
                "Критические разделы (нажмите для подписи)",
                "Автоподпись AVB перед прошивкой (защита от Red State)",
                "Использовать режим Chained AVB",
                "GitHub Патч + Подпись",
                "Выберите репозиторий GitHub",
                "Зеркало загрузки",
                "Прямой GitHub",
                "Проверить релиз",
                "Патч + Подпись",
                "Y700 SN Спасение",
                "Сохранённые копии",
                "Бэкап и восстановление SN",
                "Бэкап SN устройства",
                "Восстановить последнюю",
                "Целевая версия (Y700 Gen 4)",
                "Обычная версия",
                "Platinum Unicorn",
                "Способ генерации SN",
                "Случайный (HA + 6 знаков)",
                "Вручную (HA + 6 знаков)",
                "Экспорт на /sdcard",
                "Восстановить SN в устройстве",
                "9008 -> Recovery ZIP",
                "Конвертер прошивок 9008 (EDL)",
                "Поддержка папок rawprogram*.xml и архивов .zip/.7z/.tar.gz · защита GPT/SN/persist · автоподпись AVB",
                "Найденные пакеты 9008 (/sdcard/Download)",
                "Пакеты 9008 не найдены. Нажмите кнопку выше, чтобы выбрать папку, rawprogram*.xml или архив .zip/.7z/.tar.gz.",
                "Параметры безопасности",
                "Автоподпись AVB для boot/init_boot",
                "Включить низкоуровневую прошивку (xbl/abl/tz)",
                "Прошить оба слота A/B",
                "Создать ZIP для Recovery",
                "Прямая прошивка 9008",
                "Модули Root (Анти-бутлуп)",
                "Отключение /data/adb/modules при циклической перезагрузке",
                "Отключите проблемные модули KSU / Magisk / APatch для выхода из бутлупа.",
                "Отключить все модули",
                "Установленные модули (/data/adb/modules)",
                "Модули не найдены (проверьте, что /data расшифрован и смонтирован).",
                "Расшифрован",
                "Зашифрован",
            ],
        },
    }

    for fname, spec in lang_specs.items():
        fpath = i18n_dir / fname
        replace_once(fpath, spec["home_old"], spec["home_new"], spec["home_new"].strip(), f"{fname} home_summary")
        replace_once(fpath, spec["act_anchor"], spec["act_insert"], spec["act_insert"].splitlines()[2].strip(), f"{fname} actions[12]")
        block = spec["swap_anchor"] + "\n" + "\n".join(f'  "{s}",' for s in spec["strings"])
        replace_once(fpath, spec["swap_anchor"], block, f'"{spec["strings"][-1]}"', f"{fname} 54 Gugu strings")

    # Default language -> Simplified Chinese (zh_CN) + actionable Chinese decrypt failure guidance!
    replace_once(
        i18n_dir / "i18n.cpp",
        "  return language_id::ENGLISH;\n}",
        "  return language_id::ZH_CN;\n}",
        "return language_id::ZH_CN;",
        "i18n.cpp default fallback -> zh_CN",
    )
    replace_once(
        rec_dir / "gui2" / "console" / "messages.cpp",
        "  gui2_i18n::language_id language = gui2_i18n::language_id::ENGLISH;",
        "  gui2_i18n::language_id language = gui2_i18n::language_id::ZH_CN;",
        "language = gui2_i18n::language_id::ZH_CN;",
        "messages.cpp default console language -> zh_CN",
    )
    zh_file = i18n_dir / "zh_cn.cpp"
    replace_once(
        zh_file,
        '  "凭据不正确，请重试",',
        '  "解密失败：锁屏密码/图案不正确，或切换 A16/A17 系统后 SPU 密钥不匹配。请核对密码；若仍无法解密，请确认底层固件匹配，或在清除页执行「格式化 Data」去除加密。",',
        "切换 A16/A17 系统后 SPU 密钥不匹配",
        "zh_cn.cpp enhanced Chinese decrypt_failed guidance",
    )
    replace_once(
        zh_file,
        '  "Data 仍处于加密状态，点此解密。",',
        '  "Data 分区未解密（暂无法访问内部存储）：点此输入锁屏密码解密；若跨版本刷机后仍无法解密，请先检查 ABL/persist 匹配或格式化 Data。",',
        "暂无法访问内部存储",
        "zh_cn.cpp enhanced Chinese data_encrypted_notice",
    )
    replace_once(
        zh_file,
        '  "无法使用默认密码来解密，您可能需要格式化 Data 分区。",',
        '  "无法解密 /data 分区：请核对锁屏凭据；若切换过 Android 16/17 系统或底层 SPU/persist 不匹配，请检查固件状态或执行「清除 -> 格式化 Data」。",',
        "无法解密 /data 分区：请核对锁屏凭据",
        "zh_cn.cpp enhanced Chinese unable_to_decrypt",
    )
    replace_once(
        rec_dir / "gui2" / "pages" / "decrypt_page.cpp",
        """  lv_obj_set_style_text_color(view.status, options.failed ? metrics.danger : metrics.accent,
                              LV_PART_MAIN);""",
        """  lv_obj_set_style_text_color(view.status, options.failed ? metrics.danger : metrics.accent,
                              LV_PART_MAIN);
  if (options.failed) {
    lv_obj_t* tip = lv_obj_create(view.body);
    lv_obj_set_width(tip, metrics.content_width);
    lv_obj_set_height(tip, LV_SIZE_CONTENT);
    gui2_core::set_surface_style(tip, metrics.danger_surface);
    lv_obj_set_style_radius(tip, gui2_core::ui_px(24), LV_PART_MAIN);
    lv_obj_set_style_pad_hor(tip, gui2_core::ui_px(26), LV_PART_MAIN);
    lv_obj_set_style_pad_ver(tip, gui2_core::ui_px(16), LV_PART_MAIN);
    gui2_core::disable_scrolling(tip);
    lv_obj_t* tl = lv_label_create(tip);
    lv_label_set_text(tl,
        "中文排查提示：1) 请确认输入的是当前系统锁屏密码/PIN/图案；"
        "2) 若刚跨 Android 16/17 刷机导致无法解密，请检查底层与 SPU/persist 是否完整；"
        "3) 如无需保留数据，可返回主页进入「清除 -> 格式化 Data」重新初始化加密。");
    lv_label_set_long_mode(tl, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(tl, std::max(1, metrics.content_width - gui2_core::ui_px(52)));
    lv_obj_set_style_text_color(tl, metrics.danger, LV_PART_MAIN);
    lv_obj_set_style_text_font(tl, metrics.status_font, LV_PART_MAIN);
  }""",
        "中文排查提示：1)",
        "decrypt_page.cpp Chinese decrypt failure guidance card",
    )


def patch_wifi_backend(rec_dir: Path) -> None:
    print("==> Step 9: Enhance Wi-Fi backend (Peach v2, read-only System WifiConfigStore sync, WPA3, dhcpcd)")
    wh = rec_dir / "gui2" / "backend" / "wifi_backend.h"
    replace_once(
        wh,
        "struct wifi_network {\n"
        "  std::string ssid;\n"
        "  std::string bssid;\n"
        "  int signal_dbm = 0;\n"
        "  wifi_security security = wifi_security::OPEN;\n"
        "};",
        "struct wifi_network {\n"
        "  std::string ssid;\n"
        "  std::string bssid;\n"
        "  int signal_dbm = 0;\n"
        "  wifi_security security = wifi_security::OPEN;\n"
        "  bool has_saved_cred = false;\n"
        "  bool system_encrypted = false;\n"
        "};",
        "bool has_saved_cred",
        "wifi_backend.h saved-credential flags on wifi_network",
    )
    replace_once(
        wh,
        "  virtual bool start_connect(const std::string& ssid, wifi_security security,\n"
        "                             const std::string& password) = 0;",
        "  virtual bool start_connect(const std::string& ssid, wifi_security security,\n"
        "                             const std::string& password) = 0;\n"
        "  virtual bool start_connect_saved(const std::string& /*ssid*/,\n"
        "                                   wifi_security /*security*/) { return false; }",
        "start_connect_saved",
        "wifi_backend.h start_connect_saved virtual method",
    )

    twh = rec_dir / "gui2" / "backend" / "twrp_wifi_backend.h"
    replace_once(
        twh,
        '#include <thread>\n#include <vector>\n\n#include "wifi_backend.h"',
        '#include <thread>\n#include <unordered_map>\n#include <vector>\n\n'
        '#include "gugu_wifi_store.h"\n#include "wifi_backend.h"',
        "gugu_wifi_store.h",
        "twrp_wifi_backend.h include gugu_wifi_store.h",
    )
    replace_once(
        twh,
        "  bool start_connect(const std::string& ssid, wifi_security security,\n"
        "                     const std::string& password) override;",
        "  bool start_connect(const std::string& ssid, wifi_security security,\n"
        "                     const std::string& password) override;\n"
        "  bool start_connect_saved(const std::string& ssid, wifi_security security) override;",
        "start_connect_saved",
        "twrp_wifi_backend.h declare start_connect_saved",
    )
    replace_once(
        twh,
        "  void run_connect(std::string ssid, wifi_security security, std::string password);",
        "  void run_connect(std::string ssid, wifi_security security, std::string password);\n"
        "  void run_connect_internal(const std::string& ssid, wifi_security security,\n"
        "                            const std::string& password, bool used_saved);",
        "run_connect_internal",
        "twrp_wifi_backend.h declare run_connect_internal",
    )
    replace_once(
        twh,
        "  std::vector<wifi_network> networks_;",
        "  std::vector<wifi_network> networks_;\n"
        "  std::unordered_map<std::string, gugu_wifi_store::saved_wifi_entry> saved_creds_;\n"
        "  std::atomic<bool> auto_connect_on_scan_{ false };",
        "auto_connect_on_scan_",
        "twrp_wifi_backend.h saved credentials cache & auto-connect flag",
    )

    wp = rec_dir / "gui2" / "pages" / "wifi_page.cpp"
    replace_once(
        wp,
        '        char detail[64];\n'
        '        std::snprintf(detail, sizeof(detail), "%s · %d dBm",\n'
        '                      security_label(strings, network.security), network.signal_dbm);',
        '        char detail[128];\n'
        '        const char* saved_tag =\n'
        '            network.has_saved_cred\n'
        '                ? " · 系统已保存（免密直连）"\n'
        '                : (network.system_encrypted ? " · 系统已加密（需手动输入密码）" : "");\n'
        '        std::snprintf(detail, sizeof(detail), "%s · %d dBm%s",\n'
        '                      security_label(strings, network.security), network.signal_dbm,\n'
        '                      saved_tag);',
        "系统已保存（免密直连）",
        "wifi_page.cpp show saved-credential tag on scanned networks",
    )

    wb = rec_dir / "gui2" / "backend" / "twrp_wifi_backend.cpp"
    replace_once(
        wb,
        "#include <chrono>\n",
        "#include <algorithm>\n#include <chrono>\n",
        "#include <algorithm>",
        "twrp_wifi_backend.cpp include <algorithm>",
    )
    replace_once(
        wb,
        '  note(running ? "Starting WLAN service...\\n" : "Stopping WLAN service...\\n");\n'
        '  if (!android::base::SetProperty(running ? "ctl.start" : "ctl.stop", kService)) {',
        '  note(running ? "Starting WLAN service...\\n" : "Stopping WLAN service...\\n");\n'
        '  if (running && access("/system/bin/gugu_wifi_bringup.sh", X_OK) == 0) {\n'
        '    note("Running Y700 Peach v2 Wi-Fi hardware bring-up...\\n");\n'
        '    run("/system/bin/sh /system/bin/gugu_wifi_bringup.sh");\n'
        '  }\n'
        '  if (!android::base::SetProperty(running ? "ctl.start" : "ctl.stop", kService)) {',
        "gugu_wifi_bringup.sh",
        "twrp_wifi_backend.cpp Peach v2 bring-up hook",
    )
    replace_once(
        wb,
        '  if (!running) {\n'
        '    std::lock_guard<std::mutex> lock(mutex_);\n'
        '    networks_.clear();\n'
        '    connected_.clear();\n'
        '  }\n'
        '  return true;',
        '  if (!running) {\n'
        '    std::lock_guard<std::mutex> lock(mutex_);\n'
        '    networks_.clear();\n'
        '    connected_.clear();\n'
        '  } else {\n'
        '    auto_connect_on_scan_.store(true);\n'
        '    start_scan();\n'
        '  }\n'
        '  return true;',
        "auto_connect_on_scan_.store(true);",
        "twrp_wifi_backend.cpp auto-scan & auto-connect immediately after enabling WLAN",
    )
    replace_once(
        wb,
        '  note("Found %zu network(s)\\n", found.size());\n'
        '  {\n'
        '    std::lock_guard<std::mutex> lock(mutex_);\n'
        '    networks_ = std::move(found);\n'
        '  }\n'
        '  finish(true);',
        '  auto saved = gugu_wifi_store::load_all();\n'
        '  if (saved.sys_plain_count > 0 || saved.sys_encrypted_count > 0) {\n'
        '    note("已只读同步系统 Wi-Fi（明文可用 %zu / Keystore加密 %zu）\\n",\n'
        '         saved.sys_plain_count, saved.sys_encrypted_count);\n'
        '  }\n'
        '  for (auto& net : found) {\n'
        '    auto it = saved.by_ssid.find(net.ssid);\n'
        '    if (it != saved.by_ssid.end()) {\n'
        '      if (it->second.keystore_encrypted) {\n'
        '        net.system_encrypted = true;\n'
        '      } else {\n'
        '        net.has_saved_cred = true;\n'
        '      }\n'
        '    }\n'
        '  }\n'
        '  std::sort(found.begin(), found.end(), [&](const wifi_network& a, const wifi_network& b) {\n'
        '    if (a.has_saved_cred != b.has_saved_cred) return a.has_saved_cred;\n'
        '    if (a.has_saved_cred && b.has_saved_cred) {\n'
        '      auto ia = saved.by_ssid.find(a.ssid);\n'
        '      auto ib = saved.by_ssid.find(b.ssid);\n'
        '      int64_t ta = ia == saved.by_ssid.end() ? 0 : ia->second.last_used;\n'
        '      int64_t tb = ib == saved.by_ssid.end() ? 0 : ib->second.last_used;\n'
        '      if (ta != tb) return ta > tb;\n'
        '    }\n'
        '    return a.signal_dbm > b.signal_dbm;\n'
        '  });\n'
        '  note("Found %zu network(s)\\n", found.size());\n'
        '  std::string auto_ssid;\n'
        '  wifi_security auto_sec = wifi_security::WPA2;\n'
        '  std::string auto_psk;\n'
        '  const bool want_auto = auto_connect_on_scan_.exchange(false);\n'
        '  {\n'
        '    std::lock_guard<std::mutex> lock(mutex_);\n'
        '    saved_creds_ = std::move(saved.by_ssid);\n'
        '    networks_ = std::move(found);\n'
        '    if (want_auto && connected_.empty()) {\n'
        '      for (const auto& net : networks_) {\n'
        '        if (!net.has_saved_cred) continue;\n'
        '        auto it = saved_creds_.find(net.ssid);\n'
        '        if (it != saved_creds_.end() && !it->second.keystore_encrypted) {\n'
        '          auto_ssid = net.ssid;\n'
        '          auto_sec = net.security;\n'
        '          auto_psk = it->second.psk;\n'
        '          state_ = wifi_state::CONNECTING;\n'
        '          break;\n'
        '        }\n'
        '      }\n'
        '    }\n'
        '  }\n'
        '  if (!auto_ssid.empty()) {\n'
        '    note("匹配到系统已保存热点 %s，正在自动免密连接...\\n", auto_ssid.c_str());\n'
        '    run_connect_internal(auto_ssid, auto_sec, auto_psk, true);\n'
        '    return;\n'
        '  }\n'
        '  finish(true);',
        "gugu_wifi_store::load_all()",
        "twrp_wifi_backend.cpp annotate system-saved networks, sort to top, and auto-connect on enable",
    )
    replace_once(
        wb,
        'void twrp_wifi_backend::run_connect(std::string ssid, wifi_security security,\n'
        '                                    std::string password) {\n'
        '  note("Connecting to %s...\\n", ssid.c_str());',
        'bool twrp_wifi_backend::start_connect_saved(const std::string& ssid,\n'
        '                                            wifi_security security) {\n'
        '  if (ssid.empty()) return false;\n'
        '  gugu_wifi_store::saved_wifi_entry entry;\n'
        '  bool found = false;\n'
        '  {\n'
        '    std::lock_guard<std::mutex> lock(mutex_);\n'
        '    auto it = saved_creds_.find(ssid);\n'
        '    if (it != saved_creds_.end() && !it->second.keystore_encrypted) {\n'
        '      entry = it->second;\n'
        '      found = true;\n'
        '    }\n'
        '  }\n'
        '  if (!found) {\n'
        '    auto fresh = gugu_wifi_store::load_all();\n'
        '    auto it = fresh.by_ssid.find(ssid);\n'
        '    if (it != fresh.by_ssid.end() && !it->second.keystore_encrypted) {\n'
        '      entry = it->second;\n'
        '      found = true;\n'
        '    }\n'
        '  }\n'
        '  if (!found) return false;\n'
        '  if (!begin(wifi_state::CONNECTING)) return false;\n'
        '  worker_ = std::thread([this, ssid, security, psk = entry.psk]() {\n'
        '    run_connect_internal(ssid, security, psk, true);\n'
        '  });\n'
        '  return true;\n'
        '}\n\n'
        'void twrp_wifi_backend::run_connect(std::string ssid, wifi_security security,\n'
        '                                    std::string password) {\n'
        '  run_connect_internal(ssid, security, password, false);\n'
        '}\n\n'
        'void twrp_wifi_backend::run_connect_internal(const std::string& ssid,\n'
        '                                             wifi_security security,\n'
        '                                             const std::string& password,\n'
        '                                             bool used_saved) {\n'
        '  note("Connecting to %s...\\n", ssid.c_str());',
        "run_connect_internal(const std::string& ssid,",
        "twrp_wifi_backend.cpp start_connect_saved & run_connect_internal",
    )
    replace_once(
        wb,
        '  if (!connected) {\n'
        '    note("Failed to connect: timed out or the password was refused\\n");\n'
        '    finish(false);\n'
        '    return;\n'
        '  }',
        '  if (!connected) {\n'
        '    if (used_saved) {\n'
        '      std::lock_guard<std::mutex> lock(mutex_);\n'
        '      saved_creds_.erase(ssid);\n'
        '      for (auto& n : networks_) {\n'
        '        if (n.ssid == ssid) n.has_saved_cred = false;\n'
        '      }\n'
        '      note("系统已保存密码认证失败（密码可能已变更），请重新点选该网络手动输入密码\\n");\n'
        '    } else {\n'
        '      note("Failed to connect: timed out or the password was refused\\n");\n'
        '    }\n'
        '    finish(false);\n'
        '    return;\n'
        '  }',
        "系统已保存密码认证失败",
        "twrp_wifi_backend.cpp clear failed system-saved entry in memory so user can type new password",
    )
    replace_once(
        wb,
        'void twrp_wifi_backend::run_scan() {\n'
        '  note("Scanning for networks...\\n");',
        'void twrp_wifi_backend::run_scan() {\n'
        '  for (int wait_i = 0; wait_i < 40; ++wait_i) {\n'
        '    if (access("/tmp/recovery/sockets/wlan0", F_OK) == 0) break;\n'
        '    usleep(100000);\n'
        '  }\n'
        '  note("Scanning for networks...\\n");',
        '/tmp/recovery/sockets/wlan0',
        "twrp_wifi_backend.cpp wait for wpa_supplicant socket before scanning",
    )
    replace_once(
        wb,
        '  wpa(std::string("set_network 0 key_mgmt ") + key_management_for(security));',
        '  if (security == wifi_security::WPA3) {\n'
        '    wpa("set_network 0 key_mgmt SAE WPA-PSK");\n'
        '    wpa("set_network 0 ieee80211w 1");\n'
        '  } else {\n'
        '    wpa(std::string("set_network 0 key_mgmt ") + key_management_for(security));\n'
        '  }',
        "set_network 0 key_mgmt SAE WPA-PSK",
        "twrp_wifi_backend.cpp seamless WPA3 + mixed WPA2/WPA3 transition support",
    )
    replace_once(
        wb,
        '  note("Link established, requesting an address with dhcpcd...\\n");\n'
        '  run(std::string("dhcpcd ") + kInterface);\n'
        '  sleep(5);',
        '  note("Link established, requesting an address with dhcpcd...\\n");\n'
        '  run(std::string("mkdir -p /data/misc/dhcp /tmp/recovery /etc && "\n'
        '                  "touch /tmp/recovery/dns.conf /etc/resolv.conf && "\n'
        '                  "chmod 0666 /tmp/recovery/dns.conf /etc/resolv.conf 2>/dev/null; "\n'
        '                  "dhcpcd -x ") + kInterface + " 2>/dev/null; killall dhcpcd 2>/dev/null; "\n'
        '                  "rm -f /data/misc/dhcp/dhcpcd-*.lease* 2>/dev/null; "\n'
        '                  "dhcpcd -A -t 20 -4 " + kInterface);\n'
        '  if (first_line_of(std::string("ifconfig ") + kInterface + " | grep \'inet \'").empty()) {\n'
        '    run(std::string("rm -f /data/misc/dhcp/dhcpcd-*.lease* 2>/dev/null; dhcpcd -A -t 15 -4 ") + kInterface);\n'
        '  }\n'
        '  for (int w = 0; w < 10; ++w) {\n'
        '    if (!first_line_of(std::string("ifconfig ") + kInterface + " | grep \'inet \'").empty()) break;\n'
        '    usleep(300000);\n'
        '  }',
        "dhcpcd -A -t 20 -4 ",
        "twrp_wifi_backend.cpp instant noarp IPv4 dhcpcd lease with stale-lease cleanup",
    )
    replace_once(
        wb,
        '  note("Connected\\n");',
        '  run("mkdir -p /tmp/recovery /etc && if [ ! -s /tmp/recovery/dns.conf ]; then printf \\"nameserver 223.5.5.5\\\\nnameserver 119.29.29.29\\\\nnameserver 1.1.1.1\\\\nnameserver 8.8.8.8\\\\n\\" > /tmp/recovery/dns.conf; fi && chmod 0666 /tmp/recovery/dns.conf && cp /tmp/recovery/dns.conf /etc/resolv.conf && chmod 0666 /etc/resolv.conf");\n'
        '  {\n'
        '    std::lock_guard<std::mutex> lock(mutex_);\n'
        '    connected_ = ssid;\n'
        '  }\n'
        '  note("Connected\\n");',
        "if [ ! -s /tmp/recovery/dns.conf ]",
        "twrp_wifi_backend.cpp preserve router DNS from dhcpcd hook + fallback",
    )
    replace_once(
        wb,
        '  const std::string outside = run(ping_command() + " -I " + kInterface + " -c 4 8.8.8.8");\n'
        '  const bool reachable = all_replied(outside);',
        '  std::string outside = run(ping_command() + " -I " + kInterface + " -c 2 223.5.5.5");\n'
        '  bool reachable = all_replied(outside);\n'
        '  if (!reachable) {\n'
        '    outside = run(ping_command() + " -I " + kInterface + " -c 2 1.1.1.1");\n'
        '    reachable = all_replied(outside);\n'
        '  }',
        '" -c 2 223.5.5.5"',
        "twrp_wifi_backend.cpp China-friendly connectivity test",
    )


    # 9b. Ensure real DRM blanking works on TB322FC (aw99706a ignores brightness=0 without DRM blank)
    sb = rec_dir / "gui2" / "backend" / "twrp_screen_backend.cpp"
    replace_once(
        sb,
        '#include "twrp_screen_backend.h"',
        '#include "twrp_screen_backend.h"\n\n'
        '// TB322FC msm_drm (I2C aw99706a) ignores sysfs brightness=0; require atomic DRM gr_fb_blank.\n'
        '#ifdef TW_NO_SCREEN_BLANK\n'
        '#undef TW_NO_SCREEN_BLANK\n'
        '#endif',
        "#undef TW_NO_SCREEN_BLANK",
        "twrp_screen_backend.cpp enable atomic DRM screen blanking for aw99706a",
    )


def patch_gui2_cpp(rec_dir: Path) -> None:
    print("==> Step 10: Wire 5 Gugu-YARP pages, Pre-Flash AVB Guard, Reboot Check & Quick Wi-Fi into gui2.cpp")
    g2 = rec_dir / "gui2" / "gui2.cpp"

    replace_once(
        g2,
        '#include "pages/wifi_page.h"\n',
        '#include "pages/wifi_page.h"\n'
        '#include "backend/gugu_services.h"\n'
        '#include "pages/gugu_avb_page.h"\n'
        '#include "pages/gugu_edl_page.h"\n'
        '#include "pages/gugu_pack_page.h"\n'
        '#include "pages/gugu_patch_page.h"\n'
        '#include "pages/gugu_sn_page.h"\n'
        '#include "pages/gugu_modules_page.h"\n'
        '#include "pages/gugu_about_page.h"\n'
        '#include "pages/gugu_battery_page.h"\n',
        'pages/gugu_battery_page.h',
        "gui2.cpp includes",
    )
    replace_once(
        g2,
        "static gui2_pages::mount_page_view mount_view;\n",
        "static gui2_pages::mount_page_view mount_view;\n"
        "static gui2_backend::gugu_services gugu_svc;\n"
        "static std::string gugu_install_avb_text;\n"
        "static bool gugu_install_avb_safe = true;\n"
        "static bool gugu_install_avb_applicable = false;\n"
        "static std::string gugu_reboot_avb_warning;\n"
        "static std::string gugu_hero_slot;\n"
        "static std::string gugu_hero_avb;\n"
        "static std::string gugu_hero_wifi;\n"
        "static std::string gugu_hero_sn;\n",
        "gui2_backend::gugu_services gugu_svc;",
        "gui2.cpp gugu_svc global instance",
    )
    replace_once(
        g2,
        "static void show_wifi_password_page(page_transition transition);\n",
        "static void show_wifi_password_page(page_transition transition);\n"
        "static void show_gugu_avb_page(page_transition transition);\n"
        "static void show_gugu_edl_page(page_transition transition);\n"
        "static void show_gugu_pack_page(page_transition transition);\n"
        "static void show_gugu_patch_page(page_transition transition);\n"
        "static void show_gugu_sn_page(page_transition transition);\n"
        "static void show_gugu_modules_page(page_transition transition);\n"
        "static void show_gugu_about_page(page_transition transition);\n"
        "static void show_gugu_battery_page(page_transition transition);\n",
        "show_gugu_battery_page",
        "gui2.cpp forward declarations",
    )
    replace_once(
        g2,
        """  if (definition->id == action_id::INSTALL) {
    page_state.install_queue.clear();
    page_state.install_from_file_manager = false;
    page_state.install_repack = false;
    navigate_to(page_kind::INSTALL, nullptr, page_transition::PUSH);
    return;
  }""",
        """  if (definition->id == action_id::INSTALL) {
    page_state.install_queue.clear();
    page_state.install_from_file_manager = false;
    page_state.install_repack = false;
    page_state.gugu_patch_picking_img = false;
    page_state.gugu_edl_picking_pkg = false;
    page_state.gugu_avb_pick_part = -1;
    navigate_to(page_kind::INSTALL, nullptr, page_transition::PUSH);
    return;
  }
  if (definition->id == action_id::GUGU_AVB) {
    page_state.gugu_avb_tab = 0;
    page_state.gugu_avb_pick_part = -1;
    gugu_svc.start_refresh_avb_async(false);
    navigate_to(page_kind::GUGU_AVB, nullptr, page_transition::PUSH);
    return;
  }
  if (definition->id == action_id::GUGU_EDL) {
    gugu_svc.start_refresh_edl_async(false);
    navigate_to(page_kind::GUGU_EDL, nullptr, page_transition::PUSH);
    return;
  }
  if (definition->id == action_id::GUGU_PATCH) {
    navigate_to(page_kind::GUGU_PATCH, nullptr, page_transition::PUSH);
    return;
  }
  if (definition->id == action_id::GUGU_SN) {
    gugu_svc.start_refresh_sn_async(false);
    navigate_to(page_kind::GUGU_SN, nullptr, page_transition::PUSH);
    return;
  }
  if (definition->id == action_id::WIFI) {
    navigate_to(page_kind::WIFI, nullptr, page_transition::PUSH);
    return;
  }""",
        "action_id::GUGU_EDL",
        "gui2.cpp Home action routing",
    )
    replace_once(
        g2,
        "  UNMAP_SUPER,\n};",
        "  UNMAP_SUPER,\n  GUGU_MODULES,\n  GUGU_PACK_PARTS,\n  GUGU_GRAB_LOGS,\n};",
        "GUGU_GRAB_LOGS,",
        "gui2.cpp settings_target::GUGU_MODULES, GUGU_PACK_PARTS & GUGU_GRAB_LOGS",
    )
    replace_once(
        g2,
        "static constexpr settings_target unmap_super_target = settings_target::UNMAP_SUPER;",
        "static constexpr settings_target unmap_super_target = settings_target::UNMAP_SUPER;\n"
        "static constexpr settings_target gugu_modules_target = settings_target::GUGU_MODULES;\n"
        "static constexpr settings_target gugu_pack_parts_target = settings_target::GUGU_PACK_PARTS;\n"
        "static constexpr settings_target gugu_grab_logs_target = settings_target::GUGU_GRAB_LOGS;",
        "gugu_grab_logs_target",
        "gui2.cpp gugu_modules, pack_parts & grab_logs target constants",
    )
    replace_once(
        g2,
        "  } else if (page_router.current() == page_kind::WIFI) {\n"
        "    navigate_to(page_kind::ACTION,\n"
        "                &gui2_pages::action_definitions()[static_cast<int>(action_id::ADVANCED)],\n"
        "                page_transition::POP);",
        "  } else if (page_router.current() == page_kind::WIFI ||\n"
        "             page_router.current() == page_kind::GUGU_AVB ||\n"
        "             page_router.current() == page_kind::GUGU_EDL ||\n"
        "             page_router.current() == page_kind::GUGU_PACK ||\n"
        "             page_router.current() == page_kind::GUGU_PATCH ||\n"
        "             page_router.current() == page_kind::GUGU_SN ||\n"
        "             page_router.current() == page_kind::GUGU_ABOUT ||\n"
        "             page_router.current() == page_kind::GUGU_BATTERY) {\n"
        "    navigate_to(page_kind::HOME, nullptr, page_transition::POP);\n"
        "  } else if (page_router.current() == page_kind::GUGU_MODULES) {\n"
        "    navigate_to(page_kind::ACTION,\n"
        "                &gui2_pages::action_definitions()[static_cast<int>(action_id::ADVANCED)],\n"
        "                page_transition::POP);",
        "page_router.current() == page_kind::GUGU_ABOUT",
        "gui2.cpp back navigation",
    )
    replace_once(
        g2,
        "static void navigation_event_cb(lv_event_t* event) {",
        "static void header_back_event_cb(lv_event_t* event) {\n"
        "  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;\n"
        "  close_quick_menu();\n"
        "  if (hardware != nullptr) hardware->vibrate(gui2_backend::haptic_channel::BUTTON);\n"
        "  navigate_back();\n"
        "}\n\n"
        "static void navigation_event_cb(lv_event_t* event) {",
        "static void header_back_event_cb",
        "gui2.cpp header top-left back button callback",
    )
    replace_once(
        g2,
        "  const auto scaffold =\n"
        "      page_host.build(title, summary, reserved, transition, !page_is_progress(page));",
        "  const bool show_top_back =\n"
        "      !is_home && keeps_navigation &&\n"
        "      (settings == nullptr || settings->get_int(\"tw_gugu_top_back_btn\", 1) != 0);\n"
        "  const auto scaffold = page_host.build(\n"
        "      title, summary, reserved, transition, !page_is_progress(page),\n"
        "      show_top_back ? header_back_event_cb : nullptr,\n"
        "      show_top_back ? press_cancel_guard_cb : nullptr);",
        "tw_gugu_top_back_btn",
        "gui2.cpp show top-left Back button on all subpages",
    )
    replace_once(
        g2,
        '  add(text.appearance_title, text.swap_navigation, "tw_gui2_swap_navigation");',
        '  add(text.appearance_title, text.swap_navigation, "tw_gui2_swap_navigation");\n'
        '  if (general_settings_count < std::size(general_settings_items))\n'
        '    general_settings_items[general_settings_count++] = {\n'
        '        nullptr, "子页面左上角显示返回按钮", "tw_gugu_top_back_btn",\n'
        '        flag("tw_gugu_top_back_btn", 1) != 0 };',
        '"子页面左上角显示返回按钮"',
        "gui2.cpp General Settings toggle for top-left Back button",
    )
    replace_once(
        g2,
        '  if (strcmp(item.key, "tw_gui2_swap_navigation") == 0)\n'
        '    gui2_shell::set_bottom_navigation_swapped(navigation_view, ui, wanted);',
        '  if (strcmp(item.key, "tw_gui2_swap_navigation") == 0)\n'
        '    gui2_shell::set_bottom_navigation_swapped(navigation_view, ui, wanted);\n'
        '  if (strcmp(item.key, "tw_gugu_top_back_btn") == 0)\n'
        '    navigate_to(page_kind::GENERAL_SETTINGS, nullptr, page_transition::REPLACE);',
        'strcmp(item.key, "tw_gugu_top_back_btn") == 0',
        "gui2.cpp live-refresh when toggling top-left Back button",
    )
    replace_once(
        g2,
        "  home_page_active = is_home;\n"
        "  home_navigation_active = true;\n"
        "  const bool keeps_navigation = page_keeps_navigation(page);\n"
        "  if (navigation_view.root != nullptr) {\n"
        "    if (keeps_navigation)\n"
        "      lv_obj_set_hidden(navigation_view.root, false);\n"
        "    else\n"
        "      lv_obj_set_hidden(navigation_view.root, true);\n"
        "  }",
        "  home_page_active = is_home;\n"
        "  home_navigation_active = is_home;\n"
        "  const bool keeps_navigation = page_keeps_navigation(page);\n"
        "  auto active_nav = gui2_shell::navigation_action::NONE;\n"
        "  if (is_home || page == page_kind::HOME || page == page_kind::FASTBOOTD)\n"
        "    active_nav = gui2_shell::navigation_action::HOME;\n"
        "  else if (page == page_kind::CONSOLE)\n"
        "    active_nav = gui2_shell::navigation_action::LOG;\n"
        "  else if (page == page_kind::GUGU_ABOUT)\n"
        "    active_nav = gui2_shell::navigation_action::ABOUT;\n"
        "  else if (page == page_kind::REBOOT)\n"
        "    active_nav = gui2_shell::navigation_action::POWER;\n"
        "  if (navigation_view.root != nullptr) {\n"
        "    if (keeps_navigation) {\n"
        "      lv_obj_set_hidden(navigation_view.root, false);\n"
        "      gui2_shell::set_bottom_navigation_active(navigation_view, ui, active_nav);\n"
        "    } else {\n"
        "      lv_obj_set_hidden(navigation_view.root, true);\n"
        "    }\n"
        "  }",
        "set_bottom_navigation_active(navigation_view, ui, active_nav)",
        "gui2.cpp dynamically update bottom dock active tab highlight on every page navigation",
    )
    replace_once(
        g2,
        "  // Legacy skips the password page for an open network.\n"
        "  if (network.security == gui2_backend::wifi_security::OPEN) {\n"
        "    wifi_start(wifi_job::CONNECT,\n"
        "               wifi->start_connect(network.ssid, network.security, std::string()));\n"
        "    return;\n"
        "  }",
        "  // Skip password page for open networks OR networks with saved System/REC credentials!\n"
        "  if (network.security == gui2_backend::wifi_security::OPEN) {\n"
        "    wifi_start(wifi_job::CONNECT,\n"
        "               wifi->start_connect(network.ssid, network.security, std::string()));\n"
        "    return;\n"
        "  }\n"
        "  if (network.has_saved_cred) {\n"
        "    wifi_start(wifi_job::CONNECT,\n"
        "               wifi->start_connect_saved(network.ssid, network.security));\n"
        "    return;\n"
        "  }",
        "wifi->start_connect_saved",
        "gui2.cpp direct passwordless connect for saved System/REC Wi-Fi networks",
    )
    replace_once(
        g2,
        "  if (*action == gui2_shell::navigation_action::LOG) {\n"
        "    if (page_router.current() != page_kind::CONSOLE)\n"
        "      navigate_to(page_kind::CONSOLE, nullptr, navigation_transition(page_kind::CONSOLE));\n"
        "    return;\n"
        "  }",
        "  if (*action == gui2_shell::navigation_action::LOG) {\n"
        "    if (page_router.current() != page_kind::CONSOLE)\n"
        "      navigate_to(page_kind::CONSOLE, nullptr, navigation_transition(page_kind::CONSOLE));\n"
        "    return;\n"
        "  }\n\n"
        "  if (*action == gui2_shell::navigation_action::ABOUT) {\n"
        "    if (page_router.current() != page_kind::GUGU_ABOUT)\n"
        "      navigate_to(page_kind::GUGU_ABOUT, nullptr, page_transition::PUSH);\n"
        "    return;\n"
        "  }",
        "*action == gui2_shell::navigation_action::ABOUT",
        "gui2.cpp bottom nav About click handler",
    )
    replace_once(
        g2,
        "enum class quick_action {\n  SCREENSHOT,\n  SCREEN_OFF,\n  RECORDING,\n};",
        "enum class quick_action {\n  WIFI,\n  SCREENSHOT,\n  SCREEN_OFF,\n  RECORDING,\n};\n"
        "static constexpr quick_action wifi_quick_action = quick_action::WIFI;",
        "wifi_quick_action",
        "gui2.cpp quick_action::WIFI",
    )
    replace_once(
        g2,
        "  if (*action == quick_action::SCREENSHOT) {",
        "  if (*action == quick_action::WIFI) {\n"
        "    close_quick_menu();\n"
        "    navigate_to(page_kind::WIFI, nullptr, page_transition::PUSH);\n"
        "    return;\n"
        "  }\n\n"
        "  if (*action == quick_action::SCREENSHOT) {",
        "if (*action == quick_action::WIFI)",
        "gui2.cpp quick panel Wi-Fi click handler",
    )
    replace_once(
        g2,
        "  gui2_shell::quick_action_item entries[3];\n"
        "  int action_count = 0;\n"
        "  entries[action_count++] = { &kGui2IconScrShot, strings().screenshot, &screenshot_action };",
        "  gui2_shell::quick_action_item entries[4];\n"
        "  int action_count = 0;\n"
        "  if (wifi != nullptr && wifi->available())\n"
        "    entries[action_count++] = { &kGui2IconWifi, strings().wifi_title, &wifi_quick_action };\n"
        "  entries[action_count++] = { &kGui2IconScrShot, strings().screenshot, &screenshot_action };",
        "&wifi_quick_action",
        "gui2.cpp add Wi-Fi tile to Quick Panel",
    )
    replace_once(
        g2,
        "  options.warning_text = no_os ? strings().no_os_warning : nullptr;",
        "  gugu_reboot_avb_warning.clear();\n"
        "  const bool avb_reboot_risk = page_state.reboot.target_selected &&\n"
        "      page_state.reboot.selected_target == gui2_backend::reboot_target::SYSTEM &&\n"
        "      !gugu_svc.check_active_slot_reboot_safe_cached(&gugu_reboot_avb_warning);\n"
        "  options.warning_text = avb_reboot_risk ? gugu_reboot_avb_warning.c_str()\n"
        "                                         : (no_os ? strings().no_os_warning : nullptr);",
        "const bool avb_reboot_risk =",
        "gui2.cpp Reboot page AVB Red-State pre-check warning",
    )
    replace_once(
        g2,
        "  else if (*target == settings_target::WIFI)",
        "  else if (*target == settings_target::GUGU_MODULES) {\n"
        "    gugu_svc.start_refresh_modules_async();\n"
        "    navigate_to(page_kind::GUGU_MODULES);\n"
        "  }\n"
        "  else if (*target == settings_target::GUGU_PACK_PARTS) {\n"
        "    navigate_to(page_kind::GUGU_PACK, nullptr, page_transition::PUSH);\n"
        "  }\n"
        "  else if (*target == settings_target::GUGU_GRAB_LOGS) {\n"
        "    std::string out;\n"
        "    FILE* fp = popen(\"/system/bin/sh /system/bin/gugu_grab_logs.sh 2>&1\", \"r\");\n"
        "    if (fp != nullptr) {\n"
        "      char buf[256];\n"
        "      while (fgets(buf, sizeof(buf), fp) != nullptr) out += buf;\n"
        "      pclose(fp);\n"
        "    }\n"
        "    gui2_console::write_raw(gui2_console::severity::highlight,\n"
        "                            \"[Gugu-YARP 开发者日志] \" + (out.empty() ? \"已完成抓取\" : out));\n"
        "    navigate_to(page_kind::CONSOLE, nullptr, page_transition::PUSH);\n"
        "  }\n"
        "  else if (*target == settings_target::WIFI)",
        "else if (*target == settings_target::GUGU_GRAB_LOGS)",
        "gui2.cpp Advanced -> Modules & Developer Crash Log Grabber navigation",
    )
    replace_once(
        g2,
        """static void install_confirmed(void*) {
  if (install == nullptr) return;
  bool started = false;
  if (page_state.install_image) {
    if (!page_state.install_target_mount.empty())
      started = install->start_image(page_state.install_selection,
                                     page_state.install_target_mount,
                                     page_state.install_both_slots);
  } else if (!page_state.install_queue.empty()) {""",
        """static void install_confirmed(void*) {
  if (install == nullptr) return;
  bool started = false;
  if (page_state.install_image) {
    if (!page_state.install_target_mount.empty()) {
      std::string flash_path = page_state.install_selection;
      std::string synced_vbmeta;
      if (gugu_install_avb_applicable) {
        if (!gugu_install_avb_safe && page_state.install_avb_auto_sign) {
          std::string err;
          if (!gugu_svc.sign_image_for_flash(page_state.install_selection,
                                             page_state.install_target_mount,
                                             page_state.install_avb_chained, &flash_path,
                                             &synced_vbmeta, &err)) {
            gui2_console::write_raw(gui2_console::severity::error,
                                    "Gugu-YARP AVB Sign FAILED (blocked flash): " + err);
            page_state.install_confirm.reset();
            return;
          }
          gui2_console::write_raw(gui2_console::severity::highlight,
                                  "Gugu-YARP: Auto AVB-signed image before flashing -> " +
                                      flash_path);
          if (!synced_vbmeta.empty()) {
            std::string verr;
            if (!gugu_svc.flash_vbmeta_if_updated(synced_vbmeta, &verr)) {
              gui2_console::write_raw(gui2_console::severity::error,
                                      "Gugu-YARP vbmeta sync FAILED: " + verr);
              page_state.install_confirm.reset();
              return;
            }
            gui2_console::write_raw(gui2_console::severity::highlight,
                                    "Gugu-YARP: Synced vbmeta descriptor cleanly.");
          }
        } else if (!gugu_install_avb_safe && page_state.gugu_avb_block_unsafe) {
          gui2_console::write_raw(
              gui2_console::severity::error,
              "BLOCKED BY GUGU-YARP AVB GUARD: Image would cause Locked-BL RED STATE!");
          page_state.install_confirm.reset();
          return;
        }
      }
      started = install->start_image(flash_path, page_state.install_target_mount,
                                     page_state.install_both_slots);
    }
  } else if (!page_state.install_queue.empty()) {""",
        "BLOCKED BY GUGU-YARP AVB GUARD",
        "gui2.cpp install_confirmed Pre-Flash AVB Sign & Red-State Interlock",
    )
    replace_once(
        g2,
        """  if (page_state.install_image) {
    // flashimage_confirm: tw_is_slot_part and tw_has_boot_slots, over
    // tw_flash_both_slots.
    page_state.install_both_slots = flag("tw_flash_both_slots", 0) != 0;
    for (const auto& target : install_targets)
      if (target.mount_point == page_state.install_target_mount && target.slot_partition &&
          flag("tw_has_boot_slots", 0) != 0)
        add(text.install_both_slots, "tw_flash_both_slots", page_state.install_both_slots);
    return;
  }""",
        """  if (page_state.install_image) {
    page_state.install_both_slots = flag("tw_flash_both_slots", 0) != 0;
    for (const auto& target : install_targets)
      if (target.mount_point == page_state.install_target_mount && target.slot_partition &&
          flag("tw_has_boot_slots", 0) != 0)
        add(text.install_both_slots, "tw_flash_both_slots", page_state.install_both_slots);
    if (gugu_install_avb_applicable) {
      page_state.install_avb_auto_sign = flag("tw_gugu_avb_auto_sign", 1) != 0;
      page_state.install_avb_chained = flag("tw_gugu_avb_chained", 0) != 0;
      add(text.gugu_install_auto_sign, "tw_gugu_avb_auto_sign", page_state.install_avb_auto_sign);
      add(text.gugu_install_chained_mode, "tw_gugu_avb_chained", page_state.install_avb_chained);
    }
    return;
  }""",
        "tw_gugu_avb_auto_sign",
        "gui2.cpp install_confirm AVB checkboxes",
    )
    replace_once(
        g2,
        """  item.value = wanted;
  if (page_state.install_image) page_state.install_both_slots = wanted;""",
        """  item.value = wanted;
  if (page_state.install_image) {
    if (std::strcmp(item.key, "tw_flash_both_slots") == 0)
      page_state.install_both_slots = wanted;
    else if (std::strcmp(item.key, "tw_gugu_avb_auto_sign") == 0)
      page_state.install_avb_auto_sign = wanted;
    else if (std::strcmp(item.key, "tw_gugu_avb_chained") == 0)
      page_state.install_avb_chained = wanted;
  }""",
        'std::strcmp(item.key, "tw_gugu_avb_chained") == 0',
        "gui2.cpp install_option_event_cb handle AVB keys",
    )
    replace_once(
        g2,
        "  rebuild_install_options();",
        "  gugu_install_avb_applicable = false;\n"
        "  gugu_install_avb_safe = true;\n"
        "  gugu_install_avb_text.clear();\n"
        "  if (page_state.install_image && !page_state.install_target_mount.empty()) {\n"
        "    auto pf = gugu_svc.preflight_image(page_state.install_selection,\n"
        "                                       page_state.install_target_mount);\n"
        "    gugu_install_avb_applicable = pf.applicable;\n"
        "    gugu_install_avb_safe = pf.safe;\n"
        "    gugu_install_avb_text = pf.verdict_text;\n"
        "    if (pf.applicable && settings != nullptr && settings->get_string(\"tw_gugu_avb_chained\", \"\").empty())\n"
        "      settings->set_persistent(\"tw_gugu_avb_chained\", pf.chained_recommended ? \"1\" : \"0\");\n"
        "  }\n"
        "  rebuild_install_options();",
        "gugu_svc.preflight_image",
        "gui2.cpp run preflight_image on show_install_confirm_page",
    )
    replace_once(
        g2,
        "  options.press_guard_callback = press_cancel_guard_cb;\n"
        "  gui2_pages::build_install_confirm_page(options);",
        "  options.press_guard_callback = press_cancel_guard_cb;\n"
        "  options.avb_guard_text =\n"
        "      gugu_install_avb_applicable ? gugu_install_avb_text.c_str() : nullptr;\n"
        "  options.avb_guard_safe = gugu_install_avb_safe;\n"
        "  gui2_pages::build_install_confirm_page(options);",
        "options.avb_guard_safe",
        "gui2.cpp pass AVB pre-flash guard card to install_confirm_page",
    )

    gugu_page_impls = """
// ---- Gugu-YARP Pages (AVB, 9008->ZIP, GitHub Patcher, Y700 SN Rescue, Modules) ----
static constexpr int kGuguModeValues[2] = {0, 1};
static constexpr int kGuguAvbTabValues[2] = {0, 1};
static constexpr int kGuguAvbPartValues[8] = {0, 1, 2, 3, 4, 5, 6, 7};
static constexpr int kGuguAvbSchemeValues[4] = {0, 1, 2, 3};
static constexpr int kGuguMirrorValues[3] = {0, 1, 2};
static constexpr int kGuguSnEditionValues[2] = {0, 1};
static constexpr int kGuguSnGenModeValues[2] = {0, 1};
static constexpr int kGuguPackPartValues[9] = {0, 1, 2, 3, 4, 5, 6, 7, 8};
static constexpr int kGuguPackPresetValues[4] = {0, 1, 2, 3};

static void home_hero_avb_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  page_state.gugu_avb_tab = 1;  // Hero live status pill jumps directly to 实时状态 folder
  gugu_svc.start_refresh_avb_async(false);
  navigate_to(page_kind::GUGU_AVB, nullptr, page_transition::PUSH);
}

static void home_hero_wifi_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  navigate_to(page_kind::WIFI, nullptr, page_transition::PUSH);
}

static void home_hero_sn_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  gugu_svc.start_refresh_sn_async(false);
  navigate_to(page_kind::GUGU_SN, nullptr, page_transition::PUSH);
}

static void home_pack_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  navigate_to(page_kind::GUGU_PACK, nullptr, page_transition::PUSH);
}

static void home_about_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  navigate_to(page_kind::GUGU_ABOUT, nullptr, page_transition::PUSH);
}

static void home_battery_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  navigate_to(page_kind::GUGU_BATTERY, nullptr, page_transition::PUSH);
}

static void gugu_avb_tab_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  const auto* val = static_cast<const int*>(lv_event_get_user_data(event));
  if (val == nullptr) return;
  page_state.gugu_avb_tab = (*val == 1) ? 1 : 0;
  if (page_state.gugu_avb_tab == 1 && !gugu_svc.avb_loaded()) {
    gugu_svc.start_refresh_avb_async(false);
  }
  navigate_to(page_kind::GUGU_AVB, nullptr, page_transition::REPLACE);
}

static void gugu_avb_manual_part_toggle_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  const auto* val = static_cast<const int*>(lv_event_get_user_data(event));
  if (val == nullptr || *val < 0 || *val >= 8) return;
  const uint32_t next_mask = page_state.gugu_avb_part_mask ^ (1u << static_cast<unsigned>(*val));
  if (next_mask == 0) return;  // Keep at least 1 partition selected
  page_state.gugu_avb_part_mask = next_mask;
  // Auto-switch signing scheme immediately when partition selection changes!
  page_state.gugu_avb_manual_scheme = gui2_pages::gugu_avb_auto_scheme_for_mask(next_mask);
  navigate_to(page_kind::GUGU_AVB, nullptr, page_transition::REPLACE);
}

static void gugu_avb_manual_pick_file_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  const auto* val = static_cast<const int*>(lv_event_get_user_data(event));
  if (val == nullptr || *val < 0 || *val >= 8) return;
  page_state.gugu_avb_pick_part = *val;
  page_state.gugu_patch_picking_img = false;
  page_state.gugu_edl_picking_pkg = false;
  page_state.install_repack = false;
  navigate_to(page_kind::INSTALL, nullptr, page_transition::PUSH);
}

static void gugu_avb_manual_toggle_device_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  const auto* val = static_cast<const int*>(lv_event_get_user_data(event));
  if (val == nullptr || *val < 0 || *val >= 8) return;
  page_state.gugu_avb_use_dev[*val] = !page_state.gugu_avb_use_dev[*val];
  navigate_to(page_kind::GUGU_AVB, nullptr, page_transition::REPLACE);
}

static void gugu_avb_manual_scheme_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  const auto* val = static_cast<const int*>(lv_event_get_user_data(event));
  if (val == nullptr || !gui2_pages::gugu_avb_scheme_enabled(page_state.gugu_avb_part_mask, *val))
    return;
  page_state.gugu_avb_manual_scheme = *val;
  navigate_to(page_kind::GUGU_AVB, nullptr, page_transition::REPLACE);
}

static gui2_backend::gugu_manual_avb_request make_manual_avb_req(bool flash) {
  gui2_backend::gugu_manual_avb_request req;
  req.part_mask = page_state.gugu_avb_part_mask;
  req.use_device = page_state.gugu_avb_use_dev;
  req.part_imgs = page_state.gugu_avb_part_imgs;
  req.scheme = page_state.gugu_avb_manual_scheme;
  req.flash_to_device = flash;
  return req;
}

static void gugu_avb_manual_export_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  gugu_svc.start_manual_avb_sign(make_manual_avb_req(false));
  navigate_to(page_kind::GUGU_AVB, nullptr, page_transition::REPLACE);
}

static void gugu_avb_manual_flash_confirmed_cb(lv_event_t*) {
  gugu_svc.start_flash_last_signed();
  navigate_to(page_kind::GUGU_AVB, nullptr, page_transition::REPLACE);
}

static void gugu_avb_manual_flash_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  const auto art = gugu_svc.last_signed_artifact();
  if (!art.valid) return;
  static std::string flash_body;
  static std::string flash_note;
  flash_body = "即将直接刷入本机分区：" + art.summary_targets + "\\n签名模式：" + art.scheme_desc +
               " · " + art.verify_detail + "\\n刷前将自动备份原分区，5 秒倒计时结束后才可解锁确认！";
  flash_note = "已保存副本目录：" + art.out_dir;
  gui2_pages::gugu_danger_confirm_options dopts;
  dopts.metrics = &ui;
  dopts.title = "高危操作确认：直接刷入已签名镜像";
  dopts.body = flash_body.c_str();
  dopts.backup_note = flash_note.c_str();
  dopts.cancel_text = "取消";
  dopts.confirm_text = "确认刷入本机";
  dopts.countdown_seconds = 5;
  dopts.confirm_callback = gugu_avb_manual_flash_confirmed_cb;
  dopts.press_guard_callback = press_cancel_guard_cb;
  gui2_pages::show_gugu_danger_confirm(dopts);
}

static void gugu_avb_mode_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  const auto* val = static_cast<const int*>(lv_event_get_user_data(event));
  if (val == nullptr) return;
  page_state.gugu_avb_chained = (*val == 1);
  if (settings != nullptr) {
    settings->set_persistent("tw_gugu_avb_chained", page_state.gugu_avb_chained ? "1" : "0");
    settings->flush();
  }
  navigate_to(page_kind::GUGU_AVB, nullptr, page_transition::REPLACE);
}

static void gugu_avb_block_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_VALUE_CHANGED) return;
  lv_obj_t* toggle = static_cast<lv_obj_t*>(lv_event_get_target(event));
  page_state.gugu_avb_block_unsafe = toggle != nullptr && lv_obj_has_state(toggle, LV_STATE_CHECKED);
  if (settings != nullptr) {
    settings->set_persistent("tw_gugu_avb_block_unsafe",
                             page_state.gugu_avb_block_unsafe ? "1" : "0");
    settings->flush();
  }
}

static void gugu_avb_autosign_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_VALUE_CHANGED) return;
  lv_obj_t* toggle = static_cast<lv_obj_t*>(lv_event_get_target(event));
  page_state.gugu_avb_auto_sign = toggle != nullptr && lv_obj_has_state(toggle, LV_STATE_CHECKED);
  if (settings != nullptr) {
    settings->set_persistent("tw_gugu_avb_auto_sign", page_state.gugu_avb_auto_sign ? "1" : "0");
    settings->flush();
  }
}

static void gugu_avb_refresh_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  gugu_svc.start_refresh_avb_async(true);
  navigate_to(page_kind::GUGU_AVB, nullptr, page_transition::REPLACE);
}

static void gugu_avb_sign_part_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  const auto* idx = static_cast<const int*>(lv_event_get_user_data(event));
  if (idx == nullptr || *idx < 0) return;
  // NEVER instant-flash on partition card tap! Safely jump to 分区签名 with that partition
  // pre-selected in AOSP Standard (topology-safe) mode, requiring export + 5s confirm to flash.
  // kAvbParts order: 0=vbmeta, 1=boot, 2=init_boot, 3=vendor_boot, 4=dtbo, 5=recovery, 6=vbmeta_system
  static constexpr int kRowToManualPart[7] = {5, 0, 1, 2, 3, 4, 6};
  const int pidx = (*idx < 7) ? kRowToManualPart[*idx] : 1;
  page_state.gugu_avb_part_mask = (1u << static_cast<unsigned>(pidx));
  page_state.gugu_avb_use_dev[pidx] = true;
  page_state.gugu_avb_use_dev[5] = true;
  page_state.gugu_avb_manual_scheme =
      gui2_pages::gugu_avb_auto_scheme_for_mask(page_state.gugu_avb_part_mask);
  page_state.gugu_avb_tab = 0;
  navigate_to(page_kind::GUGU_AVB, nullptr, page_transition::REPLACE);
}

static void gugu_avb_sign_all_confirmed_cb(lv_event_t*) {
  gugu_svc.start_resign_all_risky(page_state.gugu_avb_chained);
  navigate_to(page_kind::GUGU_AVB, nullptr, page_transition::REPLACE);
}

static void gugu_avb_sign_all_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  gui2_pages::gugu_danger_confirm_options dopts;
  dopts.metrics = &ui;
  dopts.title = "高危操作确认：一键修复异常分区";
  dopts.body =
      "仅对当前校验异常的分区按本机原有 AVB 拓扑（boot/recovery 链式、init_boot/vendor_boot/dtbo 非链）重新签名并校验回读。\\n"
      "已显示 SAFE 的正常分区不会改动，请确认 5 秒倒计时后执行！";
  dopts.backup_note = "安全拦截：严禁破坏现有链式槽位或新增 >3 槽位，确保免解 BL 不爆红";
  dopts.cancel_text = "取消";
  dopts.confirm_text = "确认修复异常分区";
  dopts.countdown_seconds = 5;
  dopts.confirm_callback = gugu_avb_sign_all_confirmed_cb;
  dopts.press_guard_callback = press_cancel_guard_cb;
  gui2_pages::show_gugu_danger_confirm(dopts);
}

static void gugu_avb_migrate_a17_confirmed_cb(lv_event_t*) {
  gugu_svc.start_migrate_a17_vbmeta();
  navigate_to(page_kind::GUGU_AVB, nullptr, page_transition::REPLACE);
}

static void gugu_avb_migrate_a17_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  gui2_pages::gugu_danger_confirm_options dopts;
  dopts.metrics = &ui;
  dopts.title = "高危操作确认：A17/358 迁移 init_boot";
  dopts.body =
      "仅适用于 ZUX A17 / A16-358 且已刷回旧版兼容 ABL 的设备。\\n"
      "将剥离 vbmeta_system 中的 init_boot 描述符并迁入 vbmeta。请确认 5 秒后执行！";
  dopts.backup_note = "非 A17/358 布局请勿点击，以免无谓改动 vbmeta_system";
  dopts.cancel_text = "取消";
  dopts.confirm_text = "确认执行迁移";
  dopts.countdown_seconds = 5;
  dopts.confirm_callback = gugu_avb_migrate_a17_confirmed_cb;
  dopts.press_guard_callback = press_cancel_guard_cb;
  gui2_pages::show_gugu_danger_confirm(dopts);
}

static void gugu_avb_arb_sync_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  gugu_svc.start_arb_sync_resign();
  navigate_to(page_kind::GUGU_AVB, nullptr, page_transition::REPLACE);
}

static void show_gugu_avb_page(page_transition transition) {
  create_page_scaffold(page_kind::GUGU_AVB, false, strings().gugu_avb_title, "", 0, transition);
  if (settings != nullptr) {
    page_state.gugu_avb_chained = settings->get_int("tw_gugu_avb_chained", 0) != 0;
    page_state.gugu_avb_block_unsafe = settings->get_int("tw_gugu_avb_block_unsafe", 1) != 0;
    page_state.gugu_avb_auto_sign = settings->get_int("tw_gugu_avb_auto_sign", 1) != 0;
  }
  auto rows = gugu_svc.avb_rows();
  if (!gugu_svc.avb_loaded()) {
    gugu_svc.start_refresh_avb_async(false);
  }
  bool err = false;
  bool abl_ok = true;
  gui2_pages::gugu_avb_page_options opt;
  opt.content = main_content;
  opt.metrics = &ui;
  opt.strings = &strings();
  opt.active_tab = page_state.gugu_avb_tab;
  opt.tab_callback = gugu_avb_tab_cb;
  opt.tab_values = kGuguAvbTabValues;
  opt.slot_label = "拯救者 Y700 四代 (TB322FC) · 槽位 " +
                   std::string(gugu_svc.active_slot_suffix() == "_b" ? "B" : "A");
  opt.slot_suffix = gugu_svc.active_slot_suffix();
  opt.key_summary = "内置免解 BL 密钥: AOSP testkey_rsa4096 (SHA1: 2597c218...7011)";
  opt.manual_part_mask = page_state.gugu_avb_part_mask;
  opt.manual_use_device = page_state.gugu_avb_use_dev;
  opt.manual_part_imgs = page_state.gugu_avb_part_imgs;
  opt.manual_scheme = page_state.gugu_avb_manual_scheme;
  {
    const auto art = gugu_svc.last_signed_artifact();
    opt.has_signed_output = art.valid;
    if (art.valid) {
      opt.signed_output_title =
          "已签就绪：" + art.summary_targets + " (" + art.scheme_desc + ")";
      opt.signed_output_detail =
          "校验结果：" + art.verify_detail + "\\n输出目录：" + art.out_dir;
    }
  }
  opt.manual_part_toggle_callback = gugu_avb_manual_part_toggle_cb;
  opt.manual_part_values = kGuguAvbPartValues;
  opt.manual_pick_file_callback = gugu_avb_manual_pick_file_cb;
  opt.manual_toggle_device_callback = gugu_avb_manual_toggle_device_cb;
  opt.manual_scheme_callback = gugu_avb_manual_scheme_cb;
  opt.manual_scheme_values = kGuguAvbSchemeValues;
  opt.manual_export_callback = gugu_avb_manual_export_cb;
  opt.manual_flash_callback = gugu_avb_manual_flash_cb;
  opt.chained_mode = page_state.gugu_avb_chained;
  opt.block_unsafe = page_state.gugu_avb_block_unsafe;
  opt.auto_sign_on_flash = page_state.gugu_avb_auto_sign;
  opt.busy = gugu_svc.is_busy() ||
             (page_state.gugu_avb_tab == 1 && !gugu_svc.avb_loaded() && gugu_svc.is_bg_busy());
  opt.status_banner = gugu_svc.avb_banner(&err);
  if (opt.status_banner.empty() && page_state.gugu_avb_tab == 1 && !gugu_svc.avb_loaded()) {
    opt.status_banner = "正在后台校验当前槽位 7 个关键分区 AVB 签名...";
    err = false;
  }
  opt.status_is_error = err;
  opt.abl_summary = gugu_svc.avb_abl_summary(&abl_ok);
  opt.abl_compatible = abl_ok;
  opt.a17_vbmeta_system_detected = gugu_svc.avb_a17_layout_detected();
  opt.arb_summary = gugu_svc.avb_arb_summary();
  opt.partitions = std::move(rows);
  opt.mode_callback = gugu_avb_mode_cb;
  opt.mode_values = kGuguModeValues;
  opt.block_unsafe_callback = gugu_avb_block_cb;
  opt.auto_sign_callback = gugu_avb_autosign_cb;
  opt.refresh_callback = gugu_avb_refresh_cb;
  opt.sign_part_callback = gugu_avb_sign_part_cb;
  opt.sign_part_indices = row_indices(opt.partitions.size());
  opt.sign_all_callback = gugu_avb_sign_all_cb;
  opt.migrate_a17_callback = gugu_avb_migrate_a17_cb;
  opt.arb_sync_callback = gugu_avb_arb_sync_cb;
  opt.press_guard_callback = press_cancel_guard_cb;
  gui2_pages::build_gugu_avb_page(opt);
}

static void gugu_edl_pkg_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  const auto* idx = static_cast<const int*>(lv_event_get_user_data(event));
  if (idx == nullptr) return;
  page_state.gugu_edl_pkg = *idx;
  navigate_to(page_kind::GUGU_EDL, nullptr, page_transition::REPLACE);
}

static void gugu_edl_auto_avb_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_VALUE_CHANGED) return;
  lv_obj_t* t = static_cast<lv_obj_t*>(lv_event_get_target(event));
  page_state.gugu_edl_auto_avb = t != nullptr && lv_obj_has_state(t, LV_STATE_CHECKED);
}

static void gugu_edl_fw_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_VALUE_CHANGED) return;
  lv_obj_t* t = static_cast<lv_obj_t*>(lv_event_get_target(event));
  page_state.gugu_edl_include_fw = t != nullptr && lv_obj_has_state(t, LV_STATE_CHECKED);
}

static void gugu_edl_both_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_VALUE_CHANGED) return;
  lv_obj_t* t = static_cast<lv_obj_t*>(lv_event_get_target(event));
  page_state.gugu_edl_both_slots = t != nullptr && lv_obj_has_state(t, LV_STATE_CHECKED);
}

static void gugu_edl_replace_rec_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_VALUE_CHANGED) return;
  lv_obj_t* t = static_cast<lv_obj_t*>(lv_event_get_target(event));
  page_state.gugu_edl_replace_rec_gugu = t != nullptr && lv_obj_has_state(t, LV_STATE_CHECKED);
}

static void gugu_edl_protect_rec_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_VALUE_CHANGED) return;
  lv_obj_t* t = static_cast<lv_obj_t*>(lv_event_get_target(event));
  page_state.gugu_edl_protect_rec = t != nullptr && lv_obj_has_state(t, LV_STATE_CHECKED);
}

static void gugu_edl_auto_reflash_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_VALUE_CHANGED) return;
  lv_obj_t* t = static_cast<lv_obj_t*>(lv_event_get_target(event));
  page_state.gugu_edl_auto_reflash_gugu = t != nullptr && lv_obj_has_state(t, LV_STATE_CHECKED);
}

static void gugu_edl_convert_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  gugu_svc.start_edl_convert(page_state.gugu_edl_pkg, page_state.gugu_edl_include_fw,
                             page_state.gugu_edl_include_rec, page_state.gugu_edl_replace_rec_gugu,
                             page_state.gugu_edl_both_slots, page_state.gugu_edl_auto_avb,
                             page_state.gugu_avb_chained);
  navigate_to(page_kind::GUGU_EDL, nullptr, page_transition::REPLACE);
}

static void gugu_edl_direct_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  gugu_svc.start_edl_direct_flash(page_state.gugu_edl_pkg, page_state.gugu_edl_include_fw,
                                  page_state.gugu_edl_protect_rec,
                                  page_state.gugu_edl_auto_reflash_gugu,
                                  page_state.gugu_edl_both_slots, page_state.gugu_edl_auto_avb,
                                  page_state.gugu_avb_chained);
  navigate_to(page_kind::GUGU_EDL, nullptr, page_transition::REPLACE);
}

static void gugu_edl_scan_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  gugu_svc.start_refresh_edl_async(true);
  navigate_to(page_kind::GUGU_EDL, nullptr, page_transition::REPLACE);
}

static void gugu_edl_pick_custom_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  page_state.gugu_edl_picking_pkg = true;
  page_state.gugu_patch_picking_img = false;
  page_state.install_repack = false;
  navigate_to(page_kind::INSTALL, nullptr, page_transition::PUSH);
}

static void show_gugu_edl_page(page_transition transition) {
  create_page_scaffold(page_kind::GUGU_EDL, false, strings().gugu_edl_title, "", 0, transition);
  if (!gugu_svc.edl_loaded()) gugu_svc.start_refresh_edl_async(false);
  bool err = false;
  gui2_pages::gugu_edl_page_options opt;
  opt.content = main_content;
  opt.metrics = &ui;
  opt.strings = &strings();
  opt.packages = gugu_svc.edl_packages();
  opt.selected_pkg = page_state.gugu_edl_pkg;
  opt.include_firmware = page_state.gugu_edl_include_fw;
  opt.include_recovery = page_state.gugu_edl_include_rec;
  opt.replace_rec_with_gugu = page_state.gugu_edl_replace_rec_gugu;
  opt.protect_keep_gugu_rec = page_state.gugu_edl_protect_rec;
  opt.auto_reflash_gugu_after = page_state.gugu_edl_auto_reflash_gugu;
  opt.flash_both_slots = page_state.gugu_edl_both_slots;
  opt.auto_avb_sign = page_state.gugu_edl_auto_avb;
  opt.busy = gugu_svc.is_busy() || gugu_svc.is_bg_busy();
  opt.status_banner = gugu_svc.edl_banner(&err);
  opt.status_is_error = err;
  opt.log_lines = gugu_svc.edl_logs();
  opt.pkg_indices = row_indices(opt.packages.size());
  opt.pkg_callback = gugu_edl_pkg_cb;
  opt.scan_callback = gugu_edl_scan_cb;
  opt.pick_custom_callback = gugu_edl_pick_custom_cb;
  opt.auto_avb_callback = gugu_edl_auto_avb_cb;
  opt.include_fw_callback = gugu_edl_fw_cb;
  opt.replace_rec_gugu_callback = gugu_edl_replace_rec_cb;
  opt.protect_rec_callback = gugu_edl_protect_rec_cb;
  opt.auto_reflash_gugu_callback = gugu_edl_auto_reflash_cb;
  opt.both_slots_callback = gugu_edl_both_cb;
  opt.convert_zip_callback = gugu_edl_convert_cb;
  opt.direct_flash_callback = gugu_edl_direct_cb;
  opt.press_guard_callback = press_cancel_guard_cb;
  gui2_pages::build_gugu_edl_page(opt);
}

static void gugu_pack_part_toggle_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  const auto* idx = static_cast<const int*>(lv_event_get_user_data(event));
  if (idx == nullptr || *idx < 0 || *idx >= static_cast<int>(gui2_pages::kPackablePartCount))
    return;
  page_state.gugu_pack_part_mask ^= (1u << static_cast<unsigned>(*idx));
  navigate_to(page_kind::GUGU_PACK, nullptr, page_transition::REPLACE);
}

static void gugu_pack_autofix_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_VALUE_CHANGED) return;
  lv_obj_t* t = static_cast<lv_obj_t*>(lv_event_get_target(event));
  page_state.gugu_pack_auto_fix = t != nullptr && lv_obj_has_state(t, LV_STATE_CHECKED);
}

static void gugu_pack_both_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_VALUE_CHANGED) return;
  lv_obj_t* t = static_cast<lv_obj_t*>(lv_event_get_target(event));
  page_state.gugu_pack_both_slots = t != nullptr && lv_obj_has_state(t, LV_STATE_CHECKED);
}

static void gugu_pack_preset_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  const auto* idx = static_cast<const int*>(lv_event_get_user_data(event));
  if (idx == nullptr) return;
  gugu_svc.start_pack_preset(*idx, page_state.gugu_pack_both_slots, page_state.gugu_pack_auto_fix,
                             page_state.gugu_avb_chained);
  navigate_to(page_kind::GUGU_PACK, nullptr, page_transition::REPLACE);
}

static void gugu_pack_custom_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  std::vector<std::string> parts;
  for (size_t i = 0; i < gui2_pages::kPackablePartCount; ++i) {
    if ((page_state.gugu_pack_part_mask & (1u << i)) != 0)
      parts.emplace_back(gui2_pages::kPackableParts[i]);
  }
  gugu_svc.start_pack_partitions(parts, "custom_" + std::to_string(parts.size()) + "parts",
                                 page_state.gugu_pack_both_slots, page_state.gugu_pack_auto_fix,
                                 page_state.gugu_avb_chained);
  navigate_to(page_kind::GUGU_PACK, nullptr, page_transition::REPLACE);
}

static void show_gugu_pack_page(page_transition transition) {
  create_page_scaffold(page_kind::GUGU_PACK, false, "制作分区卡刷包", "", 0, transition);
  bool err = false;
  gui2_pages::gugu_pack_page_options opt;
  opt.content = main_content;
  opt.metrics = &ui;
  opt.strings = &strings();
  opt.slot_label = "本机分区卡刷包制作 · 当前槽位 " +
                   std::string(gugu_svc.active_slot_suffix() == "_b" ? "B" : "A");
  opt.pack_part_mask = page_state.gugu_pack_part_mask;
  opt.pack_auto_fix_avb = page_state.gugu_pack_auto_fix;
  opt.flash_both_slots = page_state.gugu_pack_both_slots;
  opt.busy = gugu_svc.is_busy();
  opt.status_banner = gugu_svc.pack_banner(&err);
  opt.status_is_error = err;
  opt.avb_warnings = gugu_svc.pack_avb_warnings();
  opt.log_lines = gugu_svc.pack_logs();
  opt.pack_part_indices = kGuguPackPartValues;
  opt.pack_preset_indices = kGuguPackPresetValues;
  opt.pack_part_toggle_callback = gugu_pack_part_toggle_cb;
  opt.pack_preset_callback = gugu_pack_preset_cb;
  opt.pack_custom_callback = gugu_pack_custom_cb;
  opt.pack_auto_fix_callback = gugu_pack_autofix_cb;
  opt.both_slots_callback = gugu_pack_both_cb;
  opt.press_guard_callback = press_cancel_guard_cb;
  gui2_pages::build_gugu_pack_page(opt);
}

static void gugu_patch_repo_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  const auto* idx = static_cast<const int*>(lv_event_get_user_data(event));
  if (idx == nullptr) return;
  page_state.gugu_patch_repo = *idx;
  // Auto-switch AVB signing mode per TB322FC topology: boot (AK3/APatch)=Chained, init_boot=Non-Chained!
  page_state.gugu_patch_chained = (*idx == 4 || *idx == 5);
  navigate_to(page_kind::GUGU_PATCH, nullptr, page_transition::REPLACE);
}

static void gugu_patch_mirror_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  const auto* val = static_cast<const int*>(lv_event_get_user_data(event));
  if (val == nullptr) return;
  page_state.gugu_patch_mirror = *val;
  navigate_to(page_kind::GUGU_PATCH, nullptr, page_transition::REPLACE);
}

static void gugu_patch_mode_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  const auto* val = static_cast<const int*>(lv_event_get_user_data(event));
  if (val == nullptr) return;
  page_state.gugu_patch_chained = (*val == 1);
  navigate_to(page_kind::GUGU_PATCH, nullptr, page_transition::REPLACE);
}

static void gugu_patch_check_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  gugu_svc.start_check_latest(page_state.gugu_patch_repo, page_state.gugu_patch_mirror);
  navigate_to(page_kind::GUGU_PATCH, nullptr, page_transition::REPLACE);
}

static void gugu_patch_source_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  const auto* val = static_cast<const int*>(lv_event_get_user_data(event));
  if (val == nullptr) return;
  page_state.gugu_patch_source_mode = *val;
  navigate_to(page_kind::GUGU_PATCH, nullptr, page_transition::REPLACE);
}

static void gugu_patch_pick_img_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  page_state.gugu_patch_picking_img = true;
  page_state.install_repack = false;
  navigate_to(page_kind::INSTALL, nullptr, page_transition::PUSH);
}

static void gugu_patch_run_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  const std::string custom_src =
      (page_state.gugu_patch_source_mode == 1) ? page_state.gugu_patch_custom_img : "";
  gugu_svc.start_patch_and_sign(page_state.gugu_patch_repo, page_state.gugu_patch_mirror,
                                page_state.gugu_patch_chained, custom_src);
  navigate_to(page_kind::GUGU_PATCH, nullptr, page_transition::REPLACE);
}

static void show_gugu_patch_page(page_transition transition) {
  create_page_scaffold(page_kind::GUGU_PATCH, false, strings().gugu_patch_title, "", 0, transition);
  bool err = false;
  gui2_pages::gugu_patch_page_options opt;
  opt.content = main_content;
  opt.metrics = &ui;
  opt.strings = &strings();
  opt.wifi_ssid = (wifi != nullptr && wifi->available()) ? wifi->connected_ssid() : "";
  opt.detected_kmi = gugu_svc.detected_kmi();
  opt.selected_repo = page_state.gugu_patch_repo;
  opt.selected_mirror = page_state.gugu_patch_mirror;
  opt.source_mode = page_state.gugu_patch_source_mode;
  opt.custom_image_path = page_state.gugu_patch_custom_img;
  opt.chained_mode = page_state.gugu_patch_chained;
  opt.busy = gugu_svc.is_busy();
  opt.status_text = gugu_svc.patch_status(&err);
  opt.status_is_error = err;
  opt.repos = gugu_svc.patch_repos();
  opt.log_lines = gugu_svc.patch_logs();
  opt.repo_indices = row_indices(opt.repos.size());
  opt.mirror_values = kGuguMirrorValues;
  opt.source_values = kGuguModeValues;
  opt.mode_values = kGuguModeValues;
  opt.open_wifi_callback = home_hero_wifi_cb;
  opt.repo_callback = gugu_patch_repo_cb;
  opt.mirror_callback = gugu_patch_mirror_cb;
  opt.source_mode_callback = gugu_patch_source_cb;
  opt.pick_custom_image_callback = gugu_patch_pick_img_cb;
  opt.mode_callback = gugu_patch_mode_cb;
  opt.check_latest_callback = gugu_patch_check_cb;
  opt.run_patch_callback = gugu_patch_run_cb;
  opt.press_guard_callback = press_cancel_guard_cb;
  gui2_pages::build_gugu_patch_page(opt);
}

static void gugu_sn_backup_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  gugu_svc.start_sn_backup();
  navigate_to(page_kind::GUGU_SN, nullptr, page_transition::REPLACE);
}

static void gugu_sn_restore_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  gugu_svc.start_sn_restore_latest();
  navigate_to(page_kind::GUGU_SN, nullptr, page_transition::REPLACE);
}

static void gugu_sn_edition_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  const auto* val = static_cast<const int*>(lv_event_get_user_data(event));
  if (val == nullptr) return;
  page_state.gugu_sn_edition = *val;
  navigate_to(page_kind::GUGU_SN, nullptr, page_transition::REPLACE);
}

static void gugu_sn_gen_mode_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  const auto* val = static_cast<const int*>(lv_event_get_user_data(event));
  if (val == nullptr) return;
  page_state.gugu_sn_gen_mode = *val;
  navigate_to(page_kind::GUGU_SN, nullptr, page_transition::REPLACE);
}

static void gugu_sn_sync_custom_input(void) {
  if (page_state.gugu_sn_input != nullptr) {
    const char* txt = lv_textarea_get_text(page_state.gugu_sn_input);
    if (txt != nullptr) page_state.gugu_sn_custom_text = txt;
  }
}

static void gugu_sn_input_focus_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || page_state.gugu_sn_input == nullptr) return;
  if (page_state.gugu_sn_keyboard.root() == nullptr) {
    gui2_components::keyboard_options kb;
    kb.parent = lv_layer_top();
    kb.metrics = &ui;
    kb.strings = &strings();
    kb.textarea = page_state.gugu_sn_input;
    kb.start_hidden = false;
    kb.key_callback = keyboard_feedback_cb;
    lv_obj_t* root = page_state.gugu_sn_keyboard.create(kb);
    if (root != nullptr) lv_obj_set_align(root, LV_ALIGN_TOP_LEFT);
  } else {
    page_state.gugu_sn_keyboard.bind(page_state.gugu_sn_input);
    page_state.gugu_sn_keyboard.show();
  }
}

static void gugu_sn_export_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  gugu_sn_sync_custom_input();
  gugu_svc.start_sn_generate(page_state.gugu_sn_edition, page_state.gugu_sn_gen_mode,
                             page_state.gugu_sn_custom_text, false);
  navigate_to(page_kind::GUGU_SN, nullptr, page_transition::REPLACE);
}

static void gugu_sn_apply_confirmed_cb(lv_event_t*) {
  gugu_svc.start_sn_generate(page_state.gugu_sn_edition, page_state.gugu_sn_gen_mode,
                             page_state.gugu_sn_custom_text, true);
  navigate_to(page_kind::GUGU_SN, nullptr, page_transition::REPLACE);
}

static void gugu_sn_apply_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  gugu_sn_sync_custom_input();
  gui2_pages::gugu_danger_confirm_options dopts;
  dopts.metrics = &ui;
  dopts.title = "高危操作确认：一键自救写入本机";
  dopts.body =
      "即将把新序列号写入本机 devinfo 与 persist/.sn.bin 分区，请核对目标版本与 SN。\\n"
      "注意：序列号变动后必须双清（清除 Cache + 格式化 Data）！";
  dopts.backup_note =
      "安全保障：写入前默认自动备份当前原机序列号至 /sdcard/Download/Y700_SN_Backup/（写入完成后请务必双清）";
  dopts.cancel_text = "取消";
  dopts.confirm_text = "确定写入";
  dopts.countdown_seconds = 3;
  dopts.confirm_callback = gugu_sn_apply_confirmed_cb;
  dopts.press_guard_callback = press_cancel_guard_cb;
  gui2_pages::show_gugu_danger_confirm(dopts);
}

static void show_gugu_sn_page(page_transition transition) {
  create_page_scaffold(page_kind::GUGU_SN, false, strings().gugu_sn_title, "", 0, transition);
  gui2_pages::gugu_sn_page_options opt;
  opt.content = main_content;
  opt.metrics = &ui;
  opt.strings = &strings();
  gugu_svc.fill_sn_page(&opt);
  opt.selected_edition = page_state.gugu_sn_edition;
  opt.selected_gen_mode = page_state.gugu_sn_gen_mode;
  opt.custom_sn_text = page_state.gugu_sn_custom_text;
  opt.edition_values = kGuguSnEditionValues;
  opt.gen_mode_values = kGuguSnGenModeValues;
  opt.backup_callback = gugu_sn_backup_cb;
  opt.restore_latest_callback = gugu_sn_restore_cb;
  opt.edition_callback = gugu_sn_edition_cb;
  opt.gen_mode_callback = gugu_sn_gen_mode_cb;
  opt.custom_input_focus_callback = gugu_sn_input_focus_cb;
  opt.export_callback = gugu_sn_export_cb;
  opt.apply_rescue_callback = gugu_sn_apply_cb;
  opt.press_guard_callback = press_cancel_guard_cb;
  auto view = gui2_pages::build_gugu_sn_page(opt);
  page_state.gugu_sn_input = view.custom_input;
}

static void gugu_modules_toggle_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_VALUE_CHANGED) return;
  const auto* idx = static_cast<const int*>(lv_event_get_user_data(event));
  lv_obj_t* toggle = static_cast<lv_obj_t*>(lv_event_get_target(event));
  if (idx == nullptr || *idx < 0 || toggle == nullptr) return;
  gugu_svc.toggle_module(static_cast<size_t>(*idx), lv_obj_has_state(toggle, LV_STATE_CHECKED));
  navigate_to(page_kind::GUGU_MODULES, nullptr, page_transition::REPLACE);
}

static void gugu_modules_disable_all_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  gugu_svc.disable_all_modules();
  navigate_to(page_kind::GUGU_MODULES, nullptr, page_transition::REPLACE);
}

static void gugu_modules_refresh_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  gugu_svc.start_refresh_modules_async();
  navigate_to(page_kind::GUGU_MODULES, nullptr, page_transition::REPLACE);
}

static void show_gugu_modules_page(page_transition transition) {
  create_page_scaffold(page_kind::GUGU_MODULES, false, strings().gugu_modules_title, "", 0,
                       transition);
  gui2_pages::gugu_modules_page_options opt;
  opt.content = main_content;
  opt.metrics = &ui;
  opt.strings = &strings();
  opt.modules = gugu_svc.modules();
  opt.status_banner = gugu_svc.modules_banner();
  opt.module_indices = row_indices(opt.modules.size());
  opt.toggle_callback = gugu_modules_toggle_cb;
  opt.disable_all_callback = gugu_modules_disable_all_cb;
  opt.refresh_callback = gugu_modules_refresh_cb;
  opt.press_guard_callback = press_cancel_guard_cb;
  gui2_pages::build_gugu_modules_page(opt);
}

static void show_gugu_about_page(page_transition transition) {
  create_page_scaffold(page_kind::GUGU_ABOUT, false, "关于 Gugu-YARP", "", 0, transition);
  gui2_pages::gugu_about_page_options opt;
  opt.content = main_content;
  opt.metrics = &ui;
  opt.strings = &strings();
  gui2_pages::build_gugu_about_page(opt);
}

static void gugu_battery_read_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || !accept_click(event)) return;
  gugu_svc.start_battery_read();
  navigate_to(page_kind::GUGU_BATTERY, nullptr, page_transition::REPLACE);
}

static void show_gugu_battery_page(page_transition transition) {
  create_page_scaffold(page_kind::GUGU_BATTERY, false, "电池信息与熔断检测", "", 0, transition);
  gui2_pages::gugu_battery_page_options opt;
  opt.content = main_content;
  opt.metrics = &ui;
  opt.strings = &strings();
  gugu_svc.fill_battery_page(&opt);
  opt.read_callback = gugu_battery_read_cb;
  opt.press_guard_callback = press_cancel_guard_cb;
  gui2_pages::build_gugu_battery_page(opt);
}
"""
    replace_once(
        g2,
        """static void show_home_page(page_transition transition) {
  create_page_scaffold(page_kind::HOME, true, "YARP", "", 0, transition);
  gui2_pages::home_page_options options;
  options.content = main_content;
  options.metrics = &ui;
  options.strings = &strings();
  options.actions = gui2_pages::action_definitions();
  options.action_count = gui2_pages::action_definition_count();
  options.action_event_callback = action_card_event_cb;
  options.press_guard_callback = press_cancel_guard_cb;
  if (data_locked()) {
    options.notice_text = strings().data_encrypted_notice;
    options.notice_event_callback = home_notice_event_cb;
  }
  gui2_pages::build_home_page(options);
}""",
        gugu_page_impls
        + """
static void show_home_page(page_transition transition) {
  create_page_scaffold(page_kind::HOME, true, "Gugu-YARP", "", 0, transition);
  const auto hs = gugu_svc.home_status();
  gugu_hero_slot = "Slot " + hs.slot;
  gugu_hero_avb = hs.avb_safe ? "安全绿标" : "存在风险";
  const std::string ssid = (wifi != nullptr && wifi->available()) ? wifi->connected_ssid() : "";
  gugu_hero_wifi = ssid.empty() ? "未连接" : ssid;
  gugu_hero_sn = hs.sn_pill.rfind("SN: ", 0) == 0 ? hs.sn_pill.substr(4) : hs.sn_pill;

  gui2_pages::home_page_options options;
  options.content = main_content;
  options.metrics = &ui;
  options.strings = &strings();
  options.actions = gui2_pages::action_definitions();
  options.action_count = gui2_pages::action_definition_count();
  options.action_event_callback = action_card_event_cb;
  options.press_guard_callback = press_cancel_guard_cb;
  options.hero_device_title = "拯救者 Y700 四代";
  options.hero_device_subtitle = "TB322FC · SM8750P · Android 16 / 17";
  options.hero_slot_text = gugu_hero_slot.c_str();
  options.hero_avb_text = gugu_hero_avb.c_str();
  options.hero_avb_safe = hs.avb_safe;
  options.hero_decrypt_text =
      data_locked() ? strings().gugu_hero_encrypted : strings().gugu_hero_decrypted;
  options.hero_decrypted = !data_locked();
  options.hero_wifi_text = gugu_hero_wifi.c_str();
  options.hero_wifi_connected = !ssid.empty();
  options.hero_sn_text = gugu_hero_sn.c_str();
  options.hero_sn_ok = hs.sn_ok;
  options.hero_avb_callback = home_hero_avb_cb;
  options.hero_wifi_callback = home_hero_wifi_cb;
  options.hero_sn_callback = home_hero_sn_cb;
  options.pack_callback = home_pack_cb;
  options.about_callback = home_about_cb;
  options.battery_callback = home_battery_cb;
  if (data_locked()) {
    options.notice_text = strings().data_encrypted_notice;
    options.notice_event_callback = home_notice_event_cb;
  }
  gui2_pages::build_home_page(options);
}""",
        "拯救者 Y700 四代",
        "gui2.cpp 5 Gugu-YARP pages + Aurora Bento Home Hero",
    )

    replace_once(
        g2,
        "    advanced_options.file_manager_target = &file_manager_target;",
        "    advanced_options.file_manager_target = &file_manager_target;\n"
        "    advanced_options.modules_target = &gugu_modules_target;\n"
        "    advanced_options.pack_parts_target = &gugu_pack_parts_target;\n"
        "    advanced_options.grab_logs_target = &gugu_grab_logs_target;",
        "advanced_options.grab_logs_target",
        "gui2.cpp pass modules, pack_parts & crash log grabber targets to advanced_page",
    )
    replace_once(
        g2,
        "    case page_kind::TOOL_INPUT:\n      show_tool_input_page(request.transition);\n      return;",
        "    case page_kind::TOOL_INPUT:\n      show_tool_input_page(request.transition);\n      return;\n"
        "    case page_kind::GUGU_AVB:\n      show_gugu_avb_page(request.transition);\n      return;\n"
        "    case page_kind::GUGU_EDL:\n      show_gugu_edl_page(request.transition);\n      return;\n"
        "    case page_kind::GUGU_PACK:\n      show_gugu_pack_page(request.transition);\n      return;\n"
        "    case page_kind::GUGU_PATCH:\n      show_gugu_patch_page(request.transition);\n      return;\n"
        "    case page_kind::GUGU_SN:\n      show_gugu_sn_page(request.transition);\n      return;\n"
        "    case page_kind::GUGU_MODULES:\n      show_gugu_modules_page(request.transition);\n      return;\n"
        "    case page_kind::GUGU_ABOUT:\n      show_gugu_about_page(request.transition);\n      return;\n"
        "    case page_kind::GUGU_BATTERY:\n      show_gugu_battery_page(request.transition);\n      return;",
        "case page_kind::GUGU_BATTERY:",
        "gui2.cpp build_page cases",
    )
    replace_once(
        g2,
        "  poll_wifi(now_ms);",
        "  poll_wifi(now_ms);\n"
        "  if (gugu_svc.poll_home_dirty() && page_router.current() == page_kind::HOME) {\n"
        "    navigate_to(page_kind::HOME, nullptr, page_transition::REPLACE);\n"
        "  }\n"
        "  if (gugu_svc.poll_dirty()) {\n"
        "    const auto cur = page_router.current();\n"
        "    if (cur == page_kind::GUGU_AVB || cur == page_kind::GUGU_EDL ||\n"
        "        cur == page_kind::GUGU_PACK || cur == page_kind::GUGU_PATCH ||\n"
        "        cur == page_kind::GUGU_SN || cur == page_kind::GUGU_MODULES ||\n"
        "        cur == page_kind::GUGU_BATTERY)\n"
        "      navigate_to(cur, nullptr, page_transition::REPLACE);\n"
        "  }",
        "gugu_svc.poll_dirty()",
        "gui2.cpp poll gugu_svc background tasks",
    )
    replace_once(
        g2,
        "  mount_task.join();",
        "  gugu_svc.stop();\n  mount_task.join();",
        "gugu_svc.stop()",
        "gui2.cpp join gugu_svc on shutdown",
    )
    # Show rawprogram*.xml & unextracted 9008 archives (.zip/.7z/.tgz/.tar.gz/.tar/.rar) in Install browser!
    replace_once(
        g2,
        'static const gui2_backend::file_filter install_filter{\n'
        '  ".zip;.ozip;.ZIP;.OZIP;.img;.IMG", "Magisk-;Magisk.apk;app-release.apk;app-debug.apk" };',
        'static const gui2_backend::file_filter install_filter{\n'
        '  ".zip;.ozip;.ZIP;.OZIP;.img;.IMG;.pem;.PEM;.xml;.XML;.7z;.7Z;.tgz;.TGZ;.gz;.GZ;.tar;.TAR;.rar;.RAR",\n'
        '  "Magisk-;Magisk.apk;app-release.apk;app-debug.apk;rawprogram" };',
        ";.7z;.7Z",
        "gui2.cpp install_filter include 9008 rawprogram.xml and unextracted archives",
    )
    replace_once(
        g2,
        'static void select_install_file(const std::string& folder, const std::string& name) {\n'
        '  page_state.install_selection = file_manager_join(folder, name);',
        'static void select_install_file(const std::string& folder, const std::string& name) {\n'
        '  const std::string picked_path = file_manager_join(folder, name);\n'
        '  if (page_state.gugu_avb_pick_part >= 0 && page_state.gugu_avb_pick_part < 8) {\n'
        '    const int idx = page_state.gugu_avb_pick_part;\n'
        '    page_state.gugu_avb_pick_part = -1;\n'
        '    page_state.gugu_avb_use_dev[idx] = false;\n'
        '    page_state.gugu_avb_part_imgs[idx] = picked_path;\n'
        '    navigate_to(page_kind::GUGU_AVB, nullptr, page_transition::POP);\n'
        '    return;\n'
        '  }\n'
        '  if (page_state.gugu_patch_picking_img) {\n'
        '    page_state.gugu_patch_picking_img = false;\n'
        '    page_state.gugu_patch_source_mode = 1;\n'
        '    page_state.gugu_patch_custom_img = picked_path;\n'
        '    navigate_to(page_kind::GUGU_PATCH, nullptr, page_transition::POP);\n'
        '    return;\n'
        '  }\n'
        '  if (page_state.gugu_edl_picking_pkg) {\n'
        '    page_state.gugu_edl_picking_pkg = false;\n'
        '    int idx = 0;\n'
        '    if (gugu_svc.select_custom_edl_path(picked_path, &idx)) {\n'
        '      page_state.gugu_edl_pkg = idx;\n'
        '    }\n'
        '    navigate_to(page_kind::GUGU_EDL, nullptr, page_transition::POP);\n'
        '    return;\n'
        '  }\n'
        '  if (gugu_svc.is_edl_9008_file(picked_path)) {\n'
        '    int idx = 0;\n'
        '    gugu_svc.select_custom_edl_path(picked_path, &idx);\n'
        '    page_state.gugu_edl_pkg = idx;\n'
        '    navigate_to(page_kind::GUGU_EDL, nullptr, page_transition::PUSH);\n'
        '    return;\n'
        '  }\n'
        '  page_state.install_selection = picked_path;',
        "if (page_state.gugu_edl_picking_pkg)",
        "gui2.cpp Install browser auto-detect 9008 package & custom 9008 archive picker",
    )
    # Wire bold_font into gui2.cpp + set default tw_language -> zh_CN!
    replace_once(
        g2,
        "static lv_font_t* runtime_brand_font;\nstatic lv_font_t* runtime_keyboard_font;",
        "static lv_font_t* runtime_brand_font;\nstatic lv_font_t* runtime_bold_font;\nstatic lv_font_t* runtime_keyboard_font;",
        "runtime_bold_font",
        "gui2.cpp runtime_bold_font variable",
    )
    replace_once(
        g2,
        "  options.brand_font = runtime_brand_font;\n  options.keyboard_font = runtime_keyboard_font;",
        "  options.brand_font = runtime_brand_font;\n  options.bold_font = runtime_bold_font;\n  options.keyboard_font = runtime_keyboard_font;",
        "options.bold_font = runtime_bold_font;",
        "gui2.cpp shell bold_font",
    )
    replace_once(
        g2,
        "  runtime_status_font = nullptr;\n  runtime_brand_font = nullptr;",
        "  runtime_status_font = nullptr;\n  runtime_brand_font = nullptr;\n  runtime_bold_font = nullptr;",
        "runtime_bold_font = nullptr;",
        "gui2.cpp clear runtime_bold_font",
    )
    replace_once(
        g2,
        "  page_state.backup_keyboard_widget.dismiss();",
        "  page_state.backup_keyboard_widget.dismiss();\n  page_state.gugu_sn_keyboard.dismiss();\n  page_state.gugu_sn_input = nullptr;",
        "page_state.gugu_sn_keyboard.dismiss();",
        "gui2.cpp dismiss gugu_sn_keyboard on page reset",
    )
    replace_once(
        g2,
        "  runtime_brand_font = graphics.brand_font;\n  runtime_keyboard_font = graphics.keyboard_font;",
        "  runtime_brand_font = graphics.brand_font;\n  runtime_bold_font = graphics.bold_font;\n  runtime_keyboard_font = graphics.keyboard_font;",
        "runtime_bold_font = graphics.bold_font;",
        "gui2.cpp assign runtime_bold_font",
    )
    replace_once(
        g2,
        "    metrics_options.brand_font = runtime_brand_font;\n    metrics_options.keyboard_font = runtime_keyboard_font;",
        "    metrics_options.brand_font = runtime_brand_font;\n    metrics_options.bold_font = runtime_bold_font;\n    metrics_options.keyboard_font = runtime_keyboard_font;",
        "metrics_options.bold_font = runtime_bold_font;",
        "gui2.cpp splash metrics bold_font",
    )
    # Default language -> zh_CN across all 4 tw_language lookups in gui2.cpp
    g2_txt = g2.read_text(encoding="utf-8").replace("\r\n", "\n")
    if 'get_string("tw_language", "en")' in g2_txt:
        g2.write_text(
            g2_txt.replace('get_string("tw_language", "en")', 'get_string("tw_language", "zh_CN")'),
            encoding="utf-8",
            newline="\n",
        )
        print("  [ok]   gui2.cpp default tw_language -> zh_CN")
    else:
        print("  [skip] gui2.cpp default tw_language -> zh_CN (already applied)")

    # Default Beijing Time (UTC+8, TAIST-8;TAIDT) so clock shows accurate local China time on boot
    data_cpp = rec_dir / "data.cpp"
    if data_cpp.is_file():
        replace_once(
            data_cpp,
            '  persist_[TW_TIME_ZONE_VAR] = "CST6CDT,M3.2.0,M11.1.0";',
            '  persist_[TW_TIME_ZONE_VAR] = "TAIST-8";',
            'persist_[TW_TIME_ZONE_VAR] = "TAIST-8"',
            "data.cpp default timezone -> Beijing Time (UTC+8)",
        )
        replace_once(
            data_cpp,
            '  persist_[TW_TIME_ZONE_GUISEL] = "CST6;CDT,M3.2.0,M11.1.0";',
            '  persist_[TW_TIME_ZONE_GUISEL] = "TAIST-8;TAIDT";',
            'persist_[TW_TIME_ZONE_GUISEL] = "TAIST-8;TAIDT"',
            "data.cpp default timezone GUI selection -> UTC+8",
        )
        replace_once(
            data_cpp,
            '  persist_["tw_military_time"] = false;',
            '  persist_["tw_military_time"] = true;',
            'persist_["tw_military_time"] = true;',
            "data.cpp default 24-hour military clock -> true",
        )
        replace_once(
            data_cpp,
            '  persist_["tw_language"] = TW_DEFAULT_LANGUAGE;',
            '  persist_["tw_language"] = "zh_CN";',
            'persist_["tw_language"] = "zh_CN";',
            "data.cpp fresh-boot default language -> zh_CN",
        )
    g2_tz = g2.read_text(encoding="utf-8")
    if '"CST6CDT,M3.2.0,M11.1.0"' in g2_tz:
        g2.write_text(g2_tz.replace('"CST6CDT,M3.2.0,M11.1.0"', '"TAIST-8"'), encoding="utf-8", newline="\n")
        print("  [ok]   gui2.cpp default timezone fallback -> TAIST-8")


def patch_a16_a17_decryption_core(aosp_root: Path | None, rec_dir: Path) -> None:
    print("==> Step 11: Apply TB322FC A16/A17 Decryption, Display-Ready & Universal scrcpy adbd Banner Patches")
    init_rc = rec_dir / "etc" / "init.rc"
    if init_rc.is_file():
        replace_once(
            init_rc,
            "service adbd /system/bin/adbd --root_seclabel=u:r:su:s0 --device_banner=recovery",
            "service adbd /system/bin/adbd --root_seclabel=u:r:su:s0 --device_banner=device",
            "--device_banner=device",
            "etc/init.rc adbd device banner for universal scrcpy/LenovoPadTools/Violet compatibility",
        )
    replace_once(
        rec_dir / "twrp.cpp",
        "\t// Load default values to set DataManager constants and handle ifdefs\n"
        "\tDataManager::SetDefaultValues();",
        "\t// Gugu-YARP (Y700 Gen 4): /dev/dri/card0 & panel0-backlight appear ~1-2 s after init.\n"
        "\tfor (int waited_ms = 0; waited_ms < 10000; waited_ms += 100) {\n"
        "\t\tif (access(\"/dev/dri/card0\", F_OK) == 0 &&\n"
        "\t\t    access(\"/sys/class/backlight/panel0-backlight/brightness\", F_OK) == 0)\n"
        "\t\t\tbreak;\n"
        "\t\tusleep(100000);\n"
        "\t}\n\n"
        "\t// Load default values to set DataManager constants and handle ifdefs\n"
        "\tDataManager::SetDefaultValues();",
        "panel0-backlight/brightness",
        "PATCH 3: twrp.cpp DRM + backlight ready wait",
    )
    pm = rec_dir / "partitionmanager.cpp"
    kml = rec_dir / "kernel_module_loader.cpp"
    if kml.is_file():
        replace_once(
            kml,
            '  LOGINFO("Attempting to load modules\\n");',
            '  LOGINFO("Attempting to load modules\\n");\n'
            '  // Gugu-YARP: if all requested modules (spcom/spss_utils/adsp/etc.) are already\n'
            '  // loaded by first-stage init or on-fs, skip mounting/unmounting /vendor so TWRP\n'
            '  // NEVER SIGKILLs running ramdisk /vendor/bin/{sec_nvm,spdaemon,qseecomd} daemons!\n'
            '  if (SkipLoadedKernelModules().empty()) {\n'
            '    LOGINFO("All requested vendor modules already loaded; skipping /vendor mount/unmount\\n");\n'
            '    android::base::SetProperty(TW_MODULES_MOUNTED_PROP, "true");\n'
            '    return true;\n'
            '  }',
            "skipping /vendor mount/unmount",
            "PATCH 4a: kernel_module_loader.cpp skip /vendor mount when modules already loaded",
        )
    twf = rec_dir / "twrp_functions.cpp"
    if twf.is_file():
        replace_once(
            twf,
            '    if (!(fields >> command >> pid) || pid <= 1 || pid == getpid() || command == "recovery") continue;',
            '    if (!(fields >> command >> pid) || pid <= 1 || pid == getpid() || command == "recovery" ||\n'
            '        command == "sec_nvm" || command == "spdaemon" || command == "qseecomd" ||\n'
            '        command == "hlosminkdaemon" || command == "qrtr-ns" || command == "cnss-daemon" ||\n'
            '        command == "wpa_supplicant" || command == "adbd" ||\n'
            '        command.starts_with("android.hardwar") || command.starts_with("vendor.qti."))\n'
            '      continue;',
            'command == "spdaemon"',
            "PATCH 4b: twrp_functions.cpp protect SPU/TEE/Wi-Fi ramdisk daemons from SIGKILL on /vendor unmount",
        )
    replace_once(
        pm,
        "  if (TWPartition* data = FindPartitionByPath(\"/data\");\n"
        "    data && data->is_encrypted_ && !data->is_decrypted_) {\n"
        "    SetCryptoState();",
        "  if (TWPartition* data = FindPartitionByPath(\"/data\");\n"
        "    data && data->is_encrypted_ && !data->is_decrypted_) {\n"
        "    // Gugu-YARP V4.1 zero-restart SPU sync: wait up to 90s for fox_spu_bringup.sh +\n"
        "    // fox_crypto_select.sh + fox_spu_check to publish all 7 AIDL Binder services.\n"
        "    if (access(\"/system/bin/fox_spu_bringup.sh\", F_OK) == 0 &&\n"
        "        android::base::GetProperty(\"twrp.spu.ready\", \"\") != \"true\") {\n"
        "      if (android::base::GetProperty(\"init.svc.fox_spu_bringup\", \"\") != \"running\") {\n"
        "        android::base::SetProperty(\"twrp.spu.failed\", \"false\");\n"
        "        android::base::SetProperty(\"twrp.spu.requested\", \"0\");\n"
        "        usleep(50000);\n"
        "      }\n"
        "      android::base::SetProperty(\"twrp.storage.ready\", \"1\");\n"
        "      android::base::SetProperty(\"twrp.spu.requested\", \"1\");\n"
        "      bool spu_done = false;\n"
        "      bool kicked_ctl = false;\n"
        "      for (int waited_ms = 0; waited_ms < 90000; waited_ms += 100) {\n"
        "        if (android::base::GetProperty(\"twrp.spu.ready\", \"\") == \"true\" ||\n"
        "            android::base::GetProperty(\"twrp.spu.failed\", \"\") == \"true\") {\n"
        "          spu_done = true;\n"
        "          break;\n"
        "        }\n"
        "        if (!kicked_ctl && waited_ms == 600 &&\n"
        "            android::base::GetProperty(\"init.svc.fox_spu_bringup\", \"\") != \"running\") {\n"
        "          android::base::SetProperty(\"ctl.start\", \"fox_spu_bringup\");\n"
        "          kicked_ctl = true;\n"
        "        }\n"
        "        usleep(100000);\n"
        "      }\n"
        "      if (!spu_done) {\n"
        "        android::base::SetProperty(\"twrp.decrypt.reason\",\n"
        "            \"SPU 安全服务等待超时（90s），请查看 /tmp/fox_spu.log\");\n"
        "      }\n"
        "    }\n"
        "    SetCryptoState();",
        "twrp.spu.requested",
        "PATCH 5: partitionmanager.cpp V4.1 zero-restart SPU readiness wait",
    )
    replace_once(
        pm,
        "      constexpr std::vector<bool> device_aliased;\n"
        "      if (constexpr std::vector<std::string> user_devices;\n"
        "        reused_mapping ||\n"
        "        android::vold::fscrypt_mount_metadata_encrypted(data->actual_block_device_,\n"
        "                                                        data->mount_point_, false, false,\n"
        "                                                        data->current_file_system_, false,\n"
        "                                                        user_devices, device_aliased, 0,\n"
        "                                                        TWFunc::IsPathExists(additional_fstab)\n"
        "                                                          ? additional_fstab\n"
        "                                                          : \"\")) {",
        "      constexpr std::vector<bool> device_aliased;\n"
        "      constexpr std::vector<std::string> user_devices;\n"
        "      const std::string meta_fstab =\n"
        "          TWFunc::IsPathExists(additional_fstab) ? additional_fstab : \"\";\n"
        "      bool meta_mounted = reused_mapping;\n"
        "      for (int meta_try = 0; !meta_mounted && meta_try < 3; ++meta_try) {\n"
        "        if (meta_try == 1) {\n"
        "          LOGINFO(\"Metadata decrypt transient retry 2/3 after 1s settle...\\n\");\n"
        "          sleep(1);\n"
        "        } else if (meta_try == 2) {\n"
        "          LOGINFO(\"Metadata decrypt retry 3/3: bouncing keystore2 cleanly...\\n\");\n"
        "          android::base::SetProperty(\"ctl.stop\", \"keystore2\");\n"
        "          for (int w = 0; w < 30; ++w) {\n"
        "            if (android::base::GetProperty(\"init.svc.keystore2\", \"\") == \"stopped\") break;\n"
        "            usleep(100000);\n"
        "          }\n"
        "          android::base::SetProperty(\"ctl.start\", \"keystore2\");\n"
        "          for (int w = 0; w < 40; ++w) {\n"
        "            if (access(\"/system/bin/fox_spu_check\", X_OK) == 0 &&\n"
        "                TWFunc::ExecCmd(\"/system/bin/fox_spu_check\") == 0)\n"
        "              break;\n"
        "            usleep(250000);\n"
        "          }\n"
        "          usleep(500000);\n"
        "        }\n"
        "        meta_mounted = android::vold::fscrypt_mount_metadata_encrypted(\n"
        "            data->actual_block_device_, data->mount_point_, false, false,\n"
        "            data->current_file_system_, false, user_devices, device_aliased, 0, meta_fstab);\n"
        "      }\n"
        "      if (meta_mounted) {",
        "Metadata decrypt retry 3/3",
        "PATCH 5e: partitionmanager.cpp bounded 3-attempt metadata decrypt retry with keystore2 bounce",
    )
    replace_once(
        pm,
        '        LOGINFO("Unable to decrypt metadata encryption\\n");\n        return;',
        '        gui2_console::write_raw(gui2_console::severity::error,\n'
        '            android::base::GetProperty("twrp.decrypt.reason",\n'
        '                "无法解密 metadata 加密：请确认锁屏凭据与 SPU/persist 状态，详见 /tmp/fox_spu.log；跨 A16/A17 版本切换后可尝试格式化 Data"));\n'
        '        LOGINFO("Unable to decrypt metadata encryption\\n");\n        return;',
        "无法解密 metadata 加密",
        "PATCH 5a: partitionmanager.cpp Chinese metadata decrypt error on screen",
    )
    replace_once(
        pm,
        '          LOGINFO("Failed to mount data after metadata decrypt\\n");\n          return;',
        '          gui2_console::write_raw(gui2_console::severity::error,\n'
        '              android::base::GetProperty("twrp.decrypt.reason",\n'
        '                  "metadata 已解密但挂载 /data 失败：请检查文件系统或重启 Recovery"));\n'
        '          LOGINFO("Failed to mount data after metadata decrypt\\n");\n          return;',
        "metadata 已解密但挂载 /data 失败",
        "PATCH 5b: partitionmanager.cpp Chinese mount error on screen",
    )
    replace_once(
        pm,
        "  // Remove the remaining top-level devices before their backing devices.\n"
        "  for (const auto layer : layers) {\n"
        "    for (const auto& partition_name : partition_names) {\n"
        "      const auto name = partition_name + layer;\n"
        "      if (mapped.erase(name) == 0) continue;\n"
        "      LOGINFO(\"Removing dynamic partition mapping: %s\\n\", name.c_str());\n"
        "      if (!dm.DeleteDeviceIfExists(name)) return false;\n"
        "    }\n"
        "  }",
        "  // Gugu-YARP: sweep /proc/mounts for any lingering mount backed by a super dynamic dm-*\n"
        "  // device (e.g. /vendor_dlkm, /system_dlkm, or manual mounts not tracked in partitions_)\n"
        "  // so dm.DeleteDeviceIfExists NEVER fails with EBUSY during Format Data!\n"
        "  {\n"
        "    std::set<std::string> super_dm_real;\n"
        "    char rbuf[PATH_MAX];\n"
        "    for (const auto layer : layers) {\n"
        "      for (const auto& partition_name : partition_names) {\n"
        "        const std::string mpath = \"/dev/block/mapper/\" + partition_name + layer;\n"
        "        if (realpath(mpath.c_str(), rbuf) != nullptr) super_dm_real.insert(rbuf);\n"
        "      }\n"
        "    }\n"
        "    if (!super_dm_real.empty()) {\n"
        "      std::vector<std::pair<std::string, std::string>> stray;\n"
        "      std::ifstream mf(\"/proc/mounts\");\n"
        "      std::string dev, mp, fstype;\n"
        "      while (mf >> dev >> mp >> fstype) {\n"
        "        std::string rest;\n"
        "        std::getline(mf, rest);\n"
        "        if (mp == \"/\" || mp == \"/data\" || mp == \"/metadata\" || mp == \"/firmware\" ||\n"
        "            mp == \"/persist\" || mp == \"/mnt/vendor/persist\" || mp == \"/mnt/vendor/spunvm\")\n"
        "          continue;\n"
        "        if (dev.starts_with(\"/dev/block/\") && realpath(dev.c_str(), rbuf) != nullptr &&\n"
        "            super_dm_real.contains(rbuf)) {\n"
        "          stray.emplace_back(mp, dev);\n"
        "        }\n"
        "      }\n"
        "      for (auto it = stray.rbegin(); it != stray.rend(); ++it) {\n"
        "        LOGINFO(\"Unmounted stray dynamic mount %s (%s)\\n\", it->first.c_str(),\n"
        "                it->second.c_str());\n"
        "        if (umount2(it->first.c_str(), 0) != 0) umount2(it->first.c_str(), MNT_DETACH);\n"
        "      }\n"
        "    }\n"
        "  }\n\n"
        "  // Remove the remaining top-level devices before their backing devices.\n"
        "  for (const auto layer : layers) {\n"
        "    for (const auto& partition_name : partition_names) {\n"
        "      const auto name = partition_name + layer;\n"
        "      if (mapped.erase(name) == 0) continue;\n"
        "      LOGINFO(\"Removing dynamic partition mapping: %s\\n\", name.c_str());\n"
        "      bool removed = false;\n"
        "      for (int attempt = 0; attempt < 5; ++attempt) {\n"
        "        if (dm.DeleteDeviceIfExists(name)) {\n"
        "          removed = true;\n"
        "          break;\n"
        "        }\n"
        "        usleep(100000);\n"
        "      }\n"
        "      if (!removed) {\n"
        "        LOGERR(\"Unable to delete dynamic partition mapping: %s\\n\", name.c_str());\n"
        "        return false;\n"
        "      }\n"
        "    }\n"
        "  }",
        "Unmounted stray dynamic mount",
        "PATCH 5c: partitionmanager.cpp UnmapSuperDevices sweep stray /proc/mounts + retry",
    )
    replace_once(
        pm,
        "  if (!UnmapSuperDevices()) {\n"
        "    LOGERR(\"Unable to unmap dynamic partitions.\\n\");\n"
        "    return false;\n"
        "  }",
        "  if (!UnmapSuperDevices()) {\n"
        "    if (sm->GetUpdateState() == android::snapshot::UpdateState::None) {\n"
        "      LOGINFO(\"No Virtual A/B snapshot merge pending; continuing Format Data despite lingering super map\\n\");\n"
        "    } else {\n"
        "      LOGERR(\"Unable to unmap dynamic partitions.\\n\");\n"
        "      return false;\n"
        "    }\n"
        "  }",
        "No Virtual A/B snapshot merge pending",
        "PATCH 5d: partitionmanager.cpp CheckPendingMerges allow Format Data when UpdateState::None",
    )

    if aosp_root is None:
        print("  [info] recovery-only mode: skipped base_vendor.mk & system/vold/Weaver1.cpp")
        return

    bv = aosp_root / "build" / "make" / "target" / "product" / "base_vendor.mk"
    if bv.is_file():
        s = bv.read_text(encoding="utf-8")
        if "servicemanager.recovery" in s:
            lines = [ln for ln in s.splitlines(True) if ln.strip() != "servicemanager.recovery \\"]
            bv.write_text("".join(lines), encoding="utf-8", newline="\n")
            print("  [ok]   PATCH 1: dropped servicemanager.recovery from base_vendor.mk")

    wv = aosp_root / "system" / "vold" / "Weaver1.cpp"
    if wv.is_file():
        replace_once(
            wv,
            "\tif (mAidlDevice != nullptr) {\n"
            "\t\tauto r = mAidlDevice->getConfig(&aidlConfig);\n"
            "\t\tif (r.isOk()) {\n"
            "\t\t\tGottenConfig = true;\n"
            "\t\t\treturn true;\n"
            "\t\t}\n"
            "\t\treturn false;\n"
            "\t}",
            "\tif (mAidlDevice != nullptr) {\n"
            "\t\tfor (int attempt = 0; attempt < 80; attempt++) {\n"
            "\t\t\tauto r = mAidlDevice->getConfig(&aidlConfig);\n"
            "\t\t\tif (r.isOk() && aidlConfig.keySize > 0 && aidlConfig.valueSize > 0) {\n"
            "\t\t\t\tGottenConfig = true;\n"
            "\t\t\t\treturn true;\n"
            "\t\t\t}\n"
            "\t\t\tusleep(250000);\n"
            "\t\t}\n"
            "\t\treturn false;\n"
            "\t}",
            "attempt < 80",
            "PATCH 2: system/vold/Weaver1.cpp SPU Weaver getConfig retry",
        )
        replace_once(
            wv,
            "\tif (mAidlDevice != nullptr) {\n"
            "\t\t::aidl::android::hardware::weaver::WeaverReadResponse rep;\n"
            "\t\tauto r = mAidlDevice->read(slot, key, &rep);\n"
            "\t\tif (r.isOk() && rep.status == ::aidl::android::hardware::weaver::WeaverReadStatus::OK) {\n"
            "\t\t\t*payload = rep.value;\n"
            "\t\t\treturn true;\n"
            "\t\t}\n"
            "\t\treturn false;\n"
            "\t}",
            "\tif (mAidlDevice != nullptr) {\n"
            "\t\tfor (int attempt = 0; attempt < 6; attempt++) {\n"
            "\t\t\t::aidl::android::hardware::weaver::WeaverReadResponse rep;\n"
            "\t\t\tauto r = mAidlDevice->read(slot, key, &rep);\n"
            "\t\t\tif (r.isOk()) {\n"
            "\t\t\t\tif (rep.status == ::aidl::android::hardware::weaver::WeaverReadStatus::OK) {\n"
            "\t\t\t\t\t*payload = rep.value;\n"
            "\t\t\t\t\treturn true;\n"
            "\t\t\t\t}\n"
            "\t\t\t\t// NEVER retry INCORRECT_KEY or THROTTLE (preserves user attempt counter).\n"
            "\t\t\t\tif (rep.status != ::aidl::android::hardware::weaver::WeaverReadStatus::FAILED) {\n"
            "\t\t\t\t\treturn false;\n"
            "\t\t\t\t}\n"
            "\t\t\t}\n"
            "\t\t\tusleep(300000);\n"
            "\t\t}\n"
            "\t\treturn false;\n"
            "\t}",
            "NEVER retry INCORRECT_KEY or THROTTLE",
            "PATCH 2a: system/vold/Weaver1.cpp transient-only WeaverVerify retry",
        )
        wtxt = wv.read_text(encoding="utf-8")
        if "#include <unistd.h>" not in wtxt:
            wv.write_text(
                wtxt.replace("#include <iostream>", "#include <iostream>\n#include <unistd.h>", 1),
                encoding="utf-8",
                newline="\n",
            )

    ks = aosp_root / "system" / "vold" / "Keystore.cpp"
    if ks.is_file():
        replace_once(
            ks,
            "#include <aidl/android/system/keystore2/KeyDescriptor.h>",
            "#include <aidl/android/system/keystore2/KeyDescriptor.h>\n"
            "#include <aidl/android/system/keystore2/ResponseCode.h>",
            "keystore2/ResponseCode.h",
            "PATCH 2b-1: system/vold/Keystore.cpp include ResponseCode.h",
        )
        replace_once(
            ks,
            "static bool logKeystore2ExceptionIfPresent(::ndk::ScopedAStatus& rc, const std::string& func_name) {",
            "static bool isTransientKeystoreError(const ::ndk::ScopedAStatus& rc) {\n"
            "    if (rc.isOk()) return false;\n"
            "    if (rc.getExceptionCode() != EX_SERVICE_SPECIFIC) return true;\n"
            "    const int32_t err = rc.getServiceSpecificError();\n"
            "    return err == static_cast<int32_t>(ks2::ResponseCode::SYSTEM_ERROR) ||\n"
            "           err == static_cast<int32_t>(ks2::ResponseCode::BACKEND_BUSY) ||\n"
            "           err == static_cast<int32_t>(km::ErrorCode::SECURE_HW_BUSY) ||\n"
            "           err == static_cast<int32_t>(km::ErrorCode::SECURE_HW_COMMUNICATION_FAILED) ||\n"
            "           err == static_cast<int32_t>(km::ErrorCode::KEYMINT_NOT_CONFIGURED) ||\n"
            "           err == static_cast<int32_t>(km::ErrorCode::HARDWARE_TYPE_UNAVAILABLE) ||\n"
            "           err == static_cast<int32_t>(km::ErrorCode::HARDWARE_NOT_YET_AVAILABLE);\n"
            "}\n\n"
            "static bool logKeystore2ExceptionIfPresent(::ndk::ScopedAStatus& rc, const std::string& func_name) {",
            "isTransientKeystoreError",
            "PATCH 2b-2: system/vold/Keystore.cpp transient error classifier",
        )
        replace_once(
            ks,
            "    auto rc = keystore2Service->getSecurityLevel(km::SecurityLevel::TRUSTED_ENVIRONMENT,\n"
            "                                                 &securityLevel);\n"
            "    if (logKeystore2ExceptionIfPresent(rc, \"getSecurityLevel\"))\n"
            "        LOG(ERROR) << \"Vold unable to get security level from keystore2.\";",
            "    ::ndk::ScopedAStatus rc;\n"
            "    for (int attempt = 0; attempt < 20; ++attempt) {\n"
            "        rc = keystore2Service->getSecurityLevel(km::SecurityLevel::TRUSTED_ENVIRONMENT,\n"
            "                                                &securityLevel);\n"
            "        if (rc.isOk() && securityLevel) break;\n"
            "        usleep(250000);\n"
            "    }\n"
            "    if (logKeystore2ExceptionIfPresent(rc, \"getSecurityLevel\"))\n"
            "        LOG(ERROR) << \"Vold unable to get security level from keystore2.\";",
            "attempt < 20; ++attempt",
            "PATCH 2b-3: system/vold/Keystore.cpp retry getSecurityLevel on startup race",
        )
        replace_once(
            ks,
            "    ks2::EphemeralStorageKeyResponse ephemeral_key_response;\n"
            "    auto rc = securityLevel->convertStorageKeyToEphemeral(storageKey, &ephemeral_key_response);\n"
            "\n"
            "    if (logKeystore2ExceptionIfPresent(rc, \"exportKey\")) goto out;",
            "    ks2::EphemeralStorageKeyResponse ephemeral_key_response;\n"
            "    ::ndk::ScopedAStatus rc;\n"
            "    for (int attempt = 0; attempt < 8; ++attempt) {\n"
            "        rc = securityLevel->convertStorageKeyToEphemeral(storageKey, &ephemeral_key_response);\n"
            "        if (rc.isOk() || !isTransientKeystoreError(rc)) break;\n"
            "        usleep(250000);\n"
            "    }\n"
            "\n"
            "    if (logKeystore2ExceptionIfPresent(rc, \"exportKey\")) goto out;",
            "convertStorageKeyToEphemeral(storageKey, &ephemeral_key_response);\n        if (rc.isOk() || !isTransientKeystoreError(rc))",
            "PATCH 2b-4: system/vold/Keystore.cpp transient retry in exportKey",
        )
        replace_once(
            ks,
            "    ks2::CreateOperationResponse cor;\n"
            "    auto rc = securityLevel->createOperation(keyDesc, inParams.vector_data(), false, &cor);\n"
            "    if (logKeystore2ExceptionIfPresent(rc, \"createOperation\")) {",
            "    ks2::CreateOperationResponse cor;\n"
            "    ::ndk::ScopedAStatus rc;\n"
            "    for (int attempt = 0; attempt < 8; ++attempt) {\n"
            "        rc = securityLevel->createOperation(keyDesc, inParams.vector_data(), false, &cor);\n"
            "        if (rc.isOk() || !isTransientKeystoreError(rc)) break;\n"
            "        usleep(250000);\n"
            "    }\n"
            "    if (logKeystore2ExceptionIfPresent(rc, \"createOperation\")) {",
            "createOperation(keyDesc, inParams.vector_data(), false, &cor);\n        if (rc.isOk() || !isTransientKeystoreError(rc))",
            "PATCH 2b-5: system/vold/Keystore.cpp transient retry in begin",
        )

    dc = aosp_root / "system" / "vold" / "Decrypt.cpp"
    if dc.is_file():
        replace_once(
            dc,
            "#include <aidl/android/hardware/security/keymint/HardwareAuthToken.h>",
            "#include <aidl/android/hardware/security/keymint/ErrorCode.h>\n"
            "#include <aidl/android/hardware/security/keymint/HardwareAuthToken.h>",
            "keymint/ErrorCode.h",
            "PATCH 2c-0: system/vold/Decrypt.cpp include keymint ErrorCode.h",
        )
        replace_once(
            dc,
            "    for (int i = 0; i < 100; i++) {\n"
            "        if (AServiceManager_checkService(\"android.system.keystore2.IKeystoreService/default\") !=\n"
            "            nullptr) {\n"
            "            synced = copied;\n"
            "            return copied;\n"
            "        }\n"
            "        usleep(100000);\n"
            "    }",
            "    for (int i = 0; i < 120; i++) {\n"
            "        ::ndk::SpAIBinder ks_b(AServiceManager_checkService(\n"
            "                \"android.system.keystore2.IKeystoreService/default\"));\n"
            "        ::ndk::SpAIBinder auth_b(AServiceManager_checkService(\n"
            "                \"android.security.authorization\"));\n"
            "        if (ks_b.get() != nullptr && auth_b.get() != nullptr &&\n"
            "            AIBinder_ping(ks_b.get()) == STATUS_OK &&\n"
            "            AIBinder_ping(auth_b.get()) == STATUS_OK) {\n"
            "            // Allow keystore2 background SharedSecret negotiation to conclude.\n"
            "            usleep(400000);\n"
            "            synced = copied;\n"
            "            return copied;\n"
            "        }\n"
            "        usleep(100000);\n"
            "    }",
            "Allow keystore2 background SharedSecret negotiation",
            "PATCH 2c-1: system/vold/Decrypt.cpp syncKeystoreDb wait for ping + auth + SharedSecret settle",
        )
        replace_once(
            dc,
            "    ks2::KeyEntryResponse keyEntryResponse;\n"
            "    ::ndk::SpAIBinder keystoreBinder(\n"
            "            AServiceManager_checkService(\"android.system.keystore2.IKeystoreService/default\"));\n"
            "    auto keystore = ks2::IKeystoreService::fromBinder(keystoreBinder);\n"
            "    if (auto rc = keystore->getKeyEntry(keyDescriptor(keystore_alias), &keyEntryResponse);\n"
            "        !rc.isOk()) {\n"
            "        if (auto error = unwrapError(rc);\n"
            "            static_cast<ks2::ResponseCode>(error) == ks2::ResponseCode::KEY_NOT_FOUND) {\n"
            "            printf(\"key not found\\n\");\n"
            "        } else {\n"
            "            printf(\"Failed to get key entry: %s\\n\", rc.getDescription().c_str());\n"
            "        }\n"
            "        return disk_decryption_secret_key;\n"
            "    }\n"
            "    ks2::CreateOperationResponse encOperationResponse;\n"
            "    auto begin_rc = keyEntryResponse.iSecurityLevel->createOperation(\n"
            "            keyEntryResponse.metadata.key, begin_params.vector_data(), true, &encOperationResponse);\n"
            "    if (!begin_rc.isOk()) {\n"
            "        printf(\"Begin Operation failed\\n\");\n"
            "        return disk_decryption_secret_key;\n"
            "    }",
            "    ks2::KeyEntryResponse keyEntryResponse;\n"
            "    ::ndk::SpAIBinder keystoreBinder(\n"
            "            waitForService(\"android.system.keystore2.IKeystoreService/default\"));\n"
            "    auto keystore = ks2::IKeystoreService::fromBinder(keystoreBinder);\n"
            "    if (!keystore) {\n"
            "        printf(\"Failed to connect to keystore2 service\\n\");\n"
            "        return disk_decryption_secret_key;\n"
            "    }\n"
            "    auto isTransientDecryptErr = [](const ndk::ScopedAStatus& st) -> bool {\n"
            "        if (st.isOk()) return false;\n"
            "        if (st.getExceptionCode() != EX_SERVICE_SPECIFIC) return true;\n"
            "        const int32_t e = st.getServiceSpecificError();\n"
            "        return e == static_cast<int32_t>(ks2::ResponseCode::SYSTEM_ERROR) ||\n"
            "               e == static_cast<int32_t>(ks2::ResponseCode::BACKEND_BUSY) ||\n"
            "               e == static_cast<int32_t>(keymint::ErrorCode::SECURE_HW_BUSY) ||\n"
            "               e == static_cast<int32_t>(keymint::ErrorCode::SECURE_HW_COMMUNICATION_FAILED) ||\n"
            "               e == static_cast<int32_t>(keymint::ErrorCode::KEYMINT_NOT_CONFIGURED) ||\n"
            "               e == static_cast<int32_t>(keymint::ErrorCode::HARDWARE_TYPE_UNAVAILABLE) ||\n"
            "               e == static_cast<int32_t>(keymint::ErrorCode::HARDWARE_NOT_YET_AVAILABLE);\n"
            "    };\n"
            "    ndk::ScopedAStatus rc;\n"
            "    for (int attempt = 0; attempt < 6; ++attempt) {\n"
            "        rc = keystore->getKeyEntry(keyDescriptor(keystore_alias), &keyEntryResponse);\n"
            "        if (rc.isOk() || !isTransientDecryptErr(rc)) break;\n"
            "        usleep(300000);\n"
            "    }\n"
            "    if (!rc.isOk()) {\n"
            "        if (auto error = unwrapError(rc);\n"
            "            static_cast<ks2::ResponseCode>(error) == ks2::ResponseCode::KEY_NOT_FOUND) {\n"
            "            printf(\"key not found\\n\");\n"
            "        } else {\n"
            "            printf(\"Failed to get key entry: %s\\n\", rc.getDescription().c_str());\n"
            "        }\n"
            "        return disk_decryption_secret_key;\n"
            "    }\n"
            "    ks2::CreateOperationResponse encOperationResponse;\n"
            "    ndk::ScopedAStatus begin_rc;\n"
            "    for (int attempt = 0; attempt < 6; ++attempt) {\n"
            "        begin_rc = keyEntryResponse.iSecurityLevel->createOperation(\n"
            "                keyEntryResponse.metadata.key, begin_params.vector_data(), true,\n"
            "                &encOperationResponse);\n"
            "        if (begin_rc.isOk() || !isTransientDecryptErr(begin_rc)) break;\n"
            "        usleep(300000);\n"
            "    }\n"
            "    if (!begin_rc.isOk()) {\n"
            "        printf(\"Begin Operation failed: %s\\n\", begin_rc.getDescription().c_str());\n"
            "        return disk_decryption_secret_key;\n"
            "    }",
            "isTransientDecryptErr",
            "PATCH 2c-2: system/vold/Decrypt.cpp transient retry in unwrapSyntheticPasswordBlob",
        )
        replace_once(
            dc,
            "    if (aidl_gk_device) {\n"
            "        AidlGatekeeperVerifyResp rsp;\n"
            "        const auto result = aidl_gk_device->verify(fakeUid(user_id), 0 /* challenge */, pwd_handle_hidl,\n"
            "                                             gk_pwd_token_hidl, &rsp);\n"
            "        free(gk_pwd_token);\n"
            "        if (!result.isOk()) {",
            "    if (aidl_gk_device) {\n"
            "        AidlGatekeeperVerifyResp rsp;\n"
            "        ndk::ScopedAStatus result;\n"
            "        for (int attempt = 0; attempt < 5; ++attempt) {\n"
            "            result = aidl_gk_device->verify(fakeUid(user_id), 0 /* challenge */, pwd_handle_hidl,\n"
            "                                            gk_pwd_token_hidl, &rsp);\n"
            "            // Retry ONLY on Binder transport error; NEVER retry wrong password!\n"
            "            if (result.isOk()) break;\n"
            "            usleep(300000);\n"
            "        }\n"
            "        free(gk_pwd_token);\n"
            "        if (!result.isOk()) {",
            "Retry ONLY on Binder transport error; NEVER retry wrong password",
            "PATCH 2c-3: system/vold/Decrypt.cpp Binder-only transient retry in Gatekeeper_Verify",
        )
        replace_once(
            dc,
            "    auto binder_result = service->addAuthToken(authToken);\n"
            "    if (!binder_result.isOk()) {",
            "    ndk::ScopedAStatus binder_result;\n"
            "    for (int attempt = 0; attempt < 5; ++attempt) {\n"
            "        binder_result = service->addAuthToken(authToken);\n"
            "        if (binder_result.isOk()) break;\n"
            "        usleep(250000);\n"
            "    }\n"
            "    if (!binder_result.isOk()) {",
            "service->addAuthToken(authToken);\n        if (binder_result.isOk()) break;",
            "PATCH 2c-4: system/vold/Decrypt.cpp transient retry on addAuthToken",
        )


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--repo-root", required=True, type=Path)
    ap.add_argument("--aosp-root", type=Path, default=None)
    ap.add_argument("--recovery-dir", type=Path, default=None)
    args = ap.parse_args()

    rec_dir = args.recovery_dir or (args.aosp_root / "bootable" / "recovery")
    if not (rec_dir / "gui2" / "gui2.cpp").is_file():
        print(f"ERROR: recovery dir not valid: {rec_dir}", file=sys.stderr)
        return 2

    patch_tools_and_additions(args.repo_root, rec_dir)
    patch_gui2_android_bp(rec_dir)
    patch_aurora_glass_theme(rec_dir)
    patch_home_and_actions(rec_dir)
    patch_install_confirm_avb_guard(rec_dir)
    patch_advanced_page(rec_dir)
    patch_router_and_state(rec_dir)
    patch_i18n(rec_dir)
    patch_wifi_backend(rec_dir)
    patch_gui2_cpp(rec_dir)
    patch_a16_a17_decryption_core(args.aosp_root, rec_dir)

    print("==> ALL Gugu-YARP v2.0.6 Aurora Bento Glass patches applied cleanly!")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
