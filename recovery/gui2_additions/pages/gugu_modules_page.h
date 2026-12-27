#ifndef GUI2_PAGES_GUGU_MODULES_PAGE_H
#define GUI2_PAGES_GUGU_MODULES_PAGE_H

#include <string>
#include <vector>

#include "core/ui_metrics.h"
#include "i18n/i18n.h"
#include "lvgl.h"

namespace gui2_pages {

struct gugu_module_item {
  std::string id;
  std::string name;
  std::string version;
  std::string author;
  bool disabled = false;
};

struct gugu_modules_page_options {
  lv_obj_t* content = nullptr;
  const gui2_core::ui_metrics* metrics = nullptr;
  const gui2_i18n::language_pack* strings = nullptr;
  std::vector<gugu_module_item> modules;
  std::string status_banner;
  const int* module_indices = nullptr;
  lv_event_cb_t toggle_callback = nullptr;
  lv_event_cb_t disable_all_callback = nullptr;
  lv_event_cb_t refresh_callback = nullptr;
  lv_event_cb_t press_guard_callback = nullptr;
};

void build_gugu_modules_page(const gugu_modules_page_options& options);

}  // namespace gui2_pages

#endif
