#include "pages/gugu_modules_page.h"

#include <algorithm>

#include "components/check_row.h"
#include "components/icon.h"
#include "components/section_label.h"
#include "components/tip_card.h"
#include "core/ui_helpers.h"
#include "gui2_svg_assets.h"

namespace gui2_pages {

namespace {

const lv_font_t* bold_or_text(const gui2_core::ui_metrics& m) {
  return m.bold_font != nullptr ? m.bold_font : m.text_font;
}

}  // namespace

void build_gugu_modules_page(const gugu_modules_page_options& options) {
  if (options.content == nullptr || options.metrics == nullptr || options.strings == nullptr)
    return;

  const auto& metrics = *options.metrics;
  const auto& strings = *options.strings;
  const int pad = gui2_core::card_inner_padding();
  const int gap = metrics.card_gap;
  const int half_w = std::max(1, (metrics.content_width - gap) / 2);
  const int btn_h = gui2_core::single_line_card_height();
  const int inner_w = std::max(1, metrics.content_width - pad * 2);

  lv_obj_t* body = lv_obj_create(options.content);
  lv_obj_set_pos(body, metrics.content_left, 0);
  lv_obj_set_width(body, metrics.content_width);
  lv_obj_set_height(body, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(body, metrics.background, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(body, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_row(body, gap, LV_PART_MAIN);
  lv_obj_set_style_pad_bottom(body, gui2_core::ui_px(220), LV_PART_MAIN);
  lv_obj_set_layout(body, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(body, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  gui2_core::disable_scrolling(body);

  // Flagship Obsidian/Porcelain Hero Card
  lv_obj_t* hero = lv_obj_create(body);
  lv_obj_set_width(hero, metrics.content_width);
  lv_obj_set_height(hero, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(hero, metrics.card_color);
  lv_obj_set_style_radius(hero, gui2_core::ui_px(36), LV_PART_MAIN);
  lv_obj_set_style_pad_all(hero, pad, LV_PART_MAIN);
  lv_obj_set_style_pad_column(hero, gui2_core::ui_px(24), LV_PART_MAIN);
  gui2_core::set_card_shadow(hero);
  lv_obj_set_layout(hero, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(hero, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(hero, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  gui2_core::disable_scrolling(hero);

  const int orb_sz = gui2_core::ui_px(92);
  lv_obj_t* orb = lv_obj_create(hero);
  lv_obj_set_size(orb, orb_sz, orb_sz);
  lv_obj_set_style_radius(orb, orb_sz * 30 / 100, LV_PART_MAIN);
  gui2_core::set_surface_style(
      orb, lv_color_mix(metrics.danger, metrics.card_color, metrics.dark ? 45 : 26));
  gui2_core::disable_scrolling(orb);
  lv_obj_t* mart = gui2_components::create_svg_image(orb, &kGui2IconModules, orb_sz * 58 / 100,
                                                     orb_sz * 58 / 100);
  lv_obj_set_style_image_recolor(mart, metrics.danger, LV_PART_MAIN);
  lv_obj_set_style_image_recolor_opa(mart, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_center(mart);

  lv_obj_t* htxt = lv_obj_create(hero);
  lv_obj_set_width(htxt, std::max(1, inner_w - orb_sz - gui2_core::ui_px(26)));
  lv_obj_set_height(htxt, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(htxt, metrics.card_color, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(htxt, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_row(htxt, gui2_core::ui_px(6), LV_PART_MAIN);
  lv_obj_set_layout(htxt, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(htxt, LV_FLEX_FLOW_COLUMN);
  gui2_core::disable_scrolling(htxt);

  lv_obj_t* hl1 = lv_label_create(htxt);
  lv_label_set_text(hl1, strings.gugu_modules_hint);
  lv_label_set_long_mode(hl1, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(hl1, lv_pct(100));
  lv_obj_set_style_text_color(hl1, metrics.primary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(hl1, bold_or_text(metrics), LV_PART_MAIN);

  if (!options.status_banner.empty()) {
    lv_obj_t* hl2 = lv_label_create(htxt);
    lv_label_set_text(hl2, options.status_banner.c_str());
    lv_label_set_long_mode(hl2, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(hl2, lv_pct(100));
    lv_obj_set_style_text_color(hl2, metrics.secondary_text, LV_PART_MAIN);
    lv_obj_set_style_text_font(hl2, metrics.status_font, LV_PART_MAIN);
  }

  lv_obj_t* row = lv_obj_create(body);
  lv_obj_set_size(row, metrics.content_width, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(row, metrics.background, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(row, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_column(row, gap, LV_PART_MAIN);
  lv_obj_set_layout(row, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_overflow_visible(row, true);
  gui2_core::disable_scrolling(row);

  auto make_btn = [&](int w, const char* txt, bool danger, lv_event_cb_t cb) {
    lv_obj_t* b = lv_obj_create(row);
    lv_obj_set_size(b, w, btn_h);
    lv_obj_set_clickable(b, true);
    lv_obj_set_style_radius(b, gui2_core::ui_px(28), LV_PART_MAIN);
    if (danger) {
      gui2_core::set_surface_style(b, metrics.danger);
    } else {
      gui2_core::set_surface_style(b, metrics.card_color);
      gui2_core::set_card_shadow(b);
    }
    gui2_core::disable_scrolling(b);
    if (options.press_guard_callback != nullptr)
      lv_obj_add_event_cb(b, options.press_guard_callback, LV_EVENT_ALL, nullptr);
    if (cb != nullptr) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr);
    lv_obj_t* l = lv_label_create(b);
    lv_label_set_text(l, txt == nullptr ? "" : txt);
    lv_obj_set_style_text_color(l, danger ? lv_color_hex(0xFFFFFF) : metrics.primary_text,
                                LV_PART_MAIN);
    lv_obj_set_style_text_font(l, bold_or_text(metrics), LV_PART_MAIN);
    lv_obj_center(l);
  };
  make_btn(half_w, strings.gugu_modules_disable_all, true, options.disable_all_callback);
  make_btn(metrics.content_width - half_w - gap, strings.gugu_refresh, false,
           options.refresh_callback);

  gui2_components::create_section_label(body, metrics, strings.gugu_modules_list_section);
  if (options.modules.empty()) {
    gui2_components::create_tip_card(body, metrics, strings.gugu_modules_empty,
                                     metrics.secondary_text, metrics.card_color);
    return;
  }

  for (size_t i = 0; i < options.modules.size(); ++i) {
    const auto& m = options.modules[i];
    std::string label = m.name.empty() ? m.id : m.name;
    if (!m.version.empty()) label += " (" + m.version + ")";
    gui2_components::create_switch_row(
        body, metrics, label.c_str(), !m.disabled, options.toggle_callback,
        options.module_indices == nullptr ? nullptr
                                          : const_cast<int*>(&options.module_indices[i]));
  }
}

}  // namespace gui2_pages
