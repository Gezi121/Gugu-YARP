#include "pages/gugu_avb_page.h"

#include <algorithm>
#include <vector>

#include "components/check_row.h"
#include "components/choice_card.h"
#include "components/icon.h"
#include "components/section_label.h"
#include "core/ui_helpers.h"
#include "gui2_svg_assets.h"

namespace gui2_pages {

bool gugu_avb_part_is_chained_child(int part_idx) {
  return part_idx == 0 || part_idx == 4;  // boot, recovery
}

bool gugu_avb_part_is_hash_child(int part_idx) {
  return part_idx == 1 || part_idx == 2 || part_idx == 3;  // init_boot, vendor_boot, dtbo
}

int gugu_avb_auto_scheme_for_mask(uint32_t part_mask) {
  const bool has_chained = (part_mask & ((1u << 0) | (1u << 4))) != 0;
  const bool has_hash = (part_mask & ((1u << 1) | (1u << 2) | (1u << 3))) != 0;
  if (has_chained && has_hash) return 3;  // 自定义（同时签名链式 + 非链）
  if (has_chained) return 0;              // 链式签名
  if (has_hash) return 1;                 // 非链签名
  return 2;                               // 仅独立 vbmeta* 表 -> AOSP 标准
}

bool gugu_avb_scheme_enabled(uint32_t part_mask, int scheme) {
  const bool has_chained = (part_mask & ((1u << 0) | (1u << 4))) != 0;
  const bool has_hash = (part_mask & ((1u << 1) | (1u << 2) | (1u << 3))) != 0;
  if (scheme == 2) return true;  // AOSP 标准在任意分区组合下都安全可用
  if (has_chained && has_hash) {
    // 混合多选（链式 + 非链）：禁用单一链式/非链，启用自定义混合与 AOSP 标准
    return scheme == 3;
  }
  if (has_chained) {
    // 仅链式分区（boot / recovery + 可选 vbmeta*）：仅允许链式与 AOSP 标准
    return scheme == 0;
  }
  if (has_hash) {
    // 仅非链分区（init_boot / vendor_boot / dtbo + 可选 vbmeta*）：仅允许非链与 AOSP 标准
    return scheme == 1;
  }
  // 仅独立 vbmeta / vbmeta_system / vbmeta_vendor：仅允许 AOSP 标准
  return false;
}

namespace {

static constexpr const char* kManualPartNames[kAvbManualPartCount] = {
    "boot",     "init_boot", "vendor_boot",   "dtbo",
    "recovery", "vbmeta",    "vbmeta_system", "vbmeta_vendor",
};

static constexpr const char* kManualPartDescs[kAvbManualPartCount] = {
    "内核镜像",     "Init 引导",   "厂商引导",    "设备树覆盖",
    "恢复环境 REC", "主校验元数据", "系统校验表",  "厂商校验表",
};

static constexpr const char* kManualPartRoles[kAvbManualPartCount] = {
    "链式", "非链", "非链", "非链", "链式", "主表", "系统表", "厂商表",
};

static constexpr const char* kSchemeNames[4] = {
    "链式签名", "非链签名", "AOSP 标准", "自定义",
};

const lv_font_t* bold_or_text(const gui2_core::ui_metrics& m) {
  return m.bold_font != nullptr ? m.bold_font : m.text_font;
}

std::string short_basename(const std::string& path) {
  if (path.empty()) return "";
  const size_t pos = path.find_last_of('/');
  return pos == std::string::npos ? path : path.substr(pos + 1);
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

lv_obj_t* create_card(lv_obj_t* parent, const gui2_core::ui_metrics& metrics, int width, int pad,
                      int row_gap) {
  lv_obj_t* card = lv_obj_create(parent);
  lv_obj_set_width(card, width);
  lv_obj_set_height(card, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(card, metrics.card_color);
  lv_obj_set_style_radius(card, gui2_core::ui_px(32), LV_PART_MAIN);
  lv_obj_set_style_pad_all(card, pad, LV_PART_MAIN);
  lv_obj_set_style_pad_row(card, row_gap, LV_PART_MAIN);
  gui2_core::set_card_shadow(card);
  lv_obj_set_layout(card, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
  gui2_core::disable_scrolling(card);
  return card;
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
                              int height, const char* label, bool active, bool enabled,
                              lv_event_cb_t cb, const void* user_data, lv_event_cb_t guard) {
  lv_obj_t* item = lv_obj_create(track);
  lv_obj_set_size(item, width, height);
  lv_obj_set_clickable(item, enabled);
  lv_obj_set_style_radius(item, gui2_core::ui_px(22), LV_PART_MAIN);
  if (!enabled) {
    gui2_core::set_surface_style(item, lv_color_hex(metrics.dark ? 0x13161E : 0xE2E6EE),
                                 LV_OPA_60);
    lv_obj_set_style_border_width(item, std::max(1, gui2_core::ui_px(1)), LV_PART_MAIN);
    lv_obj_set_style_border_color(item, metrics.outline, LV_PART_MAIN);
    lv_obj_set_style_border_opa(item, 45, LV_PART_MAIN);
  } else if (active) {
    gui2_core::set_surface_style(item, metrics.accent);
  } else {
    gui2_core::set_surface_style(item, lv_color_hex(0x000000), LV_OPA_TRANSP);
    lv_obj_set_style_bg_color(item, gui2_core::tinted(metrics.card_color, 18), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(item, LV_OPA_COVER, LV_STATE_PRESSED);
  }
  gui2_core::disable_scrolling(item);
  if (enabled) {
    if (guard != nullptr) lv_obj_add_event_cb(item, guard, LV_EVENT_ALL, nullptr);
    if (cb != nullptr)
      lv_obj_add_event_cb(item, cb, LV_EVENT_CLICKED, const_cast<void*>(user_data));
  }

  lv_obj_t* lbl = lv_label_create(item);
  lv_label_set_text(lbl, label == nullptr ? "" : label);
  lv_label_set_long_mode(lbl, LV_LABEL_LONG_CLIP);
  if (!enabled) {
    lv_obj_set_style_text_color(lbl, metrics.secondary_text, LV_PART_MAIN);
    lv_obj_set_style_text_opa(lbl, LV_OPA_30, LV_PART_MAIN);
    lv_obj_set_style_text_decor(lbl, LV_TEXT_DECOR_STRIKETHROUGH, LV_PART_MAIN);
  } else {
    lv_obj_set_style_text_color(lbl, active ? lv_color_hex(0xFFFFFF) : metrics.primary_text,
                                LV_PART_MAIN);
    lv_obj_set_style_text_opa(lbl, active ? LV_OPA_COVER : LV_OPA_80, LV_PART_MAIN);
  }
  lv_obj_set_style_text_font(lbl, active ? bold_or_text(metrics) : metrics.text_font, LV_PART_MAIN);
  lv_obj_center(lbl);
  return item;
}

void create_folder_tab_card(lv_obj_t* row, const gui2_core::ui_metrics& metrics, int width,
                            const char* title, const char* subtitle, bool active,
                            lv_event_cb_t cb, const void* user_data, lv_event_cb_t guard) {
  const int h = gui2_core::ui_px(138);
  lv_obj_t* tab = lv_obj_create(row);
  lv_obj_set_size(tab, width, h);
  lv_obj_set_clickable(tab, true);
  lv_obj_set_style_radius(tab, gui2_core::ui_px(28), LV_PART_MAIN);
  if (active) {
    gui2_core::set_surface_style(
        tab, lv_color_mix(metrics.accent, metrics.card_color, metrics.dark ? 54 : 30));
    lv_obj_set_style_border_width(tab, std::max(2, gui2_core::ui_px(2)), LV_PART_MAIN);
    lv_obj_set_style_border_color(tab, metrics.accent, LV_PART_MAIN);
    lv_obj_set_style_border_opa(tab, LV_OPA_COVER, LV_PART_MAIN);
  } else {
    gui2_core::set_surface_style(tab, metrics.card_color);
    lv_obj_set_style_border_width(tab, std::max(1, gui2_core::ui_px(1)), LV_PART_MAIN);
    lv_obj_set_style_border_color(tab, metrics.outline, LV_PART_MAIN);
    lv_obj_set_style_border_opa(tab, 110, LV_PART_MAIN);
  }
  lv_obj_set_style_bg_color(tab, gui2_core::tinted(metrics.accent_surface, 16), LV_STATE_PRESSED);
  lv_obj_set_style_pad_hor(tab, gui2_core::ui_px(26), LV_PART_MAIN);
  lv_obj_set_style_pad_ver(tab, gui2_core::ui_px(20), LV_PART_MAIN);
  lv_obj_set_style_pad_row(tab, gui2_core::ui_px(6), LV_PART_MAIN);
  lv_obj_set_layout(tab, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(tab, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(tab, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  gui2_core::disable_scrolling(tab);
  if (guard != nullptr) lv_obj_add_event_cb(tab, guard, LV_EVENT_ALL, nullptr);
  if (cb != nullptr)
    lv_obj_add_event_cb(tab, cb, LV_EVENT_CLICKED, const_cast<void*>(user_data));

  lv_obj_t* top = lv_obj_create(tab);
  lv_obj_set_width(top, lv_pct(100));
  lv_obj_set_height(top, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(top, metrics.card_color, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(top, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_column(top, gui2_core::ui_px(12), LV_PART_MAIN);
  lv_obj_set_layout(top, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(top, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_clickable(top, false);
  gui2_core::disable_scrolling(top);

  lv_obj_t* dot = lv_obj_create(top);
  lv_obj_set_size(dot, gui2_core::ui_px(14), gui2_core::ui_px(14));
  lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, LV_PART_MAIN);
  gui2_core::set_surface_style(dot, active ? metrics.accent : metrics.secondary_text);
  lv_obj_set_clickable(dot, false);

  lv_obj_t* t_lbl = lv_label_create(top);
  lv_label_set_text(t_lbl, title);
  lv_obj_set_style_text_color(t_lbl, active ? metrics.accent : metrics.primary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(t_lbl, bold_or_text(metrics), LV_PART_MAIN);

  lv_obj_t* s_lbl = lv_label_create(tab);
  lv_label_set_text(s_lbl, subtitle);
  lv_label_set_long_mode(s_lbl, LV_LABEL_LONG_CLIP);
  lv_obj_set_width(s_lbl, lv_pct(100));
  lv_obj_set_style_text_color(s_lbl, metrics.secondary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(s_lbl, metrics.status_font, LV_PART_MAIN);
}

void add_status_banner(lv_obj_t* parent, const gui2_core::ui_metrics& metrics, int width,
                       const std::string& text, bool is_error) {
  if (text.empty()) return;
  lv_obj_t* well = lv_obj_create(parent);
  lv_obj_set_width(well, width);
  lv_obj_set_height(well, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(
      well, is_error ? metrics.danger_surface
                     : lv_color_hex(metrics.dark ? 0x0E241C : 0xECFDF5));
  lv_obj_set_style_radius(well, gui2_core::ui_px(24), LV_PART_MAIN);
  lv_obj_set_style_pad_hor(well, gui2_core::ui_px(24), LV_PART_MAIN);
  lv_obj_set_style_pad_ver(well, gui2_core::ui_px(18), LV_PART_MAIN);
  gui2_core::disable_scrolling(well);

  lv_obj_t* sl = lv_label_create(well);
  lv_label_set_text(sl, text.c_str());
  lv_label_set_long_mode(sl, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(sl, lv_pct(100));
  lv_obj_set_style_text_color(sl, is_error ? metrics.danger : metrics.success, LV_PART_MAIN);
  lv_obj_set_style_text_font(sl, metrics.status_font, LV_PART_MAIN);
}

lv_color_t role_badge_fg(const gui2_core::ui_metrics& metrics, int pidx) {
  if (gugu_avb_part_is_chained_child(pidx)) return metrics.accent;
  if (gugu_avb_part_is_hash_child(pidx)) return metrics.success;
  if (pidx == 5) return lv_color_hex(0x818CF8);  // indigo for master vbmeta
  return metrics.warning;
}

void build_source_picker_row(lv_obj_t* parent, const gugu_avb_page_options& options,
                             const gui2_core::ui_metrics& metrics, int row_w, int pidx,
                             bool is_shared_vbmeta_companion) {
  const bool use_dev = options.manual_use_device[pidx];
  const std::string& path = options.manual_part_imgs[pidx];
  const std::string suf = options.slot_suffix.empty() ? "_a" : options.slot_suffix;

  lv_obj_t* rbox = lv_obj_create(parent);
  lv_obj_set_width(rbox, row_w);
  lv_obj_set_height(rbox, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(rbox, metrics.card_color, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(rbox, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_row(rbox, gui2_core::ui_px(10), LV_PART_MAIN);
  lv_obj_set_layout(rbox, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(rbox, LV_FLEX_FLOW_COLUMN);
  gui2_core::disable_scrolling(rbox);

  // Header line: [part_name · desc] ........................ [mode pill]
  lv_obj_t* hdr = lv_obj_create(rbox);
  lv_obj_set_width(hdr, row_w);
  lv_obj_set_height(hdr, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(hdr, metrics.card_color, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(hdr, 0, LV_PART_MAIN);
  lv_obj_set_layout(hdr, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(hdr, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(hdr, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
  gui2_core::disable_scrolling(hdr);

  std::string htitle = std::string(kManualPartNames[pidx]) + " · " + kManualPartDescs[pidx];
  if (pidx == 5 && is_shared_vbmeta_companion) {
    htitle = "vbmeta · 主校验表（同步所有分区描述符）";
  }
  lv_obj_t* hlbl = lv_label_create(hdr);
  lv_label_set_text(hlbl, htitle.c_str());
  lv_obj_set_style_text_color(hlbl, metrics.primary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(hlbl, bold_or_text(metrics), LV_PART_MAIN);

  const char* pill_txt = gugu_avb_part_is_chained_child(pidx) ? "链式签名"
                         : gugu_avb_part_is_hash_child(pidx)  ? "非链签名"
                         : (pidx == 5 && is_shared_vbmeta_companion)
                             ? "共享主表"
                             : "独立重签";
  const lv_color_t pfg = role_badge_fg(metrics, pidx);
  lv_obj_t* pill = lv_obj_create(hdr);
  lv_obj_set_size(pill, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(pill, lv_color_mix(pfg, metrics.card_color, metrics.dark ? 42 : 24));
  lv_obj_set_style_radius(pill, LV_RADIUS_CIRCLE, LV_PART_MAIN);
  lv_obj_set_style_pad_hor(pill, gui2_core::ui_px(16), LV_PART_MAIN);
  lv_obj_set_style_pad_ver(pill, gui2_core::ui_px(4), LV_PART_MAIN);
  gui2_core::disable_scrolling(pill);

  lv_obj_t* plbl = lv_label_create(pill);
  lv_label_set_text(plbl, pill_txt);
  lv_obj_set_style_text_color(plbl, pfg, LV_PART_MAIN);
  lv_obj_set_style_text_font(plbl, metrics.status_font, LV_PART_MAIN);

  // 3-Column Horizontal Control Bar:
  //   [ Local File Selection Box ] [ 选择 ] [ ■ 本机镜像 ]
  const int ctrl_h = gui2_core::ui_px(86);
  const int col_gap = gui2_core::ui_px(12);
  const int pick_w = std::clamp(row_w * 15 / 100, gui2_core::ui_px(128), gui2_core::ui_px(168));
  const int dev_w = std::clamp(row_w * 23 / 100, gui2_core::ui_px(196), gui2_core::ui_px(250));
  const int box_w = std::max(1, row_w - pick_w - dev_w - col_gap * 2);

  lv_obj_t* bar = lv_obj_create(rbox);
  lv_obj_set_width(bar, row_w);
  lv_obj_set_height(bar, ctrl_h);
  gui2_core::set_surface_style(bar, metrics.card_color, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(bar, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_column(bar, col_gap, LV_PART_MAIN);
  lv_obj_set_layout(bar, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  gui2_core::disable_scrolling(bar);

  const void* part_ud =
      options.manual_part_values == nullptr ? nullptr : &options.manual_part_values[pidx];

  // (1) Left: Local File Selection Box (also clickable to pick file)
  lv_obj_t* fbox = lv_obj_create(bar);
  lv_obj_set_size(fbox, box_w, ctrl_h);
  lv_obj_set_clickable(fbox, true);
  lv_obj_set_style_radius(fbox, gui2_core::ui_px(20), LV_PART_MAIN);
  lv_obj_set_style_pad_hor(fbox, gui2_core::ui_px(18), LV_PART_MAIN);
  lv_obj_set_style_pad_ver(fbox, 0, LV_PART_MAIN);
  lv_obj_set_layout(fbox, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(fbox, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(fbox, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  gui2_core::disable_scrolling(fbox);
  if (use_dev) {
    gui2_core::set_surface_style(fbox, lv_color_hex(metrics.dark ? 0x11141C : 0xF2F4F8));
    lv_obj_set_style_border_width(fbox, std::max(1, gui2_core::ui_px(1)), LV_PART_MAIN);
    lv_obj_set_style_border_color(fbox, metrics.outline, LV_PART_MAIN);
    lv_obj_set_style_border_opa(fbox, 85, LV_PART_MAIN);
  } else if (!path.empty()) {
    gui2_core::set_surface_style(fbox, lv_color_hex(metrics.dark ? 0x0B0E15 : 0xFFFFFF));
    lv_obj_set_style_border_width(fbox, std::max(1, gui2_core::ui_px(2)), LV_PART_MAIN);
    lv_obj_set_style_border_color(fbox, metrics.accent, LV_PART_MAIN);
    lv_obj_set_style_border_opa(fbox, 190, LV_PART_MAIN);
  } else {
    gui2_core::set_surface_style(fbox, lv_color_hex(metrics.dark ? 0x171411 : 0xFFFBF2));
    lv_obj_set_style_border_width(fbox, std::max(1, gui2_core::ui_px(1)), LV_PART_MAIN);
    lv_obj_set_style_border_color(fbox, metrics.warning, LV_PART_MAIN);
    lv_obj_set_style_border_opa(fbox, 165, LV_PART_MAIN);
  }
  lv_obj_set_style_bg_color(fbox, gui2_core::tinted(metrics.card_color, 18), LV_STATE_PRESSED);
  if (options.press_guard_callback != nullptr)
    lv_obj_add_event_cb(fbox, options.press_guard_callback, LV_EVENT_ALL, nullptr);
  if (options.manual_pick_file_callback != nullptr && part_ud != nullptr)
    lv_obj_add_event_cb(fbox, options.manual_pick_file_callback, LV_EVENT_CLICKED,
                        const_cast<void*>(part_ud));

  std::string box_text;
  lv_color_t box_fg = metrics.primary_text;
  if (use_dev) {
    box_text = std::string("默认本机 ") + kManualPartNames[pidx] + suf + " 分区";
    box_fg = metrics.secondary_text;
  } else if (!path.empty()) {
    box_text = short_basename(path);
    box_fg = metrics.primary_text;
  } else {
    box_text = std::string("点击选择本地 ") + kManualPartNames[pidx] + ".img";
    box_fg = metrics.warning;
  }
  lv_obj_t* flbl = lv_label_create(fbox);
  lv_label_set_text(flbl, box_text.c_str());
  lv_label_set_long_mode(flbl, LV_LABEL_LONG_DOT);
  lv_obj_set_width(flbl, std::max(1, box_w - gui2_core::ui_px(36)));
  lv_obj_set_style_text_color(flbl, box_fg, LV_PART_MAIN);
  lv_obj_set_style_text_font(flbl, metrics.status_font, LV_PART_MAIN);

  // (2) Middle-Right: Select File Button ("选择")
  const lv_color_t pbtn_bg =
      use_dev ? lv_color_hex(metrics.dark ? 0x1D212B : 0xEBEEF5)
              : lv_color_mix(metrics.accent, metrics.card_color, metrics.dark ? 52 : 28);
  lv_obj_t* pbtn = lv_obj_create(bar);
  lv_obj_set_size(pbtn, pick_w, ctrl_h);
  lv_obj_set_clickable(pbtn, true);
  gui2_core::set_surface_style(pbtn, pbtn_bg);
  lv_obj_set_style_bg_color(pbtn, gui2_core::tinted(pbtn_bg, 24), LV_STATE_PRESSED);
  lv_obj_set_style_radius(pbtn, gui2_core::ui_px(20), LV_PART_MAIN);
  lv_obj_set_style_border_width(pbtn, std::max(1, gui2_core::ui_px(1)), LV_PART_MAIN);
  lv_obj_set_style_border_color(pbtn, use_dev ? metrics.outline : metrics.accent, LV_PART_MAIN);
  lv_obj_set_style_border_opa(pbtn, use_dev ? 90 : 170, LV_PART_MAIN);
  gui2_core::disable_scrolling(pbtn);
  if (options.press_guard_callback != nullptr)
    lv_obj_add_event_cb(pbtn, options.press_guard_callback, LV_EVENT_ALL, nullptr);
  if (options.manual_pick_file_callback != nullptr && part_ud != nullptr)
    lv_obj_add_event_cb(pbtn, options.manual_pick_file_callback, LV_EVENT_CLICKED,
                        const_cast<void*>(part_ud));

  lv_obj_t* pbl = lv_label_create(pbtn);
  lv_label_set_text(pbl, "选择");
  lv_obj_set_style_text_color(pbl, use_dev ? metrics.secondary_text : metrics.accent, LV_PART_MAIN);
  lv_obj_set_style_text_font(pbl, bold_or_text(metrics), LV_PART_MAIN);
  lv_obj_center(pbl);

  // (3) Far-Right: Default Device Image Checkbox Chip ("[√] 本机镜像")
  const lv_color_t dchip_bg =
      use_dev ? lv_color_mix(metrics.accent, metrics.card_color, metrics.dark ? 44 : 24)
              : lv_color_hex(metrics.dark ? 0x181B24 : 0xF1F4F9);
  lv_obj_t* dchip = lv_obj_create(bar);
  lv_obj_set_size(dchip, dev_w, ctrl_h);
  lv_obj_set_clickable(dchip, true);
  gui2_core::set_surface_style(dchip, dchip_bg);
  lv_obj_set_style_bg_color(dchip, gui2_core::tinted(dchip_bg, 22), LV_STATE_PRESSED);
  lv_obj_set_style_radius(dchip, gui2_core::ui_px(20), LV_PART_MAIN);
  lv_obj_set_style_border_width(dchip, std::max(1, gui2_core::ui_px(1)), LV_PART_MAIN);
  lv_obj_set_style_border_color(dchip, use_dev ? metrics.accent : metrics.outline, LV_PART_MAIN);
  lv_obj_set_style_border_opa(dchip, use_dev ? 200 : 100, LV_PART_MAIN);
  lv_obj_set_style_pad_hor(dchip, gui2_core::ui_px(12), LV_PART_MAIN);
  lv_obj_set_style_pad_ver(dchip, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_column(dchip, gui2_core::ui_px(10), LV_PART_MAIN);
  lv_obj_set_layout(dchip, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(dchip, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(dchip, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  gui2_core::disable_scrolling(dchip);
  if (options.press_guard_callback != nullptr)
    lv_obj_add_event_cb(dchip, options.press_guard_callback, LV_EVENT_ALL, nullptr);
  if (options.manual_toggle_device_callback != nullptr && part_ud != nullptr)
    lv_obj_add_event_cb(dchip, options.manual_toggle_device_callback, LV_EVENT_CLICKED,
                        const_cast<void*>(part_ud));

  const int cb_sz = gui2_core::ui_px(32);
  lv_obj_t* cb_box = lv_obj_create(dchip);
  lv_obj_set_size(cb_box, cb_sz, cb_sz);
  lv_obj_set_style_radius(cb_box, gui2_core::ui_px(9), LV_PART_MAIN);
  lv_obj_set_clickable(cb_box, false);
  gui2_core::disable_scrolling(cb_box);
  if (use_dev) {
    gui2_core::set_surface_style(cb_box, metrics.accent);
    lv_obj_set_style_border_width(cb_box, 0, LV_PART_MAIN);
    lv_obj_t* tick = lv_label_create(cb_box);
    lv_label_set_text(tick, "√");
    lv_obj_set_style_text_color(tick, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
    lv_obj_set_style_text_font(tick, metrics.status_font, LV_PART_MAIN);
    lv_obj_center(tick);
  } else {
    gui2_core::set_surface_style(cb_box, metrics.card_color, LV_OPA_TRANSP);
    lv_obj_set_style_border_width(cb_box, std::max(2, gui2_core::ui_px(2)), LV_PART_MAIN);
    lv_obj_set_style_border_color(cb_box, metrics.secondary_text, LV_PART_MAIN);
    lv_obj_set_style_border_opa(cb_box, 180, LV_PART_MAIN);
  }

  lv_obj_t* dlbl = lv_label_create(dchip);
  lv_label_set_text(dlbl, "本机镜像");
  lv_obj_set_style_text_color(dlbl, use_dev ? metrics.primary_text : metrics.secondary_text,
                              LV_PART_MAIN);
  lv_obj_set_style_text_font(dlbl, metrics.status_font, LV_PART_MAIN);

  // Subtle full-path caption when a local file is selected
  if (!use_dev && !path.empty()) {
    lv_obj_t* cap = lv_label_create(rbox);
    lv_label_set_text(cap, path.c_str());
    lv_label_set_long_mode(cap, LV_LABEL_LONG_DOT);
    lv_obj_set_width(cap, row_w);
    lv_obj_set_style_text_color(cap, metrics.secondary_text, LV_PART_MAIN);
    lv_obj_set_style_text_font(cap, metrics.status_font, LV_PART_MAIN);
  }
}

void build_manual_sign_folder(lv_obj_t* body, const gugu_avb_page_options& options,
                              const gui2_core::ui_metrics& metrics, int pad, int gap) {
  uint32_t mask = options.manual_part_mask;
  if (mask == 0) mask = (1u << 1);  // Guarantee at least 1 partition selected

  const bool has_chained = (mask & ((1u << 0) | (1u << 4))) != 0;
  const bool has_hash = (mask & ((1u << 1) | (1u << 2) | (1u << 3))) != 0;
  const bool has_any_child = has_chained || has_hash;
  const bool explicit_vbmeta = (mask & (1u << 5)) != 0;

  int sel_scheme = std::clamp(options.manual_scheme, 0, 3);
  if (!gugu_avb_scheme_enabled(mask, sel_scheme)) {
    sel_scheme = gugu_avb_auto_scheme_for_mask(mask);
  }

  // 1. Multi-Select Target Partition Grid (① 选择目标分区 · 支持多选)
  gui2_components::create_section_label(body, metrics, "① 选择目标分区（支持多选，自动匹配签名方式）");
  const int card_pad = pad * 85 / 100;
  lv_obj_t* part_card = create_card(body, metrics, metrics.content_width, card_pad,
                                    gui2_core::ui_px(16));
  const int p_inner = std::max(1, metrics.content_width - card_pad * 2);
  const int p_gap = gui2_core::ui_px(14);
  const int p_cols = 2;
  const int p_cell_w = std::max(1, (p_inner - p_gap * (p_cols - 1)) / p_cols);

  lv_obj_t* pgrid = lv_obj_create(part_card);
  lv_obj_set_width(pgrid, p_inner);
  lv_obj_set_height(pgrid, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(pgrid, metrics.card_color, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(pgrid, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_row(pgrid, p_gap, LV_PART_MAIN);
  lv_obj_set_style_pad_column(pgrid, p_gap, LV_PART_MAIN);
  lv_obj_set_layout(pgrid, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(pgrid, LV_FLEX_FLOW_ROW_WRAP);
  gui2_core::disable_scrolling(pgrid);

  int selected_count = 0;
  std::string selected_summary;
  for (int i = 0; i < kAvbManualPartCount; ++i) {
    const bool active = (mask & (1u << i)) != 0;
    if (active) {
      ++selected_count;
      if (!selected_summary.empty()) selected_summary += " + ";
      selected_summary += kManualPartNames[i];
    }

    lv_obj_t* cell = lv_obj_create(pgrid);
    lv_obj_set_size(cell, p_cell_w, gui2_core::ui_px(114));
    lv_obj_set_clickable(cell, true);
    lv_obj_set_style_radius(cell, gui2_core::ui_px(22), LV_PART_MAIN);
    if (active) {
      gui2_core::set_surface_style(cell, metrics.accent);
    } else {
      gui2_core::set_surface_style(cell, lv_color_hex(metrics.dark ? 0x1A1E28 : 0xF1F4F9));
      lv_obj_set_style_border_width(cell, std::max(1, gui2_core::ui_px(1)), LV_PART_MAIN);
      lv_obj_set_style_border_color(cell, metrics.outline, LV_PART_MAIN);
      lv_obj_set_style_border_opa(cell, 90, LV_PART_MAIN);
    }
    lv_obj_set_style_pad_hor(cell, gui2_core::ui_px(20), LV_PART_MAIN);
    lv_obj_set_style_pad_ver(cell, gui2_core::ui_px(14), LV_PART_MAIN);
    lv_obj_set_style_pad_row(cell, gui2_core::ui_px(4), LV_PART_MAIN);
    lv_obj_set_layout(cell, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(cell, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    gui2_core::disable_scrolling(cell);
    if (options.press_guard_callback != nullptr)
      lv_obj_add_event_cb(cell, options.press_guard_callback, LV_EVENT_ALL, nullptr);
    if (options.manual_part_toggle_callback != nullptr && options.manual_part_values != nullptr)
      lv_obj_add_event_cb(cell, options.manual_part_toggle_callback, LV_EVENT_CLICKED,
                          const_cast<int*>(&options.manual_part_values[i]));

    // Top row: [check dot + name] ................ [role pill]
    lv_obj_t* crow = lv_obj_create(cell);
    lv_obj_set_width(crow, std::max(1, p_cell_w - gui2_core::ui_px(40)));
    lv_obj_set_height(crow, LV_SIZE_CONTENT);
    gui2_core::set_surface_style(crow, metrics.card_color, LV_OPA_TRANSP);
    lv_obj_set_style_pad_all(crow, 0, LV_PART_MAIN);
    lv_obj_set_layout(crow, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(crow, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(crow, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_clickable(crow, false);
    gui2_core::disable_scrolling(crow);

    lv_obj_t* ngrp = lv_obj_create(crow);
    lv_obj_set_size(ngrp, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    gui2_core::set_surface_style(ngrp, metrics.card_color, LV_OPA_TRANSP);
    lv_obj_set_style_pad_all(ngrp, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_column(ngrp, gui2_core::ui_px(10), LV_PART_MAIN);
    lv_obj_set_layout(ngrp, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(ngrp, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ngrp, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_clickable(ngrp, false);
    gui2_core::disable_scrolling(ngrp);

    lv_obj_t* ind = lv_obj_create(ngrp);
    lv_obj_set_size(ind, gui2_core::ui_px(16), gui2_core::ui_px(16));
    lv_obj_set_style_radius(ind, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_set_clickable(ind, false);
    if (active) {
      gui2_core::set_surface_style(ind, lv_color_hex(0xFFFFFF));
    } else {
      gui2_core::set_surface_style(ind, metrics.card_color, LV_OPA_TRANSP);
      lv_obj_set_style_border_width(ind, std::max(2, gui2_core::ui_px(2)), LV_PART_MAIN);
      lv_obj_set_style_border_color(ind, metrics.secondary_text, LV_PART_MAIN);
      lv_obj_set_style_border_opa(ind, 140, LV_PART_MAIN);
    }

    lv_obj_t* pn = lv_label_create(ngrp);
    lv_label_set_text(pn, kManualPartNames[i]);
    lv_obj_set_style_text_color(pn, active ? lv_color_hex(0xFFFFFF) : metrics.primary_text,
                                LV_PART_MAIN);
    lv_obj_set_style_text_font(pn, bold_or_text(metrics), LV_PART_MAIN);

    const lv_color_t rfg = role_badge_fg(metrics, i);
    lv_obj_t* rpill = lv_obj_create(crow);
    lv_obj_set_size(rpill, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_radius(rpill, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_set_style_pad_hor(rpill, gui2_core::ui_px(12), LV_PART_MAIN);
    lv_obj_set_style_pad_ver(rpill, gui2_core::ui_px(2), LV_PART_MAIN);
    lv_obj_set_clickable(rpill, false);
    gui2_core::disable_scrolling(rpill);
    if (active) {
      gui2_core::set_surface_style(rpill, lv_color_hex(0xFFFFFF), LV_OPA_20);
    } else {
      gui2_core::set_surface_style(
          rpill, lv_color_mix(rfg, metrics.card_color, metrics.dark ? 40 : 22));
    }

    lv_obj_t* rl = lv_label_create(rpill);
    lv_label_set_text(rl, kManualPartRoles[i]);
    lv_obj_set_style_text_color(rl, active ? lv_color_hex(0xFFFFFF) : rfg, LV_PART_MAIN);
    lv_obj_set_style_text_font(rl, metrics.status_font, LV_PART_MAIN);

    lv_obj_t* pd = lv_label_create(cell);
    lv_label_set_text(pd, kManualPartDescs[i]);
    lv_obj_set_style_text_color(pd, active ? lv_color_hex(0xDCEBFF) : metrics.secondary_text,
                                LV_PART_MAIN);
    lv_obj_set_style_text_font(pd, metrics.status_font, LV_PART_MAIN);
  }

  std::string sum_line = "已选 " + std::to_string(selected_count) + " 项：" + selected_summary;
  if (has_any_child && !explicit_vbmeta) {
    sum_line += "（自动关联 1 份共享 vbmeta）";
  } else if (has_any_child && explicit_vbmeta) {
    sum_line += "（共用 1 份 vbmeta 同步输出）";
  }
  lv_obj_t* sum_lbl = lv_label_create(part_card);
  lv_label_set_text(sum_lbl, sum_line.c_str());
  lv_label_set_long_mode(sum_lbl, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(sum_lbl, p_inner);
  lv_obj_set_style_text_color(sum_lbl, metrics.secondary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(sum_lbl, metrics.status_font, LV_PART_MAIN);

  // 2. Per-Partition Local File Picker Box + Select Button + Device Image Checkbox
  gui2_components::create_section_label(body, metrics, "② 选择镜像文件或勾选本机镜像");
  lv_obj_t* src_card = create_card(body, metrics, metrics.content_width, card_pad,
                                   gui2_core::ui_px(20));
  const int s_inner = std::max(1, metrics.content_width - card_pad * 2);

  // Ordered rows: selected child partitions (0..4), then vbmeta_system/vendor (6..7),
  // then shared vbmeta (5) whenever any child OR vbmeta itself is selected (never duplicated!).
  std::vector<int> row_order;
  for (int i = 0; i <= 4; ++i) {
    if ((mask & (1u << i)) != 0) row_order.push_back(i);
  }
  for (int i = 6; i <= 7; ++i) {
    if ((mask & (1u << i)) != 0) row_order.push_back(i);
  }
  const bool need_shared_vbmeta = has_any_child || explicit_vbmeta;
  if (need_shared_vbmeta) row_order.push_back(5);

  for (size_t k = 0; k < row_order.size(); ++k) {
    if (k > 0) {
      lv_obj_t* div = lv_obj_create(src_card);
      lv_obj_set_size(div, s_inner, 1);
      gui2_core::set_surface_style(div, metrics.outline, metrics.dark ? 95 : 150);
      gui2_core::disable_scrolling(div);
    }
    const int pidx = row_order[k];
    build_source_picker_row(src_card, options, metrics, s_inner, pidx,
                            pidx == 5 && has_any_child);
  }

  // 3. Auto-Matched Signing Scheme Selector with Unsupported Modes Disabled
  gui2_components::create_section_label(body, metrics, "③ 签名方式（已按分区自动切换，不支持项已禁用）");
  lv_obj_t* scheme_card = create_card(body, metrics, metrics.content_width, card_pad,
                                      gui2_core::ui_px(16));
  const int sc_inner = std::max(1, metrics.content_width - card_pad * 2);

  lv_obj_t* strack = create_segmented_track(scheme_card, metrics, sc_inner);
  const int seg_w = std::max(1, (sc_inner - gui2_core::ui_px(16) - gui2_core::ui_px(8) * 3) / 4);
  const int seg_h = gui2_core::ui_px(92);
  for (int i = 0; i < 4; ++i) {
    const bool en = gugu_avb_scheme_enabled(mask, i);
    create_segment_item(strack, metrics, seg_w, seg_h, kSchemeNames[i], i == sel_scheme && en, en,
                        options.manual_scheme_callback,
                        options.manual_scheme_values == nullptr ? nullptr
                                                                : &options.manual_scheme_values[i],
                        options.press_guard_callback);
  }

  std::string hint_text;
  if (sel_scheme == 0) {
    hint_text =
        "已自动匹配「链式签名」：所选 boot / recovery 为链式分区（ABL 回滚槽 1/3），"
        "非链签名与自定义已禁用，防止免解 BL 爆红。";
  } else if (sel_scheme == 1) {
    hint_text =
        "已自动匹配「非链签名」：所选分区均为内联哈希分区（ABL 槽位 0~3 已满），"
        "链式签名与自定义已禁用，所有分区哈希将同步写入同一份 vbmeta。";
  } else if (sel_scheme == 3) {
    hint_text =
        "已自动切换「自定义（混合签名）」：同时勾选了链式与非链分区，单一链式/非链已禁用。"
        "将逐分区按对应结构签名并统一合并至 1 份 vbmeta：";
  } else {
    if (!has_any_child) {
      hint_text =
          "已自动匹配「AOSP 标准」：独立重签 vbmeta 校验表（使用内置 AOSP testkey_rsa4096），"
          "链式/非链/自定义模式不适用于纯校验表重签，已自动禁用。";
    } else {
      hint_text =
          "AOSP 标准：使用内置 AOSP testkey_rsa4096，严格按本机 vbmeta 拓扑自动执行签名"
          "（链式保链、非链同步），支持多分区批量统一输出。";
    }
  }

  lv_obj_t* hint = lv_label_create(scheme_card);
  lv_label_set_text(hint, hint_text.c_str());
  lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(hint, sc_inner);
  lv_obj_set_style_text_color(hint, metrics.secondary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(hint, metrics.status_font, LV_PART_MAIN);

  // Per-partition signing breakdown well when Custom (mixed chain+non-chained) or multi-part batch
  if (sel_scheme == 3 || row_order.size() > 2) {
    lv_obj_t* plan = lv_obj_create(scheme_card);
    lv_obj_set_width(plan, sc_inner);
    lv_obj_set_height(plan, LV_SIZE_CONTENT);
    gui2_core::set_surface_style(plan, lv_color_hex(metrics.dark ? 0x111520 : 0xF3F6FB));
    lv_obj_set_style_radius(plan, gui2_core::ui_px(20), LV_PART_MAIN);
    lv_obj_set_style_pad_hor(plan, gui2_core::ui_px(20), LV_PART_MAIN);
    lv_obj_set_style_pad_ver(plan, gui2_core::ui_px(14), LV_PART_MAIN);
    lv_obj_set_style_pad_row(plan, gui2_core::ui_px(6), LV_PART_MAIN);
    lv_obj_set_layout(plan, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(plan, LV_FLEX_FLOW_COLUMN);
    gui2_core::disable_scrolling(plan);

    for (int pidx : row_order) {
      std::string line = std::string("• ") + kManualPartNames[pidx] + "  →  ";
      if (pidx == 0) {
        line += "链式签名 (Chain · loc=3)";
      } else if (pidx == 4) {
        line += "链式签名 (Chain · loc=1)";
      } else if (gugu_avb_part_is_hash_child(pidx)) {
        line += "非链签名 (Inline Hash → vbmeta)";
      } else if (pidx == 5 && has_any_child) {
        line += "主校验表 (合并写入所有链式/非链描述符)";
      } else {
        line += "独立校验表 (AOSP testkey_rsa4096 重签)";
      }
      lv_obj_t* pl = lv_label_create(plan);
      lv_label_set_text(pl, line.c_str());
      lv_label_set_long_mode(pl, LV_LABEL_LONG_WRAP);
      lv_obj_set_width(pl, lv_pct(100));
      lv_obj_set_style_text_color(pl, role_badge_fg(metrics, pidx), LV_PART_MAIN);
      lv_obj_set_style_text_font(pl, metrics.status_font, LV_PART_MAIN);
    }
  }

  // 4. Primary Action Button: Sign & Save to /sdcard/Download/gugu/
  std::string cta_txt;
  if (options.busy) {
    cta_txt = "正在批量签名校验中...";
  } else if (selected_count > 1) {
    cta_txt = "开始批量签名 (" + std::to_string(selected_count) + " 项) 并保存至 Download/gugu";
  } else {
    cta_txt = "开始签名并保存至 Download/gugu";
  }
  create_pill_btn(body, metrics, metrics.content_width, cta_txt.c_str(), true, metrics.accent,
                  options.manual_export_callback, options.press_guard_callback);

  // 5. Post-Sign Direct Flash Card (appears after signing succeeds; triggers 5s countdown confirm)
  if (options.has_signed_output) {
    lv_obj_t* flash_card = create_card(body, metrics, metrics.content_width, card_pad,
                                       gui2_core::ui_px(16));
    lv_obj_set_style_border_width(flash_card, std::max(2, gui2_core::ui_px(2)), LV_PART_MAIN);
    lv_obj_set_style_border_color(flash_card, metrics.success, LV_PART_MAIN);
    lv_obj_set_style_border_opa(flash_card, 180, LV_PART_MAIN);
    const int f_inner = std::max(1, metrics.content_width - card_pad * 2);

    lv_obj_t* ft = lv_label_create(flash_card);
    lv_label_set_text(ft, options.signed_output_title.empty() ? "签名已完成 · AVB 校验通过"
                                                              : options.signed_output_title.c_str());
    lv_label_set_long_mode(ft, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(ft, f_inner);
    lv_obj_set_style_text_color(ft, metrics.success, LV_PART_MAIN);
    lv_obj_set_style_text_font(ft, bold_or_text(metrics), LV_PART_MAIN);

    if (!options.signed_output_detail.empty()) {
      lv_obj_t* fd = lv_label_create(flash_card);
      lv_label_set_text(fd, options.signed_output_detail.c_str());
      lv_label_set_long_mode(fd, LV_LABEL_LONG_WRAP);
      lv_obj_set_width(fd, f_inner);
      lv_obj_set_style_text_color(fd, metrics.secondary_text, LV_PART_MAIN);
      lv_obj_set_style_text_font(fd, metrics.status_font, LV_PART_MAIN);
    }

    create_pill_btn(flash_card, metrics, f_inner,
                    options.busy ? "刷入中..." : "直接刷入刚签好的镜像（需 5 秒确认）", true,
                    metrics.danger, options.manual_flash_callback, options.press_guard_callback);
  }

  (void)gap;
}

void build_live_monitor_folder(lv_obj_t* body, const gugu_avb_page_options& options,
                               const gui2_core::ui_metrics& metrics,
                               const gui2_i18n::language_pack& strings, int pad, int gap) {
  const int half_w = std::max(1, (metrics.content_width - gap) / 2);
  const int inner_w = std::max(1, metrics.content_width - pad * 2);

  // 1. Live Device AVB Hero Card
  lv_obj_t* hero = create_card(body, metrics, metrics.content_width, pad, gui2_core::ui_px(20));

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

  // 2. Primary Action Row (Fix All / Refresh)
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

  // 3. 2-Column Live Partition Health Grid (tapping jumps safely to 分区签名, NEVER instant-flashes!)
  gui2_components::create_section_label(body, metrics,
                                        "关键分区实时状态（点击跳转到签名页，不直接刷盘）");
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

  // 4. Flash Guard & Default Mode
  gui2_components::create_section_label(body, metrics, strings.gugu_avb_guard_section);
  lv_obj_t* track = create_segmented_track(body, metrics, metrics.content_width);
  const int seg_h = gui2_core::ui_px(88);
  const int seg_w = std::max(1, (metrics.content_width - gui2_core::ui_px(24)) / 2);
  create_segment_item(track, metrics, seg_w, seg_h, strings.gugu_avb_mode_nonchained,
                      !options.chained_mode, true, options.mode_callback,
                      options.mode_values == nullptr ? nullptr : &options.mode_values[0],
                      options.press_guard_callback);
  create_segment_item(track, metrics, seg_w, seg_h, strings.gugu_avb_mode_chained,
                      options.chained_mode, true, options.mode_callback,
                      options.mode_values == nullptr ? nullptr : &options.mode_values[1],
                      options.press_guard_callback);

  gui2_components::create_switch_row(body, metrics, strings.gugu_avb_block_unsafe,
                                     options.block_unsafe, options.block_unsafe_callback, nullptr);
  gui2_components::create_switch_row(body, metrics, strings.gugu_avb_auto_sign,
                                     options.auto_sign_on_flash, options.auto_sign_callback,
                                     nullptr);

  // 5. ZUX A17 / A16-358 ABL Compatibility & Experimental ARB Rollback Section
  gui2_components::create_section_label(body, metrics,
                                        "A17 / 358 底层适配与防回滚检测（实验性）");
  lv_obj_t* arb_card = create_card(body, metrics, metrics.content_width, pad * 90 / 100,
                                   gui2_core::ui_px(14));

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
  add_info_row("AVB 防回滚索引（只读检测 · 严禁随意抬高以防旧内核爆红）",
               options.arb_summary.empty()
                   ? "仅提供只读防回滚检测，不修改分区或硬件熔断索引"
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

  const int exp_w =
      std::max(1, (metrics.content_width - pad * 180 / 100 - gui2_core::ui_px(16)) / 2);
  const lv_color_t tonal_btn = lv_color_hex(metrics.dark ? 0x23262F : 0xEFF2F6);
  create_pill_btn(exp_row, metrics, exp_w, "A17/358 迁移（5s确认）",
                  options.a17_vbmeta_system_detected, metrics.warning,
                  options.migrate_a17_callback, options.press_guard_callback);
  lv_obj_t* b_a17 = lv_obj_get_child(exp_row, 0);
  if (b_a17 != nullptr && !options.a17_vbmeta_system_detected)
    gui2_core::set_surface_style(b_a17, tonal_btn);
  lv_obj_t* b_arb = create_pill_btn(exp_row, metrics, exp_w, "刷新只读回滚检测", false,
                                    tonal_btn, options.arb_sync_callback,
                                    options.press_guard_callback);
  if (b_arb != nullptr) gui2_core::set_surface_style(b_arb, tonal_btn);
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

  lv_obj_t* body = create_col(options.content, metrics, metrics.content_width, gap);
  lv_obj_set_pos(body, metrics.content_left, 0);
  lv_obj_set_style_pad_bottom(body, gui2_core::ui_px(220), LV_PART_MAIN);

  // Top Dual-Folder Switcher: [ 分区签名 ] | [ 实时状态 ]
  lv_obj_t* folder_row = lv_obj_create(body);
  lv_obj_set_size(folder_row, metrics.content_width, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(folder_row, metrics.background, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(folder_row, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_column(folder_row, gap, LV_PART_MAIN);
  lv_obj_set_layout(folder_row, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(folder_row, LV_FLEX_FLOW_ROW);
  lv_obj_set_overflow_visible(folder_row, true);
  gui2_core::disable_scrolling(folder_row);

  create_folder_tab_card(folder_row, metrics, half_w, "分区签名",
                         "多选分区 · 1 份 vbmeta 统一签名", options.active_tab == 0,
                         options.tab_callback,
                         options.tab_values == nullptr ? nullptr : &options.tab_values[0],
                         options.press_guard_callback);
  create_folder_tab_card(folder_row, metrics, metrics.content_width - half_w - gap, "实时状态",
                         "本机全分区校验 · 刷前防爆红与回滚", options.active_tab == 1,
                         options.tab_callback,
                         options.tab_values == nullptr ? nullptr : &options.tab_values[1],
                         options.press_guard_callback);

  // Shared Status Banner (always visible across both folders)
  add_status_banner(body, metrics, metrics.content_width, options.status_banner,
                    options.status_is_error);

  if (options.active_tab == 0) {
    build_manual_sign_folder(body, options, metrics, pad, gap);
  } else {
    build_live_monitor_folder(body, options, metrics, strings, pad, gap);
  }
}

}  // namespace gui2_pages
