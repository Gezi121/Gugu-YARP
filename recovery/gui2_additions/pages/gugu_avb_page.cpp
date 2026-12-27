#include "pages/gugu_avb_page.h"

#include <algorithm>

#include "components/check_row.h"
#include "components/choice_card.h"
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

lv_obj_t* create_pill_btn(lv_obj_t* parent, const gui2_core::ui_metrics& metrics, int width,
                          const char* text, bool primary, lv_color_t accent_bg, lv_event_cb_t cb,
                          lv_event_cb_t guard) {
  const int height = gui2_core::single_line_card_height();
  lv_obj_t* btn = lv_obj_create(parent);
  lv_obj_set_size(btn, width, height);
  lv_obj_set_clickable(btn, true);
  lv_obj_set_style_radius(btn, gui2_core::ui_px(28), LV_PART_MAIN);
  if (primary) {
    gui2_core::set_surface_style(btn, accent_bg);
    lv_obj_set_style_bg_color(btn, gui2_core::tinted(accent_bg, 28), LV_STATE_PRESSED);
  } else {
    gui2_core::set_surface_style(btn, metrics.card_color);
    gui2_core::set_card_shadow(btn);
    lv_obj_set_style_bg_color(btn, gui2_core::tinted(metrics.card_color, 18), LV_STATE_PRESSED);
  }
  gui2_core::disable_scrolling(btn);
  if (guard != nullptr) lv_obj_add_event_cb(btn, guard, LV_EVENT_ALL, nullptr);
  if (cb != nullptr) lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, nullptr);

  lv_obj_t* lbl = lv_label_create(btn);
  lv_label_set_text(lbl, text == nullptr ? "" : text);
  lv_label_set_long_mode(lbl, LV_LABEL_LONG_CLIP);
  lv_obj_set_style_text_color(lbl, primary ? lv_color_hex(0xFFFFFF) : metrics.primary_text,
                              LV_PART_MAIN);
  lv_obj_set_style_text_font(lbl, bold_or_text(metrics), LV_PART_MAIN);
  lv_obj_center(lbl);
  return btn;
}

lv_obj_t* create_segmented_track(lv_obj_t* parent, const gui2_core::ui_metrics& metrics,
                                 int width) {
  lv_obj_t* track = lv_obj_create(parent);
  lv_obj_set_width(track, width);
  lv_obj_set_height(track, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(track, lv_color_hex(metrics.dark ? 0x0D0F14 : 0xEBEEF4));
  lv_obj_set_style_radius(track, gui2_core::ui_px(30), LV_PART_MAIN);
  lv_obj_set_style_pad_all(track, gui2_core::ui_px(8), LV_PART_MAIN);
  lv_obj_set_style_pad_column(track, gui2_core::ui_px(8), LV_PART_MAIN);
  lv_obj_set_style_border_width(track, std::max(1, gui2_core::ui_px(1)), LV_PART_MAIN);
  lv_obj_set_style_border_color(track, metrics.outline, LV_PART_MAIN);
  lv_obj_set_style_border_opa(track, 120, LV_PART_MAIN);
  lv_obj_set_layout(track, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(track, LV_FLEX_FLOW_ROW);
  gui2_core::disable_scrolling(track);
  return track;
}

lv_obj_t* create_segment_item(lv_obj_t* track, const gui2_core::ui_metrics& metrics, int width,
                              int height, const char* label, bool active, lv_event_cb_t cb,
                              const void* user_data, lv_event_cb_t guard) {
  lv_obj_t* item = lv_obj_create(track);
  lv_obj_set_size(item, width, height);
  lv_obj_set_clickable(item, true);
  lv_obj_set_style_radius(item, gui2_core::ui_px(22), LV_PART_MAIN);
  if (active) {
    gui2_core::set_surface_style(item, metrics.accent);
  } else {
    gui2_core::set_surface_style(item, lv_color_hex(0x000000), LV_OPA_TRANSP);
  }
  gui2_core::disable_scrolling(item);
  if (guard != nullptr) lv_obj_add_event_cb(item, guard, LV_EVENT_ALL, nullptr);
  if (cb != nullptr)
    lv_obj_add_event_cb(item, cb, LV_EVENT_CLICKED, const_cast<void*>(user_data));

  lv_obj_t* lbl = lv_label_create(item);
  lv_label_set_text(lbl, label == nullptr ? "" : label);
  lv_label_set_long_mode(lbl, LV_LABEL_LONG_CLIP);
  lv_obj_set_style_text_color(lbl, active ? lv_color_hex(0xFFFFFF) : metrics.secondary_text,
                              LV_PART_MAIN);
  lv_obj_set_style_text_font(lbl, active ? bold_or_text(metrics) : metrics.text_font, LV_PART_MAIN);
  lv_obj_center(lbl);
  return item;
}

}  // namespace

void build_gugu_avb_page(const gugu_avb_page_options& options) {
  if (options.content == nullptr || options.metrics == nullptr || options.strings == nullptr)
    return;

  const auto& metrics = *options.metrics;
  const auto& strings = *options.strings;
  const int pad = gui2_core::card_inner_padding();
  const int gap = metrics.card_gap;
  const int half_w = std::max(1, (metrics.content_width - gap) / 2);
  const int inner_w = std::max(1, metrics.content_width - pad * 2);

  lv_obj_t* body = create_col(options.content, metrics, metrics.content_width, gap);
  lv_obj_set_pos(body, metrics.content_left, 0);
  lv_obj_set_style_pad_bottom(body, gui2_core::ui_px(220), LV_PART_MAIN);

  // 1. Flagship Obsidian/Porcelain Architectural Hero Shield Card
  lv_obj_t* hero = lv_obj_create(body);
  lv_obj_set_width(hero, metrics.content_width);
  lv_obj_set_height(hero, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(hero, metrics.card_color);
  lv_obj_set_style_radius(hero, gui2_core::ui_px(36), LV_PART_MAIN);
  lv_obj_set_style_pad_all(hero, pad, LV_PART_MAIN);
  lv_obj_set_style_pad_row(hero, gui2_core::ui_px(20), LV_PART_MAIN);
  gui2_core::set_card_shadow(hero);
  lv_obj_set_layout(hero, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(hero, LV_FLEX_FLOW_COLUMN);
  gui2_core::disable_scrolling(hero);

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
  const lv_color_t shield_tint = options.status_is_error ? metrics.danger : metrics.success;
  lv_obj_t* orb = lv_obj_create(hrow);
  lv_obj_set_size(orb, orb_sz, orb_sz);
  lv_obj_set_style_radius(orb, orb_sz * 30 / 100, LV_PART_MAIN);
  gui2_core::set_surface_style(
      orb, lv_color_mix(shield_tint, metrics.card_color, metrics.dark ? 45 : 26));
  gui2_core::disable_scrolling(orb);
  lv_obj_t* shield_art = gui2_components::create_svg_image(orb, &kGui2IconAvbShield,
                                                           orb_sz * 58 / 100, orb_sz * 58 / 100);
  lv_obj_set_style_image_recolor(shield_art, shield_tint, LV_PART_MAIN);
  lv_obj_set_style_image_recolor_opa(shield_art, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_center(shield_art);

  lv_obj_t* htxt = create_col(hrow, metrics, std::max(1, inner_w - orb_sz - gui2_core::ui_px(26)),
                              gui2_core::ui_px(6));
  lv_obj_t* slot_lbl = lv_label_create(htxt);
  lv_label_set_text(slot_lbl, options.slot_label.c_str());
  lv_label_set_long_mode(slot_lbl, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(slot_lbl, lv_pct(100));
  lv_obj_set_style_text_color(slot_lbl, metrics.primary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(slot_lbl, bold_or_text(metrics), LV_PART_MAIN);

  lv_obj_t* key_lbl = lv_label_create(htxt);
  lv_label_set_text(key_lbl, options.key_summary.c_str());
  lv_label_set_long_mode(key_lbl, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(key_lbl, lv_pct(100));
  lv_obj_set_style_text_color(key_lbl, metrics.secondary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(key_lbl, metrics.status_font, LV_PART_MAIN);

  if (!options.status_banner.empty()) {
    lv_obj_t* st_well = lv_obj_create(hero);
    lv_obj_set_width(st_well, inner_w);
    lv_obj_set_height(st_well, LV_SIZE_CONTENT);
    gui2_core::set_surface_style(
        st_well, options.status_is_error
                     ? metrics.danger_surface
                     : lv_color_hex(metrics.dark ? 0x0E241C : 0xECFDF5));
    lv_obj_set_style_radius(st_well, gui2_core::ui_px(20), LV_PART_MAIN);
    lv_obj_set_style_pad_hor(st_well, gui2_core::ui_px(22), LV_PART_MAIN);
    lv_obj_set_style_pad_ver(st_well, gui2_core::ui_px(14), LV_PART_MAIN);
    gui2_core::disable_scrolling(st_well);

    lv_obj_t* sl = lv_label_create(st_well);
    lv_label_set_text(sl, options.status_banner.c_str());
    lv_label_set_long_mode(sl, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(sl, lv_pct(100));
    lv_obj_set_style_text_color(sl, options.status_is_error ? metrics.danger : metrics.success,
                                LV_PART_MAIN);
    lv_obj_set_style_text_font(sl, metrics.status_font, LV_PART_MAIN);
  }

  // 2. Signing Mode iOS-style Segmented Control
  gui2_components::create_section_label(body, metrics, strings.gugu_avb_mode_section);
  lv_obj_t* track = create_segmented_track(body, metrics, metrics.content_width);
  const int seg_h = gui2_core::ui_px(94);
  const int seg_w = std::max(1, (metrics.content_width - gui2_core::ui_px(24)) / 2);
  create_segment_item(track, metrics, seg_w, seg_h, strings.gugu_avb_mode_nonchained,
                      !options.chained_mode, options.mode_callback,
                      options.mode_values == nullptr ? nullptr : &options.mode_values[0],
                      options.press_guard_callback);
  create_segment_item(track, metrics, seg_w, seg_h, strings.gugu_avb_mode_chained,
                      options.chained_mode, options.mode_callback,
                      options.mode_values == nullptr ? nullptr : &options.mode_values[1],
                      options.press_guard_callback);

  // 3. Guard Switches
  gui2_components::create_section_label(body, metrics, strings.gugu_avb_guard_section);
  gui2_components::create_switch_row(body, metrics, strings.gugu_avb_block_unsafe,
                                     options.block_unsafe, options.block_unsafe_callback, nullptr);
  gui2_components::create_switch_row(body, metrics, strings.gugu_avb_auto_sign,
                                     options.auto_sign_on_flash, options.auto_sign_callback,
                                     nullptr);

  // 4. Primary Action Row
  lv_obj_t* act_row = lv_obj_create(body);
  lv_obj_set_size(act_row, metrics.content_width, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(act_row, metrics.background, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(act_row, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_column(act_row, gap, LV_PART_MAIN);
  lv_obj_set_layout(act_row, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(act_row, LV_FLEX_FLOW_ROW);
  lv_obj_set_overflow_visible(act_row, true);
  gui2_core::disable_scrolling(act_row);

  create_pill_btn(act_row, metrics, half_w,
                  options.busy ? strings.gugu_working : strings.gugu_avb_resign_all, true,
                  metrics.accent, options.sign_all_callback, options.press_guard_callback);
  create_pill_btn(act_row, metrics, metrics.content_width - half_w - gap, strings.gugu_refresh,
                  false, metrics.card_color, options.refresh_callback,
                  options.press_guard_callback);

  // 5. ZUX A17 / A16-358 ABL Compatibility & Experimental ARB Rollback Section
  gui2_components::create_section_label(body, metrics,
                                        "A17 / 358 底层适配与防回滚检测（实验性）");
  lv_obj_t* arb_card = lv_obj_create(body);
  lv_obj_set_width(arb_card, metrics.content_width);
  lv_obj_set_height(arb_card, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(arb_card, metrics.card_color);
  lv_obj_set_style_radius(arb_card, gui2_core::ui_px(32), LV_PART_MAIN);
  lv_obj_set_style_pad_all(arb_card, pad * 90 / 100, LV_PART_MAIN);
  lv_obj_set_style_pad_row(arb_card, gui2_core::ui_px(14), LV_PART_MAIN);
  gui2_core::set_card_shadow(arb_card);
  lv_obj_set_layout(arb_card, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(arb_card, LV_FLEX_FLOW_COLUMN);
  gui2_core::disable_scrolling(arb_card);

  auto add_info_row = [&](const char* k, const std::string& v, lv_color_t vc) {
    lv_obj_t* r = lv_obj_create(arb_card);
    lv_obj_set_width(r, std::max(1, metrics.content_width - pad * 180 / 100));
    lv_obj_set_height(r, LV_SIZE_CONTENT);
    gui2_core::set_surface_style(r, metrics.card_color, LV_OPA_TRANSP);
    lv_obj_set_style_pad_all(r, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_row(r, gui2_core::ui_px(4), LV_PART_MAIN);
    lv_obj_set_layout(r, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_COLUMN);
    gui2_core::disable_scrolling(r);

    lv_obj_t* kl = lv_label_create(r);
    lv_label_set_text(kl, k);
    lv_obj_set_style_text_color(kl, metrics.secondary_text, LV_PART_MAIN);
    lv_obj_set_style_text_font(kl, metrics.status_font, LV_PART_MAIN);

    lv_obj_t* vl = lv_label_create(r);
    lv_label_set_text(vl, v.c_str());
    lv_label_set_long_mode(vl, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(vl, lv_pct(100));
    lv_obj_set_style_text_color(vl, vc, LV_PART_MAIN);
    lv_obj_set_style_text_font(vl, metrics.status_font, LV_PART_MAIN);
  };

  add_info_row("ABL 引导校验状态",
               options.abl_summary.empty() ? "兼容旧版 ABL（支持免解 BL AOSP testkey 签名）"
                                           : options.abl_summary,
               options.abl_compatible ? metrics.success : metrics.warning);
  add_info_row("AVB 防回滚索引（实验性 · 注：硬件 QFPROM 熔断不可清零）",
               options.arb_summary.empty()
                   ? "最高回滚索引 1788566400 (2026-09-05) · 仅支持对齐 AVB 回滚索引重签"
                   : options.arb_summary,
               metrics.primary_text);

  lv_obj_t* exp_row = lv_obj_create(arb_card);
  lv_obj_set_width(exp_row, std::max(1, metrics.content_width - pad * 180 / 100));
  lv_obj_set_height(exp_row, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(exp_row, metrics.card_color, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(exp_row, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_column(exp_row, gui2_core::ui_px(16), LV_PART_MAIN);
  lv_obj_set_layout(exp_row, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(exp_row, LV_FLEX_FLOW_ROW);
  gui2_core::disable_scrolling(exp_row);

  const int exp_w = std::max(1, (metrics.content_width - pad * 180 / 100 - gui2_core::ui_px(16)) / 2);
  const lv_color_t tonal_btn = lv_color_hex(metrics.dark ? 0x23262F : 0xEFF2F6);
  create_pill_btn(exp_row, metrics, exp_w, "A17/358 迁移 init_boot",
                  options.a17_vbmeta_system_detected, metrics.warning,
                  options.migrate_a17_callback, options.press_guard_callback);
  lv_obj_t* b_a17 = lv_obj_get_child(exp_row, 0);
  if (b_a17 != nullptr && !options.a17_vbmeta_system_detected)
    gui2_core::set_surface_style(b_a17, tonal_btn);
  lv_obj_t* b_arb = create_pill_btn(exp_row, metrics, exp_w, "对齐回滚索引（实验性）", false,
                                    tonal_btn, options.arb_sync_callback,
                                    options.press_guard_callback);
  if (b_arb != nullptr) gui2_core::set_surface_style(b_arb, tonal_btn);

  // 6. 2-Column Partition Health Grid
  gui2_components::create_section_label(body, metrics, strings.gugu_avb_partitions_section);
  lv_obj_t* grid = lv_obj_create(body);
  lv_obj_set_width(grid, metrics.content_width);
  lv_obj_set_height(grid, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(grid, metrics.background, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(grid, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_row(grid, gap, LV_PART_MAIN);
  lv_obj_set_style_pad_column(grid, gap, LV_PART_MAIN);
  lv_obj_set_layout(grid, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_overflow_visible(grid, true);
  gui2_core::disable_scrolling(grid);

  const int cols = gui2_core::grid_columns();
  const int card_w = (metrics.content_width - gap * (cols - 1)) / cols;
  for (size_t i = 0; i < options.partitions.size(); ++i) {
    const auto& p = options.partitions[i];
    lv_obj_t* card = lv_obj_create(grid);
    lv_obj_set_width(card, card_w);
    lv_obj_set_height(card, LV_SIZE_CONTENT);
    lv_obj_set_clickable(card, true);
    gui2_core::set_surface_style(card, metrics.card_color);
    lv_obj_set_style_radius(card, gui2_core::ui_px(30), LV_PART_MAIN);
    lv_obj_set_style_pad_all(card, pad * 85 / 100, LV_PART_MAIN);
    lv_obj_set_style_bg_color(card, gui2_core::tinted(metrics.card_color, 18), LV_STATE_PRESSED);
    gui2_core::set_card_shadow(card);
    gui2_core::disable_scrolling(card);
    if (options.press_guard_callback != nullptr)
      lv_obj_add_event_cb(card, options.press_guard_callback, LV_EVENT_ALL, nullptr);
    if (options.sign_part_callback != nullptr && options.sign_part_indices != nullptr)
      lv_obj_add_event_cb(card, options.sign_part_callback, LV_EVENT_CLICKED,
                          const_cast<int*>(&options.sign_part_indices[i]));

    lv_obj_set_layout(card, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(card, gui2_core::ui_px(8), LV_PART_MAIN);

    lv_obj_t* top = lv_obj_create(card);
    lv_obj_set_width(top, std::max(1, card_w - pad * 170 / 100));
    lv_obj_set_height(top, LV_SIZE_CONTENT);
    gui2_core::set_surface_style(top, metrics.card_color, LV_OPA_TRANSP);
    lv_obj_set_style_pad_all(top, 0, LV_PART_MAIN);
    lv_obj_set_layout(top, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_clickable(top, false);
    gui2_core::disable_scrolling(top);

    lv_obj_t* name = lv_label_create(top);
    lv_label_set_text(name, p.name.c_str());
    lv_obj_set_style_text_color(name, metrics.primary_text, LV_PART_MAIN);
    lv_obj_set_style_text_font(name, bold_or_text(metrics), LV_PART_MAIN);

    lv_obj_t* badge_box = lv_obj_create(top);
    lv_obj_set_size(badge_box, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    const lv_color_t badge_bg =
        p.safe ? lv_color_hex(metrics.dark ? 0x0D2B20 : 0xDCFCE7)
               : (p.warning ? metrics.warning_surface : metrics.danger_surface);
    const lv_color_t badge_fg =
        p.safe ? metrics.success : (p.warning ? metrics.warning : metrics.danger);
    gui2_core::set_surface_style(badge_box, badge_bg);
    lv_obj_set_style_radius(badge_box, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_set_style_pad_hor(badge_box, gui2_core::ui_px(18), LV_PART_MAIN);
    lv_obj_set_style_pad_ver(badge_box, gui2_core::ui_px(5), LV_PART_MAIN);
    lv_obj_set_clickable(badge_box, false);
    gui2_core::disable_scrolling(badge_box);

    lv_obj_t* badge_lbl = lv_label_create(badge_box);
    lv_label_set_text(badge_lbl, p.badge.c_str());
    lv_obj_set_style_text_color(badge_lbl, badge_fg, LV_PART_MAIN);
    lv_obj_set_style_text_font(badge_lbl, metrics.status_font, LV_PART_MAIN);

    lv_obj_t* det = lv_label_create(card);
    lv_label_set_text(det, p.detail.c_str());
    lv_label_set_long_mode(det, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(det, std::max(1, card_w - pad * 170 / 100));
    lv_obj_set_style_text_color(det, metrics.secondary_text, LV_PART_MAIN);
    lv_obj_set_style_text_font(det, metrics.status_font, LV_PART_MAIN);
  }
}

}  // namespace gui2_pages
