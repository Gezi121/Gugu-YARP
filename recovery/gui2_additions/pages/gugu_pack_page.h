#ifndef GUI2_PAGES_GUGU_PACK_PAGE_H
#define GUI2_PAGES_GUGU_PACK_PAGE_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/ui_metrics.h"
#include "i18n/i18n.h"
#include "lvgl.h"

namespace gui2_pages {

static constexpr size_t kPackablePartCount = 9;
static constexpr const char* kPackableParts[kPackablePartCount] = {
    "boot", "init_boot", "vendor_boot", "dtbo", "recovery",
    "vbmeta", "vbmeta_system", "odm", "system_ext",
};

struct gugu_pack_page_options {
  lv_obj_t* content = nullptr;
  const gui2_core::ui_metrics* metrics = nullptr;
  const gui2_i18n::language_pack* strings = nullptr;
  std::string slot_label;
  uint32_t pack_part_mask = (1u << 0) | (1u << 1) | (1u << 5);
  bool pack_auto_fix_avb = false;
  bool flash_both_slots = false;
  bool busy = false;
  std::string status_banner;
  bool status_is_error = false;
  std::vector<std::string> avb_warnings;
  std::vector<std::string> log_lines;
  const int* pack_part_indices = nullptr;
  const int* pack_preset_indices = nullptr;
  lv_event_cb_t pack_part_toggle_callback = nullptr;
  lv_event_cb_t pack_preset_callback = nullptr;
  lv_event_cb_t pack_custom_callback = nullptr;
  lv_event_cb_t pack_auto_fix_callback = nullptr;
  lv_event_cb_t both_slots_callback = nullptr;
  lv_event_cb_t press_guard_callback = nullptr;
};

void build_gugu_pack_page(const gugu_pack_page_options& options);

}  // namespace gui2_pages

#endif
