#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "components/icon.h"
#include "components/swipe_slider.h"
#include "core/ui_helpers.h"
#include "core/ui_metrics.h"
#include "gui2_svg_assets.h"
#include "gui2_svg_cache.h"
#include "i18n/i18n.h"
#include "lvgl.h"
#include "pages/action_definitions.h"
#include "pages/gugu_about_page.h"
#include "pages/gugu_avb_page.h"
#include "pages/gugu_battery_page.h"
#include "pages/gugu_edl_page.h"
#include "pages/gugu_modules_page.h"
#include "pages/gugu_pack_page.h"
#include "pages/gugu_patch_page.h"
#include "pages/gugu_sn_page.h"
#include "pages/home_page.h"
#include "pages/install_confirm_page.h"
#include "pages/wifi_page.h"
#include "shell/bottom_navigation.h"
#include "shell/gui_shell_base.h"
#include "shell/navigation_fade.h"
#include "shell/page_scaffold.h"
#include "shell/status_bar.h"
#include "theme/font_manager.h"

// Lenovo Legion Y700 Gen 4 (TB322FC) 8.8" physical geometry: 1904 x 3040, 119mm x 190mm
static constexpr int kFbWidth = 1904;
static constexpr int kFbHeight = 3040;

extern "C" {
int gr_fb_width(void) { return kFbWidth; }
int gr_fb_height(void) { return kFbHeight; }
bool gr_fb_physical_size(int* width_mm, int* height_mm) {
  if (width_mm) *width_mm = 119;
  if (height_mm) *height_mm = 190;
  return true;
}
}

namespace gui2_core {
void vibrate_slider() {}
}

namespace {

std::vector<uint32_t> g_fb(kFbWidth * kFbHeight, 0);

void flush_cb(lv_display_t* disp, const lv_area_t* area, uint8_t* px_map) {
  const uint32_t* src = reinterpret_cast<const uint32_t*>(px_map);
  const int w = area->x2 - area->x1 + 1;
  for (int y = area->y1; y <= area->y2; ++y) {
    if (y >= 0 && y < kFbHeight) {
      int x0 = std::max(0, static_cast<int>(area->x1));
      int x1 = std::min(kFbWidth - 1, static_cast<int>(area->x2));
      if (x1 >= x0) {
        std::memcpy(&g_fb[y * kFbWidth + x0], src + (y - area->y1) * w + (x0 - area->x1),
                    static_cast<size_t>(x1 - x0 + 1) * sizeof(uint32_t));
      }
    }
  }
  lv_display_flush_ready(disp);
}

void save_ppm(const std::string& path) {
  std::ofstream f(path, std::ios::binary);
  f << "P6\n" << kFbWidth << " " << kFbHeight << "\n255\n";
  std::vector<uint8_t> row(kFbWidth * 3);
  for (int y = 0; y < kFbHeight; ++y) {
    const uint32_t* s = &g_fb[y * kFbWidth];
    for (int x = 0; x < kFbWidth; ++x) {
      uint32_t px = s[x];
      row[x * 3 + 0] = static_cast<uint8_t>((px >> 16) & 0xFF);
      row[x * 3 + 1] = static_cast<uint8_t>((px >> 8) & 0xFF);
      row[x * 3 + 2] = static_cast<uint8_t>(px & 0xFF);
    }
    f.write(reinterpret_cast<const char*>(row.data()), static_cast<std::streamsize>(row.size()));
  }
}

void render_and_dump(const std::string& out_dir, const std::string& name) {
  lv_obj_update_layout(lv_screen_active());
  lv_refr_now(nullptr);
  std::string ppm = out_dir + "/" + name + ".ppm";
  save_ppm(ppm);
  std::printf("Rendered %s (%dx%d)\n", ppm.c_str(), kFbWidth, kFbHeight);
}

struct ShellFrame {
  lv_obj_t* page_layer = nullptr;
  lv_obj_t* content = nullptr;
};

void dummy_back_cb(lv_event_t*) {}

ShellFrame setup_shell(gui2_theme::font_manager& fonts, bool dark, const char* title,
                       const char* summary, bool home_active, int bottom_reserved = 0) {
  lv_obj_clean(lv_layer_top());
  lv_obj_clean(lv_screen_active());
  lv_display_t* disp = lv_display_get_default();
  lv_display_set_theme(disp, lv_theme_default_init(disp, lv_palette_main(LV_PALETTE_BLUE),
                                                   lv_palette_main(LV_PALETTE_RED), dark,
                                                   LV_FONT_DEFAULT));

  gui2_shell::gui_shell_base_options opt;
  opt.dark = dark;
  opt.screen = lv_screen_active();
  opt.text_font = fonts.text();
  opt.status_font = fonts.status();
  opt.brand_font = fonts.brand();
  opt.bold_font = fonts.bold();
  opt.keyboard_font = fonts.keyboard();
  opt.recording_text = "REC";
  auto base = gui2_shell::create_gui_shell_base(opt);

  if (base.status.time_label != nullptr) lv_label_set_text(base.status.time_label, "09:41");
  if (base.status.battery_value != nullptr) lv_label_set_text(base.status.battery_value, "96%");

  auto sc = gui2_shell::build_page_scaffold(
      base.page_layer, gui2_core::ui, title, summary,
      bottom_reserved > 0 ? bottom_reserved : gui2_core::navigation_safe_area(),
      home_active ? nullptr : dummy_back_cb, nullptr);

  gui2_shell::create_navigation_fade(lv_screen_active(), gui2_core::ui);
  gui2_shell::create_bottom_navigation(lv_screen_active(), gui2_core::ui, home_active, nullptr,
                                       nullptr, true);

  return {base.page_layer, sc.content};
}

}  // namespace

int main(int argc, char** argv) {
  std::string out_dir = (argc >= 2) ? argv[1] : "/tmp/gugu_previews";

  lv_init();
  lv_display_t* disp = lv_display_create(kFbWidth, kFbHeight);
  lv_display_set_color_format(disp, LV_COLOR_FORMAT_XRGB8888);
  std::vector<uint8_t> draw_buf(kFbWidth * 128 * 4);
  lv_display_set_buffers(disp, draw_buf.data(), nullptr, draw_buf.size(),
                         LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(disp, flush_cb);

  const float scale = gui2_core::ui_scale_for(kFbWidth, kFbHeight, 119);
  gui2_theme::font_manager fonts;
  if (!fonts.initialize(scale)) {
    std::fprintf(stderr, "ERROR: Failed initializing TinyTTF fonts!\n");
    return 1;
  }

  const auto& zh = gui2_i18n::get_language_pack(gui2_i18n::language_id::ZH_CN);

  // 1. Aurora Midnight Glass Dark Home (Bento Control Center!)
  {
    auto sf = setup_shell(fonts, true, "Gugu-YARP", "", true);
    gui2_pages::home_page_options opt;
    opt.content = sf.content;
    opt.metrics = &gui2_core::ui;
    opt.strings = &zh;
    opt.actions = gui2_pages::action_definitions();
    opt.action_count = gui2_pages::action_definition_count();
    opt.hero_device_title = "拯救者 Y700 四代";
    opt.hero_device_subtitle = "TB322FC · SM8750P · Android 16 / 17";
    opt.hero_slot_text = "Slot A";
    opt.hero_avb_text = "安全绿标";
    opt.hero_avb_safe = true;
    opt.hero_decrypt_text = zh.gugu_hero_decrypted;
    opt.hero_decrypted = true;
    opt.hero_wifi_text = "Legion_5G";
    opt.hero_wifi_connected = true;
    opt.hero_sn_text = "HA2DEMO8";
    opt.hero_sn_ok = true;
    gui2_pages::build_home_page(opt);
    render_and_dump(out_dir, "01_home_dark");
  }

  // 2. Aurora Porcelain Glass Light Home
  {
    auto sf = setup_shell(fonts, false, "Gugu-YARP", "", true);
    gui2_pages::home_page_options opt;
    opt.content = sf.content;
    opt.metrics = &gui2_core::ui;
    opt.strings = &zh;
    opt.actions = gui2_pages::action_definitions();
    opt.action_count = gui2_pages::action_definition_count();
    opt.hero_device_title = "拯救者 Y700 四代";
    opt.hero_device_subtitle = "TB322FC · SM8750P · Android 16 / 17";
    opt.hero_slot_text = "Slot A";
    opt.hero_avb_text = "安全绿标";
    opt.hero_avb_safe = true;
    opt.hero_decrypt_text = zh.gugu_hero_decrypted;
    opt.hero_decrypted = true;
    opt.hero_wifi_text = "Legion_5G";
    opt.hero_wifi_connected = true;
    opt.hero_sn_text = "HA2DEMO8";
    opt.hero_sn_ok = true;
    gui2_pages::build_home_page(opt);
    render_and_dump(out_dir, "02_home_light");
  }

  // 3. AVB Shield & Signer Page (Emerald-Jade Gradient Hero + 2-Col Telemetry)
  {
    auto sf = setup_shell(fonts, true, zh.gugu_avb_title, "", false);
    gui2_pages::gugu_avb_page_options opt;
    opt.content = sf.content;
    opt.metrics = &gui2_core::ui;
    opt.strings = &zh;
    opt.slot_label = "拯救者 Y700 四代 (TB322FC) · 槽位 A";
    opt.slot_suffix = "_a";
    opt.key_summary = "免解 BL 公钥: AOSP testkey_rsa4096 · SHA1 2597c218...7011";
    opt.manual_part_mask = (1u << 0) | (1u << 1);  // boot + init_boot mixed demo
    opt.manual_part_imgs[0] = "/sdcard/Download/boot_6.18.img";
    opt.manual_part_imgs[1] = "/sdcard/Download/ksu_init_boot.img";
    opt.manual_use_device[5] = true;
    opt.manual_scheme = 3;  // auto-matched custom mixed mode
    opt.chained_mode = false;
    opt.block_unsafe = true;
    opt.auto_sign_on_flash = true;
    opt.status_banner = "当前槽位 7 个关键分区已全部通过 vbmeta_a 安全校验";
    opt.abl_compatible = true;
    opt.abl_summary = "兼容旧版 ABL（SHA-256 f663a333... · 支持免解 AOSP testkey 签名）";
    opt.a17_vbmeta_system_detected = false;
    opt.arb_summary = "槽位 _a 最高 AVB 回滚索引: 1788566400 (2026-09-05) · boot: 2025-02-05";
    opt.partitions = {
        {"vbmeta_a", "SHA256_RSA4096 · 6 项描述符 · flags=0", "已签名", true, false},
        {"boot_a", "链式签名 (loc 3 · os=15 · 2026-10)", "安全", true, false},
        {"init_boot_a", "内联哈希与 vbmeta_a 匹配 (os=17)", "安全", true, false},
        {"vendor_boot_a", "内联哈希与 vbmeta_a 匹配 (96 MiB)", "安全", true, false},
        {"dtbo_a", "内联哈希与 vbmeta_a 匹配 (32 MiB)", "安全", true, false},
        {"recovery_a", "链式签名 (loc 1 · Gugu-YARP 2.0.6)", "安全", true, false},
    };
    gui2_pages::build_gugu_avb_page(opt);
    render_and_dump(out_dir, "03_avb_guard_dark");

    // 14. AVB Sign Center Folder 2: Real-Time TB322FC Topology & Partition Monitor!
    auto sf_live = setup_shell(fonts, true, zh.gugu_avb_title, "", false);
    opt.content = sf_live.content;
    opt.active_tab = 1;
    opt.status_banner = "当前槽位 7 个关键分区已全部通过 TB322FC 拓扑与签名终检 (SAFE_GREEN)";
    opt.partitions = {
        {"vbmeta_a", "拓扑与签名均安全 (AOSP 2597c218 · flags=0 · 6 项)", "安全", true, false},
        {"vbmeta_system_a", "拓扑与签名均安全 (AOSP 2597c218 · loc=2 链匹配)", "安全", true, false},
        {"boot_a", "Chained AVB PASS (SHA256_RSA4096 · loc=3 · 6.18)", "安全", true, false},
        {"init_boot_a", "Inline AVB PASS (与主 vbmeta 哈希匹配 · AOSP)", "安全", true, false},
        {"vendor_boot_a", "Inline AVB PASS (VNDRBOOT 头与主 vbmeta 匹配)", "安全", true, false},
        {"dtbo_a", "Inline AVB PASS (DTBO 头与主 vbmeta 匹配)", "安全", true, false},
        {"recovery_a", "Chained AVB PASS (loc=1 · Gugu-YARP 2.0.6)", "安全", true, false},
    };
    gui2_pages::build_gugu_avb_page(opt);
    render_and_dump(out_dir, "14_avb_live_dark");
  }

  // 4. Pre-Flash AVB Red-State Warning inside Install Confirm Page
  {
    const int track_h = gui2_core::ui_px(142);
    const int reserved = gui2_core::ui.nav_height + track_h + gui2_core::ui.cards_top_gap * 2;
    auto sf = setup_shell(fonts, true, zh.install_confirm, "ksu_patched_init_boot.img", false,
                          reserved);
    gui2_backend::image_target targets[3] = {
        {"boot", "/boot", true},
        {"init_boot", "/init_boot", true},
        {"vendor_boot", "/vendor_boot", true},
    };
    gui2_pages::install_option opts[3] = {
        {zh.install_both_slots, "tw_flash_both_slots", false},
        {zh.gugu_install_auto_sign, "tw_gugu_avb_auto_sign", true},
        {zh.gugu_install_chained_mode, "tw_gugu_avb_chained", false},
    };
    const int idx[3] = {0, 1, 2};
    gui2_pages::install_confirm_page_options opt;
    opt.content = sf.content;
    opt.metrics = &gui2_core::ui;
    opt.strings = &zh;
    opt.image = true;
    opt.folder = "/sdcard/Download";
    opt.file = "ksu_patched_init_boot.img";
    opt.targets = targets;
    opt.target_count = 3;
    opt.target_indices = idx;
    opt.selected_target = 1;
    opt.option_list = opts;
    opt.option_count = 3;
    opt.option_indices = idx;
    opt.avb_guard_safe = false;
    opt.avb_guard_text =
        "防爆红预警：检测到未签名的 init_boot 镜像！免解 BL 直接刷入将触发 Red State 爆红。\n"
        "已自动启用「刷前 AVB 签名」，滑动确认后将自动签名并同步 vbmeta_a 再安全刷入。";
    gui2_pages::build_install_confirm_page(opt);
    gui2_components::swipe_slider slider;
    slider.create(sf.page_layer, gui2_core::ui, gui2_core::ui.content_left,
                  gui2_core::ui.height - gui2_core::ui.status_height - gui2_core::ui.nav_height -
                      track_h - gui2_core::ui.cards_top_gap,
                  gui2_core::ui.content_width, track_h, zh.swipe_install, nullptr, nullptr);
    render_and_dump(out_dir, "04_preflash_avb_warning");
  }

  // 5. GitHub Online Patcher + Auto-Sign Page
  {
    auto sf = setup_shell(fonts, true, zh.gugu_patch_title, "", false);
    gui2_pages::gugu_patch_page_options opt;
    opt.content = sf.content;
    opt.metrics = &gui2_core::ui;
    opt.strings = &zh;
    opt.wifi_ssid = "Legion_5G";
    opt.detected_kmi = "android15-6.6";
    opt.selected_repo = 1;
    opt.selected_mirror = 1;
    opt.source_mode = 1;
    opt.custom_image_path = "/sdcard/Download/stock_init_boot.img";
    opt.chained_mode = false;
    opt.status_text = "[全检通过] SukiSU-Nova v3.0.0 · ramdisk 深检通过 · SAFE_GREEN（已安全刷入并回读复核）";
    opt.repos = {
        {"kernelsu", "KernelSU 官方版", "tiann/KernelSU", "init_boot", "v3.3.2"},
        {"sukisu", "SukiSU-Nova", "SukiSU-Nova/SukiSU-Nova", "init_boot", "v3.0.0"},
        {"bakasu", "BakaSU", "Baka-SU/BakaSU", "init_boot", "v1.0.0"},
        {"ksun", "KernelSU-Next", "KernelSU-Next/KernelSU-Next", "init_boot", "v3.4.2"},
        {"anykernel3", "AnyKernel3 内核", "osm0sis/AnyKernel3", "boot", "本地/在线"},
        {"apatch", "APatch", "bmax121/APatch", "boot", "11107"},
    };
    opt.log_lines = {
        "[1/6] 源镜像校验通过 · 实测系统 boot 内核 KMI: android15-6.6",
        "[2/6] 下载并校验 LKM 模块 vermagic: 6.6.89-android15-8",
        "[3/6] 修补产物深检通过: ramdisk 深检通过 (init + kernelsu.ko)",
        "[4/6] 非链签名 init_boot 并同步 vbmeta_a -> 交叉验签 SAFE_GREEN",
        "[5/6] 写入 init_boot_a / vbmeta_a 并完成 SHA-256 逐字节回读校验",
        "[6/6] 实盘 UFS 复核通过：init_boot 与 vbmeta 均为安全绿标！",
    };
    gui2_pages::build_gugu_patch_page(opt);
    render_and_dump(out_dir, "05_github_patch_dark");
  }

  // 6. Y700 SN Inspector, Backup & Self-Rescue Page
  {
    auto sf = setup_shell(fonts, true, zh.gugu_sn_title, "", false);
    gui2_pages::gugu_sn_page_options opt;
    opt.content = sf.content;
    opt.metrics = &gui2_core::ui;
    opt.strings = &zh;
    opt.health_code = 0;
    opt.devinfo_gsn = "HA2DEMO8";
    opt.persist_gsn = "";
    opt.persist_healthy = true;
    opt.psn = "8SSP69A6R5W7HA1255C00KM";
    opt.model_sku = "TB322FC · SM8750P · 16+512 普通版";
    opt.backup_count = 2;
    opt.latest_backup_name = "HA2DEMO8_20261228_094012";
    opt.selected_edition = 1;
    opt.selected_gen_mode = 1;
    opt.custom_sn_text = "HA2DEMO8";
    opt.status_banner = "SHA-256 备份已保存至 /sdcard/Gugu-YARP/sn_backup/";
    gui2_pages::build_gugu_sn_page(opt);
    render_and_dump(out_dir, "06_sn_rescue_dark");
  }

  // 7. Qualcomm 9008 -> Recovery Flashable ZIP Converter Page (Pure 9008 + Unextracted Archives!)
  {
    auto sf = setup_shell(fonts, true, zh.gugu_edl_title, "", false);
    gui2_pages::gugu_edl_page_options opt;
    opt.content = sf.content;
    opt.metrics = &gui2_core::ui;
    opt.strings = &zh;
    opt.selected_pkg = 0;
    opt.auto_avb_sign = true;
    opt.include_firmware = false;
    opt.flash_both_slots = false;
    opt.status_banner = "扫描完成：已识别 2 个 9008 线刷包（支持已解压目录与未解压 .zip/.7z/.tar.gz）";
    opt.packages = {
        {"TB322FC_ColorOS17_V10.4_9008.7z [压缩包]",
         "/sdcard/Download/TB322FC_ColorOS17_V10.4_9008.7z",
         "XML: 6 · 核心分区: 11 (8.6 GiB) · 底层固件: 36 · 已保护跳过 GPT/SN/persist: 15"},
        {"TB322FC_ZUXOS_2.5_Stock_9008", "/sdcard/Download/TB322FC_ZUXOS_2.5_Stock_9008",
         "XML: 6 · 核心分区: 11 (7.4 GiB) · 底层固件: 36 · 已保护跳过 GPT/SN/persist: 15"},
    };
    opt.log_lines = {
        "[9008 解压] 支持直接解析未解压 .zip / .7z / .tar.gz，执行时自动解压并在结束后清理缓存",
        "[gugu_avb] 检测到 init_boot 未签名，已自动执行非链式 AVB 签名并同步 vbmeta.img",
        "[gugu_edl] ZIP64 STORE 无损打包完成，支持直接卡刷或免转换流式直刷！",
    };
    gui2_pages::build_gugu_edl_page(opt);
    render_and_dump(out_dir, "07_edl_9008_dark");
  }

  // 9. Standalone Partition Flashable ZIP Creator Page!
  {
    auto sf = setup_shell(fonts, true, "制作分区卡刷包", "", false);
    gui2_pages::gugu_pack_page_options opt;
    opt.content = sf.content;
    opt.metrics = &gui2_core::ui;
    opt.strings = &zh;
    opt.slot_label = "本机分区卡刷包制作 · 当前槽位 A";
    opt.pack_part_mask = (1u << 0) | (1u << 1) | (1u << 5);
    opt.pack_auto_fix_avb = false;
    opt.flash_both_slots = false;
    opt.status_banner =
        "[警报] 已生成卡刷包（3 个分区），发现 1 项安全 / AVB 签名异常提醒 -> GuguPack_custom.zip";
    opt.status_is_error = true;
    opt.avb_warnings = {
        "[签名异常提醒] init_boot：检测到未签名/已修改镜像（免解 BL 机友直接刷入可能爆红！）",
    };
    opt.log_lines = {
        "[AVB 正常] boot: Chained AVB PASS (SHA256_RSA4096, key 2597c218)",
        "[签名异常提醒] init_boot: Broken AVB footer -> RED STATE RISK!",
        "[AVB 正常] vbmeta: vbmeta valid (AOSP testkey_rsa4096, flags=0)",
    };
    gui2_pages::build_gugu_pack_page(opt);
    render_and_dump(out_dir, "09_pack_parts_dark");
  }

  // 11. SN Rescue 3-Second Red Exclamation High-Risk Confirm Modal Preview!
  {
    auto sf = setup_shell(fonts, true, zh.gugu_sn_title, "", false);
    gui2_pages::gugu_sn_page_options opt;
    opt.content = sf.content;
    opt.metrics = &gui2_core::ui;
    opt.strings = &zh;
    opt.health_code = 0;
    opt.devinfo_gsn = "HA2DEMO8";
    opt.persist_gsn = "";
    opt.persist_healthy = true;
    opt.psn = "8SSP69A6R5W7HA1255C00KM";
    opt.model_sku = "TB322FC · SM8750P · 16+512 普通版";
    opt.backup_count = 2;
    opt.latest_backup_name = "HA2DEMO8_20261228_094012";
    opt.selected_edition = 1;
    opt.selected_gen_mode = 1;
    opt.custom_sn_text = "HA2DEMO8";
    gui2_pages::build_gugu_sn_page(opt);
    gui2_pages::gugu_danger_confirm_options dopts;
    dopts.metrics = &gui2_core::ui;
    dopts.title = "高危操作确认：一键自救写入本机";
    dopts.body =
        "即将把新序列号写入本机 devinfo 与 persist/.sn.bin 分区，请核对目标版本与 SN。\n"
        "注意：序列号变动后必须双清（清除 Cache + 格式化 Data）！";
    dopts.backup_note =
        "安全保障：写入前默认自动备份当前原机序列号至 /sdcard/Download/Y700_SN_Backup/（写入完成后请务必双清）";
    dopts.cancel_text = "取消";
    dopts.confirm_text = "确定写入";
    dopts.countdown_seconds = 3;
    gui2_pages::show_gugu_danger_confirm(dopts);
    render_and_dump(out_dir, "11_sn_confirm_modal");
  }

  // 8. Root Modules Anti-Bootloop Manager (Aurora Porcelain Light)
  {
    auto sf = setup_shell(fonts, false, zh.gugu_modules_title, "", false);
    gui2_pages::gugu_modules_page_options opt;
    opt.content = sf.content;
    opt.metrics = &gui2_core::ui;
    opt.strings = &zh;
    opt.status_banner = "检测到 4 个 Root 模块，关闭异常模块后重启即可恢复";
    opt.modules = {
        {"zygisk_next", "Zygisk Next", "v1.2.8", "Dr-TSNG", false},
        {"tricky_store", "Tricky Store", "v1.3.0", "5ec1cff", false},
        {"susfs4ksu", "SUSFS4KSU", "v1.5.5", "simonpunk", false},
        {"bad_font_mod", "异常字体测试模块（已禁用）", "v0.1", "user", true},
    };
    gui2_pages::build_gugu_modules_page(opt);
    render_and_dump(out_dir, "08_modules_rescue_light");
  }

  // 10. About Gugu-YARP Page (Author Ge_zi + QQ Group 811503622 + Upstream YARP Credits!)
  {
    auto sf = setup_shell(fonts, true, "关于 Gugu-YARP", "", false);
    gui2_pages::gugu_about_page_options opt;
    opt.content = sf.content;
    opt.metrics = &gui2_core::ui;
    opt.strings = &zh;
    gui2_pages::build_gugu_about_page(opt);
    render_and_dump(out_dir, "10_about_dark");
  }

  // 12. Battery Info & Dual-Cell MM8013 (0xF2) Fuse Check Page!
  {
    auto sf = setup_shell(fonts, true, "电池信息与熔断检测", "", false);
    gui2_pages::gugu_battery_page_options opt;
    opt.content = sf.content;
    opt.metrics = &gui2_core::ui;
    opt.strings = &zh;
    opt.has_result = true;
    opt.usb_online = 0;
    opt.date_cached = true;
    opt.severity = 0;
    opt.verdict_headline = "正常 · 未触发原厂熔断条件";
    opt.verdict_summary = "FG1 2025-04-12 / FG2 2025-04-15（差 3 天）· 双电芯厂商与电压均通过原厂判定";
    opt.soh_text = "96.4%";
    opt.capacity_text = "82% · 放电中";
    opt.capacity_mah_text = "7330 / 7600 mAh";
    opt.cycle_text = "68 次";
    opt.temp_text = "29.2 °C";
    opt.voltage_text = "4118 mV";
    opt.current_text = "-420 mA";
    opt.status_health_text = "Good · Li-ion · 未插电 (5s 低频安全)";
    opt.fg1_date_text = "2025-04-12 [250412]";
    opt.fg2_date_text = "2025-04-15 [250415]";
    opt.day_diff_text = "相差 3 天（ADSP <=366 / ZUXOS <=365 通过）";
    opt.manu_text = "FG1 厂商代码 1 / FG2 厂商代码 1（一致）";
    opt.cell_volt_text = "FG1 4116 mV / FG2 4119 mV（均 >= 3000 mV）";
    opt.rule_audit_text =
        "[通过] 1. 日期合法性 (ADSP 0x6004c460)：双电芯有效 YYMMDD 且 >=2024\n"
        "[通过] 2. 双电芯日期跨度：3 天 <= 365 天（未触发 STATE=3 锁旁路）\n"
        "[通过] 3. 双电芯厂商一致性：FG1 与 FG2 一致（未触发 STATE=2）\n"
        "[通过] 4. 双电芯在线电压：双电芯均 >= 3000 mV";
    gui2_pages::build_gugu_battery_page(opt);
    render_and_dump(out_dir, "12_battery_fuse_dark");
  }

  // 15. Wi-Fi Page with Read-Only System WifiConfigStore.xml Sync!
  {
    auto sf = setup_shell(fonts, true, zh.wifi_title, "", false);
    gui2_backend::wifi_network nets[4];
    nets[0].ssid = "Legion_5G";
    nets[0].bssid = "aa:bb:cc:dd:ee:01";
    nets[0].signal_dbm = -44;
    nets[0].security = gui2_backend::wifi_security::WPA2;
    nets[0].has_saved_cred = true;

    nets[1].ssid = "咕咕工作室_WiFi6";
    nets[1].bssid = "aa:bb:cc:dd:ee:02";
    nets[1].signal_dbm = -53;
    nets[1].security = gui2_backend::wifi_security::WPA3;
    nets[1].has_saved_cred = true;

    nets[2].ssid = "Office_Encrypted_5G";
    nets[2].bssid = "aa:bb:cc:dd:ee:03";
    nets[2].signal_dbm = -61;
    nets[2].security = gui2_backend::wifi_security::WPA2;
    nets[2].system_encrypted = true;

    nets[3].ssid = "Guest_2.4G";
    nets[3].bssid = "aa:bb:cc:dd:ee:04";
    nets[3].signal_dbm = -72;
    nets[3].security = gui2_backend::wifi_security::OPEN;

    const int nidx[4] = {0, 1, 2, 3};
    gui2_pages::wifi_page_options opt;
    opt.content = sf.content;
    opt.metrics = &gui2_core::ui;
    opt.strings = &zh;
    opt.log_font = fonts.status();
    opt.service_running = true;
    opt.networks = nets;
    opt.network_count = 4;
    opt.network_indices = nidx;
    opt.connected_ssid = "Legion_5G";
    auto wv = gui2_pages::build_wifi_page(opt);
    if (wv.log.empty_label != nullptr) {
      lv_label_set_text(
          wv.log.empty_label,
          "已只读同步系统 Wi-Fi（明文可用 2 / Keystore加密 1）\n"
          "已自动免密连接 Legion_5G (IPv4 ready · DNS 223.5.5.5)");
    }
    render_and_dump(out_dir, "15_wifi_saved_dark");
  }

  fonts.shutdown();
  return 0;
}
