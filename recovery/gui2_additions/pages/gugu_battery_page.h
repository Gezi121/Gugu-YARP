#ifndef GUI2_PAGES_GUGU_BATTERY_PAGE_H
#define GUI2_PAGES_GUGU_BATTERY_PAGE_H

#include <string>

#include "core/ui_metrics.h"
#include "i18n/i18n.h"
#include "lvgl.h"

namespace gui2_pages {

struct gugu_battery_page_options {
  lv_obj_t* content = nullptr;
  const gui2_core::ui_metrics* metrics = nullptr;
  const gui2_i18n::language_pack* strings = nullptr;
  bool has_result = false;
  bool busy = false;
  int usb_online = -1;     // -1 unknown, 0 unplugged, 1 plugged
  bool date_cached = false;

  // Fuse evaluation severity: 0=OK, 1=WARN, 2=FUSE, 3=READ_ERR
  int severity = 3;
  std::string verdict_headline;
  std::string verdict_summary;

  // General battery telemetry
  std::string capacity_text;
  std::string soh_text;
  std::string cycle_text;
  std::string temp_text;
  std::string voltage_text;
  std::string current_text;
  std::string status_health_text;
  std::string capacity_mah_text;

  // Dual-cell MM8013 (0xF2) fuse audit details
  std::string fg1_date_text;
  std::string fg2_date_text;
  std::string day_diff_text;
  std::string manu_text;
  std::string cell_volt_text;
  std::string rule_audit_text;

  lv_event_cb_t read_callback = nullptr;
  lv_event_cb_t press_guard_callback = nullptr;
};

void build_gugu_battery_page(const gugu_battery_page_options& options);

}  // namespace gui2_pages

#endif
