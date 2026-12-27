#ifndef GUI2_PAGES_GUGU_EDL_PAGE_H
#define GUI2_PAGES_GUGU_EDL_PAGE_H

#include <cstddef>
#include <string>
#include <vector>

#include "core/ui_metrics.h"
#include "i18n/i18n.h"
#include "lvgl.h"

namespace gui2_pages {

struct gugu_edl_pkg_row {
  std::string name;
  std::string path;
  std::string summary;
};

struct gugu_edl_page_options {
  lv_obj_t* content = nullptr;
  const gui2_core::ui_metrics* metrics = nullptr;
  const gui2_i18n::language_pack* strings = nullptr;
  std::vector<gugu_edl_pkg_row> packages;
  int selected_pkg = 0;
  bool include_firmware = false;
  bool include_recovery = false;
  bool replace_rec_with_gugu = false;    // Convert ZIP: default OFF
  bool protect_keep_gugu_rec = true;     // Direct flash: default ON (verify slot after flash)
  bool auto_reflash_gugu_after = false;  // Direct flash: optional double-safety reflash
  bool flash_both_slots = false;
  bool auto_avb_sign = true;
  bool busy = false;
  std::string status_banner;
  bool status_is_error = false;
  std::vector<std::string> log_lines;
  const int* pkg_indices = nullptr;
  lv_event_cb_t pkg_callback = nullptr;
  lv_event_cb_t scan_callback = nullptr;
  lv_event_cb_t pick_custom_callback = nullptr;
  lv_event_cb_t include_fw_callback = nullptr;
  lv_event_cb_t include_rec_callback = nullptr;
  lv_event_cb_t replace_rec_gugu_callback = nullptr;
  lv_event_cb_t protect_rec_callback = nullptr;
  lv_event_cb_t auto_reflash_gugu_callback = nullptr;
  lv_event_cb_t both_slots_callback = nullptr;
  lv_event_cb_t auto_avb_callback = nullptr;
  lv_event_cb_t convert_zip_callback = nullptr;
  lv_event_cb_t direct_flash_callback = nullptr;
  lv_event_cb_t press_guard_callback = nullptr;
};

void build_gugu_edl_page(const gugu_edl_page_options& options);

}  // namespace gui2_pages

#endif
