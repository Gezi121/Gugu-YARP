#include "pages/gugu_battery_page.h"

#include <algorithm>

#include "components/icon.h"
#include "components/section_label.h"
#include "core/ui_helpers.h"
#include "gui2_svg_assets.h"

namespace gui2_pages {

namespace {

const lv_font_t* bold_or_text(const gui2_core::ui_metrics& m) {
  return m.bold_font != nullptr ? m.bold_font : m.text_font;
}

lv_obj_t* create_col(lv_obj_t* parent, const gui2_core::ui_metrics& metrics, int width, int gap) {
  lv_obj_t* col = lv_obj_create(parent);
  lv_obj_set_width(col, width);
  lv_obj_set_height(col, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(col, metrics.background, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(col, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_row(col, gap, LV_PART_MAIN);
  lv_obj_set_layout(col, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(col, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  gui2_core::disable_scrolling(col);
  return col;
}

void add_divider(lv_obj_t* parent, const gui2_core::ui_metrics& metrics, int width) {
  lv_obj_t* d = lv_obj_create(parent);
  lv_obj_set_size(d, width, 1);
  gui2_core::set_surface_style(d, metrics.outline, metrics.dark ? 115 : 170);
  gui2_core::disable_scrolling(d);
}

void add_kv_cell(lv_obj_t* parent, const gui2_core::ui_metrics& metrics, int w, const char* k,
                 const std::string& v, lv_color_t val_color) {
  lv_obj_t* cell = lv_obj_create(parent);
  lv_obj_set_width(cell, w);
  lv_obj_set_height(cell, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(cell, lv_color_hex(metrics.dark ? 0x1E2028 : 0xF3F5F9));
  lv_obj_set_style_radius(cell, gui2_core::ui_px(22), LV_PART_MAIN);
  lv_obj_set_style_pad_hor(cell, gui2_core::ui_px(24), LV_PART_MAIN);
  lv_obj_set_style_pad_ver(cell, gui2_core::ui_px(18), LV_PART_MAIN);
  lv_obj_set_style_pad_row(cell, gui2_core::ui_px(6), LV_PART_MAIN);
  lv_obj_set_layout(cell, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(cell, LV_FLEX_FLOW_COLUMN);
  gui2_core::disable_scrolling(cell);

  lv_obj_t* kl = lv_label_create(cell);
  lv_label_set_text(kl, k);
  lv_obj_set_style_text_color(kl, metrics.secondary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(kl, metrics.status_font, LV_PART_MAIN);

  lv_obj_t* vl = lv_label_create(cell);
  lv_label_set_text(vl, v.empty() ? "--" : v.c_str());
  lv_label_set_long_mode(vl, LV_LABEL_LONG_CLIP);
  lv_obj_set_width(vl, lv_pct(100));
  lv_obj_set_style_text_color(vl, val_color, LV_PART_MAIN);
  lv_obj_set_style_text_font(vl, bold_or_text(metrics), LV_PART_MAIN);
}

void add_detail_row(lv_obj_t* parent, const gui2_core::ui_metrics& metrics, int w, const char* k,
                    const std::string& v) {
  lv_obj_t* row = lv_obj_create(parent);
  lv_obj_set_width(row, w);
  lv_obj_set_height(row, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(row, metrics.card_color, LV_OPA_TRANSP);
  lv_obj_set_style_pad_ver(row, gui2_core::ui_px(6), LV_PART_MAIN);
  lv_obj_set_style_pad_hor(row, 0, LV_PART_MAIN);
  lv_obj_set_layout(row, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
  gui2_core::disable_scrolling(row);

  lv_obj_t* kl = lv_label_create(row);
  lv_label_set_text(kl, k);
  lv_obj_set_style_text_color(kl, metrics.secondary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(kl, metrics.status_font, LV_PART_MAIN);

  lv_obj_t* vl = lv_label_create(row);
  lv_label_set_text(vl, v.empty() ? "--" : v.c_str());
  lv_obj_set_style_text_color(vl, metrics.primary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(vl, bold_or_text(metrics), LV_PART_MAIN);
}

}  // namespace

void build_gugu_battery_page(const gugu_battery_page_options& options) {
  if (options.content == nullptr || options.metrics == nullptr || options.strings == nullptr)
    return;

  const auto& metrics = *options.metrics;
  const auto& strings = *options.strings;
  const int pad = gui2_core::card_inner_padding();
  const int gap = metrics.card_gap;
  const int inner_w = std::max(1, metrics.content_width - pad * 2);

  lv_obj_t* body = create_col(options.content, metrics, metrics.content_width, gap);
  lv_obj_set_pos(body, metrics.content_left, 0);
  lv_obj_set_style_pad_bottom(body, gui2_core::ui_px(220), LV_PART_MAIN);

  // 1. Hero Card + Verdict Banner
  lv_obj_t* hero = create_col(body, metrics, metrics.content_width, gui2_core::ui_px(20));
  gui2_core::set_surface_style(hero, metrics.card_color);
  lv_obj_set_style_radius(hero, gui2_core::ui_px(36), LV_PART_MAIN);
  lv_obj_set_style_pad_all(hero, pad, LV_PART_MAIN);
  gui2_core::set_card_shadow(hero);

  lv_obj_t* hrow = lv_obj_create(hero);
  lv_obj_set_width(hrow, inner_w);
  lv_obj_set_height(hrow, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(hrow, metrics.card_color, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(hrow, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_column(hrow, gui2_core::ui_px(24), LV_PART_MAIN);
  lv_obj_set_layout(hrow, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(hrow, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(hrow, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  gui2_core::disable_scrolling(hrow);

  const int orb_sz = gui2_core::ui_px(96);
  const lv_color_t bt_tint =
      !options.has_result ? lv_color_hex(0x10B981)
                          : (options.severity == 0
                                 ? metrics.success
                                 : (options.severity == 1 ? metrics.warning : metrics.danger));
  lv_obj_t* orb = lv_obj_create(hrow);
  lv_obj_set_size(orb, orb_sz, orb_sz);
  lv_obj_set_style_radius(orb, orb_sz * 30 / 100, LV_PART_MAIN);
  gui2_core::set_surface_style(orb, lv_color_mix(bt_tint, metrics.card_color, metrics.dark ? 45 : 26));
  gui2_core::disable_scrolling(orb);
  lv_obj_t* bart = gui2_components::create_svg_image(orb, &kGui2IconBattery, orb_sz * 58 / 100,
                                                     orb_sz * 58 / 100);
  lv_obj_set_style_image_recolor(bart, bt_tint, LV_PART_MAIN);
  lv_obj_set_style_image_recolor_opa(bart, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_center(bart);

  lv_obj_t* htxt = create_col(hrow, metrics, std::max(1, inner_w - orb_sz - gui2_core::ui_px(26)),
                              gui2_core::ui_px(6));
  lv_obj_t* ht1 = lv_label_create(htxt);
  lv_label_set_text(ht1, options.has_result ? options.verdict_headline.c_str()
                                            : "电池信息与双电芯熔断自检");
  lv_label_set_long_mode(ht1, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(ht1, lv_pct(100));
  lv_obj_set_style_text_color(ht1, options.has_result ? bt_tint : metrics.primary_text,
                              LV_PART_MAIN);
  lv_obj_set_style_text_font(ht1, bold_or_text(metrics), LV_PART_MAIN);

  lv_obj_t* ht2 = lv_label_create(htxt);
  lv_label_set_text(ht2,
                    options.has_result
                        ? options.verdict_summary.c_str()
                        : "按需手动单次只读查询电池健康度、循环、双电芯 MM8013 (0xF2) 出厂日期与原厂熔断规则（进入页面绝不自动读取）");
  lv_label_set_long_mode(ht2, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(ht2, lv_pct(100));
  lv_obj_set_style_text_color(ht2, metrics.secondary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(ht2, metrics.status_font, LV_PART_MAIN);

  // 2. Prominent Risk Warning Box (matching Gugu Console BatteryFuseCheckUi warning!)
  lv_obj_t* warn_card = create_col(body, metrics, metrics.content_width, gui2_core::ui_px(12));
  gui2_core::set_surface_style(warn_card, metrics.warning_surface);
  lv_obj_set_style_radius(warn_card, gui2_core::ui_px(30), LV_PART_MAIN);
  lv_obj_set_style_pad_all(warn_card, pad * 85 / 100, LV_PART_MAIN);

  lv_obj_t* wt = lv_label_create(warn_card);
  lv_label_set_text(wt, "读取前潜在风险提示（请仔细阅读）");
  lv_obj_set_style_text_color(wt, metrics.warning, LV_PART_MAIN);
  lv_obj_set_style_text_font(wt, bold_or_text(metrics), LV_PART_MAIN);

  std::string wmsg =
      "1. 本功能仅对 MM8013 电量计 DataFlash 0xF2 执行【纯只读】查询，绝不发送任何 Flash 擦写指令；\n"
      "2. 受联想原厂 ADSP 固件实现限制，每次直接读取 0xF2 日期需短暂执行 Unseal 解锁 -> 读取 -> Seal 上锁。"
      "若读取瞬间发生 I2C 通信异常，原厂固件错误分支可能未补发上锁；读取期间请保持设备稳定，切勿断电或强行重启；\n"
      "3. 安全防护：双电芯间隔 300ms 串行读取，单次开机读取成功后自动缓存于内存，重复点击不会再次解锁电量计。";
  if (options.date_cached) {
    wmsg += "\n当前状态：本次开机已完成读取并缓存于内存，再次点击仅刷新常规参数，不会二次解锁电量计。";
  } else if (options.usb_online == 1) {
    wmsg += "\n[插电提醒] 检测到当前正在充电（ADSP 1.5s 高频轮询），强烈建议先拔掉充电线（5s 低频轮询）后再执行读取！";
  } else if (options.usb_online == 0) {
    wmsg += "\n当前未插电（ADSP 处于 5s 低频轮询安全状态），可放心执行单次只读检测。";
  }
  lv_obj_t* wb = lv_label_create(warn_card);
  lv_label_set_text(wb, wmsg.c_str());
  lv_label_set_long_mode(wb, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(wb, std::max(1, metrics.content_width - pad * 170 / 100));
  lv_obj_set_style_text_color(wb, metrics.primary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(wb, metrics.status_font, LV_PART_MAIN);

  // 3. Explicit Manual Read CTA Button
  const int btn_h = gui2_core::single_line_card_height();
  lv_obj_t* rbtn = lv_obj_create(body);
  lv_obj_set_size(rbtn, metrics.content_width, btn_h);
  lv_obj_set_clickable(rbtn, true);
  lv_obj_set_style_radius(rbtn, gui2_core::ui_px(28), LV_PART_MAIN);
  gui2_core::set_surface_style(rbtn, metrics.accent);
  lv_obj_set_style_bg_color(rbtn, gui2_core::tinted(metrics.accent, 26), LV_STATE_PRESSED);
  gui2_core::disable_scrolling(rbtn);
  if (options.press_guard_callback != nullptr)
    lv_obj_add_event_cb(rbtn, options.press_guard_callback, LV_EVENT_ALL, nullptr);
  if (options.read_callback != nullptr)
    lv_obj_add_event_cb(rbtn, options.read_callback, LV_EVENT_CLICKED, nullptr);
  lv_obj_t* rlbl = lv_label_create(rbtn);
  const char* btn_txt = options.busy
                            ? strings.gugu_working
                            : (options.date_cached ? "刷新常规电池参数（使用已缓存熔断日期）"
                                                   : "知晓风险，读取电池全部信息与熔断状态");
  lv_label_set_text(rlbl, btn_txt);
  lv_obj_set_style_text_color(rlbl, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
  lv_obj_set_style_text_font(rlbl, bold_or_text(metrics), LV_PART_MAIN);
  lv_obj_center(rlbl);

  if (!options.has_result) return;

  // 4. Full Battery Telemetry Grid (SOH, Capacity, Cycles, Temp, Voltage, Current, Health)
  gui2_components::create_section_label(body, metrics, "当前电池全部参数与健康度");
  lv_obj_t* bcard = create_col(body, metrics, metrics.content_width, gui2_core::ui_px(16));
  gui2_core::set_surface_style(bcard, metrics.card_color);
  lv_obj_set_style_radius(bcard, gui2_core::ui_px(34), LV_PART_MAIN);
  lv_obj_set_style_pad_all(bcard, pad, LV_PART_MAIN);
  gui2_core::set_card_shadow(bcard);

  const int cgap = gui2_core::ui_px(16);
  const int cw = std::max(1, (inner_w - cgap) / 2);
  lv_obj_t* grid = lv_obj_create(bcard);
  lv_obj_set_width(grid, inner_w);
  lv_obj_set_height(grid, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(grid, metrics.card_color, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(grid, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_row(grid, cgap, LV_PART_MAIN);
  lv_obj_set_style_pad_column(grid, cgap, LV_PART_MAIN);
  lv_obj_set_layout(grid, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
  gui2_core::disable_scrolling(grid);

  add_kv_cell(grid, metrics, cw, "估算健康度 (SOH)", options.soh_text, metrics.success);
  add_kv_cell(grid, metrics, cw, "当前电量与状态", options.capacity_text, metrics.primary_text);
  add_kv_cell(grid, metrics, cw, "满电 / 设计容量", options.capacity_mah_text, metrics.primary_text);
  add_kv_cell(grid, metrics, cw, "充电循环次数", options.cycle_text, metrics.primary_text);
  add_kv_cell(grid, metrics, cw, "电池实时温度", options.temp_text, metrics.primary_text);
  add_kv_cell(grid, metrics, cw, "总电压 / 实时电流",
              options.voltage_text + " · " + options.current_text, metrics.primary_text);

  add_divider(bcard, metrics, inner_w);
  add_detail_row(bcard, metrics, inner_w, "系统健康状态与电芯类型", options.status_health_text);

  // 5. Dual-Cell MM8013 (0xF2) Factory Fuse Evaluation Card
  gui2_components::create_section_label(body, metrics, "双电芯 MM8013 (0xF2) 熔断判定结果");
  lv_obj_t* fcard = create_col(body, metrics, metrics.content_width, gui2_core::ui_px(12));
  gui2_core::set_surface_style(fcard, metrics.card_color);
  lv_obj_set_style_radius(fcard, gui2_core::ui_px(34), LV_PART_MAIN);
  lv_obj_set_style_pad_all(fcard, pad, LV_PART_MAIN);
  gui2_core::set_card_shadow(fcard);

  // Verdict pill inside fuse card
  lv_obj_t* vpill = lv_obj_create(fcard);
  lv_obj_set_width(vpill, inner_w);
  lv_obj_set_height(vpill, LV_SIZE_CONTENT);
  const lv_color_t vbg =
      options.severity == 0
          ? lv_color_mix(metrics.success, metrics.card_color, metrics.dark ? 42 : 24)
          : (options.severity == 1 ? metrics.warning_surface : metrics.danger_surface);
  gui2_core::set_surface_style(vpill, vbg);
  lv_obj_set_style_radius(vpill, gui2_core::ui_px(22), LV_PART_MAIN);
  lv_obj_set_style_pad_hor(vpill, gui2_core::ui_px(24), LV_PART_MAIN);
  lv_obj_set_style_pad_ver(vpill, gui2_core::ui_px(16), LV_PART_MAIN);
  gui2_core::disable_scrolling(vpill);
  lv_obj_t* vl = lv_label_create(vpill);
  lv_label_set_text(vl, options.verdict_headline.c_str());
  lv_label_set_long_mode(vl, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(vl, lv_pct(100));
  lv_obj_set_style_text_color(vl, bt_tint, LV_PART_MAIN);
  lv_obj_set_style_text_font(vl, bold_or_text(metrics), LV_PART_MAIN);

  add_detail_row(fcard, metrics, inner_w, "电芯 1 (FG1) 生产日期", options.fg1_date_text);
  add_divider(fcard, metrics, inner_w);
  add_detail_row(fcard, metrics, inner_w, "电芯 2 (FG2) 生产日期", options.fg2_date_text);
  add_divider(fcard, metrics, inner_w);
  add_detail_row(fcard, metrics, inner_w, "双电芯日期跨度", options.day_diff_text);
  add_divider(fcard, metrics, inner_w);
  add_detail_row(fcard, metrics, inner_w, "双电芯厂商 ID", options.manu_text);
  add_divider(fcard, metrics, inner_w);
  add_detail_row(fcard, metrics, inner_w, "双电芯实时电压", options.cell_volt_text);

  if (!options.rule_audit_text.empty()) {
    add_divider(fcard, metrics, inner_w);
    lv_obj_t* rtxt = lv_label_create(fcard);
    lv_label_set_text(rtxt, options.rule_audit_text.c_str());
    lv_label_set_long_mode(rtxt, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(rtxt, inner_w);
    lv_obj_set_style_text_color(rtxt, metrics.secondary_text, LV_PART_MAIN);
    lv_obj_set_style_text_font(rtxt, metrics.status_font, LV_PART_MAIN);
  }
}

}  // namespace gui2_pages
