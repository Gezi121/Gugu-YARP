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

static constexpr const char* kManualPartNames[8] = {
    "boot",     "init_boot", "vendor_boot",   "dtbo",
    "recovery", "vbmeta",    "vbmeta_system", "vbmeta_vendor",
};

static constexpr const char* kManualPartDescs[8] = {
    "内核镜像",     "Init 引导",   "厂商引导",    "设备树覆盖",
    "恢复环境 REC", "主校验元数据", "系统校验表",  "厂商校验表",
};

static constexpr const char* kSchemeNames[4] = {
    "链式签名", "非链签名", "AOSP 标准", "自定义",
};

static constexpr const char* kSchemeHints[4] = {
    "链式模式：为目标分区写入独立 AVB 签名尾，并在 vbmeta 中写入 Chain 描述符，适合 boot / recovery 或升级链式分区。",
    "非链模式：为目标分区生成哈希签名尾，并将内联 Hash 描述符同步写入 vbmeta，适合 init_boot / vendor_boot / dtbo。",
    "AOSP 标准：使用内置 AOSP testkey_rsa4096，自动匹配当前 vbmeta 拓扑结构（链式保链、非链同步），免解 BL 绿锁首选。",
    "自定义模式：支持自选外部 RSA 私钥 (.pem)、自由切换链式/非链结构，以及自定义 vbmeta 校验开关。",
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

lv_obj_t* create_tonal_btn(lv_obj_t* parent, const gui2_core::ui_metrics& metrics, int width,
                           int height, const char* text, lv_event_cb_t cb, lv_event_cb_t guard) {
  const lv_color_t bg = lv_color_hex(metrics.dark ? 0x222734 : 0xEBEEF5);
  lv_obj_t* btn = lv_obj_create(parent);
  lv_obj_set_size(btn, width, height);
  lv_obj_set_clickable(btn, true);
  gui2_core::set_surface_style(btn, bg);
  lv_obj_set_style_bg_color(btn, gui2_core::tinted(bg, 22), LV_STATE_PRESSED);
  lv_obj_set_style_radius(btn, gui2_core::ui_px(22), LV_PART_MAIN);
  lv_obj_set_style_border_width(btn, std::max(1, gui2_core::ui_px(1)), LV_PART_MAIN);
  lv_obj_set_style_border_color(btn, metrics.outline, LV_PART_MAIN);
  lv_obj_set_style_border_opa(btn, 120, LV_PART_MAIN);
  gui2_core::disable_scrolling(btn);
  if (guard != nullptr) lv_obj_add_event_cb(btn, guard, LV_EVENT_ALL, nullptr);
  if (cb != nullptr) lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, nullptr);

  lv_obj_t* lbl = lv_label_create(btn);
  lv_label_set_text(lbl, text == nullptr ? "" : text);
  lv_label_set_long_mode(lbl, LV_LABEL_LONG_CLIP);
  lv_obj_set_style_text_color(lbl, metrics.primary_text, LV_PART_MAIN);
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

void build_manual_sign_folder(lv_obj_t* body, const gugu_avb_page_options& options,
                              const gui2_core::ui_metrics& metrics, int pad, int gap) {
  const int inner_w = std::max(1, metrics.content_width - pad * 2);
  const int half_w = std::max(1, (metrics.content_width - gap) / 2);
  const int sel_part = std::clamp(options.manual_part, 0, 7);
  const int sel_scheme = std::clamp(options.manual_scheme, 0, 3);
  const bool is_vbmeta_self = (sel_part >= 5);  // vbmeta / vbmeta_system / vbmeta_vendor

  // 1. Target Partition Selector (8 partitions in clean 2-col or 4-col grid)
  gui2_components::create_section_label(body, metrics, "① 选择目标分区");
  lv_obj_t* part_card = create_card(body, metrics, metrics.content_width, pad * 85 / 100,
                                    gui2_core::ui_px(14));
  const int p_inner = std::max(1, metrics.content_width - (pad * 85 / 100) * 2);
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

  for (int i = 0; i < 8; ++i) {
    const bool active = (i == sel_part);
    lv_obj_t* cell = lv_obj_create(pgrid);
    lv_obj_set_size(cell, p_cell_w, gui2_core::ui_px(108));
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
    lv_obj_set_style_pad_row(cell, gui2_core::ui_px(2), LV_PART_MAIN);
    lv_obj_set_layout(cell, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(cell, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    gui2_core::disable_scrolling(cell);
    if (options.press_guard_callback != nullptr)
      lv_obj_add_event_cb(cell, options.press_guard_callback, LV_EVENT_ALL, nullptr);
    if (options.manual_part_callback != nullptr && options.manual_part_values != nullptr)
      lv_obj_add_event_cb(cell, options.manual_part_callback, LV_EVENT_CLICKED,
                          const_cast<int*>(&options.manual_part_values[i]));

    lv_obj_t* pn = lv_label_create(cell);
    lv_label_set_text(pn, kManualPartNames[i]);
    lv_obj_set_style_text_color(pn, active ? lv_color_hex(0xFFFFFF) : metrics.primary_text,
                                LV_PART_MAIN);
    lv_obj_set_style_text_font(pn, bold_or_text(metrics), LV_PART_MAIN);

    lv_obj_t* pd = lv_label_create(cell);
    lv_label_set_text(pd, kManualPartDescs[i]);
    lv_obj_set_style_text_color(pd, active ? lv_color_hex(0xDCEBFF) : metrics.secondary_text,
                                LV_PART_MAIN);
    lv_obj_set_style_text_font(pd, metrics.status_font, LV_PART_MAIN);
  }

  // 2. Source Image & Companion vbmeta Selection
  gui2_components::create_section_label(body, metrics, "② 镜像与 vbmeta 来源");

  // 2a. Target partition image source
  const std::string part_label = std::string("直接使用本机 ") + kManualPartNames[sel_part] + " 分区";
  gui2_components::create_switch_row(body, metrics, part_label.c_str(),
                                     options.manual_use_device_part,
                                     options.manual_use_device_part_callback, nullptr);

  if (!options.manual_use_device_part) {
    lv_obj_t* fcard = create_card(body, metrics, metrics.content_width, pad * 85 / 100,
                                  gui2_core::ui_px(16));
    const int fi_w = std::max(1, metrics.content_width - (pad * 85 / 100) * 2);

    lv_obj_t* ft = lv_label_create(fcard);
    const std::string title = std::string("待签 ") + kManualPartNames[sel_part] + " 镜像文件";
    lv_label_set_text(ft, title.c_str());
    lv_obj_set_style_text_color(ft, metrics.secondary_text, LV_PART_MAIN);
    lv_obj_set_style_text_font(ft, metrics.status_font, LV_PART_MAIN);

    lv_obj_t* fp = lv_label_create(fcard);
    const std::string display = options.manual_target_img.empty()
                                    ? "未选择镜像文件（点击下方按钮自选 .img）"
                                    : (short_basename(options.manual_target_img) + "\n" +
                                       options.manual_target_img);
    lv_label_set_text(fp, display.c_str());
    lv_label_set_long_mode(fp, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(fp, fi_w);
    lv_obj_set_style_text_color(
        fp, options.manual_target_img.empty() ? metrics.warning : metrics.primary_text,
        LV_PART_MAIN);
    lv_obj_set_style_text_font(fp, metrics.status_font, LV_PART_MAIN);

    const std::string pick_btn_txt =
        std::string("选择 ") + kManualPartNames[sel_part] + " 镜像 (.img)";
    create_tonal_btn(fcard, metrics, fi_w, gui2_core::ui_px(96), pick_btn_txt.c_str(),
                     options.manual_pick_target_callback, options.press_guard_callback);
  }

  // 2b. Companion vbmeta source (for boot / init_boot / vendor_boot / dtbo / recovery)
  if (!is_vbmeta_self) {
    gui2_components::create_switch_row(body, metrics, "vbmeta 使用本机当前分区（推荐）",
                                       options.manual_use_device_vbmeta,
                                       options.manual_use_device_vbmeta_callback, nullptr);

    if (!options.manual_use_device_vbmeta) {
      lv_obj_t* vcard = create_card(body, metrics, metrics.content_width, pad * 85 / 100,
                                    gui2_core::ui_px(16));
      const int vi_w = std::max(1, metrics.content_width - (pad * 85 / 100) * 2);

      lv_obj_t* vt = lv_label_create(vcard);
      lv_label_set_text(vt, "自选外部 vbmeta 镜像文件");
      lv_obj_set_style_text_color(vt, metrics.secondary_text, LV_PART_MAIN);
      lv_obj_set_style_text_font(vt, metrics.status_font, LV_PART_MAIN);

      lv_obj_t* vp = lv_label_create(vcard);
      const std::string vdisp = options.manual_vbmeta_img.empty()
                                    ? "未选择外部 vbmeta.img（点击下方按钮选择文件）"
                                    : (short_basename(options.manual_vbmeta_img) + "\n" +
                                       options.manual_vbmeta_img);
      lv_label_set_text(vp, vdisp.c_str());
      lv_label_set_long_mode(vp, LV_LABEL_LONG_WRAP);
      lv_obj_set_width(vp, vi_w);
      lv_obj_set_style_text_color(
          vp, options.manual_vbmeta_img.empty() ? metrics.warning : metrics.primary_text,
          LV_PART_MAIN);
      lv_obj_set_style_text_font(vp, metrics.status_font, LV_PART_MAIN);

      create_tonal_btn(vcard, metrics, vi_w, gui2_core::ui_px(96), "选择外部 vbmeta.img 文件",
                       options.manual_pick_vbmeta_callback, options.press_guard_callback);
    }
  }

  // 3. Signing Scheme Selector: 链式 / 非链 / AOSP 标准 / 自定义
  gui2_components::create_section_label(body, metrics, "③ 选择签名方式");
  lv_obj_t* scheme_card = create_card(body, metrics, metrics.content_width, pad * 85 / 100,
                                      gui2_core::ui_px(18));
  const int s_inner = std::max(1, metrics.content_width - (pad * 85 / 100) * 2);

  lv_obj_t* strack = create_segmented_track(scheme_card, metrics, s_inner);
  const int seg_w = std::max(1, (s_inner - gui2_core::ui_px(16) - gui2_core::ui_px(8) * 3) / 4);
  const int seg_h = gui2_core::ui_px(92);
  for (int i = 0; i < 4; ++i) {
    create_segment_item(strack, metrics, seg_w, seg_h, kSchemeNames[i], i == sel_scheme,
                        options.manual_scheme_callback,
                        options.manual_scheme_values == nullptr ? nullptr
                                                                : &options.manual_scheme_values[i],
                        options.press_guard_callback);
  }

  lv_obj_t* hint = lv_label_create(scheme_card);
  lv_label_set_text(hint, kSchemeHints[sel_scheme]);
  lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(hint, s_inner);
  lv_obj_set_style_text_color(hint, metrics.secondary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(hint, metrics.status_font, LV_PART_MAIN);

  // Custom signing extra controls (only shown when scheme == 3 自定义)
  if (sel_scheme == 3) {
    lv_obj_t* klbl = lv_label_create(scheme_card);
    const std::string kdisp =
        options.manual_custom_key_pem.empty()
            ? "当前私钥：内置 AOSP testkey_rsa4096.pem（可点击自选 .pem）"
            : ("自定义私钥：" + short_basename(options.manual_custom_key_pem) + "\n" +
               options.manual_custom_key_pem);
    lv_label_set_text(klbl, kdisp.c_str());
    lv_label_set_long_mode(klbl, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(klbl, s_inner);
    lv_obj_set_style_text_color(klbl, metrics.primary_text, LV_PART_MAIN);
    lv_obj_set_style_text_font(klbl, metrics.status_font, LV_PART_MAIN);

    create_tonal_btn(scheme_card, metrics, s_inner, gui2_core::ui_px(90),
                     "选择自定义私钥 (.pem)", options.manual_pick_key_callback,
                     options.press_guard_callback);

    if (!is_vbmeta_self) {
      lv_obj_t* ctrack = create_segmented_track(scheme_card, metrics, s_inner);
      const int cw = std::max(1, (s_inner - gui2_core::ui_px(24)) / 2);
      create_segment_item(ctrack, metrics, cw, gui2_core::ui_px(84), "自定义结构：非链 (Hash)",
                          !options.manual_custom_chained, options.manual_custom_chain_callback,
                          options.manual_custom_chain_values == nullptr
                              ? nullptr
                              : &options.manual_custom_chain_values[0],
                          options.press_guard_callback);
      create_segment_item(ctrack, metrics, cw, gui2_core::ui_px(84), "自定义结构：链式 (Chain)",
                          options.manual_custom_chained, options.manual_custom_chain_callback,
                          options.manual_custom_chain_values == nullptr
                              ? nullptr
                              : &options.manual_custom_chain_values[1],
                          options.press_guard_callback);
    }

    gui2_components::create_switch_row(body, metrics,
                                       "关闭 vbmeta 校验 flags=2（仅限已解 BL，免解勿开）",
                                       options.manual_custom_disable_verity,
                                       options.manual_custom_flags_callback, nullptr);
  }

  // 4. Primary Action Button: Sign & Save to /sdcard/Download/gugu/AVB_<part>_<date>/
  create_pill_btn(body, metrics, metrics.content_width,
                  options.busy ? "正在签名校验中..." : "开始签名并保存至 Download/gugu", true,
                  metrics.accent, options.manual_export_callback, options.press_guard_callback);

  // 5. Post-Sign Direct Flash Card (appears after signing succeeds; triggers 5s countdown confirm)
  if (options.has_signed_output) {
    lv_obj_t* flash_card = create_card(body, metrics, metrics.content_width, pad * 85 / 100,
                                       gui2_core::ui_px(16));
    lv_obj_set_style_border_width(flash_card, std::max(2, gui2_core::ui_px(2)), LV_PART_MAIN);
    lv_obj_set_style_border_color(flash_card, metrics.success, LV_PART_MAIN);
    lv_obj_set_style_border_opa(flash_card, 180, LV_PART_MAIN);
    const int f_inner = std::max(1, metrics.content_width - (pad * 85 / 100) * 2);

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

  (void)half_w;
  (void)inner_w;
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
  gui2_components::create_section_label(body, metrics, "关键分区实时状态（点击跳转到签名页，不直接刷盘）");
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
                      !options.chained_mode, options.mode_callback,
                      options.mode_values == nullptr ? nullptr : &options.mode_values[0],
                      options.press_guard_callback);
  create_segment_item(track, metrics, seg_w, seg_h, strings.gugu_avb_mode_chained,
                      options.chained_mode, options.mode_callback,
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
                         "自选分区与镜像 · 链式/非链/AOSP/自定义", options.active_tab == 0,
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
