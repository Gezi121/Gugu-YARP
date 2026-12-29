#ifndef GUI2_BACKEND_GUGU_SERVICES_H
#define GUI2_BACKEND_GUGU_SERVICES_H

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "pages/gugu_avb_page.h"
#include "pages/gugu_battery_page.h"
#include "pages/gugu_edl_page.h"
#include "pages/gugu_modules_page.h"
#include "pages/gugu_patch_page.h"
#include "pages/gugu_sn_page.h"

namespace gui2_backend {

struct gugu_preflight_summary {
  bool applicable = false;
  bool safe = true;
  bool chained_recommended = false;
  std::string partition;
  std::string verdict_text;
};

struct gugu_home_status {
  std::string slot = "A";
  bool avb_safe = true;
  std::string avb_pill;
  bool sn_ok = true;
  std::string sn_pill;
  std::string kmi = "android15-6.6";
};

struct gugu_manual_avb_request {
  uint32_t part_mask = (1u << 1);  // bitmask over 0=boot..7=vbmeta_vendor
  std::array<bool, 8> use_device = {false, false, false, false, false, true, false, false};
  std::array<std::string, 8> part_imgs;
  int scheme = 1;  // 0=链式, 1=非链, 2=AOSP标准, 3=自定义(链式+非链混合)
  bool flash_to_device = false;
};

struct gugu_signed_item {
  std::string partition;
  std::string signed_path;
  std::string mode_label;
  std::string verify_detail;
  bool is_vbmeta_table = false;
};

struct gugu_signed_artifact {
  bool valid = false;
  std::string slot;
  std::string summary_targets;
  std::string scheme_desc;
  std::string verify_detail;
  std::string out_dir;
  std::vector<gugu_signed_item> items;
  std::string signed_vbmeta_path;
  std::string migrated_vbs_path;
};

class gugu_services {
 public:
  gugu_services();
  ~gugu_services();

  void stop();
  bool poll_dirty();
  bool poll_home_dirty();
  bool is_busy() const { return busy_.load(); }
  bool is_bg_busy() const { return bg_busy_.load(); }

  std::string active_slot_suffix() const;
  gugu_home_status home_status() const;
  void start_home_prewarm_async();

  // --- AVB Pre-Flash Guard & Signer ---
  gugu_preflight_summary preflight_image(const std::string& image_path,
                                         const std::string& target_mount) const;
  bool sign_image_for_flash(const std::string& image_path, const std::string& target_mount,
                            bool chained_mode, std::string* out_signed_path,
                            std::string* out_vbmeta_path, std::string* out_error) const;
  bool flash_vbmeta_if_updated(const std::string& vbmeta_path, std::string* out_error) const;
  bool check_active_slot_reboot_safe(std::string* out_warning) const;
  bool check_active_slot_reboot_safe_cached(std::string* out_warning) const;

  void refresh_avb_status();
  void start_refresh_avb_async(bool force = true);
  bool avb_loaded() const;
  void start_sign_partition(size_t index, bool chained_mode);
  void start_manual_avb_sign(const gugu_manual_avb_request& req);
  void start_flash_last_signed();
  gugu_signed_artifact last_signed_artifact() const;
  void start_resign_all_risky(bool chained_mode);
  void start_migrate_a17_vbmeta();
  void start_arb_sync_resign();
  std::vector<gui2_pages::gugu_avb_part_row> avb_rows() const;
  std::string avb_banner(bool* is_err) const;
  std::string avb_abl_summary(bool* compatible) const;
  std::string avb_arb_summary() const;
  bool avb_a17_layout_detected() const;

  // --- GitHub Online Patcher + Auto-Sign ---
  std::vector<gui2_pages::gugu_patch_repo_row> patch_repos() const;
  std::string detected_kmi() const;
  void start_check_latest(int repo_idx, int mirror_idx);
  void start_patch_and_sign(int repo_idx, int mirror_idx, bool chained_mode,
                            const std::string& custom_source_image = "");
  std::string patch_status(bool* is_err) const;
  std::vector<std::string> patch_logs() const;

  // --- Y700 SN Inspector, Backup & Rescue ---
  void refresh_sn_status();
  void start_refresh_sn_async(bool force = true);
  bool sn_loaded() const;
  void start_sn_backup();
  void start_sn_restore_latest();
  void start_sn_generate(int edition, int gen_mode, const std::string& custom_sn,
                         bool apply_device);
  void fill_sn_page(gui2_pages::gugu_sn_page_options* out) const;

  // --- KSU / Magisk / APatch Anti-Bootloop Modules ---
  void refresh_modules();
  void start_refresh_modules_async();
  std::vector<gui2_pages::gugu_module_item> modules() const;
  void toggle_module(size_t index, bool enable);
  void disable_all_modules();
  std::string modules_banner() const;

  // --- Qualcomm 9008 (EDL) -> Flashable Recovery ZIP & Direct Flash ---
  void refresh_edl_packages();
  void start_refresh_edl_async(bool force = true);
  bool edl_loaded() const;
  bool is_edl_9008_file(const std::string& path) const;
  bool select_custom_edl_path(const std::string& path, int* out_index);
  std::vector<gui2_pages::gugu_edl_pkg_row> edl_packages() const;
  void start_edl_convert(int pkg_idx, bool include_fw, bool include_rec, bool replace_rec_gugu,
                         bool both_slots, bool auto_avb, bool chained_mode);
  void start_edl_direct_flash(int pkg_idx, bool include_fw, bool protect_keep_rec,
                              bool auto_reflash_gugu, bool both_slots, bool auto_avb,
                              bool chained_mode);
  // --- Standalone Partition Flashable ZIP Creator ---
  void start_pack_partitions(const std::vector<std::string>& partitions, const std::string& tag,
                             bool both_slots, bool auto_fix_avb, bool chained_mode);
  void start_pack_preset(int preset_id, bool both_slots, bool auto_fix_avb, bool chained_mode);
  std::string pack_banner(bool* is_err) const;
  std::vector<std::string> pack_avb_warnings() const;
  std::vector<std::string> pack_logs() const;
  std::string edl_banner(bool* is_err) const;
  std::vector<std::string> edl_logs() const;

  // --- On-Demand Battery Info & MM8013 Dual-Cell Fuse Checker ---
  // Strictly NEVER reads 0xF2 automatically on boot/open; only on explicit start_battery_read().
  void start_battery_read();
  void fill_battery_page(gui2_pages::gugu_battery_page_options* out) const;

 private:
  void join_worker();
  void join_bg();
  void schedule_bg_tasks(uint32_t mask);
  void push_patch_log(const std::string& line);
  void push_edl_log(const std::string& line);
  void push_pack_log(const std::string& line);

  mutable std::mutex mu_;
  std::atomic<bool> busy_{false};
  std::atomic<bool> dirty_{false};
  std::atomic<bool> home_dirty_{false};
  std::atomic<bool> bg_busy_{false};
  std::atomic<uint32_t> bg_pending_mask_{0};
  std::atomic<bool> prewarm_started_{false};
  std::thread worker_;
  std::thread bg_thread_;

  std::string slot_suffix_ = "_a";
  std::string kmi_cache_ = "android15-6.6";
  bool avb_loaded_ = false;
  bool sn_loaded_ = false;
  bool edl_loaded_ = false;
  bool home_avb_safe_ = true;
  std::string home_avb_warning_;
  bool home_sn_ok_ = true;
  std::string home_sn_pill_ = "SN: 读取中...";

  std::vector<gui2_pages::gugu_avb_part_row> avb_rows_;
  std::string avb_banner_;
  bool avb_banner_err_ = false;
  std::string avb_abl_summary_;
  bool avb_abl_compatible_ = true;
  std::string avb_arb_summary_;
  bool avb_a17_layout_ = false;
  gugu_signed_artifact last_signed_;

  std::vector<gui2_pages::gugu_patch_repo_row> patch_repos_;
  std::string patch_status_;
  bool patch_status_err_ = false;
  std::vector<std::string> patch_logs_;

  int sn_health_code_ = 3;
  std::string sn_health_summary_;
  std::string sn_devinfo_gsn_;
  std::string sn_persist_gsn_;
  bool sn_persist_healthy_ = false;
  std::string sn_psn_;
  std::string sn_model_sku_;
  std::string sn_latest_backup_path_;
  std::string sn_latest_backup_name_;
  size_t sn_backup_count_ = 0;
  std::string sn_banner_;
  bool sn_banner_err_ = false;

  std::vector<gui2_pages::gugu_module_item> modules_;
  std::string modules_banner_;

  std::vector<gui2_pages::gugu_edl_pkg_row> edl_pkgs_;
  std::string edl_banner_;
  bool edl_banner_err_ = false;
  std::vector<std::string> edl_logs_;

  std::string pack_banner_;
  bool pack_banner_err_ = false;
  std::vector<std::string> pack_avb_warnings_;
  std::vector<std::string> pack_logs_;

  bool batt_has_result_ = false;
  bool batt_date_cached_ = false;
  int batt_cached_d1_ = -1;
  int batt_cached_d2_ = -1;
  int64_t batt_last_try_ms_ = 0;
  int batt_severity_ = 3;
  std::string batt_verdict_headline_;
  std::string batt_verdict_summary_;
  std::string batt_capacity_text_;
  std::string batt_soh_text_;
  std::string batt_cycle_text_;
  std::string batt_temp_text_;
  std::string batt_voltage_text_;
  std::string batt_current_text_;
  std::string batt_status_health_text_;
  std::string batt_capacity_mah_text_;
  std::string batt_fg1_date_text_;
  std::string batt_fg2_date_text_;
  std::string batt_day_diff_text_;
  std::string batt_manu_text_;
  std::string batt_cell_volt_text_;
  std::string batt_rule_audit_text_;
};

}  // namespace gui2_backend

#endif
