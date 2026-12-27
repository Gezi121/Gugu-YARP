#include "pages/gugu_pack_page.h"

#include <algorithm>

#include "components/check_row.h"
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

void build_gugu_pack_page(const gugu_pack_page_options& options) {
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

  // 1. Flagship Borderless Hero Card
  lv_obj_t* hero = create_col(body, metrics, metrics.content_width, gui2_core::ui_px(18));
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
  const lv_color_t pk_tint = lv_color_hex(0x6366F1);
  lv_obj_t* orb = lv_obj_create(hrow);
  lv_obj_set_size(orb, orb_sz, orb_sz);
  lv_obj_set_style_radius(orb, orb_sz * 30 / 100, LV_PART_MAIN);
  gui2_core::set_surface_style(orb, lv_color_mix(pk_tint, metrics.card_color, metrics.dark ? 46 : 26));
  gui2_core::disable_scrolling(orb);
  lv_obj_t* art = gui2_components::create_svg_image(orb, &kGui2IconPackZip, orb_sz * 58 / 100,
                                                    orb_sz * 58 / 100);
  lv_obj_set_style_image_recolor(art, pk_tint, LV_PART_MAIN);
  lv_obj_set_style_image_recolor_opa(art, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_center(art);

  lv_obj_t* htxt = create_col(hrow, metrics, std::max(1, inner_w - orb_sz - gui2_core::ui_px(26)),
                              gui2_core::ui_px(6));
  lv_obj_t* ht1 = lv_label_create(htxt);
  lv_label_set_text(ht1, options.slot_label.empty() ? "本机分区卡刷包制作引擎"
                                                    : options.slot_label.c_str());
  lv_obj_set_style_text_color(ht1, metrics.primary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(ht1, bold_or_text(metrics), LV_PART_MAIN);

  lv_obj_t* ht2 = lv_label_create(htxt);
  lv_label_set_text(
      ht2,
      "提取当前槽位分区并打包为标准卡刷 ZIP64（永久屏蔽 devinfo / persist 防泄露 SN）。"
      "制作前自动执行 AVB 签名校验，若发现签名异常立即高亮提醒。");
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

  // 2. Quick One-Click Preset Buttons (2x2 clean tonal grid)
  gui2_components::create_section_label(body, metrics, "快捷一键制作");
  struct PresetDef {
    const char* title;
    const char* sub;
    uint32_t tint_hex;
  };
  static constexpr PresetDef kPresets[4] = {
      {"一键制作 boot 内核包", "导出当前槽位 boot 并校验 AVB", 0x2B7FFF},
      {"一键制作 init_boot + vb 包", "导出 init_boot 与 vbmeta 并校验", 0x10B981},
      {"一键制作完整引导包", "boot / init_boot / vendor_boot / dtbo / vb", 0x6366F1},
      {"一键制作 recovery + vb 包", "导出当前 Recovery 与 vbmeta", 0xF59E0B},
  };
  const int pcell_w = std::max(1, (metrics.content_width - gap) / 2);
  lv_obj_t* pgrid = lv_obj_create(body);
  lv_obj_set_width(pgrid, metrics.content_width);
  lv_obj_set_height(pgrid, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(pgrid, metrics.background, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(pgrid, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_row(pgrid, gap, LV_PART_MAIN);
  lv_obj_set_style_pad_column(pgrid, gap, LV_PART_MAIN);
  lv_obj_set_layout(pgrid, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(pgrid, LV_FLEX_FLOW_ROW_WRAP);
  gui2_core::disable_scrolling(pgrid);

  for (int i = 0; i < 4; ++i) {
    const lv_color_t tint = lv_color_hex(kPresets[i].tint_hex);
    lv_obj_t* pb = lv_obj_create(pgrid);
    lv_obj_set_width(pb, pcell_w);
    lv_obj_set_height(pb, LV_SIZE_CONTENT);
    lv_obj_set_clickable(pb, true);
    lv_obj_set_style_radius(pb, gui2_core::ui_px(30), LV_PART_MAIN);
    lv_obj_set_style_pad_hor(pb, gui2_core::ui_px(28), LV_PART_MAIN);
    lv_obj_set_style_pad_ver(pb, gui2_core::ui_px(24), LV_PART_MAIN);
    lv_obj_set_style_pad_row(pb, gui2_core::ui_px(8), LV_PART_MAIN);
    const lv_color_t bg = lv_color_mix(tint, metrics.card_color, metrics.dark ? 32 : 18);
    gui2_core::set_surface_style(pb, bg);
    gui2_core::set_card_shadow(pb);
    lv_obj_set_style_bg_color(pb, gui2_core::tinted(bg, 22), LV_STATE_PRESSED);
    lv_obj_set_layout(pb, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(pb, LV_FLEX_FLOW_COLUMN);
    gui2_core::disable_scrolling(pb);
    if (options.press_guard_callback != nullptr)
      lv_obj_add_event_cb(pb, options.press_guard_callback, LV_EVENT_ALL, nullptr);
    if (options.pack_preset_callback != nullptr && options.pack_preset_indices != nullptr)
      lv_obj_add_event_cb(pb, options.pack_preset_callback, LV_EVENT_CLICKED,
                          const_cast<int*>(&options.pack_preset_indices[i]));

    lv_obj_t* l1 = lv_label_create(pb);
    lv_label_set_text(l1, kPresets[i].title);
    lv_label_set_long_mode(l1, LV_LABEL_LONG_CLIP);
    lv_obj_set_width(l1, lv_pct(100));
    lv_obj_set_style_text_color(
        l1, metrics.dark ? lv_color_mix(lv_color_hex(0xFFFFFF), tint, 115) : tint, LV_PART_MAIN);
    lv_obj_set_style_text_font(l1, bold_or_text(metrics), LV_PART_MAIN);

    lv_obj_t* l2 = lv_label_create(pb);
    lv_label_set_text(l2, kPresets[i].sub);
    lv_label_set_long_mode(l2, LV_LABEL_LONG_CLIP);
    lv_obj_set_width(l2, lv_pct(100));
    lv_obj_set_style_text_color(l2, metrics.secondary_text, LV_PART_MAIN);
    lv_obj_set_style_text_font(l2, metrics.status_font, LV_PART_MAIN);
  }

  // 3. Custom Multi-Select Partition Card + AVB Anomaly Alert
  gui2_components::create_section_label(body, metrics, "自定义勾选本机分区");
  lv_obj_t* ccard = create_col(body, metrics, metrics.content_width, gui2_core::ui_px(20));
  gui2_core::set_surface_style(ccard, metrics.card_color);
  lv_obj_set_style_radius(ccard, gui2_core::ui_px(34), LV_PART_MAIN);
  lv_obj_set_style_pad_all(ccard, pad, LV_PART_MAIN);
  gui2_core::set_card_shadow(ccard);

  lv_obj_t* chips = lv_obj_create(ccard);
  lv_obj_set_width(chips, inner_w);
  lv_obj_set_height(chips, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(chips, metrics.card_color, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(chips, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_row(chips, gui2_core::ui_px(16), LV_PART_MAIN);
  lv_obj_set_style_pad_column(chips, gui2_core::ui_px(16), LV_PART_MAIN);
  lv_obj_set_layout(chips, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(chips, LV_FLEX_FLOW_ROW_WRAP);
  gui2_core::disable_scrolling(chips);

  int selected_part_count = 0;
  for (size_t i = 0; i < kPackablePartCount; ++i) {
    const bool on = (options.pack_part_mask & (1u << i)) != 0;
    if (on) ++selected_part_count;
    lv_obj_t* chip = lv_obj_create(chips);
    lv_obj_set_size(chip, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_clickable(chip, true);
    lv_obj_set_style_radius(chip, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_set_style_pad_hor(chip, gui2_core::ui_px(28), LV_PART_MAIN);
    lv_obj_set_style_pad_ver(chip, gui2_core::ui_px(13), LV_PART_MAIN);
    gui2_core::set_surface_style(
        chip, on ? metrics.accent : lv_color_hex(metrics.dark ? 0x22242C : 0xEFF2F6));
    gui2_core::disable_scrolling(chip);
    if (options.press_guard_callback != nullptr)
      lv_obj_add_event_cb(chip, options.press_guard_callback, LV_EVENT_ALL, nullptr);
    if (options.pack_part_toggle_callback != nullptr && options.pack_part_indices != nullptr)
      lv_obj_add_event_cb(chip, options.pack_part_toggle_callback, LV_EVENT_CLICKED,
                          const_cast<int*>(&options.pack_part_indices[i]));
    lv_obj_t* cl = lv_label_create(chip);
    lv_label_set_text(cl, kPackableParts[i]);
    lv_obj_set_style_text_color(cl, on ? lv_color_hex(0xFFFFFF) : metrics.primary_text,
                                LV_PART_MAIN);
    lv_obj_set_style_text_font(cl, on ? bold_or_text(metrics) : metrics.status_font, LV_PART_MAIN);
  }

  if (!options.avb_warnings.empty()) {
    lv_obj_t* wbox = lv_obj_create(ccard);
    lv_obj_set_width(wbox, inner_w);
    lv_obj_set_height(wbox, LV_SIZE_CONTENT);
    gui2_core::set_surface_style(wbox, metrics.danger_surface);
    lv_obj_set_style_radius(wbox, gui2_core::ui_px(22), LV_PART_MAIN);
    lv_obj_set_style_pad_hor(wbox, gui2_core::ui_px(24), LV_PART_MAIN);
    lv_obj_set_style_pad_ver(wbox, gui2_core::ui_px(16), LV_PART_MAIN);
    gui2_core::disable_scrolling(wbox);
    std::string wtxt;
    for (size_t i = 0; i < options.avb_warnings.size(); ++i) {
      if (i > 0) wtxt.push_back('\n');
      wtxt += options.avb_warnings[i];
    }
    lv_obj_t* wl = lv_label_create(wbox);
    lv_label_set_text(wl, wtxt.c_str());
    lv_label_set_long_mode(wl, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(wl, lv_pct(100));
    lv_obj_set_style_text_color(wl, metrics.danger, LV_PART_MAIN);
    lv_obj_set_style_text_font(wl, metrics.status_font, LV_PART_MAIN);
  }

  // 4. Options & Primary Action
  gui2_components::create_switch_row(
      body, metrics, "签名异常时自动 AVB 重签修复（可选，默认仅提醒）",
      options.pack_auto_fix_avb, options.pack_auto_fix_callback, nullptr);
  gui2_components::create_switch_row(
      body, metrics, "卡刷包默认同时刷入 A/B 双槽位", options.flash_both_slots,
      options.both_slots_callback, nullptr);

  std::string custom_btn_txt =
      options.busy ? std::string(strings.gugu_working)
                   : ("打包已选 " + std::to_string(selected_part_count) + " 个分区为卡刷 ZIP");
  create_cta(body, metrics, metrics.content_width, custom_btn_txt.c_str(), true,
             options.pack_custom_callback, options.press_guard_callback);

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
