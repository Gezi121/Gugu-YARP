#ifndef GUI2_PAGES_GUGU_AVB_PAGE_H
#define GUI2_PAGES_GUGU_AVB_PAGE_H

#include <cstddef>
#include <string>
#include <vector>

#include "core/ui_metrics.h"
#include "i18n/i18n.h"
#include "lvgl.h"

namespace gui2_pages {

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

  // Two-folder top tab: 0 = 分区签名 (Manual Signer), 1 = 实时状态 (Live Monitor)
  int active_tab = 0;
  lv_event_cb_t tab_callback = nullptr;
  const int* tab_values = nullptr;

  std::string slot_label;
  std::string key_summary;
  bool busy = false;
  std::string status_banner;
  bool status_is_error = false;

  // --- Folder 1: Manual Partition Signer (分区签名) ---
  // Partition indices: 0=boot, 1=init_boot, 2=vendor_boot, 3=dtbo,
  //                    4=recovery, 5=vbmeta, 6=vbmeta_system, 7=vbmeta_vendor
  int manual_part = 1;  // Default: init_boot (most frequently patched/signed)
  bool manual_use_device_part = false;
  std::string manual_target_img;
  bool manual_use_device_vbmeta = true;
  std::string manual_vbmeta_img;
  // Sign scheme: 0=链式, 1=非链, 2=AOSP 标准, 3=自定义
  int manual_scheme = 2;
  std::string manual_custom_key_pem;
  bool manual_custom_chained = true;
  bool manual_custom_disable_verity = false;
  bool has_signed_output = false;
  std::string signed_output_title;
  std::string signed_output_detail;

  lv_event_cb_t manual_part_callback = nullptr;
  const int* manual_part_values = nullptr;
  lv_event_cb_t manual_use_device_part_callback = nullptr;
  lv_event_cb_t manual_pick_target_callback = nullptr;
  lv_event_cb_t manual_use_device_vbmeta_callback = nullptr;
  lv_event_cb_t manual_pick_vbmeta_callback = nullptr;
  lv_event_cb_t manual_scheme_callback = nullptr;
  const int* manual_scheme_values = nullptr;
  lv_event_cb_t manual_pick_key_callback = nullptr;
  lv_event_cb_t manual_custom_chain_callback = nullptr;
  const int* manual_custom_chain_values = nullptr;
  lv_event_cb_t manual_custom_flags_callback = nullptr;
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
