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
  std::string slot_label;
  std::string key_summary;
  bool chained_mode = false;
  bool block_unsafe = true;
  bool auto_sign_on_flash = true;
  bool busy = false;
  std::string status_banner;
  bool status_is_error = false;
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
