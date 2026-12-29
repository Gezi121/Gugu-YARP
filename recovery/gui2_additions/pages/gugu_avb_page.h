#ifndef GUI2_PAGES_GUGU_AVB_PAGE_H
#define GUI2_PAGES_GUGU_AVB_PAGE_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/ui_metrics.h"
#include "i18n/i18n.h"
#include "lvgl.h"

namespace gui2_pages {

static constexpr int kAvbManualPartCount = 8;

// Partition indices:
//   0 = boot          (chained, loc=3)
//   1 = init_boot     (non-chained inline hash in vbmeta)
//   2 = vendor_boot   (non-chained inline hash in vbmeta)
//   3 = dtbo          (non-chained inline hash in vbmeta)
//   4 = recovery      (chained, loc=1)
//   5 = vbmeta        (shared master vbmeta table)
//   6 = vbmeta_system (standalone chained vbmeta table, loc=2)
//   7 = vbmeta_vendor (standalone vbmeta table)

// Returns whether partition index (0..7) is a chained child partition (boot / recovery).
bool gugu_avb_part_is_chained_child(int part_idx);

// Returns whether partition index (0..7) is an inline-hash child partition
// (init_boot / vendor_boot / dtbo).
bool gugu_avb_part_is_hash_child(int part_idx);

// Auto-selected signing scheme for the selected partition bitmask:
//   0 = 链式签名, 1 = 非链签名, 2 = AOSP 标准, 3 = 自定义(混合链式+非链)
int gugu_avb_auto_scheme_for_mask(uint32_t part_mask);

// Returns whether scheme (0..3) is valid/enabled for the selected partition bitmask.
bool gugu_avb_scheme_enabled(uint32_t part_mask, int scheme);

struct gugu_avb_part_row {
  std::string name;
  std::string detail;
  std::string badge;
  bool safe = false;
  bool warning = false;
};

struct gugu_avb_page_options {
  lv_obj_t* content = nullptr;
  const gui2_core::ui_metrics* metrics = nullptr;
  const gui2_i18n::language_pack* strings = nullptr;

  // Two-folder top tab: 0 = 分区签名 (Multi-Partition Signer), 1 = 实时状态 (Live Monitor)
  int active_tab = 0;
  lv_event_cb_t tab_callback = nullptr;
  const int* tab_values = nullptr;

  std::string slot_label;
  std::string slot_suffix = "_a";
  std::string key_summary;
  bool busy = false;
  std::string status_banner;
  bool status_is_error = false;

  // --- Folder 1: Multi-Partition Signer (分区签名) ---
  uint32_t manual_part_mask = (1u << 1);  // Default: init_boot
  std::array<bool, kAvbManualPartCount> manual_use_device = {
      false, false, false, false, false, true, false, false};  // vbmeta defaults to device
  std::array<std::string, kAvbManualPartCount> manual_part_imgs;
  // Sign scheme: 0=链式, 1=非链, 2=AOSP 标准, 3=自定义(同时签名链式与非链)
  int manual_scheme = 1;
  bool has_signed_output = false;
  std::string signed_output_title;
  std::string signed_output_detail;

  lv_event_cb_t manual_part_toggle_callback = nullptr;
  const int* manual_part_values = nullptr;
  lv_event_cb_t manual_pick_file_callback = nullptr;
  lv_event_cb_t manual_toggle_device_callback = nullptr;
  lv_event_cb_t manual_scheme_callback = nullptr;
  const int* manual_scheme_values = nullptr;
  lv_event_cb_t manual_export_callback = nullptr;
  lv_event_cb_t manual_flash_callback = nullptr;

  // --- Folder 2: Live Monitor & Flash Guard (实时状态) ---
  bool chained_mode = false;
  bool block_unsafe = true;
  bool auto_sign_on_flash = true;
  std::string abl_summary;
  bool abl_compatible = true;
  bool a17_vbmeta_system_detected = false;
  std::string arb_summary;
  std::vector<gugu_avb_part_row> partitions;
  lv_event_cb_t mode_callback = nullptr;
  const int* mode_values = nullptr;
  lv_event_cb_t block_unsafe_callback = nullptr;
  lv_event_cb_t auto_sign_callback = nullptr;
  lv_event_cb_t refresh_callback = nullptr;
  lv_event_cb_t sign_part_callback = nullptr;
  const int* sign_part_indices = nullptr;
  lv_event_cb_t sign_all_callback = nullptr;
  lv_event_cb_t migrate_a17_callback = nullptr;
  lv_event_cb_t arb_sync_callback = nullptr;

  lv_event_cb_t press_guard_callback = nullptr;
};

void build_gugu_avb_page(const gugu_avb_page_options& options);

}  // namespace gui2_pages

#endif
