#include "pages/gugu_sn_page.h"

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

lv_obj_t* create_btn(lv_obj_t* parent, const gui2_core::ui_metrics& metrics, int width,
                     const char* text, bool primary, lv_color_t bg_accent, lv_event_cb_t cb,
                     lv_event_cb_t guard) {
  const int height = gui2_core::single_line_card_height();
  lv_obj_t* btn = lv_obj_create(parent);
  lv_obj_set_size(btn, width, height);
  lv_obj_set_clickable(btn, true);
  lv_obj_set_style_radius(btn, gui2_core::ui_px(28), LV_PART_MAIN);
  if (primary) {
    gui2_core::set_surface_style(btn, bg_accent);
    lv_obj_set_style_bg_color(btn, gui2_core::tinted(bg_accent, 26), LV_STATE_PRESSED);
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

lv_obj_t* create_seg_track(lv_obj_t* parent, const gui2_core::ui_metrics& metrics, int width) {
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

lv_obj_t* create_seg_item(lv_obj_t* track, const gui2_core::ui_metrics& metrics, int width,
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

gugu_sn_page_view build_gugu_sn_page(const gugu_sn_page_options& options) {
  gugu_sn_page_view view;
  if (options.content == nullptr || options.metrics == nullptr || options.strings == nullptr)
    return view;

  const auto& metrics = *options.metrics;
  const auto& strings = *options.strings;
  const int pad = gui2_core::card_inner_padding();
  const int gap = metrics.card_gap;
  const int half_w = std::max(1, (metrics.content_width - gap) / 2);
  const int inner_w = std::max(1, metrics.content_width - pad * 2);
  const int seg_h = gui2_core::ui_px(94);
  const int seg_w = std::max(1, (metrics.content_width - gui2_core::ui_px(24)) / 2);

  lv_obj_t* body = create_col(options.content, metrics, metrics.content_width, gap);
  lv_obj_set_pos(body, metrics.content_left, 0);
  lv_obj_set_style_pad_bottom(body, gui2_core::ui_px(220), LV_PART_MAIN);

  // Flagship Obsidian/Porcelain Hardware Identity Hero Card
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

  lv_obj_t* htop = lv_obj_create(hero);
  lv_obj_set_width(htop, inner_w);
  lv_obj_set_height(htop, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(htop, metrics.card_color, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(htop, 0, LV_PART_MAIN);
  lv_obj_set_layout(htop, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(htop, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(htop, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
  gui2_core::disable_scrolling(htop);

  lv_obj_t* id_left = lv_obj_create(htop);
  lv_obj_set_size(id_left, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(id_left, metrics.card_color, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(id_left, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_column(id_left, gui2_core::ui_px(22), LV_PART_MAIN);
  lv_obj_set_layout(id_left, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(id_left, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(id_left, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  gui2_core::disable_scrolling(id_left);

  const lv_color_t st_color =
      options.loading ? metrics.accent
                      : (options.health_code == 0
                             ? metrics.success
                             : (options.health_code == 1 ? metrics.warning : metrics.danger));
  const int orb_sz = gui2_core::ui_px(96);
  lv_obj_t* orb = lv_obj_create(id_left);
  lv_obj_set_size(orb, orb_sz, orb_sz);
  lv_obj_set_style_radius(orb, orb_sz * 30 / 100, LV_PART_MAIN);
  gui2_core::set_surface_style(orb, lv_color_mix(st_color, metrics.card_color, metrics.dark ? 45 : 26));
  gui2_core::disable_scrolling(orb);
  lv_obj_t* sart = gui2_components::create_svg_image(orb, &kGui2IconSnRescue, orb_sz * 58 / 100,
                                                     orb_sz * 58 / 100);
  lv_obj_set_style_image_recolor(sart, st_color, LV_PART_MAIN);
  lv_obj_set_style_image_recolor_opa(sart, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_center(sart);

  lv_obj_t* sn_col = lv_obj_create(id_left);
  lv_obj_set_size(sn_col, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(sn_col, metrics.card_color, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(sn_col, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_row(sn_col, gui2_core::ui_px(4), LV_PART_MAIN);
  lv_obj_set_layout(sn_col, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(sn_col, LV_FLEX_FLOW_COLUMN);
  gui2_core::disable_scrolling(sn_col);

  std::string big_sn = options.loading
                           ? "读取中..."
                           : (!options.devinfo_gsn.empty()
                                  ? options.devinfo_gsn
                                  : (!options.persist_gsn.empty() ? options.persist_gsn
                                                                  : "未检测到 SN"));
  lv_obj_t* sn_lbl = lv_label_create(sn_col);
  lv_label_set_text(sn_lbl, big_sn.c_str());
  lv_obj_set_style_text_color(sn_lbl, metrics.primary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(sn_lbl, metrics.brand_font, LV_PART_MAIN);

  lv_obj_t* sku_lbl = lv_label_create(sn_col);
  lv_label_set_text(sku_lbl, options.model_sku.empty() ? "TB322FC · Y700 四代" : options.model_sku.c_str());
  lv_obj_set_style_text_color(sku_lbl, metrics.secondary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(sku_lbl, metrics.status_font, LV_PART_MAIN);

  lv_obj_t* status_pill = lv_obj_create(htop);
  lv_obj_set_size(status_pill, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(
      status_pill, lv_color_mix(st_color, metrics.card_color, metrics.dark ? 45 : 26));
  lv_obj_set_style_radius(status_pill, LV_RADIUS_CIRCLE, LV_PART_MAIN);
  lv_obj_set_style_pad_hor(status_pill, gui2_core::ui_px(22), LV_PART_MAIN);
  lv_obj_set_style_pad_ver(status_pill, gui2_core::ui_px(10), LV_PART_MAIN);
  gui2_core::disable_scrolling(status_pill);
  lv_obj_t* stp = lv_label_create(status_pill);
  const char* pill_text =
      options.loading
          ? "读取中..."
          : (options.health_code == 0
                 ? (!options.persist_gsn.empty() ? "双区一致 · 正常" : "序列号正常")
                 : (options.health_code == 1 ? "双区不一致" : "已丢失 · 需自救"));
  lv_label_set_text(stp, pill_text);
  lv_obj_set_style_text_color(stp, st_color, LV_PART_MAIN);
  lv_obj_set_style_text_font(stp, metrics.status_font, LV_PART_MAIN);

  // Recessed Hardware Verification Well
  lv_obj_t* kv_box = lv_obj_create(hero);
  lv_obj_set_width(kv_box, inner_w);
  lv_obj_set_height(kv_box, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(kv_box, lv_color_hex(metrics.dark ? 0x0D0F14 : 0xF1F4F9));
  lv_obj_set_style_radius(kv_box, gui2_core::ui_px(22), LV_PART_MAIN);
  lv_obj_set_style_pad_all(kv_box, gui2_core::ui_px(22), LV_PART_MAIN);
  lv_obj_set_style_pad_row(kv_box, gui2_core::ui_px(8), LV_PART_MAIN);
  lv_obj_set_layout(kv_box, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(kv_box, LV_FLEX_FLOW_COLUMN);
  gui2_core::disable_scrolling(kv_box);

  auto add_hero_line = [&](const std::string& txt, lv_color_t c) {
    lv_obj_t* l = lv_label_create(kv_box);
    lv_label_set_text(l, txt.c_str());
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(l, lv_pct(100));
    lv_obj_set_style_text_color(l, c, LV_PART_MAIN);
    lv_obj_set_style_text_font(l, metrics.status_font, LV_PART_MAIN);
  };
  std::string persist_state = !options.persist_gsn.empty()
                                  ? options.persist_gsn
                                  : (options.persist_healthy ? "分区正常（原厂无 .sn.bin）"
                                                             : "缺失");
  add_hero_line("devinfo: " + (options.devinfo_gsn.empty() ? "缺失" : options.devinfo_gsn) +
                    "   |   persist: " + persist_state,
                metrics.primary_text);
  add_hero_line("PSN: " + (options.psn.empty() ? "无" : options.psn), metrics.secondary_text);
  std::string bak_line = std::string(strings.gugu_sn_backups_count) + ": " +
                         std::to_string(options.backup_count);
  if (!options.latest_backup_name.empty()) bak_line += " · " + options.latest_backup_name;
  add_hero_line(bak_line, metrics.secondary_text);
  if (!options.status_banner.empty()) {
    add_hero_line("状态: " + options.status_banner,
                  options.status_is_error ? metrics.danger : metrics.accent_soft);
  }

  // Backup & Restore
  gui2_components::create_section_label(body, metrics, strings.gugu_sn_backup_section);
  lv_obj_t* brow = lv_obj_create(body);
  lv_obj_set_size(brow, metrics.content_width, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(brow, metrics.background, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(brow, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_column(brow, gap, LV_PART_MAIN);
  lv_obj_set_layout(brow, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(brow, LV_FLEX_FLOW_ROW);
  lv_obj_set_overflow_visible(brow, true);
  gui2_core::disable_scrolling(brow);

  create_btn(brow, metrics, half_w, strings.gugu_sn_backup_now, true, metrics.accent,
             options.backup_callback, options.press_guard_callback);
  create_btn(brow, metrics, metrics.content_width - half_w - gap, strings.gugu_sn_restore_latest,
             false, metrics.card_color, options.restore_latest_callback,
             options.press_guard_callback);

  // Target Edition Segmented Control
  gui2_components::create_section_label(body, metrics, strings.gugu_sn_edition_section);
  lv_obj_t* etrack = create_seg_track(body, metrics, metrics.content_width);
  create_seg_item(etrack, metrics, seg_w, seg_h, strings.gugu_sn_edition_normal,
                  options.selected_edition == 0, options.edition_callback,
                  options.edition_values == nullptr ? nullptr : &options.edition_values[0],
                  options.press_guard_callback);
  create_seg_item(etrack, metrics, seg_w, seg_h, strings.gugu_sn_edition_unicorn,
                  options.selected_edition == 1, options.edition_callback,
                  options.edition_values == nullptr ? nullptr : &options.edition_values[1],
                  options.press_guard_callback);

  // Generation Mode Segmented Control
  gui2_components::create_section_label(body, metrics, strings.gugu_sn_gen_mode_section);
  lv_obj_t* gtrack = create_seg_track(body, metrics, metrics.content_width);
  create_seg_item(gtrack, metrics, seg_w, seg_h, strings.gugu_sn_mode_random,
                  options.selected_gen_mode == 0, options.gen_mode_callback,
                  options.gen_mode_values == nullptr ? nullptr : &options.gen_mode_values[0],
                  options.press_guard_callback);
  create_seg_item(gtrack, metrics, seg_w, seg_h, strings.gugu_sn_mode_custom,
                  options.selected_gen_mode == 1, options.gen_mode_callback,
                  options.gen_mode_values == nullptr ? nullptr : &options.gen_mode_values[1],
                  options.press_guard_callback);

  if (options.selected_gen_mode == 1) {
    const int ta_h = gui2_core::single_line_card_height();
    lv_obj_t* ta = lv_textarea_create(body);
    lv_obj_set_width(ta, metrics.content_width);
    lv_obj_set_height(ta, ta_h);
    lv_textarea_set_one_line(ta, true);
    lv_textarea_set_max_length(ta, 8);
    lv_textarea_set_placeholder_text(ta, "输入 HA 后 6 位（例如 HA2DEMO8）");
    lv_textarea_set_text(ta, options.custom_sn_text.c_str());
    gui2_core::set_surface_style(ta, metrics.card_color);
    lv_obj_set_style_radius(ta, gui2_core::ui_px(28), LV_PART_MAIN);
    lv_obj_set_style_pad_hor(ta, pad, LV_PART_MAIN);
    lv_obj_set_style_border_width(ta, gui2_core::ui_px(3), LV_PART_MAIN);
    lv_obj_set_style_border_color(ta, metrics.accent, LV_PART_MAIN);
    lv_obj_set_style_border_opa(ta, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_text_color(ta, metrics.primary_text, LV_PART_MAIN);
    lv_obj_set_style_text_font(ta, bold_or_text(metrics), LV_PART_MAIN);
    if (options.custom_input_focus_callback != nullptr)
      lv_obj_add_event_cb(ta, options.custom_input_focus_callback, LV_EVENT_CLICKED, nullptr);
    view.custom_input = ta;
  }

  // Mandatory dual-wipe warning after SN modification
  {
    lv_obj_t* wcard = lv_obj_create(body);
    lv_obj_set_width(wcard, metrics.content_width);
    lv_obj_set_height(wcard, LV_SIZE_CONTENT);
    gui2_core::set_surface_style(wcard, metrics.danger_surface);
    lv_obj_set_style_radius(wcard, gui2_core::ui_px(26), LV_PART_MAIN);
    lv_obj_set_style_pad_hor(wcard, gui2_core::ui_px(26), LV_PART_MAIN);
    lv_obj_set_style_pad_ver(wcard, gui2_core::ui_px(18), LV_PART_MAIN);
    gui2_core::disable_scrolling(wcard);
    lv_obj_t* wl = lv_label_create(wcard);
    lv_label_set_text(
        wl,
        "重要提示：序列号 (SN) 发生变动后必须执行双清（清除 Cache + 格式化 Data），"
        "否则可能导致系统异常或无法正常进入桌面。");
    lv_label_set_long_mode(wl, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(wl, std::max(1, metrics.content_width - gui2_core::ui_px(52)));
    lv_obj_set_style_text_color(wl, metrics.danger, LV_PART_MAIN);
    lv_obj_set_style_text_font(wl, bold_or_text(metrics), LV_PART_MAIN);
  }

  lv_obj_t* arow = lv_obj_create(body);
  lv_obj_set_size(arow, metrics.content_width, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(arow, metrics.background, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(arow, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_column(arow, gap, LV_PART_MAIN);
  lv_obj_set_layout(arow, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(arow, LV_FLEX_FLOW_ROW);
  lv_obj_set_overflow_visible(arow, true);
  gui2_core::disable_scrolling(arow);

  create_btn(arow, metrics, half_w, strings.gugu_sn_export_img, false, metrics.card_color,
             options.export_callback, options.press_guard_callback);
  create_btn(arow, metrics, metrics.content_width - half_w - gap,
             options.busy ? strings.gugu_working : strings.gugu_sn_apply_rescue, true,
             lv_color_hex(0xD97706), options.apply_rescue_callback, options.press_guard_callback);

  return view;
}

namespace {

struct danger_modal_state {
  lv_obj_t* overlay = nullptr;
  lv_obj_t* confirm_btn = nullptr;
  lv_obj_t* confirm_lbl = nullptr;
  lv_timer_t* timer = nullptr;
  std::string confirm_base;
  lv_color_t active_bg;
  lv_color_t active_fg;
  int remaining = 3;
  lv_event_cb_t user_confirm_cb = nullptr;
};

void danger_modal_delete_cb(lv_event_t* event) {
  auto* st = static_cast<danger_modal_state*>(lv_event_get_user_data(event));
  if (st == nullptr) return;
  if (st->timer != nullptr) {
    lv_timer_delete(st->timer);
    st->timer = nullptr;
  }
  delete st;
}

void danger_modal_cancel_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED) return;
  auto* overlay = static_cast<lv_obj_t*>(lv_event_get_user_data(event));
  if (overlay != nullptr) lv_obj_delete(overlay);
}

void danger_modal_confirm_cb(lv_event_t* event) {
  if (lv_event_get_code(event) != LV_EVENT_CLICKED) return;
  auto* st = static_cast<danger_modal_state*>(lv_event_get_user_data(event));
  if (st == nullptr || st->remaining > 0) return;
  lv_event_cb_t cb = st->user_confirm_cb;
  lv_obj_t* ov = st->overlay;
  if (ov != nullptr) lv_obj_delete(ov);
  if (cb != nullptr) cb(event);
}

void danger_modal_tick_cb(lv_timer_t* timer) {
  auto* st = static_cast<danger_modal_state*>(lv_timer_get_user_data(timer));
  if (st == nullptr || st->confirm_btn == nullptr || st->confirm_lbl == nullptr) return;
  if (st->remaining > 0) --st->remaining;
  if (st->remaining <= 0) {
    lv_label_set_text(st->confirm_lbl, st->confirm_base.c_str());
    gui2_core::set_surface_style(st->confirm_btn, st->active_bg);
    lv_obj_set_style_bg_color(st->confirm_btn, gui2_core::tinted(st->active_bg, 24),
                              LV_STATE_PRESSED);
    lv_obj_set_style_text_color(st->confirm_lbl, st->active_fg, LV_PART_MAIN);
    lv_obj_add_flag(st->confirm_btn, LV_OBJ_FLAG_CLICKABLE);
    lv_timer_delete(timer);
    st->timer = nullptr;
  } else {
    std::string txt = st->confirm_base + " (" + std::to_string(st->remaining) + "s)";
    lv_label_set_text(st->confirm_lbl, txt.c_str());
  }
}

}  // namespace

lv_obj_t* show_gugu_danger_confirm(const gugu_danger_confirm_options& options) {
  if (options.metrics == nullptr) return nullptr;
  const auto& metrics = *options.metrics;
  const int card_w = std::min(metrics.content_width, gui2_core::ui_px(1120));
  const int pad = gui2_core::ui_px(44);
  const int inner_w = std::max(1, card_w - pad * 2);

  lv_obj_t* overlay = lv_obj_create(lv_layer_top());
  lv_obj_set_size(overlay, metrics.width, metrics.height);
  lv_obj_set_pos(overlay, 0, 0);
  lv_obj_set_clickable(overlay, true);
  lv_obj_set_style_bg_color(overlay, lv_color_hex(0x000000), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(overlay, 195, LV_PART_MAIN);
  lv_obj_set_style_border_width(overlay, 0, LV_PART_MAIN);
  lv_obj_set_style_radius(overlay, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_all(overlay, 0, LV_PART_MAIN);
  gui2_core::disable_scrolling(overlay);

  lv_obj_t* card = lv_obj_create(overlay);
  lv_obj_set_width(card, card_w);
  lv_obj_set_height(card, LV_SIZE_CONTENT);
  lv_obj_center(card);
  gui2_core::set_surface_style(card, metrics.card_color);
  lv_obj_set_style_radius(card, gui2_core::ui_px(42), LV_PART_MAIN);
  lv_obj_set_style_pad_all(card, pad, LV_PART_MAIN);
  lv_obj_set_style_pad_row(card, gui2_core::ui_px(24), LV_PART_MAIN);
  lv_obj_set_layout(card, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  gui2_core::disable_scrolling(card);

  // Prominent RED Exclamation Icon Badge
  const int halo_sz = gui2_core::ui_px(148);
  const int core_sz = gui2_core::ui_px(108);
  const lv_color_t red_vivid = lv_color_hex(0xEF4444);
  lv_obj_t* halo = lv_obj_create(card);
  lv_obj_set_size(halo, halo_sz, halo_sz);
  lv_obj_set_style_radius(halo, LV_RADIUS_CIRCLE, LV_PART_MAIN);
  gui2_core::set_surface_style(halo, lv_color_mix(red_vivid, metrics.card_color, metrics.dark ? 45 : 28));
  lv_obj_set_style_pad_all(halo, 0, LV_PART_MAIN);
  gui2_core::disable_scrolling(halo);

  lv_obj_t* core = lv_obj_create(halo);
  lv_obj_set_size(core, core_sz, core_sz);
  lv_obj_set_style_radius(core, LV_RADIUS_CIRCLE, LV_PART_MAIN);
  gui2_core::set_surface_style(core, red_vivid);
  lv_obj_set_style_pad_all(core, 0, LV_PART_MAIN);
  lv_obj_center(core);
  gui2_core::disable_scrolling(core);

  lv_obj_t* excl = gui2_components::create_svg_image(core, &kGui2IconDangerExcl,
                                                     core_sz * 64 / 100, core_sz * 64 / 100);
  lv_obj_set_style_image_recolor(excl, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
  lv_obj_set_style_image_recolor_opa(excl, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_center(excl);

  // Title
  lv_obj_t* title = lv_label_create(card);
  lv_label_set_text(title, options.title != nullptr ? options.title : "高危写入确认");
  lv_label_set_long_mode(title, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(title, inner_w);
  lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
  lv_obj_set_style_text_color(title, metrics.danger, LV_PART_MAIN);
  lv_obj_set_style_text_font(title, bold_or_text(metrics), LV_PART_MAIN);

  // Body
  lv_obj_t* body = lv_label_create(card);
  lv_label_set_text(body, options.body != nullptr ? options.body : "");
  lv_label_set_long_mode(body, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(body, inner_w);
  lv_obj_set_style_text_align(body, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
  lv_obj_set_style_text_color(body, metrics.primary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(body, metrics.status_font, LV_PART_MAIN);

  // Auto-backup to Download notice pill
  if (options.backup_note != nullptr && options.backup_note[0] != '\0') {
    lv_obj_t* note = lv_obj_create(card);
    lv_obj_set_width(note, inner_w);
    lv_obj_set_height(note, LV_SIZE_CONTENT);
    gui2_core::set_surface_style(note, metrics.danger_surface);
    lv_obj_set_style_radius(note, gui2_core::ui_px(22), LV_PART_MAIN);
    lv_obj_set_style_pad_hor(note, gui2_core::ui_px(24), LV_PART_MAIN);
    lv_obj_set_style_pad_ver(note, gui2_core::ui_px(16), LV_PART_MAIN);
    gui2_core::disable_scrolling(note);
    lv_obj_t* nl = lv_label_create(note);
    lv_label_set_text(nl, options.backup_note);
    lv_label_set_long_mode(nl, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(nl, lv_pct(100));
    lv_obj_set_style_text_align(nl, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_color(nl, metrics.danger, LV_PART_MAIN);
    lv_obj_set_style_text_font(nl, metrics.status_font, LV_PART_MAIN);
  }

  // Action buttons row
  const int bgap = gui2_core::ui_px(20);
  const int bw = std::max(1, (inner_w - bgap) / 2);
  const int bh = gui2_core::ui_px(108);
  lv_obj_t* brow = lv_obj_create(card);
  lv_obj_set_width(brow, inner_w);
  lv_obj_set_height(brow, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(brow, metrics.card_color, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(brow, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_top(brow, gui2_core::ui_px(8), LV_PART_MAIN);
  lv_obj_set_style_pad_column(brow, bgap, LV_PART_MAIN);
  lv_obj_set_layout(brow, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(brow, LV_FLEX_FLOW_ROW);
  gui2_core::disable_scrolling(brow);

  // Cancel button
  lv_obj_t* cbtn = lv_obj_create(brow);
  lv_obj_set_size(cbtn, bw, bh);
  lv_obj_set_clickable(cbtn, true);
  lv_obj_set_style_radius(cbtn, gui2_core::ui_px(28), LV_PART_MAIN);
  gui2_core::set_surface_style(cbtn, lv_color_hex(metrics.dark ? 0x252730 : 0xECEFF4));
  lv_obj_set_style_bg_color(cbtn, gui2_core::tinted(metrics.card_color, 26), LV_STATE_PRESSED);
  gui2_core::disable_scrolling(cbtn);
  if (options.press_guard_callback != nullptr)
    lv_obj_add_event_cb(cbtn, options.press_guard_callback, LV_EVENT_ALL, nullptr);
  lv_obj_add_event_cb(cbtn, danger_modal_cancel_cb, LV_EVENT_CLICKED, overlay);
  lv_obj_t* cl = lv_label_create(cbtn);
  lv_label_set_text(cl, options.cancel_text != nullptr ? options.cancel_text : "取消");
  lv_obj_set_style_text_color(cl, metrics.primary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(cl, bold_or_text(metrics), LV_PART_MAIN);
  lv_obj_center(cl);

  // Confirm button (locked with 3-second countdown!)
  auto* st = new danger_modal_state();
  st->overlay = overlay;
  st->confirm_base = options.confirm_text != nullptr ? options.confirm_text : "确定写入";
  st->active_bg = lv_color_hex(0xDC2626);
  st->active_fg = lv_color_hex(0xFFFFFF);
  st->remaining = std::max(0, options.countdown_seconds);
  st->user_confirm_cb = options.confirm_callback;

  lv_obj_t* okbtn = lv_obj_create(brow);
  lv_obj_set_size(okbtn, inner_w - bw - bgap, bh);
  lv_obj_set_style_radius(okbtn, gui2_core::ui_px(28), LV_PART_MAIN);
  gui2_core::disable_scrolling(okbtn);
  if (st->remaining > 0) {
    lv_obj_clear_flag(okbtn, LV_OBJ_FLAG_CLICKABLE);
    gui2_core::set_surface_style(okbtn, lv_color_hex(metrics.dark ? 0x382022 : 0xEED5D7));
  } else {
    lv_obj_add_flag(okbtn, LV_OBJ_FLAG_CLICKABLE);
    gui2_core::set_surface_style(okbtn, st->active_bg);
  }
  if (options.press_guard_callback != nullptr)
    lv_obj_add_event_cb(okbtn, options.press_guard_callback, LV_EVENT_ALL, nullptr);
  lv_obj_add_event_cb(okbtn, danger_modal_confirm_cb, LV_EVENT_CLICKED, st);

  lv_obj_t* okl = lv_label_create(okbtn);
  std::string init_txt = st->remaining > 0
                             ? (st->confirm_base + " (" + std::to_string(st->remaining) + "s)")
                             : st->confirm_base;
  lv_label_set_text(okl, init_txt.c_str());
  lv_obj_set_style_text_color(
      okl, st->remaining > 0 ? lv_color_hex(metrics.dark ? 0x9B6B6E : 0xA86B70) : st->active_fg,
      LV_PART_MAIN);
  lv_obj_set_style_text_font(okl, bold_or_text(metrics), LV_PART_MAIN);
  lv_obj_center(okl);

  st->confirm_btn = okbtn;
  st->confirm_lbl = okl;
  if (st->remaining > 0) {
    st->timer = lv_timer_create(danger_modal_tick_cb, 1000, st);
  }
  lv_obj_add_event_cb(overlay, danger_modal_delete_cb, LV_EVENT_DELETE, st);
  return overlay;
}

}  // namespace gui2_pages
