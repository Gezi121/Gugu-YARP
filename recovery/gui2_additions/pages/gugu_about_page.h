#ifndef GUI2_PAGES_GUGU_ABOUT_PAGE_H
#define GUI2_PAGES_GUGU_ABOUT_PAGE_H

#include "core/ui_metrics.h"
#include "i18n/i18n.h"
#include "lvgl.h"

namespace gui2_pages {

struct gugu_about_page_options {
  lv_obj_t* content = nullptr;
  const gui2_core::ui_metrics* metrics = nullptr;
  const gui2_i18n::language_pack* strings = nullptr;
};

void build_gugu_about_page(const gugu_about_page_options& options);

}  // namespace gui2_pages

#endif
