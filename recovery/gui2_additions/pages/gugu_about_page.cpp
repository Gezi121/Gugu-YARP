#include "pages/gugu_about_page.h"

#include <algorithm>

#include "components/section_label.h"
#include "core/ui_helpers.h"
#include "pages/gugu_about_avatars.h"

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
  lv_obj_t* div = lv_obj_create(parent);
  lv_obj_set_size(div, width, 1);
  gui2_core::set_surface_style(div, metrics.outline, metrics.dark ? 115 : 175);
  gui2_core::disable_scrolling(div);
}

void add_profile_row(lv_obj_t* parent, const gui2_core::ui_metrics& metrics, int inner_w,
                     const lv_image_dsc_t* avatar, const char* title, const char* subtitle,
                     const char* pill_text, lv_color_t pill_bg, lv_color_t pill_fg) {
  const int av_sz = 200;
  const int row_gap = gui2_core::ui_px(30);

  lv_obj_t* row = lv_obj_create(parent);
  lv_obj_set_width(row, inner_w);
  lv_obj_set_height(row, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(row, metrics.card_color, LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(row, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_column(row, row_gap, LV_PART_MAIN);
  lv_obj_set_layout(row, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  gui2_core::disable_scrolling(row);

  // Crisp squircle avatar frame (1:1 native 200x200 ARGB8888 pixels!)
  lv_obj_t* frame = lv_obj_create(row);
  lv_obj_set_size(frame, av_sz, av_sz);
  gui2_core::set_surface_style(frame, lv_color_hex(0xFFFFFF), LV_OPA_TRANSP);
  lv_obj_set_style_pad_all(frame, 0, LV_PART_MAIN);
  lv_obj_set_style_radius(frame, 44, LV_PART_MAIN);
  gui2_core::disable_scrolling(frame);

  lv_obj_t* img = lv_image_create(frame);
  lv_image_set_src(img, avatar);
  lv_obj_center(img);

  const int txt_w = std::max(1, inner_w - av_sz - row_gap);
  lv_obj_t* col = create_col(row, metrics, txt_w, gui2_core::ui_px(10));

  lv_obj_t* t = lv_label_create(col);
  lv_label_set_text(t, title);
  lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(t, lv_pct(100));
  lv_obj_set_style_text_color(t, metrics.primary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(t, bold_or_text(metrics), LV_PART_MAIN);

  lv_obj_t* s = lv_label_create(col);
  lv_label_set_text(s, subtitle);
  lv_label_set_long_mode(s, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(s, lv_pct(100));
  lv_obj_set_style_text_color(s, metrics.secondary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(s, metrics.status_font, LV_PART_MAIN);

  if (pill_text != nullptr && pill_text[0] != '\0') {
    lv_obj_t* pill = lv_obj_create(col);
    lv_obj_set_width(pill, LV_SIZE_CONTENT);
    lv_obj_set_height(pill, LV_SIZE_CONTENT);
    lv_obj_set_style_max_width(pill, txt_w, LV_PART_MAIN);
    gui2_core::set_surface_style(pill, pill_bg);
    lv_obj_set_style_radius(pill, gui2_core::ui_px(18), LV_PART_MAIN);
    lv_obj_set_style_pad_hor(pill, gui2_core::ui_px(20), LV_PART_MAIN);
    lv_obj_set_style_pad_ver(pill, gui2_core::ui_px(9), LV_PART_MAIN);
    gui2_core::disable_scrolling(pill);

    lv_obj_t* pl = lv_label_create(pill);
    lv_label_set_text(pl, pill_text);
    lv_label_set_long_mode(pl, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_max_width(pl, std::max(1, txt_w - gui2_core::ui_px(40)), LV_PART_MAIN);
    lv_obj_set_style_text_color(pl, pill_fg, LV_PART_MAIN);
    lv_obj_set_style_text_font(pl, metrics.status_font, LV_PART_MAIN);
  }
}

void add_info_row(lv_obj_t* parent, const gui2_core::ui_metrics& metrics, int inner_w,
                  const char* key, const char* val) {
  lv_obj_t* row = lv_obj_create(parent);
  lv_obj_set_width(row, inner_w);
  lv_obj_set_height(row, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(row, metrics.card_color, LV_OPA_TRANSP);
  lv_obj_set_style_pad_hor(row, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_ver(row, gui2_core::ui_px(8), LV_PART_MAIN);
  lv_obj_set_style_pad_row(row, gui2_core::ui_px(6), LV_PART_MAIN);
  lv_obj_set_layout(row, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_COLUMN);
  gui2_core::disable_scrolling(row);

  lv_obj_t* k = lv_label_create(row);
  lv_label_set_text(k, key);
  lv_obj_set_style_text_color(k, metrics.primary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(k, bold_or_text(metrics), LV_PART_MAIN);

  lv_obj_t* v = lv_label_create(row);
  lv_label_set_text(v, val);
  lv_label_set_long_mode(v, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(v, lv_pct(100));
  lv_obj_set_style_text_color(v, metrics.secondary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(v, metrics.status_font, LV_PART_MAIN);
}

}  // namespace

void build_gugu_about_page(const gugu_about_page_options& options) {
  if (options.content == nullptr || options.metrics == nullptr || options.strings == nullptr)
    return;

  const auto& metrics = *options.metrics;
  const int pad = gui2_core::card_inner_padding();
  const int gap = metrics.card_gap;
  const int inner_w = std::max(1, metrics.content_width - pad * 2);

  lv_obj_t* body = create_col(options.content, metrics, metrics.content_width, gap);
  lv_obj_set_pos(body, metrics.content_left, 0);
  lv_obj_set_style_pad_bottom(body, gui2_core::ui_px(220), LV_PART_MAIN);

  // 1. Top Author & QQ Community Card (Ge_zi + QQ Group 811503622 with both avatars!)
  lv_obj_t* hero = create_col(body, metrics, metrics.content_width, gui2_core::ui_px(26));
  gui2_core::set_surface_style(hero, metrics.card_color);
  lv_obj_set_style_radius(hero, gui2_core::ui_px(36), LV_PART_MAIN);
  lv_obj_set_style_pad_all(hero, pad, LV_PART_MAIN);
  gui2_core::set_card_shadow(hero);

  add_profile_row(
      hero, metrics, inner_w, &kGuguAvatarAuthor, "作者：Ge_zi",
      "Gugu-YARP 2.0.0 · 联想拯救者 Y700 四代 (TB322FC) 开源定制 Recovery",
      "开源仓库：github.com/Gezi121/Gugu-YARP", metrics.accent_surface, metrics.accent_soft);

  add_divider(hero, metrics, inner_w);

  const lv_color_t em_tint = lv_color_hex(0x10B981);
  add_profile_row(
      hero, metrics, inner_w, &kGuguAvatarGroup, "咕咕交流群：811503622",
      "QQ 群交流反馈 · Y700 四代底包 / Recovery / 内核 / 救砖互助",
      "挡道，纯哈气 · 欢迎机友进群交流",
      lv_color_mix(em_tint, metrics.card_color, metrics.dark ? 38 : 22),
      metrics.dark ? lv_color_hex(0x6EE7B7) : lv_color_hex(0x059669));

  // Free open-source anti-resale declaration banner (with RED highlighted "申诉退款差评")
  lv_obj_t* decl = lv_obj_create(hero);
  lv_obj_set_width(decl, inner_w);
  lv_obj_set_height(decl, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(decl, lv_color_hex(metrics.dark ? 0x201517 : 0xFEF2F2));
  lv_obj_set_style_radius(decl, gui2_core::ui_px(22), LV_PART_MAIN);
  lv_obj_set_style_pad_hor(decl, gui2_core::ui_px(24), LV_PART_MAIN);
  lv_obj_set_style_pad_ver(decl, gui2_core::ui_px(16), LV_PART_MAIN);
  lv_obj_set_style_pad_column(decl, gui2_core::ui_px(10), LV_PART_MAIN);
  lv_obj_set_layout(decl, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(decl, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_flex_align(decl, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  gui2_core::disable_scrolling(decl);

  lv_obj_t* tag = lv_obj_create(decl);
  lv_obj_set_size(tag, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  gui2_core::set_surface_style(tag, lv_color_hex(metrics.dark ? 0x10B981 : 0x059669));
  lv_obj_set_style_radius(tag, LV_RADIUS_CIRCLE, LV_PART_MAIN);
  lv_obj_set_style_pad_hor(tag, gui2_core::ui_px(16), LV_PART_MAIN);
  lv_obj_set_style_pad_ver(tag, gui2_core::ui_px(4), LV_PART_MAIN);
  gui2_core::disable_scrolling(tag);
  lv_obj_t* tl = lv_label_create(tag);
  lv_label_set_text(tl, "公益开源免费");
  lv_obj_set_style_text_color(tl, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
  lv_obj_set_style_text_font(tl, metrics.status_font, LV_PART_MAIN);

  lv_obj_t* dl1 = lv_label_create(decl);
  lv_label_set_text(dl1, "本REC为公益开源免费 · 如付费购买请进行");
  lv_obj_set_style_text_color(dl1, metrics.primary_text, LV_PART_MAIN);
  lv_obj_set_style_text_font(dl1, metrics.status_font, LV_PART_MAIN);

  lv_obj_t* dl2 = lv_label_create(decl);
  lv_label_set_text(dl2, "申诉退款差评");
  lv_obj_set_style_text_color(dl2, lv_color_hex(metrics.dark ? 0xFF5A5F : 0xDC2626), LV_PART_MAIN);
  lv_obj_set_style_text_font(dl2, bold_or_text(metrics), LV_PART_MAIN);

  // 2. Build & Device Summary Card
  gui2_components::create_section_label(body, metrics, "版本与适配信息");
  lv_obj_t* spec = create_col(body, metrics, metrics.content_width, gui2_core::ui_px(14));
  gui2_core::set_surface_style(spec, metrics.card_color);
  lv_obj_set_style_radius(spec, gui2_core::ui_px(36), LV_PART_MAIN);
  lv_obj_set_style_pad_all(spec, pad, LV_PART_MAIN);
  gui2_core::set_card_shadow(spec);

  add_info_row(spec, metrics, inner_w, "目标设备与系统解密",
               "Lenovo Legion Y700 Gen 4 (TB322FC / SM8750P) · Android 16 & 17 全自动 SPU 解密");
  add_divider(spec, metrics, inner_w);
  add_info_row(spec, metrics, inner_w, "Gugu-YARP 独家特性",
               "免解 BL AVB 防爆红护盾（链式/非链式 + A17/358 迁移 + 实验性 ARB 检测）· "
               "9008 转卡刷/直刷与分区打包 · Peach v2 Wi-Fi + GitHub 一键修补 · SN 检测与自救 · "
               "默认 USB ADB 投屏远控与 pstore 崩溃日志抓取");

  // 3. Upstream YARP Original Authors & Open-Source Credits Card (最下面附带 YARP 原作者及相关信息)
  gui2_components::create_section_label(body, metrics, "上游 YARP 原作者与开源致谢");
  lv_obj_t* cred = create_col(body, metrics, metrics.content_width, gui2_core::ui_px(14));
  gui2_core::set_surface_style(cred, metrics.card_color);
  lv_obj_set_style_radius(cred, gui2_core::ui_px(36), LV_PART_MAIN);
  lv_obj_set_style_pad_all(cred, pad, LV_PART_MAIN);
  gui2_core::set_card_shadow(cred);

  add_info_row(cred, metrics, inner_w, "YARP — Yet Another Recovery Project（上游基础框架）",
               "项目仓库：github.com/TWRP-Test/android_bootable_recovery（分支 twrp-16.0 · LVGL gui2）\n"
               "YARP 原作者与核心维护者：柒柒喵 (lingqiqi5211)、Col_or (color597)、"
               "ChinatsuHinata (YorokobiMaster) 及 TWRP-Test 社区全体贡献者");
  add_divider(cred, metrics, inner_w);
  add_info_row(cred, metrics, inner_w, "Team Win Recovery Project (TWRP)",
               "底层 Recovery 架构与文件系统/解密基础设施 · github.com/TeamWin/android_bootable_recovery");
  add_divider(cred, metrics, inner_w);
  add_info_row(cred, metrics, inner_w, "LVGL v9.6.0 · HarmonyOS Sans SC · 开源生态致谢",
               "图形渲染引擎 LVGL (lvgl/lvgl) · HarmonyOS Sans SC 字体 · "
               "KernelSU · SukiSU-Nova · BakaSU · KernelSU-Next · AnyKernel3 · APatch · DashRoot");
}

}  // namespace gui2_pages
