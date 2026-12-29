#include "pages/gugu_patch_page.h"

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
                          int height, const char* label, bool active, bool enabled,
                          lv_event_cb_t cb, const void* user_data, lv_event_cb_t guard) {
  lv_obj_t* item = lv_obj_create(track);
  lv_obj_set_size(item, width, height);
  lv_obj_set_clickable(item, enabled);
  lv_obj_set_style_radius(item, gui2_core::ui_px(22), LV_PART_MAIN);
  if (!enabled) {
    gui2_core::set_surface_style(item, lv_color_hex(metrics.dark ? 0x11131A : 0xE6E9F0), 170);
  } else if (active) {
    gui2_core::set_surface_style(item, metrics.accent);
  } else {
    gui2_core::set_surface_style(item, lv_color_hex(0x000000), LV_OPA_TRANSP);
  }
  gui2_core::disable_scrolling(item);
  if (enabled && guard != nullptr) lv_obj_add_event_cb(item, guard, LV_EVENT_ALL, nullptr);
  if (enabled && cb != nullptr)
    lv_obj_add_event_cb(item, cb, LV_EVENT_CLICKED, const_cast<void*>(user_data));

  lv_obj_t* lbl = lv_label_create(item);
  lv_label_set_text(lbl, label == nullptr ? "" : label);
  lv_label_set_long_mode(lbl, LV_LABEL_LONG_CLIP);
  lv_obj_set_style_text_color(
      lbl,
      !enabled ? lv_color_hex(metrics.dark ? 0x4E5363 : 0xA8AEBC)
               : (active ? lv_color_hex(0xFFFFFF) : metrics.secondary_text),
      LV_PART_MAIN);
  if (!enabled) {
    lv_obj_set_style_text_decor(lbl, LV_TEXT_DECOR_STRIKETHROUGH, LV_PART_MAIN);
  }
  lv_obj_set_style_text_font(lbl, (enabled && active) ? bold_or_text(metrics) : metrics.text_font,
                             LV_PART_MAIN);
  lv_obj_center(lbl);
  return item;
}

}  // namespace

void build_gugu_patch_page(const gugu_patch_page_options& options) {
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
  const bool online = !options.wifi_ssid.empty();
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
  if (options.open_wifi_callback != nullptr) {
    lv_obj_set_clickable(hero, true);
    if (options.press_guard_callback != nullptr)
      lv_obj_add_event_cb(hero, options.press_guard_callback, LV_EVENT_ALL, nullptr);
    lv_obj_add_event_cb(hero, options.open_wifi_callback, LV_EVENT_CLICKED, nullptr);
  }

  lv_obj_t* hrow = lv_obj_create(hero);
  lv_obj_set_width(hrow, inner_w);
  lv_obj_set_height(hrow, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(hrow, metrics.card_color, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(hrow, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_column(hrow, gui2_core::ui_px(24), LV_PART_MAIN);
  lv_obj_set_layout(hrow, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(hrow, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(hrow, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_clickable(hrow, false);
  gui2_core::disable_scrolling(hrow);

  const int orb_sz = gui2_core::ui_px(96);
  const lv_color_t violet = lv_color_hex(0x8B5CF6);
  lv_obj_t* orb = lv_obj_create(hrow);
  lv_obj_set_size(orb, orb_sz, orb_sz);
  lv_obj_set_style_radius(orb, orb_sz * 30 / 100, LV_PART_MAIN);
  gui2_core::set_surface_style(orb, lv_color_mix(violet, metrics.card_color, metrics.dark ? 45 : 26));
  lv_obj_set_clickable(orb, false);
  gui2_core::disable_scrolling(orb);
  lv_obj_t* gart = gui2_components::create_svg_image(orb, &kGui2IconGithubPatch, orb_sz * 58 / 100,
                                                     orb_sz * 58 / 100);
  lv_obj_set_style_image_recolor(gart, violet, LV_PART_MAIN);
  lv_obj_set_style_image_recolor_opa(gart, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_center(gart);

  lv_obj_t* htxt = create_col(hrow, metrics, std::max(1, inner_w - orb_sz - gui2_core::ui_px(26)),
                              gui2_core::ui_px(6));
  lv_obj_set_clickable(htxt, false);
  std::string wifi_title = std::string("Wi-Fi: ") +
                           (online ? options.wifi_ssid : std::string(strings.gugu_wifi_disconnected));
  lv_obj_t* wl = lv_label_create(htxt);
  lv_label_set_text(wl, wifi_title.c_str());
  lv_obj_set_style_text_color(wl, metrics.primary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(wl, bold_or_text(metrics), LV_PART_MAIN);

  std::string kmi_line = "KMI: " + (options.detected_kmi.empty() ? "android15-6.6" : options.detected_kmi) +
                         " · 自动备份 · 一键 AVB 签名";
  lv_obj_t* kl = lv_label_create(htxt);
  lv_label_set_text(kl, kmi_line.c_str());
  lv_obj_set_style_text_color(kl, metrics.secondary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(kl, metrics.status_font, LV_PART_MAIN);

  if (!options.status_text.empty()) {
    lv_obj_t* well = lv_obj_create(hero);
    lv_obj_set_width(well, inner_w);
    lv_obj_set_height(well, LV_SIZE_CONTENT);
    gui2_core::set_surface_style(well, options.status_is_error ? metrics.danger_surface
                                                               : metrics.accent_surface);
    lv_obj_set_style_radius(well, gui2_core::ui_px(20), LV_PART_MAIN);
    lv_obj_set_style_pad_hor(well, gui2_core::ui_px(22), LV_PART_MAIN);
    lv_obj_set_style_pad_ver(well, gui2_core::ui_px(14), LV_PART_MAIN);
    lv_obj_set_clickable(well, false);
    gui2_core::disable_scrolling(well);
    lv_obj_t* sl = lv_label_create(well);
    lv_label_set_text(sl, options.status_text.c_str());
    lv_label_set_long_mode(sl, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(sl, lv_pct(100));
    lv_obj_set_style_text_color(sl, options.status_is_error ? metrics.danger : metrics.accent_soft,
                                LV_PART_MAIN);
    lv_obj_set_style_text_font(sl, metrics.status_font, LV_PART_MAIN);
  }

  // 2x3 Repo Selector
  gui2_components::create_section_label(body, metrics, strings.gugu_patch_repos_section);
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
  for (size_t i = 0; i < options.repos.size(); ++i) {
    const auto& r = options.repos[i];
    const bool selected = static_cast<int>(i) == options.selected_repo;
    lv_obj_t* card = lv_obj_create(grid);
    lv_obj_set_width(card, card_w);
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
    lv_obj_set_style_pad_row(card, gui2_core::ui_px(8), LV_PART_MAIN);

    if (options.press_guard_callback != nullptr)
      lv_obj_add_event_cb(card, options.press_guard_callback, LV_EVENT_ALL, nullptr);
    if (options.repo_callback != nullptr && options.repo_indices != nullptr)
      lv_obj_add_event_cb(card, options.repo_callback, LV_EVENT_CLICKED,
                          const_cast<int*>(&options.repo_indices[i]));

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

    lv_obj_t* title = lv_label_create(top);
    lv_label_set_text(title, r.title.c_str());
    lv_obj_set_style_text_color(title, selected ? metrics.accent_soft : metrics.primary_text,
                                LV_PART_MAIN);
    lv_obj_set_style_text_font(title, bold_or_text(metrics), LV_PART_MAIN);

    if (!r.latest_tag.empty()) {
      lv_obj_t* tag = lv_obj_create(top);
      lv_obj_set_size(tag, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
      gui2_core::set_surface_style(
          tag, selected ? metrics.accent : lv_color_hex(metrics.dark ? 0x222733 : 0xEBEEF4));
      lv_obj_set_style_radius(tag, LV_RADIUS_CIRCLE, LV_PART_MAIN);
      lv_obj_set_style_pad_hor(tag, gui2_core::ui_px(16), LV_PART_MAIN);
      lv_obj_set_style_pad_ver(tag, gui2_core::ui_px(4), LV_PART_MAIN);
      lv_obj_set_clickable(tag, false);
      gui2_core::disable_scrolling(tag);
      lv_obj_t* tl = lv_label_create(tag);
      lv_label_set_text(tl, r.latest_tag.c_str());
      lv_obj_set_style_text_color(tl, selected ? lv_color_hex(0xFFFFFF) : metrics.secondary_text,
                                  LV_PART_MAIN);
      lv_obj_set_style_text_font(tl, metrics.status_font, LV_PART_MAIN);
    }

    std::string sub = r.slug + " · " + r.partition;
    lv_obj_t* sub_lbl = lv_label_create(card);
    lv_label_set_text(sub_lbl, sub.c_str());
    lv_label_set_long_mode(sub_lbl, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(sub_lbl, std::max(1, card_w - pad * 170 / 100));
    lv_obj_set_style_text_color(sub_lbl, metrics.secondary_text, LV_PART_MAIN);
    lv_obj_set_style_text_font(sub_lbl, metrics.status_font, LV_PART_MAIN);
  }

  // Image Source Selector: Device Live Partition vs Custom Local Image (.img)
  gui2_components::create_section_label(body, metrics, "修补目标镜像来源");
  lv_obj_t* srctrack = create_seg_track(body, metrics, metrics.content_width);
  const int seg_h = gui2_core::ui_px(92);
  const int sw = std::max(1, (metrics.content_width - gui2_core::ui_px(24)) / 2);
  create_seg_item(srctrack, metrics, sw, seg_h, "本机当前分区提取", options.source_mode == 0, true,
                  options.source_mode_callback,
                  options.source_values == nullptr ? nullptr : &options.source_values[0],
                  options.press_guard_callback);
  create_seg_item(srctrack, metrics, sw, seg_h, "自选本地镜像 (.img)", options.source_mode == 1,
                  true, options.source_mode_callback,
                  options.source_values == nullptr ? nullptr : &options.source_values[1],
                  options.press_guard_callback);

  if (options.source_mode == 1) {
    lv_obj_t* pcard = lv_obj_create(body);
    lv_obj_set_width(pcard, metrics.content_width);
    lv_obj_set_height(pcard, LV_SIZE_CONTENT);
    gui2_core::set_surface_style(pcard, metrics.card_color);
    lv_obj_set_style_radius(pcard, gui2_core::ui_px(30), LV_PART_MAIN);
    lv_obj_set_style_pad_all(pcard, pad * 80 / 100, LV_PART_MAIN);
    lv_obj_set_style_pad_row(pcard, gui2_core::ui_px(14), LV_PART_MAIN);
    gui2_core::set_card_shadow(pcard);
    lv_obj_set_layout(pcard, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(pcard, LV_FLEX_FLOW_COLUMN);
    gui2_core::disable_scrolling(pcard);

    lv_obj_t* prow = lv_obj_create(pcard);
    lv_obj_set_width(prow, std::max(1, metrics.content_width - pad * 160 / 100));
    lv_obj_set_height(prow, LV_SIZE_CONTENT);
    gui2_core::set_surface_style(prow, metrics.card_color, LV_OPA_TRANSP);
    lv_obj_set_style_pad_all(prow, 0, LV_PART_MAIN);
    lv_obj_set_layout(prow, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(prow, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(prow, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    gui2_core::disable_scrolling(prow);

    lv_obj_t* pl = lv_label_create(prow);
    lv_label_set_text(pl, options.custom_image_path.empty()
                              ? "尚未选择镜像（点右侧浏览选择 .img）"
                              : options.custom_image_path.c_str());
    lv_label_set_long_mode(pl, LV_LABEL_LONG_DOT);
    lv_obj_set_width(pl, std::max(1, metrics.content_width - pad * 160 / 100 - gui2_core::ui_px(290)));
    lv_obj_set_style_text_color(
        pl, options.custom_image_path.empty() ? metrics.secondary_text : metrics.primary_text,
        LV_PART_MAIN);
    lv_obj_set_style_text_font(pl, metrics.status_font, LV_PART_MAIN);

    lv_obj_t* pbtn = lv_obj_create(prow);
    lv_obj_set_size(pbtn, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_clickable(pbtn, true);
    gui2_core::set_surface_style(pbtn, metrics.accent_surface);
    lv_obj_set_style_radius(pbtn, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_set_style_pad_hor(pbtn, gui2_core::ui_px(24), LV_PART_MAIN);
    lv_obj_set_style_pad_ver(pbtn, gui2_core::ui_px(10), LV_PART_MAIN);
    gui2_core::disable_scrolling(pbtn);
    if (options.press_guard_callback != nullptr)
      lv_obj_add_event_cb(pbtn, options.press_guard_callback, LV_EVENT_ALL, nullptr);
    if (options.pick_custom_image_callback != nullptr)
      lv_obj_add_event_cb(pbtn, options.pick_custom_image_callback, LV_EVENT_CLICKED, nullptr);
    lv_obj_t* pbl = lv_label_create(pbtn);
    lv_label_set_text(pbl, "浏览选择镜像");
    lv_obj_set_style_text_color(pbl, metrics.accent, LV_PART_MAIN);
    lv_obj_set_style_text_font(pbl, bold_or_text(metrics), LV_PART_MAIN);

    lv_obj_t* tip = lv_label_create(pcard);
    lv_label_set_text(tip, "自选模式修补并 AVB 签名后将导出至 /sdcard/Gugu-YARP/patched/（不覆盖本机槽位）");
    lv_label_set_long_mode(tip, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(tip, std::max(1, metrics.content_width - pad * 160 / 100));
    lv_obj_set_style_text_color(tip, metrics.secondary_text, LV_PART_MAIN);
    lv_obj_set_style_text_font(tip, metrics.status_font, LV_PART_MAIN);
  }

  // Segmented Mirror Selector
  gui2_components::create_section_label(body, metrics, strings.gugu_patch_mirror_section);
  lv_obj_t* mtrack = create_seg_track(body, metrics, metrics.content_width);
  const char* mirror_names[3] = {strings.gugu_mirror_direct, "gh-proxy.org", "ghfast.top"};
  const int mw = std::max(1, (metrics.content_width - gui2_core::ui_px(32)) / 3);
  for (int m = 0; m < 3; ++m) {
    create_seg_item(mtrack, metrics, mw, seg_h, mirror_names[m], options.selected_mirror == m, true,
                    options.mirror_callback,
                    options.mirror_values == nullptr ? nullptr : &options.mirror_values[m],
                    options.press_guard_callback);
  }

  // Segmented AVB Sign Mode (Auto-locked per target partition: boot=Chained, init_boot=Non-Chained!)
  const bool repo_is_boot =
      (options.selected_repo >= 0 &&
       static_cast<size_t>(options.selected_repo) < options.repos.size() &&
       options.repos[static_cast<size_t>(options.selected_repo)].partition == "boot") ||
      options.selected_repo == 4 || options.selected_repo == 5;
  const bool eff_chained = repo_is_boot;
  gui2_components::create_section_label(
      body, metrics,
      repo_is_boot ? "AVB 签名模式（boot 分区已自动锁定链式防爆红）"
                   : "AVB 签名模式（init_boot 分区已自动锁定非链防爆红）");
  lv_obj_t* strack = create_seg_track(body, metrics, metrics.content_width);
  create_seg_item(strack, metrics, sw, seg_h, strings.gugu_avb_mode_nonchained, !eff_chained,
                  !repo_is_boot, options.mode_callback,
                  options.mode_values == nullptr ? nullptr : &options.mode_values[0],
                  options.press_guard_callback);
  create_seg_item(strack, metrics, sw, seg_h, strings.gugu_avb_mode_chained, eff_chained,
                  repo_is_boot, options.mode_callback,
                  options.mode_values == nullptr ? nullptr : &options.mode_values[1],
                  options.press_guard_callback);

  // Action row
  lv_obj_t* arow = lv_obj_create(body);
  lv_obj_set_size(arow, metrics.content_width, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(arow, metrics.background, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(arow, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_column(arow, gap, LV_PART_MAIN);
  lv_obj_set_layout(arow, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(arow, LV_FLEX_FLOW_ROW);
  lv_obj_set_overflow_visible(arow, true);
  gui2_core::disable_scrolling(arow);

  create_cta(arow, metrics, half_w, strings.gugu_patch_check_latest, false,
             options.check_latest_callback, options.press_guard_callback);
  create_cta(arow, metrics, metrics.content_width - half_w - gap,
             options.busy ? strings.gugu_working : strings.gugu_patch_run_now, true,
             options.run_patch_callback, options.press_guard_callback);

  if (!options.log_lines.empty()) {
    gui2_components::create_section_label(body, metrics, strings.gugu_log_section);
    lv_obj_t* lcard = create_col(body, metrics, metrics.content_width, gui2_core::ui_px(4));
    gui2_core::set_surface_style(lcard, lv_color_hex(metrics.dark ? 0x0D0F14 : 0xF1F4F9));
    lv_obj_set_style_radius(lcard, gui2_core::ui_px(26), LV_PART_MAIN);
    lv_obj_set_style_pad_all(lcard, pad, LV_PART_MAIN);
    gui2_core::set_card_shadow(lcard);
    std::string combined;
    size_t start = options.log_lines.size() > 14 ? options.log_lines.size() - 14 : 0;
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
