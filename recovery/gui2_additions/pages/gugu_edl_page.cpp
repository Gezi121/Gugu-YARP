#include "pages/gugu_edl_page.h"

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

lv_obj_t* create_cta(lv_obj_t* parent, const gui2_core::ui_metrics& metrics, int width,
                     const char* text, bool primary, lv_event_cb_t cb, lv_event_cb_t guard) {
  const int height = gui2_core::single_line_card_height();
  lv_obj_t* btn = lv_obj_create(parent);
  lv_obj_set_size(btn, width, height);
  lv_obj_set_clickable(btn, true);
  lv_obj_set_style_radius(btn, gui2_core::ui_px(28), LV_PART_MAIN);
  if (primary) {
    gui2_core::set_surface_style(btn, metrics.accent);
    lv_obj_set_style_bg_color(btn, gui2_core::tinted(metrics.accent, 26), LV_STATE_PRESSED);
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

}  // namespace

void build_gugu_edl_page(const gugu_edl_page_options& options) {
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

  // Flagship Obsidian/Porcelain Hero Card
  lv_obj_t* hero = lv_obj_create(body);
  lv_obj_set_width(hero, metrics.content_width);
  lv_obj_set_height(hero, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(hero, metrics.card_color);
  lv_obj_set_style_radius(hero, gui2_core::ui_px(36), LV_PART_MAIN);
  lv_obj_set_style_pad_all(hero, pad, LV_PART_MAIN);
  lv_obj_set_style_pad_row(hero, gui2_core::ui_px(18), LV_PART_MAIN);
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
  const lv_color_t edl_tint = lv_color_hex(0x0EA5E9);
  lv_obj_t* orb = lv_obj_create(hrow);
  lv_obj_set_size(orb, orb_sz, orb_sz);
  lv_obj_set_style_radius(orb, orb_sz * 30 / 100, LV_PART_MAIN);
  gui2_core::set_surface_style(orb, lv_color_mix(edl_tint, metrics.card_color, metrics.dark ? 45 : 26));
  gui2_core::disable_scrolling(orb);
  lv_obj_t* eart = gui2_components::create_svg_image(orb, &kGui2IconEdlConvert, orb_sz * 58 / 100,
                                                     orb_sz * 58 / 100);
  lv_obj_set_style_image_recolor(eart, edl_tint, LV_PART_MAIN);
  lv_obj_set_style_image_recolor_opa(eart, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_center(eart);

  lv_obj_t* htxt = create_col(hrow, metrics, std::max(1, inner_w - orb_sz - gui2_core::ui_px(26)),
                              gui2_core::ui_px(6));
  lv_obj_t* ht1 = lv_label_create(htxt);
  lv_label_set_text(ht1, strings.gugu_edl_hero_title);
  lv_obj_set_style_text_color(ht1, metrics.primary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(ht1, bold_or_text(metrics), LV_PART_MAIN);

  lv_obj_t* ht2 = lv_label_create(htxt);
  lv_label_set_text(ht2, strings.gugu_edl_hero_sub);
  lv_label_set_long_mode(ht2, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(ht2, lv_pct(100));
  lv_obj_set_style_text_color(ht2, metrics.secondary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(ht2, metrics.status_font, LV_PART_MAIN);

  if (!options.status_banner.empty()) {
    lv_obj_t* well = lv_obj_create(hero);
    lv_obj_set_width(well, inner_w);
    lv_obj_set_height(well, LV_SIZE_CONTENT);
    gui2_core::set_surface_style(well, options.status_is_error ? metrics.danger_surface
                                                               : metrics.accent_surface);
    lv_obj_set_style_radius(well, gui2_core::ui_px(20), LV_PART_MAIN);
    lv_obj_set_style_pad_hor(well, gui2_core::ui_px(22), LV_PART_MAIN);
    lv_obj_set_style_pad_ver(well, gui2_core::ui_px(14), LV_PART_MAIN);
    gui2_core::disable_scrolling(well);
    lv_obj_t* sl = lv_label_create(well);
    lv_label_set_text(sl, options.status_banner.c_str());
    lv_label_set_long_mode(sl, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(sl, lv_pct(100));
    lv_obj_set_style_text_color(sl, options.status_is_error ? metrics.danger : metrics.accent_soft,
                                LV_PART_MAIN);
    lv_obj_set_style_text_font(sl, metrics.status_font, LV_PART_MAIN);
  }

  // Discovered 9008 packages list + Custom Picker button!
  lv_obj_t* phead = lv_obj_create(body);
  lv_obj_set_width(phead, metrics.content_width);
  lv_obj_set_height(phead, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(phead, metrics.background, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(phead, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_top(phead, gui2_core::ui_px(8), LV_PART_MAIN);
  lv_obj_set_layout(phead, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(phead, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(phead, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
  gui2_core::disable_scrolling(phead);

  lv_obj_t* ph_lbl = lv_label_create(phead);
  lv_label_set_text(ph_lbl, strings.gugu_edl_pkgs_section);
  lv_obj_set_style_text_color(ph_lbl, metrics.secondary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(ph_lbl, metrics.status_font, LV_PART_MAIN);

  lv_obj_t* pick_pill = lv_obj_create(phead);
  lv_obj_set_size(pick_pill, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_clickable(pick_pill, true);
  gui2_core::set_surface_style(pick_pill, metrics.accent_surface);
  lv_obj_set_style_radius(pick_pill, LV_RADIUS_CIRCLE, LV_PART_MAIN);
  lv_obj_set_style_pad_hor(pick_pill, gui2_core::ui_px(24), LV_PART_MAIN);
  lv_obj_set_style_pad_ver(pick_pill, gui2_core::ui_px(10), LV_PART_MAIN);
  gui2_core::disable_scrolling(pick_pill);
  if (options.press_guard_callback != nullptr)
    lv_obj_add_event_cb(pick_pill, options.press_guard_callback, LV_EVENT_ALL, nullptr);
  if (options.pick_custom_callback != nullptr)
    lv_obj_add_event_cb(pick_pill, options.pick_custom_callback, LV_EVENT_CLICKED, nullptr);
  lv_obj_t* pl = lv_label_create(pick_pill);
  lv_label_set_text(pl, "自选 9008 目录 / XML");
  lv_obj_set_style_text_color(pl, metrics.accent, LV_PART_MAIN);
  lv_obj_set_style_text_font(pl, metrics.status_font, LV_PART_MAIN);

  if (options.packages.empty()) {
    gui2_components::create_tip_card(body, metrics, strings.gugu_edl_empty,
                                     metrics.secondary_text, metrics.card_color);
  } else {
    for (size_t i = 0; i < options.packages.size(); ++i) {
      const auto& p = options.packages[i];
      const bool selected = static_cast<int>(i) == options.selected_pkg;
      lv_obj_t* card = lv_obj_create(body);
      lv_obj_set_width(card, metrics.content_width);
      lv_obj_set_height(card, LV_SIZE_CONTENT);
      lv_obj_set_clickable(card, true);
      lv_obj_set_style_radius(card, gui2_core::ui_px(30), LV_PART_MAIN);
      lv_obj_set_style_pad_all(card, pad * 85 / 100, LV_PART_MAIN);
      gui2_core::set_surface_style(card, selected ? metrics.accent_surface : metrics.card_color);
      gui2_core::set_card_shadow(card);
      if (selected) {
        lv_obj_set_style_border_width(card, gui2_core::ui_px(3), LV_PART_MAIN);
        lv_obj_set_style_border_color(card, metrics.accent, LV_PART_MAIN);
        lv_obj_set_style_border_opa(card, LV_OPA_COVER, LV_PART_MAIN);
      }
      gui2_core::disable_scrolling(card);
      lv_obj_set_layout(card, LV_LAYOUT_FLEX);
      lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
      lv_obj_set_style_pad_row(card, gui2_core::ui_px(6), LV_PART_MAIN);
      if (options.press_guard_callback != nullptr)
        lv_obj_add_event_cb(card, options.press_guard_callback, LV_EVENT_ALL, nullptr);
      if (options.pkg_callback != nullptr && options.pkg_indices != nullptr)
        lv_obj_add_event_cb(card, options.pkg_callback, LV_EVENT_CLICKED,
                            const_cast<int*>(&options.pkg_indices[i]));

      lv_obj_t* t = lv_label_create(card);
      lv_label_set_text(t, p.name.c_str());
      lv_obj_set_style_text_color(t, selected ? metrics.accent_soft : metrics.primary_text,
                                  LV_PART_MAIN);
      lv_obj_set_style_text_font(t, bold_or_text(metrics), LV_PART_MAIN);

      lv_obj_t* s = lv_label_create(card);
      lv_label_set_text(s, p.summary.c_str());
      lv_label_set_long_mode(s, LV_LABEL_LONG_WRAP);
      lv_obj_set_width(s, std::max(1, metrics.content_width - pad * 170 / 100));
      lv_obj_set_style_text_color(s, metrics.secondary_text, LV_PART_MAIN);
      lv_obj_set_style_text_font(s, metrics.status_font, LV_PART_MAIN);
    }
  }

  // Safety & Recovery Protection Switches
  gui2_components::create_section_label(body, metrics, strings.gugu_edl_opts_section);
  gui2_components::create_switch_row(body, metrics, strings.gugu_edl_auto_avb,
                                     options.auto_avb_sign, options.auto_avb_callback, nullptr);
  gui2_components::create_switch_row(
      body, metrics, "直刷保护：不刷入包内 rec 并刷后校验卡槽防覆盖（默认开）",
      options.protect_keep_gugu_rec, options.protect_rec_callback, nullptr);
  gui2_components::create_switch_row(
      body, metrics, "直刷双保险：刷入完成后自动再重刷一遍 Gugu-YARP",
      options.auto_reflash_gugu_after, options.auto_reflash_gugu_callback, nullptr);
  gui2_components::create_switch_row(
      body, metrics, "转卡刷包：将包内 recovery 替换为本机 Gugu-YARP（默认关）",
      options.replace_rec_with_gugu, options.replace_rec_gugu_callback, nullptr);
  gui2_components::create_switch_row(body, metrics, strings.gugu_edl_include_fw,
                                     options.include_firmware, options.include_fw_callback, nullptr);
  gui2_components::create_switch_row(body, metrics, strings.gugu_edl_both_slots,
                                     options.flash_both_slots, options.both_slots_callback, nullptr);

  // Action Buttons
  lv_obj_t* arow = lv_obj_create(body);
  lv_obj_set_size(arow, metrics.content_width, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(arow, metrics.background, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(arow, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_column(arow, gap, LV_PART_MAIN);
  lv_obj_set_layout(arow, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(arow, LV_FLEX_FLOW_ROW);
  lv_obj_set_overflow_visible(arow, true);
  gui2_core::disable_scrolling(arow);

  create_cta(arow, metrics, half_w,
             options.busy ? strings.gugu_working : strings.gugu_edl_convert_btn, true,
             options.convert_zip_callback, options.press_guard_callback);
  create_cta(arow, metrics, metrics.content_width - half_w - gap,
             options.busy ? strings.gugu_working : strings.gugu_edl_direct_btn, false,
             options.direct_flash_callback, options.press_guard_callback);

  if (!options.log_lines.empty()) {
    gui2_components::create_section_label(body, metrics, strings.gugu_log_section);
    lv_obj_t* lcard = create_col(body, metrics, metrics.content_width, gui2_core::ui_px(4));
    gui2_core::set_surface_style(lcard, lv_color_hex(metrics.dark ? 0x0D0F14 : 0xF1F4F9));
    lv_obj_set_style_radius(lcard, gui2_core::ui_px(26), LV_PART_MAIN);
    lv_obj_set_style_pad_all(lcard, pad, LV_PART_MAIN);
    gui2_core::set_card_shadow(lcard);
    std::string combined;
    size_t start = options.log_lines.size() > 12 ? options.log_lines.size() - 12 : 0;
    for (size_t i = start; i < options.log_lines.size(); ++i) {
      if (!combined.empty()) combined.push_back('\n');
      combined += options.log_lines[i];
    }
    lv_obj_t* ll = lv_label_create(lcard);
    lv_label_set_text(ll, combined.c_str());
    lv_label_set_long_mode(ll, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(ll, inner_w);
    lv_obj_set_style_text_color(ll, metrics.secondary_text, LV_PART_MAIN);
    lv_obj_set_style_text_font(ll, metrics.status_font, LV_PART_MAIN);
  }
}

}  // namespace gui2_pages
