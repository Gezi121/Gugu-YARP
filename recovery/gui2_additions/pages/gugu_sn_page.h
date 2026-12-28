#ifndef GUI2_PAGES_GUGU_SN_PAGE_H
#define GUI2_PAGES_GUGU_SN_PAGE_H

#include <string>
#include <vector>

#include "core/ui_metrics.h"
#include "i18n/i18n.h"
#include "lvgl.h"

namespace gui2_pages {

struct gugu_sn_page_options {
  lv_obj_t* content = nullptr;
  const gui2_core::ui_metrics* metrics = nullptr;
  const gui2_i18n::language_pack* strings = nullptr;
  int health_code = 3;  // 0=INTACT, 1=MISMATCH, 2=WIPED, 3=UNAVAILABLE
  std::string health_summary;
  std::string devinfo_gsn;
  std::string persist_gsn;
  bool persist_healthy = false;
  bool loading = false;
  std::string psn;
  std::string model_sku;
  std::string latest_backup_name;
  size_t backup_count = 0;
  int selected_edition = 0;   // 0=normal, 1=unicorn
  int selected_gen_mode = 0;  // 0=random HA+6, 1=custom HA+6
  std::string custom_sn_text;
  std::string status_banner;
  bool status_is_error = false;
  bool busy = false;
  const int* edition_values = nullptr;
  const int* gen_mode_values = nullptr;
  lv_event_cb_t refresh_callback = nullptr;
  lv_event_cb_t backup_callback = nullptr;
  lv_event_cb_t restore_latest_callback = nullptr;
  lv_event_cb_t edition_callback = nullptr;
  lv_event_cb_t gen_mode_callback = nullptr;
  lv_event_cb_t custom_input_focus_callback = nullptr;
  lv_event_cb_t export_callback = nullptr;
  lv_event_cb_t apply_rescue_callback = nullptr;
  lv_event_cb_t press_guard_callback = nullptr;
};

struct gugu_sn_page_view {
  lv_obj_t* custom_input = nullptr;
};

struct gugu_danger_confirm_options {
  const gui2_core::ui_metrics* metrics = nullptr;
  const char* title = nullptr;
  const char* body = nullptr;
  const char* backup_note = nullptr;
  const char* cancel_text = nullptr;
  const char* confirm_text = nullptr;
  int countdown_seconds = 3;
  lv_event_cb_t confirm_callback = nullptr;
  lv_event_cb_t press_guard_callback = nullptr;
};

gugu_sn_page_view build_gugu_sn_page(const gugu_sn_page_options& options);

// High-risk modal popup with a prominent RED exclamation icon and a 3-second countdown
// before the Confirm button becomes clickable.
lv_obj_t* show_gugu_danger_confirm(const gugu_danger_confirm_options& options);

}  // namespace gui2_pages

#endif
