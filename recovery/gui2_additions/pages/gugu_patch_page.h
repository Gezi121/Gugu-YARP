#ifndef GUI2_PAGES_GUGU_PATCH_PAGE_H
#define GUI2_PAGES_GUGU_PATCH_PAGE_H

#include <cstddef>
#include <string>
#include <vector>

#include "core/ui_metrics.h"
#include "i18n/i18n.h"
#include "lvgl.h"

namespace gui2_pages {

struct gugu_patch_repo_row {
  std::string key;
  std::string title;
  std::string slug;
  std::string partition;
  std::string latest_tag;
};

struct gugu_patch_page_options {
  lv_obj_t* content = nullptr;
  const gui2_core::ui_metrics* metrics = nullptr;
  const gui2_i18n::language_pack* strings = nullptr;
  std::string wifi_ssid;
  std::string detected_kmi;
  int selected_repo = 0;
  int selected_mirror = 0;  // 0=direct, 1=gh-proxy.org, 2=ghfast.top
  int source_mode = 0;      // 0=device live partition, 1=custom local .img
  std::string custom_image_path;
  bool chained_mode = false;
  bool busy = false;
  std::string status_text;
  bool status_is_error = false;
  std::vector<gugu_patch_repo_row> repos;
  std::vector<std::string> log_lines;
  const int* repo_indices = nullptr;
  const int* mirror_values = nullptr;
  const int* source_values = nullptr;
  const int* mode_values = nullptr;
  lv_event_cb_t open_wifi_callback = nullptr;
  lv_event_cb_t repo_callback = nullptr;
  lv_event_cb_t mirror_callback = nullptr;
  lv_event_cb_t source_mode_callback = nullptr;
  lv_event_cb_t pick_custom_image_callback = nullptr;
  lv_event_cb_t mode_callback = nullptr;
  lv_event_cb_t check_latest_callback = nullptr;
  lv_event_cb_t run_patch_callback = nullptr;
  lv_event_cb_t press_guard_callback = nullptr;
};

void build_gugu_patch_page(const gugu_patch_page_options& options);

}  // namespace gui2_pages

#endif
