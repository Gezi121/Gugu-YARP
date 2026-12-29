#include "backend/gugu_services.h"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>

#include "gugu_avb.h"
#include "gugu_edl.h"
#include "gugu_patcher.h"
#include "gugu_sn.h"

namespace gui2_backend {

namespace {

static constexpr const char* kBlockDir = "/dev/block/by-name";
static constexpr const char* kAvbParts[] = {
    "vbmeta", "boot", "init_boot", "vendor_boot", "dtbo", "recovery", "vbmeta_system",
};

std::string read_prop_value(const char* name) {
  std::string cmd = std::string("getprop ") + name + " 2>/dev/null";
  FILE* p = popen(cmd.c_str(), "r");
  if (!p) return "";
  char buf[128] = {};
  std::string out;
  if (fgets(buf, sizeof(buf), p)) out = buf;
  pclose(p);
  while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == ' '))
    out.pop_back();
  return out;
}

std::string partition_name_from_mount(const std::string& mount_point) {
  std::string p = mount_point;
  while (!p.empty() && p.front() == '/') p.erase(p.begin());
  if (p.size() > 2 && (p.substr(p.size() - 2) == "_a" || p.substr(p.size() - 2) == "_b")) {
    p.resize(p.size() - 2);
  }
  return p;
}

bool is_protected_avb_partition(const std::string& part) {
  return part == "boot" || part == "init_boot" || part == "vendor_boot" || part == "dtbo" ||
         part == "recovery" || part == "vbmeta" || part == "vbmeta_system" ||
         part == "vbmeta_vendor";
}

bool copy_raw_file(const std::string& src, const std::string& dst) {
  int in_fd = open(src.c_str(), O_RDONLY);
  if (in_fd < 0) return false;
  int out_fd = open(dst.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (out_fd < 0) {
    close(in_fd);
    return false;
  }
  std::vector<uint8_t> buf(1024 * 1024);
  while (true) {
    ssize_t n = read(in_fd, buf.data(), buf.size());
    if (n < 0) {
      close(in_fd);
      close(out_fd);
      return false;
    }
    if (n == 0) break;
    size_t done = 0;
    while (done < static_cast<size_t>(n)) {
      ssize_t w = write(out_fd, buf.data() + done, static_cast<size_t>(n) - done);
      if (w <= 0) {
        close(in_fd);
        close(out_fd);
        return false;
      }
      done += static_cast<size_t>(w);
    }
  }
  fsync(out_fd);
  close(in_fd);
  close(out_fd);
  return true;
}

bool verify_written_block(const std::string& src_file, const std::string& dst_blk) {
  int f1 = open(src_file.c_str(), O_RDONLY);
  int f2 = open(dst_blk.c_str(), O_RDONLY);
  if (f1 < 0 || f2 < 0) {
    if (f1 >= 0) close(f1);
    if (f2 >= 0) close(f2);
    return false;
  }
  struct stat st{};
  if (fstat(f1, &st) != 0 || st.st_size <= 0) {
    close(f1);
    close(f2);
    return false;
  }
  uint64_t left = static_cast<uint64_t>(st.st_size);
  std::vector<uint8_t> b1(512 * 1024), b2(512 * 1024);
  bool same = true;
  while (left > 0) {
    size_t want = static_cast<size_t>(std::min<uint64_t>(b1.size(), left));
    size_t g1 = 0, g2 = 0;
    while (g1 < want) {
      ssize_t n = read(f1, b1.data() + g1, want - g1);
      if (n <= 0) { same = false; break; }
      g1 += static_cast<size_t>(n);
    }
    while (same && g2 < want) {
      ssize_t n = read(f2, b2.data() + g2, want - g2);
      if (n <= 0) { same = false; break; }
      g2 += static_cast<size_t>(n);
    }
    if (!same || std::memcmp(b1.data(), b2.data(), want) != 0) {
      same = false;
      break;
    }
    left -= want;
  }
  close(f1);
  close(f2);
  return same;
}

bool flash_file_verified(const std::string& src_file, const std::string& dst_blk) {
  if (!copy_raw_file(src_file, dst_blk)) return false;
  sync();
  return verify_written_block(src_file, dst_blk);
}

bool vbmeta_preserves_tb322fc_chains(const std::string& old_vbm_path,
                                     const std::string& new_vbm_path, std::string* err) {
  auto old_v = gugu_avb::inspect_image(old_vbm_path);
  auto new_v = gugu_avb::inspect_image(new_vbm_path);
  if (!new_v.has_avb || new_v.is_footer || !new_v.sig_verified) {
    if (err) *err = "新 vbmeta 签名自校验失败";
    return false;
  }
  // Ensure every existing chain descriptor in old vbmeta (boot loc=3, recovery loc=1,
  // vbmeta_system loc=2) is still chained at the same rollback_index_location, and no
  // chain descriptor exceeds ABL's 0..3 rollback index slots!
  for (const auto& nd : new_v.descriptors) {
    if (nd.tag == 4 && nd.rollback_index_location > 3) {
      if (err) *err = "新 vbmeta 含非法高槽位链式描述符 " + nd.partition_name +
                      " (loc=" + std::to_string(nd.rollback_index_location) + " > 3)";
      return false;
    }
  }
  if (old_v.has_avb && !old_v.is_footer) {
    for (const auto& od : old_v.descriptors) {
      if (od.tag != 4) continue;
      bool kept = false;
      for (const auto& nd : new_v.descriptors) {
        if (nd.tag == 4 && nd.partition_name == od.partition_name &&
            nd.rollback_index_location == od.rollback_index_location) {
          kept = true;
          break;
        }
      }
      if (!kept) {
        if (err) *err = "新 vbmeta 丢失原链式分区 " + od.partition_name +
                        " (loc=" + std::to_string(od.rollback_index_location) + ")";
        return false;
      }
    }
  }
  return true;
}

bool resolve_safe_chained_for_vbmeta(const std::string& vbm_path, const std::string& part,
                                     bool fallback) {
  if (!vbm_path.empty()) {
    auto vinfo = gugu_avb::inspect_image(vbm_path);
    for (const auto& d : vinfo.descriptors) {
      if (d.tag == 4 && d.partition_name == part) return true;
      if (d.tag == 2 && d.partition_name == part) return false;
    }
  }
  if (part == "boot" || part == "recovery" || part == "vbmeta_system") return true;
  if (part == "init_boot" || part == "vendor_boot" || part == "dtbo") return false;
  return fallback;
}

std::string resolve_block(const std::string& part, const std::string& suffix) {
  std::string slotted = std::string(kBlockDir) + "/" + part + suffix;
  if (access(slotted.c_str(), R_OK) == 0) return slotted;
  std::string plain = std::string(kBlockDir) + "/" + part;
  if (access(plain.c_str(), R_OK) == 0) return plain;
  return "";
}

std::string detect_slot_suffix_once() {
  // Fast zero-fork read from /proc/cmdline first!
  std::ifstream cf("/proc/cmdline");
  std::string line;
  if (std::getline(cf, line)) {
    const std::string key = "androidboot.slot_suffix=";
    size_t pos = line.find(key);
    if (pos != std::string::npos) {
      pos += key.size();
      size_t end = line.find_first_of(" \t\r\n", pos);
      std::string s = line.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
      if (s == "_a" || s == "_b") return s;
    }
  }
  std::string s = read_prop_value("ro.boot.slot_suffix");
  if (s == "_a" || s == "_b") return s;
  return "_a";
}

}  // namespace

gugu_services::gugu_services() {
  slot_suffix_ = detect_slot_suffix_once();
  for (const auto& e : gugu_patcher::repo_catalog()) {
    gui2_pages::gugu_patch_repo_row r;
    r.key = e.key;
    r.title = e.display_name;
    r.slug = e.github_slug;
    r.partition = e.target_partition;
    patch_repos_.push_back(std::move(r));
  }
}

gugu_services::~gugu_services() {
  stop();
}

void gugu_services::stop() {
  join_bg();
  join_worker();
}

void gugu_services::join_worker() {
  if (worker_.joinable()) worker_.join();
}

void gugu_services::join_bg() {
  if (bg_thread_.joinable()) bg_thread_.join();
}

bool gugu_services::poll_dirty() {
  return dirty_.exchange(false);
}

bool gugu_services::poll_home_dirty() {
  return home_dirty_.exchange(false);
}

std::string gugu_services::active_slot_suffix() const {
  return slot_suffix_;
}

static constexpr uint32_t kBgPrewarm = 1u << 0;
static constexpr uint32_t kBgAvb = 1u << 1;
static constexpr uint32_t kBgSn = 1u << 2;
static constexpr uint32_t kBgEdl = 1u << 3;
static constexpr uint32_t kBgModules = 1u << 4;

void gugu_services::schedule_bg_tasks(uint32_t mask) {
  bg_pending_mask_.fetch_or(mask);
  if (bg_busy_.exchange(true)) return;
  join_bg();
  bg_thread_ = std::thread([this]() {
    while (true) {
      uint32_t todo = bg_pending_mask_.exchange(0);
      if (todo == 0) {
        bg_busy_.store(false);
        // Re-check once after clearing bg_busy_ to close any race window
        if (bg_pending_mask_.load() != 0 && !bg_busy_.exchange(true)) continue;
        break;
      }
      if (todo & kBgPrewarm) {
        refresh_sn_status();
        home_dirty_.store(true);
        dirty_.store(true);
        std::string boot_blk = resolve_block("boot", slot_suffix_);
        std::string kmi = gugu_patcher::detect_kmi_from_boot(boot_blk);
        if (!kmi.empty()) {
          std::lock_guard<std::mutex> lk(mu_);
          kmi_cache_ = std::move(kmi);
        }
        refresh_avb_status();
        home_dirty_.store(true);
        dirty_.store(true);
        todo &= ~(kBgAvb | kBgSn);
      }
      if (todo & kBgAvb) {
        refresh_avb_status();
        home_dirty_.store(true);
        dirty_.store(true);
      }
      if (todo & kBgSn) {
        refresh_sn_status();
        home_dirty_.store(true);
        dirty_.store(true);
      }
      if (todo & kBgEdl) {
        refresh_edl_packages();
        {
          std::lock_guard<std::mutex> lk(mu_);
          edl_banner_err_ = false;
          edl_banner_ =
              edl_pkgs_.empty()
                  ? "扫描完成：未发现 9008 线刷包（可点击上方「自选 9008 包 / 压缩包」手动选择）"
                  : ("扫描完成：已识别 " + std::to_string(edl_pkgs_.size()) +
                     " 个 9008 线刷包（支持目录与未解压压缩包）");
        }
        dirty_.store(true);
      }
      if (todo & kBgModules) {
        refresh_modules();
        dirty_.store(true);
      }
    }
  });
}

void gugu_services::start_home_prewarm_async() {
  if (prewarm_started_.exchange(true)) return;
  schedule_bg_tasks(kBgPrewarm);
}

gugu_home_status gugu_services::home_status() const {
  // Strictly O(1) memory-only (< 0.01 ms) — NEVER stalls UI thread on Home or Back!
  if (!prewarm_started_.load()) {
    const_cast<gugu_services*>(this)->start_home_prewarm_async();
  }
  gugu_home_status st;
  st.slot = (slot_suffix_ == "_b") ? "B" : "A";
  std::lock_guard<std::mutex> lk(mu_);
  st.avb_safe = home_avb_safe_;
  st.avb_pill = avb_loaded_ ? (home_avb_safe_ ? "AVB: SAFE" : "AVB: RISK") : "AVB: ...";
  st.sn_ok = home_sn_ok_;
  st.sn_pill = home_sn_pill_;
  st.kmi = kmi_cache_;
  return st;
}

gugu_preflight_summary gugu_services::preflight_image(const std::string& image_path,
                                                      const std::string& target_mount) const {
  gugu_preflight_summary out;
  std::string part = partition_name_from_mount(target_mount);
  if (!is_protected_avb_partition(part)) return out;

  out.applicable = true;
  out.partition = part;
  const std::string suf = active_slot_suffix();
  const std::string vbm = resolve_block("vbmeta", suf);
  const std::string ref = resolve_block(part, suf);
  auto pf = gugu_avb::preflight_check(image_path, part, vbm, ref);
  out.safe = (pf.verdict == gugu_avb::PreflightVerdict::SAFE_GREEN);
  out.chained_recommended = (part == "boot" || part == "recovery" ||
                             pf.verdict == gugu_avb::PreflightVerdict::NEEDS_SIGN_CHAINED);
  out.verdict_text = std::string("[") + gugu_avb::verdict_name(pf.verdict) + "] " + pf.summary;
  if (!pf.recommendation.empty()) out.verdict_text += "\n" + pf.recommendation;
  return out;
}

bool gugu_services::sign_image_for_flash(const std::string& image_path,
                                         const std::string& target_mount, bool chained_mode,
                                         std::string* out_signed_path,
                                         std::string* out_vbmeta_path,
                                         std::string* out_error) const {
  std::string part = partition_name_from_mount(target_mount);
  const std::string suf = active_slot_suffix();
  const std::string vbm = resolve_block("vbmeta", suf);
  const std::string ref = resolve_block(part, suf);

  mkdir("/tmp/gugu_avb_flash", 0755);
  std::string signed_img = "/tmp/gugu_avb_flash/" + part + "_signed.img";
  std::string signed_vbm = "/tmp/gugu_avb_flash/vbmeta_signed.img";

  // Enforce live vbmeta's real chain/hash topology so pre-flash auto-sign NEVER
  // downgrades boot/recovery chains or overflows ABL rollback slots (0..3)!
  const bool safe_chained = resolve_safe_chained_for_vbmeta(vbm, part, chained_mode);

  gugu_avb::SignOptions sopts;
  sopts.mode = safe_chained ? gugu_avb::SignMode::CHAINED : gugu_avb::SignMode::NON_CHAINED;
  sopts.partition_name = part;
  sopts.ref_image_path = ref;
  bool need_vbm = (!vbm.empty()) &&
                  ((part != "boot" && part != "recovery") || !safe_chained);
  if (need_vbm) {
    sopts.vbmeta_in_path = vbm;
    sopts.vbmeta_out_path = signed_vbm;
  }

  auto res = gugu_avb::sign_image(image_path, signed_img, sopts);
  if (!res.ok) {
    if (out_error) *out_error = res.message;
    return false;
  }
  if (part == "init_boot") {
    const std::string vbs = resolve_block("vbmeta_system", suf);
    if (!vbs.empty() && gugu_avb::vbmeta_system_owns_init_boot(vbs) && !vbm.empty()) {
      std::string mig_vbs = "/tmp/gugu_avb_flash/vbmeta_system_migrated.img";
      std::string mig_vbm = "/tmp/gugu_avb_flash/vbmeta_migrated.img";
      auto mr = gugu_avb::migrate_init_boot_from_vbmeta_system(vbs, mig_vbs, vbm, mig_vbm,
                                                               signed_img);
      if (mr.ok) {
        copy_raw_file(mig_vbs, vbs);
        if (out_vbmeta_path) *out_vbmeta_path = mig_vbm;
        *out_signed_path = signed_img;
        return true;
      }
    }
  }
  *out_signed_path = signed_img;
  if (out_vbmeta_path) *out_vbmeta_path = res.vbmeta_updated ? signed_vbm : "";
  return true;
}

bool gugu_services::flash_vbmeta_if_updated(const std::string& vbmeta_path,
                                            std::string* out_error) const {
  if (vbmeta_path.empty()) return true;
  const std::string vbm = resolve_block("vbmeta", active_slot_suffix());
  if (vbm.empty()) {
    if (out_error) *out_error = "vbmeta block device not found";
    return false;
  }
  if (!copy_raw_file(vbmeta_path, vbm)) {
    if (out_error) *out_error = "failed writing synced vbmeta";
    return false;
  }
  return true;
}

bool gugu_services::check_active_slot_reboot_safe(std::string* out_warning) const {
  const std::string suf = active_slot_suffix();
  const std::string vbm = resolve_block("vbmeta", suf);
  if (vbm.empty()) return true;  // Host / non-AVB environment
  for (const char* p : {"boot", "init_boot", "vendor_boot", "dtbo"}) {
    std::string blk = resolve_block(p, suf);
    if (blk.empty()) continue;
    auto pf = gugu_avb::preflight_check(blk, p, vbm, blk);
    if (pf.verdict != gugu_avb::PreflightVerdict::SAFE_GREEN) {
      if (out_warning) {
        *out_warning = std::string("AVB RED-STATE RISK on ") + p + suf + ": " + pf.summary;
      }
      return false;
    }
  }
  return true;
}

bool gugu_services::check_active_slot_reboot_safe_cached(std::string* out_warning) const {
  std::lock_guard<std::mutex> lk(mu_);
  if (out_warning && !home_avb_safe_) *out_warning = home_avb_warning_;
  return home_avb_safe_;
}

void gugu_services::refresh_avb_status() {
  const std::string suf = active_slot_suffix();
  const std::string vbm = resolve_block("vbmeta", suf);
  std::vector<gui2_pages::gugu_avb_part_row> rows;
  bool reboot_safe = true;
  std::string reboot_warn;
  for (const char* p : kAvbParts) {
    gui2_pages::gugu_avb_part_row row;
    row.name = std::string(p) + suf;
    std::string blk = resolve_block(p, suf);
    if (blk.empty()) {
      row.badge = "N/A";
      row.detail = "Partition not present";
      row.warning = true;
    } else if (std::string(p) == "vbmeta" || std::string(p) == "vbmeta_system") {
      auto info = gugu_avb::inspect_image(blk);
      row.safe = info.has_avb && info.is_aosp_testkey;
      row.badge = row.safe ? "SIGNED" : (info.has_avb ? "CUSTOM" : "RAW");
      const std::string pk = info.public_key_sha1.size() >= 12
                                 ? info.public_key_sha1.substr(0, 12) + "..."
                                 : info.public_key_sha1;
      row.detail = "key=" + pk + " · flags=" + std::to_string(info.flags) +
                   " · descriptors=" + std::to_string(info.descriptors.size());
    } else {
      auto pf = gugu_avb::preflight_check(blk, p, vbm, blk);
      row.safe = (pf.verdict == gugu_avb::PreflightVerdict::SAFE_GREEN);
      row.warning = (pf.verdict == gugu_avb::PreflightVerdict::NEEDS_SIGN_CHAINED ||
                     pf.verdict == gugu_avb::PreflightVerdict::NEEDS_SIGN_NONCHAINED);
      row.badge = row.safe ? "SAFE" : (row.warning ? "SIGN" : "RISK");
      row.detail = pf.summary;
      if (!row.safe && reboot_safe &&
          (std::string(p) == "boot" || std::string(p) == "init_boot" ||
           std::string(p) == "vendor_boot" || std::string(p) == "dtbo")) {
        reboot_safe = false;
        reboot_warn = std::string("AVB RED-STATE RISK on ") + p + suf + ": " + pf.summary;
      }
    }
    rows.push_back(std::move(row));
  }
  auto arb = gugu_avb::inspect_arb(suf, kBlockDir);
  std::lock_guard<std::mutex> lk(mu_);
  avb_rows_ = std::move(rows);
  avb_abl_compatible_ = arb.abl.is_legacy_aosp_compatible;
  avb_abl_summary_ = arb.abl.summary;
  avb_arb_summary_ = arb.summary;
  avb_a17_layout_ = arb.a17_358_vbmeta_system_layout;
  home_avb_safe_ = reboot_safe;
  home_avb_warning_ = std::move(reboot_warn);
  avb_loaded_ = true;
}

bool gugu_services::avb_loaded() const {
  std::lock_guard<std::mutex> lk(mu_);
  return avb_loaded_;
}

void gugu_services::start_refresh_avb_async(bool force) {
  if (!force && avb_loaded()) return;
  schedule_bg_tasks(kBgAvb);
}

void gugu_services::start_migrate_a17_vbmeta() {
  if (busy_.exchange(true)) return;
  join_worker();
  worker_ = std::thread([this]() {
    const std::string suf = active_slot_suffix();
    const std::string vbs = resolve_block("vbmeta_system", suf);
    const std::string vbm = resolve_block("vbmeta", suf);
    const std::string ib = resolve_block("init_boot", suf);
    mkdir("/tmp/gugu_avb_work", 0755);
    std::string out_vbs = "/tmp/gugu_avb_work/vbmeta_system_a17.img";
    std::string out_vbm = "/tmp/gugu_avb_work/vbmeta_a17.img";
    std::string msg;
    bool ok = false;
    if (vbs.empty() || vbm.empty() || ib.empty()) {
      msg = "未找到当前槽位的 vbmeta / vbmeta_system / init_boot 分区";
    } else {
      auto mr = gugu_avb::migrate_init_boot_from_vbmeta_system(vbs, out_vbs, vbm, out_vbm, ib);
      if (mr.ok && copy_raw_file(out_vbs, vbs) && copy_raw_file(out_vbm, vbm)) {
        ok = true;
        msg = mr.message;
      } else {
        msg = mr.message.empty() ? "写入迁移后的 vbmeta/vbmeta_system 失败" : mr.message;
      }
    }
    {
      std::lock_guard<std::mutex> lk(mu_);
      avb_banner_err_ = !ok;
      avb_banner_ = msg;
    }
    refresh_avb_status();
    home_dirty_.store(true);
    busy_.store(false);
    dirty_.store(true);
  });
}

void gugu_services::start_arb_sync_resign() {
  if (busy_.exchange(true)) return;
  join_worker();
  worker_ = std::thread([this]() {
    // Strictly read-only ARB audit: NEVER raise boot's rollback index to match vbmeta_system's
    // newer timestamp, because QCOM RPMB permanently ratchets up rollback slot 3 and would
    // cause older kernels / switch zips to Red-State!
    refresh_avb_status();
    {
      std::lock_guard<std::mutex> lk(mu_);
      avb_banner_err_ = false;
      avb_banner_ = "已完成只读防回滚索引检测（为防 RPMB 槽位永久抬高导致旧内核爆红，本功能仅做安全检测，不修改分区回滚值）";
    }
    busy_.store(false);
    dirty_.store(true);
  });
}

std::string gugu_services::avb_abl_summary(bool* compatible) const {
  std::lock_guard<std::mutex> lk(mu_);
  if (compatible) *compatible = avb_abl_compatible_;
  return avb_abl_summary_;
}

std::string gugu_services::avb_arb_summary() const {
  std::lock_guard<std::mutex> lk(mu_);
  return avb_arb_summary_;
}

bool gugu_services::avb_a17_layout_detected() const {
  std::lock_guard<std::mutex> lk(mu_);
  return avb_a17_layout_;
}

void gugu_services::start_sign_partition(size_t index, bool chained_mode) {
  if (busy_.exchange(true)) return;
  join_worker();
  worker_ = std::thread([this, index, chained_mode]() {
    if (index < std::size(kAvbParts)) {
      std::string part = kAvbParts[index];
      const std::string suf = active_slot_suffix();
      std::string blk = resolve_block(part, suf);
      std::string signed_img, signed_vbm, err;
      bool ok = false;
      if (!blk.empty() && part != "vbmeta" && part != "vbmeta_system") {
        mkdir("/tmp/gugu_avb_work", 0755);
        std::string tmp_in = "/tmp/gugu_avb_work/" + part + "_in.img";
        if (copy_raw_file(blk, tmp_in) &&
            sign_image_for_flash(tmp_in, "/" + part, chained_mode, &signed_img, &signed_vbm,
                                 &err)) {
          ok = copy_raw_file(signed_img, blk) && flash_vbmeta_if_updated(signed_vbm, &err);
        }
      } else {
        err = "Select boot / init_boot / vendor_boot / dtbo / recovery to sign";
      }
      {
        std::lock_guard<std::mutex> lk(mu_);
        avb_banner_err_ = !ok;
        avb_banner_ = ok ? ("Signed & synced " + part + suf + " -> SAFE_GREEN") : err;
      }
      refresh_avb_status();
    }
    busy_.store(false);
    dirty_.store(true);
  });
}

void gugu_services::start_manual_avb_sign(const gugu_manual_avb_request& req) {
  if (busy_.exchange(true)) return;
  join_worker();
  worker_ = std::thread([this, req]() {
    static constexpr const char* kAllParts[8] = {
        "boot",     "init_boot", "vendor_boot",   "dtbo",
        "recovery", "vbmeta",    "vbmeta_system", "vbmeta_vendor",
    };
    static constexpr const char* kSchemeTags[4] = {"chained", "nonchained", "aosp", "custom"};
    static constexpr const char* kSchemeZh[4] = {"链式签名", "非链签名", "AOSP标准", "自定义"};

    const int pidx = std::clamp(req.part_idx, 0, 7);
    const int sc = std::clamp(req.scheme, 0, 3);
    const std::string part = kAllParts[pidx];
    const std::string suf = active_slot_suffix();
    const bool is_vbm_self = (pidx >= 5);

    auto finish = [&](bool ok, const std::string& msg) {
      {
        std::lock_guard<std::mutex> lk(mu_);
        avb_banner_err_ = !ok;
        avb_banner_ = msg;
      }
      if (ok && req.flash_to_device) {
        refresh_avb_status();
        home_dirty_.store(true);
      }
      busy_.store(false);
      dirty_.store(true);
    };

    mkdir("/tmp/gugu_avb_manual", 0755);
    std::string src_path;
    if (req.use_device_part) {
      const std::string blk = resolve_block(part, suf);
      if (blk.empty()) {
        finish(false, "未找到本机当前槽位分区：" + part + suf);
        return;
      }
      src_path = "/tmp/gugu_avb_manual/" + part + "_dev_src.img";
      if (!copy_raw_file(blk, src_path)) {
        finish(false, "读取本机分区失败：" + blk);
        return;
      }
    } else {
      if (req.target_img_path.empty() || access(req.target_img_path.c_str(), R_OK) != 0) {
        finish(false, "请先选择待签名的 " + part + " 镜像文件（或打开「直接使用本机分区」）");
        return;
      }
      src_path = req.target_img_path;
    }

    const std::string key_pem = (sc == 3) ? req.custom_key_pem : "";
    if (!key_pem.empty() && access(key_pem.c_str(), R_OK) != 0) {
      finish(false, "无法读取自定义私钥文件：" + key_pem);
      return;
    }
    const int flags_override = (sc == 3 && req.custom_disable_verity) ? 2 : 0;

    char tsbuf[32] = {};
    time_t now = time(nullptr);
    struct tm tmv {};
    localtime_r(&now, &tmv);
    strftime(tsbuf, sizeof(tsbuf), "%Y%m%d_%H%M%S", &tmv);

    auto make_export_dir = [&]() -> std::string {
      std::string root = "/sdcard/Download/gugu";
      if (access("/sdcard", W_OK) == 0) {
        mkdir("/sdcard/Download", 0775);
        mkdir(root.c_str(), 0775);
      } else {
        root = "/tmp/gugu";
        mkdir(root.c_str(), 0775);
      }
      std::string dir = root + "/AVB_" + part + "_" + kSchemeTags[sc] + "_" + tsbuf;
      mkdir(dir.c_str(), 0775);
      return dir;
    };

    const std::string out_signed = "/tmp/gugu_avb_manual/" + part + "_signed.img";
    const std::string out_vbm = "/tmp/gugu_avb_manual/vbmeta_signed.img";
    unlink(out_signed.c_str());
    unlink(out_vbm.c_str());

    if (is_vbm_self) {
      auto res = gugu_avb::resign_vbmeta(src_path, out_signed, key_pem, flags_override, -1);
      if (!res.ok) {
        finish(false, "重签 " + part + " 失败：" + res.message);
        return;
      }
      auto chk = gugu_avb::inspect_image(out_signed);
      if (!chk.has_avb || !chk.sig_verified) {
        finish(false, "重签后自校验失败：" + part);
        return;
      }
      const std::string kshort =
          res.public_key_sha1.size() >= 8 ? res.public_key_sha1.substr(0, 8) : res.public_key_sha1;
      const std::string dir = make_export_dir();
      const std::string exp_img = dir + "/" + part + "_signed.img";
      if (!copy_raw_file(out_signed, exp_img)) {
        finish(false, "导出签名镜像失败：" + exp_img);
        return;
      }
      {
        std::lock_guard<std::mutex> lk(mu_);
        last_signed_ = gugu_signed_artifact{};
        last_signed_.valid = true;
        last_signed_.partition = part;
        last_signed_.slot = suf;
        last_signed_.scheme_desc = std::string(kSchemeZh[sc]) + " · flags=" +
                                   std::to_string(flags_override);
        last_signed_.verify_detail = "SIG OK (key=" + kshort + ")";
        last_signed_.out_dir = dir;
        last_signed_.signed_part_path = exp_img;
      }
      finish(true, "[签名完成] " + part + "_signed.img (" + kSchemeZh[sc] + " · key=" + kshort +
                       ")\n已输出至：" + dir);
      return;
    }

    // Partition image (boot / init_boot / vendor_boot / dtbo / recovery)
    std::string vbm_src;
    if (req.use_device_vbmeta) {
      vbm_src = resolve_block("vbmeta", suf);
      if (vbm_src.empty()) {
        finish(false, "未找到本机 vbmeta" + suf + "，请取消勾选并自选外部 vbmeta.img");
        return;
      }
    } else {
      if (req.vbmeta_img_path.empty() || access(req.vbmeta_img_path.c_str(), R_OK) != 0) {
        finish(false, "请先选择外部 vbmeta.img（或勾选「vbmeta 使用本机当前分区」）");
        return;
      }
      vbm_src = req.vbmeta_img_path;
    }

    bool use_chained = false;
    if (sc == 0) {
      use_chained = true;
    } else if (sc == 1) {
      use_chained = false;
    } else if (sc == 2) {
      // AOSP Standard: preserve vbmeta's existing chain/hash topology automatically
      auto vinfo = gugu_avb::inspect_image(vbm_src);
      bool vbm_chains_it = false;
      bool vbm_hashes_it = false;
      for (const auto& d : vinfo.descriptors) {
        if (d.tag == 4 && d.partition_name == part) vbm_chains_it = true;
        if (d.tag == 2 && d.partition_name == part) vbm_hashes_it = true;
      }
      if (vbm_chains_it)
        use_chained = true;
      else if (vbm_hashes_it)
        use_chained = false;
      else
        use_chained = (part == "boot" || part == "recovery");
    } else {
      use_chained = req.custom_chained;
    }

    bool already_chained_same_key = false;
    if (use_chained && key_pem.empty() && flags_override == 0) {
      auto vinfo = gugu_avb::inspect_image(vbm_src);
      for (const auto& d : vinfo.descriptors) {
        if (d.tag == 4 && d.partition_name == part &&
            d.public_key_sha1 == "2597c218aae470a130f61162feaae70afd97f011") {
          already_chained_same_key = true;
          break;
        }
      }
    }

    gugu_avb::SignOptions sopts;
    sopts.mode = use_chained ? gugu_avb::SignMode::CHAINED : gugu_avb::SignMode::NON_CHAINED;
    sopts.partition_name = part;
    sopts.key_pem_path = key_pem;
    sopts.ref_image_path = resolve_block(part, suf);
    if (!already_chained_same_key) {
      sopts.vbmeta_in_path = vbm_src;
      sopts.vbmeta_out_path = out_vbm;
    }
    sopts.flags_override = flags_override;

    auto res = gugu_avb::sign_image(src_path, out_signed, sopts);
    if (!res.ok) {
      finish(false, "签名失败 (" + part + ")：" + res.message);
      return;
    }

    std::string final_vbm = res.vbmeta_updated ? out_vbm : vbm_src;
    std::string mig_vbs;
    if (part == "init_boot" && req.use_device_vbmeta && sc != 3) {
      const std::string vbs_blk = resolve_block("vbmeta_system", suf);
      if (!vbs_blk.empty() && gugu_avb::vbmeta_system_owns_init_boot(vbs_blk)) {
        std::string tmp_vbs = "/tmp/gugu_avb_manual/vbmeta_system_migrated.img";
        std::string tmp_vbm = "/tmp/gugu_avb_manual/vbmeta_migrated.img";
        auto mr = gugu_avb::migrate_init_boot_from_vbmeta_system(vbs_blk, tmp_vbs, vbm_src,
                                                                 tmp_vbm, out_signed, key_pem);
        if (mr.ok) {
          mig_vbs = tmp_vbs;
          final_vbm = tmp_vbm;
          res.vbmeta_updated = true;
        }
      }
    }

    std::string verify_detail;
    if (!gugu_avb::verify_parent_child(final_vbm, out_signed, part, &verify_detail)) {
      finish(false, "签名后 AVB 双向校验未通过（已拦截）：" + verify_detail);
      return;
    }

    const std::string mode_desc = std::string(kSchemeZh[sc]) + "/" +
                                  (use_chained ? "链式" : "非链");
    const std::string dir = make_export_dir();
    const std::string exp_part = dir + "/" + part + "_signed.img";
    std::string exp_vbm;
    std::string exp_vbs;
    bool ok = copy_raw_file(out_signed, exp_part);
    std::string extra;
    if (ok && res.vbmeta_updated) {
      exp_vbm = dir + "/vbmeta_signed.img";
      ok = copy_raw_file(final_vbm, exp_vbm);
      extra = " + vbmeta_signed.img";
    }
    if (ok && !mig_vbs.empty()) {
      exp_vbs = dir + "/vbmeta_system_migrated.img";
      copy_raw_file(mig_vbs, exp_vbs);
      extra += " + vbmeta_system";
    }
    if (!ok) {
      finish(false, "导出签名镜像失败：" + dir);
      return;
    }
    {
      std::lock_guard<std::mutex> lk(mu_);
      last_signed_ = gugu_signed_artifact{};
      last_signed_.valid = true;
      last_signed_.partition = part;
      last_signed_.slot = suf;
      last_signed_.scheme_desc = mode_desc;
      last_signed_.verify_detail = verify_detail;
      last_signed_.out_dir = dir;
      last_signed_.signed_part_path = exp_part;
      last_signed_.signed_vbmeta_path = exp_vbm;
      last_signed_.migrated_vbs_path = exp_vbs;
    }
    finish(true, "[签名完成] " + part + "_signed.img" + extra + " (" + mode_desc + " · " +
                     verify_detail + ")\n已输出至：" + dir);
  });
}

gugu_signed_artifact gugu_services::last_signed_artifact() const {
  std::lock_guard<std::mutex> lk(mu_);
  return last_signed_;
}

void gugu_services::start_flash_last_signed() {
  if (busy_.exchange(true)) return;
  join_worker();
  gugu_signed_artifact art;
  {
    std::lock_guard<std::mutex> lk(mu_);
    art = last_signed_;
  }
  worker_ = std::thread([this, art]() {
    auto finish = [&](bool ok, const std::string& msg) {
      {
        std::lock_guard<std::mutex> lk(mu_);
        avb_banner_err_ = !ok;
        avb_banner_ = msg;
      }
      if (ok) {
        refresh_avb_status();
        home_dirty_.store(true);
      }
      busy_.store(false);
      dirty_.store(true);
    };

    if (!art.valid || art.signed_part_path.empty() ||
        access(art.signed_part_path.c_str(), R_OK) != 0) {
      finish(false, "未找到可刷入的已签名镜像，请先执行签名");
      return;
    }
    const std::string suf = active_slot_suffix();
    const std::string live_vbm = resolve_block("vbmeta", suf);
    const bool is_vbm_self = (art.partition == "vbmeta" || art.partition == "vbmeta_system" ||
                              art.partition == "vbmeta_vendor");
    if (is_vbm_self) {
      auto chk = gugu_avb::inspect_image(art.signed_part_path);
      if (!chk.has_avb || !chk.sig_verified) {
        finish(false, "刷前复检失败：vbmeta 签名异常（已拦截）");
        return;
      }
      if (art.partition == "vbmeta" && !live_vbm.empty()) {
        std::string terr;
        if (!vbmeta_preserves_tb322fc_chains(live_vbm, art.signed_part_path, &terr)) {
          finish(false, "刷前拓扑拦截防爆红：" + terr);
          return;
        }
      }
    } else {
      const std::string vbm_ref = !art.signed_vbmeta_path.empty() ? art.signed_vbmeta_path : live_vbm;
      if (!art.signed_vbmeta_path.empty() && !live_vbm.empty()) {
        std::string terr;
        if (!vbmeta_preserves_tb322fc_chains(live_vbm, art.signed_vbmeta_path, &terr)) {
          finish(false, "刷前拓扑拦截防爆红：" + terr);
          return;
        }
      }
      std::string detail;
      if (!vbm_ref.empty() &&
          !gugu_avb::verify_parent_child(vbm_ref, art.signed_part_path, art.partition, &detail)) {
        finish(false, "刷前 AVB 复检未通过（已拦截防爆红）：" + detail);
        return;
      }
    }

    // Auto-backup original live partition + vbmeta before writing a single byte!
    const std::string dst_blk = resolve_block(art.partition, suf);
    if (dst_blk.empty()) {
      finish(false, "未找到目标分区块设备：" + art.partition + suf);
      return;
    }
    if (access("/sdcard", W_OK) == 0) {
      char ts[32] = {};
      time_t now = time(nullptr);
      struct tm tmv {};
      localtime_r(&now, &tmv);
      strftime(ts, sizeof(ts), "%Y%m%d_%H%M%S", &tmv);
      mkdir("/sdcard/Download", 0775);
      mkdir("/sdcard/Download/gugu", 0775);
      std::string bdir = std::string("/sdcard/Download/gugu/AutoBackup_") + ts;
      mkdir(bdir.c_str(), 0775);
      copy_raw_file(dst_blk, bdir + "/" + art.partition + suf + "_orig.img");
      if (!live_vbm.empty() && !is_vbm_self)
        copy_raw_file(live_vbm, bdir + "/vbmeta" + suf + "_orig.img");
    }

    if (!flash_file_verified(art.signed_part_path, dst_blk)) {
      finish(false, "写入目标分区或回读校验失败：" + art.partition + suf);
      return;
    }
    std::string extra;
    if (!art.signed_vbmeta_path.empty()) {
      if (live_vbm.empty() || !flash_file_verified(art.signed_vbmeta_path, live_vbm)) {
        finish(false, "写入同步后的 vbmeta" + suf + " 或回读校验失败");
        return;
      }
      extra += " + vbmeta" + suf;
    }
    if (!art.migrated_vbs_path.empty()) {
      const std::string vbs_blk = resolve_block("vbmeta_system", suf);
      if (!vbs_blk.empty() && flash_file_verified(art.migrated_vbs_path, vbs_blk)) {
        extra += " + vbmeta_system" + suf;
      }
    }
    finish(true, "[已安全刷入并回读校验通过] " + art.partition + suf + extra + " (" +
                     art.scheme_desc + " · " + art.verify_detail + ")");
  });
}

void gugu_services::start_resign_all_risky(bool chained_mode) {
  if (busy_.exchange(true)) return;
  join_worker();
  worker_ = std::thread([this, chained_mode]() {
    const std::string suf = active_slot_suffix();
    const std::string vbm = resolve_block("vbmeta", suf);
    int fixed = 0;
    std::string last_err;
    mkdir("/tmp/gugu_avb_work", 0755);
    for (const char* p : {"boot", "init_boot", "vendor_boot", "dtbo", "recovery"}) {
      std::string blk = resolve_block(p, suf);
      if (blk.empty()) continue;
      auto pf = gugu_avb::preflight_check(blk, p, vbm, blk);
      if (pf.verdict == gugu_avb::PreflightVerdict::SAFE_GREEN) continue;
      std::string tmp_in = std::string("/tmp/gugu_avb_work/") + p + "_in.img";
      std::string signed_img, signed_vbm, err;
      // Strictly follow live vbmeta topology (boot/recovery = Chained, init_boot/vendor_boot/dtbo = Non-chained)
      const bool use_chain = resolve_safe_chained_for_vbmeta(vbm, p, chained_mode);
      if (copy_raw_file(blk, tmp_in) &&
          sign_image_for_flash(tmp_in, std::string("/") + p, use_chain, &signed_img, &signed_vbm,
                               &err)) {
        std::string terr;
        if (!signed_vbm.empty() && !vbmeta_preserves_tb322fc_chains(vbm, signed_vbm, &terr)) {
          last_err = "拓扑拦截防爆红：" + terr;
        } else if (flash_file_verified(signed_img, blk) &&
                   (signed_vbm.empty() || flash_file_verified(signed_vbm, vbm))) {
          ++fixed;
        } else {
          last_err = std::string("写入或回读校验失败：") + p + suf;
        }
      } else {
        last_err = err;
      }
    }
    {
      std::lock_guard<std::mutex> lk(mu_);
      avb_banner_err_ = !last_err.empty();
      avb_banner_ = last_err.empty()
                        ? (fixed > 0 ? ("Fixed & signed " + std::to_string(fixed) + " partition(s)")
                                     : "All protected partitions are already SAFE_GREEN")
                        : last_err;
    }
    refresh_avb_status();
    home_dirty_.store(true);
    busy_.store(false);
    dirty_.store(true);
  });
}

std::vector<gui2_pages::gugu_avb_part_row> gugu_services::avb_rows() const {
  std::lock_guard<std::mutex> lk(mu_);
  return avb_rows_;
}

std::string gugu_services::avb_banner(bool* is_err) const {
  std::lock_guard<std::mutex> lk(mu_);
  if (is_err) *is_err = avb_banner_err_;
  return avb_banner_;
}

std::vector<gui2_pages::gugu_patch_repo_row> gugu_services::patch_repos() const {
  std::lock_guard<std::mutex> lk(mu_);
  return patch_repos_;
}

std::string gugu_services::detected_kmi() const {
  // O(1) memory cache — NEVER synchronously reads 96 MiB boot_a on UI thread!
  if (!prewarm_started_.load()) {
    const_cast<gugu_services*>(this)->start_home_prewarm_async();
  }
  std::lock_guard<std::mutex> lk(mu_);
  return kmi_cache_;
}

void gugu_services::push_patch_log(const std::string& line) {
  std::lock_guard<std::mutex> lk(mu_);
  patch_logs_.push_back(line);
  if (patch_logs_.size() > 64) patch_logs_.erase(patch_logs_.begin());
  dirty_.store(true);
}

void gugu_services::start_check_latest(int repo_idx, int mirror_idx) {
  if (busy_.exchange(true)) return;
  join_worker();
  worker_ = std::thread([this, repo_idx, mirror_idx]() {
    auto id = static_cast<gugu_patcher::RepoId>(
        std::clamp(repo_idx, 0, static_cast<int>(gugu_patcher::RepoId::COUNT) - 1));
    auto mir = mirror_idx == 1   ? gugu_http::MirrorMode::GH_PROXY_ORG
               : mirror_idx == 2 ? gugu_http::MirrorMode::GHFAST_TOP
                                 : gugu_http::MirrorMode::DIRECT;
    push_patch_log("Querying latest release for " +
                   std::string(gugu_patcher::get_repo_entry(id).github_slug) + "...");
    auto rel = gugu_patcher::fetch_latest_release(id, mir);
    {
      std::lock_guard<std::mutex> lk(mu_);
      if (rel.ok) {
        if (static_cast<size_t>(repo_idx) < patch_repos_.size()) {
          patch_repos_[repo_idx].latest_tag = rel.tag_name;
        }
        patch_status_err_ = false;
        patch_status_ = rel.repo_slug + " -> " + rel.tag_name + " (" +
                        std::to_string(rel.assets.size()) + " assets)";
        patch_logs_.push_back("Latest: " + rel.tag_name + " (" + rel.published_at + ")");
      } else {
        patch_status_err_ = true;
        patch_status_ = rel.error;
        patch_logs_.push_back("ERR: " + rel.error);
      }
    }
    busy_.store(false);
    dirty_.store(true);
  });
}

void gugu_services::start_patch_and_sign(int repo_idx, int mirror_idx, bool chained_mode,
                                         const std::string& custom_source_image) {
  if (busy_.exchange(true)) return;
  join_worker();
  worker_ = std::thread([this, repo_idx, mirror_idx, chained_mode, custom_source_image]() {
    gugu_patcher::PatchRequest req;
    req.repo = static_cast<gugu_patcher::RepoId>(
        std::clamp(repo_idx, 0, static_cast<int>(gugu_patcher::RepoId::COUNT) - 1));
    req.mirror = mirror_idx == 1   ? gugu_http::MirrorMode::GH_PROXY_ORG
                 : mirror_idx == 2 ? gugu_http::MirrorMode::GHFAST_TOP
                                   : gugu_http::MirrorMode::DIRECT;
    req.sign_mode = chained_mode ? gugu_avb::SignMode::CHAINED : gugu_avb::SignMode::NON_CHAINED;
    req.slot_suffix = active_slot_suffix();
    req.custom_source_image = custom_source_image;
    req.dry_run_no_flash = !custom_source_image.empty();
    req.auto_sign = true;
    req.log_cb = [this](const std::string& line) { push_patch_log(line); };

    auto res = gugu_patcher::run_patch_and_sign(req);
    {
      std::lock_guard<std::mutex> lk(mu_);
      patch_status_err_ = !res.ok;
      patch_status_ = res.message;
      patch_logs_.push_back(res.message);
    }
    busy_.store(false);
    dirty_.store(true);
  });
}

std::string gugu_services::patch_status(bool* is_err) const {
  std::lock_guard<std::mutex> lk(mu_);
  if (is_err) *is_err = patch_status_err_;
  return patch_status_;
}

std::vector<std::string> gugu_services::patch_logs() const {
  std::lock_guard<std::mutex> lk(mu_);
  return patch_logs_;
}

void gugu_services::refresh_sn_status() {
  auto rep = gugu_sn::inspect_device();
  auto baks = gugu_sn::list_backups();
  std::lock_guard<std::mutex> lk(mu_);
  sn_health_code_ = static_cast<int>(rep.health);
  sn_health_summary_ = rep.summary;
  sn_devinfo_gsn_ = rep.devinfo.gsn;
  sn_persist_gsn_ = rep.persist.gsn;
  sn_persist_healthy_ = rep.persist.partition_healthy;
  sn_psn_ = !rep.devinfo.psn.empty() ? rep.devinfo.psn : rep.persist.psn;
  sn_model_sku_ = rep.devinfo.model + (rep.devinfo.sku.empty() ? "" : " · " + rep.devinfo.sku);
  sn_backup_count_ = baks.size();
  if (!baks.empty()) {
    sn_latest_backup_path_ = baks.front().full_path;
    sn_latest_backup_name_ = baks.front().dir_name;
  } else {
    sn_latest_backup_path_.clear();
    sn_latest_backup_name_.clear();
  }
  home_sn_ok_ = (rep.health == gugu_sn::SnHealth::INTACT);
  if (!rep.devinfo.gsn.empty()) {
    home_sn_pill_ = "SN: " + rep.devinfo.gsn;
  } else if (!rep.persist.gsn.empty()) {
    home_sn_pill_ = "SN: " + rep.persist.gsn;
  } else {
    home_sn_pill_ = "SN: --";
  }
  sn_loaded_ = true;
}

bool gugu_services::sn_loaded() const {
  std::lock_guard<std::mutex> lk(mu_);
  return sn_loaded_;
}

void gugu_services::start_refresh_sn_async(bool force) {
  if (!force && sn_loaded()) return;
  schedule_bg_tasks(kBgSn);
}

void gugu_services::start_sn_backup() {
  if (busy_.exchange(true)) return;
  join_worker();
  worker_ = std::thread([this]() {
    auto res = gugu_sn::backup_device_sn("/sdcard/Gugu-YARP/sn_backup", true);
    {
      std::lock_guard<std::mutex> lk(mu_);
      sn_banner_err_ = !res.ok;
      sn_banner_ = res.message;
    }
    refresh_sn_status();
    home_dirty_.store(true);
    busy_.store(false);
    dirty_.store(true);
  });
}

void gugu_services::start_sn_restore_latest() {
  if (busy_.exchange(true)) return;
  join_worker();
  worker_ = std::thread([this]() {
    std::string target;
    {
      std::lock_guard<std::mutex> lk(mu_);
      target = sn_latest_backup_path_;
    }
    if (target.empty()) {
      std::lock_guard<std::mutex> lk(mu_);
      sn_banner_err_ = true;
      sn_banner_ = "No SN backup found under /sdcard/Gugu-YARP/sn_backup";
    } else {
      auto res = gugu_sn::restore_device_sn(target, false);
      std::lock_guard<std::mutex> lk(mu_);
      sn_banner_err_ = !res.ok;
      sn_banner_ = res.message;
    }
    refresh_sn_status();
    home_dirty_.store(true);
    busy_.store(false);
    dirty_.store(true);
  });
}

void gugu_services::start_sn_generate(int edition, int gen_mode, const std::string& custom_sn,
                                      bool apply_device) {
  if (busy_.exchange(true)) return;
  join_worker();
  worker_ = std::thread([this, edition, gen_mode, custom_sn, apply_device]() {
    gugu_sn::GenerateRequest req;
    req.edition = (edition == 1) ? gugu_sn::SnEdition::UNICORN : gugu_sn::SnEdition::NORMAL;
    req.gen_mode =
        (gen_mode == 1) ? gugu_sn::SnGenMode::CUSTOM_HA6 : gugu_sn::SnGenMode::RANDOM_HA6;
    req.custom_sn = custom_sn;
    req.apply_to_device = apply_device;
    auto res = gugu_sn::generate_and_rescue(req);
    {
      std::lock_guard<std::mutex> lk(mu_);
      sn_banner_err_ = !res.ok;
      sn_banner_ = res.message;
    }
    refresh_sn_status();
    home_dirty_.store(true);
    busy_.store(false);
    dirty_.store(true);
  });
}

void gugu_services::fill_sn_page(gui2_pages::gugu_sn_page_options* out) const {
  std::lock_guard<std::mutex> lk(mu_);
  out->loading = !sn_loaded_;
  out->health_code = sn_health_code_;
  out->health_summary = sn_health_summary_;
  out->devinfo_gsn = sn_devinfo_gsn_;
  out->persist_gsn = sn_persist_gsn_;
  out->persist_healthy = sn_persist_healthy_;
  out->psn = sn_psn_;
  out->model_sku = sn_model_sku_;
  out->latest_backup_name = sn_latest_backup_name_;
  out->backup_count = sn_backup_count_;
  out->status_banner = sn_banner_;
  out->status_is_error = sn_banner_err_;
  out->busy = busy_.load();
}

void gugu_services::refresh_modules() {
  std::vector<gui2_pages::gugu_module_item> list;
  const char* root = "/data/adb/modules";
  DIR* dir = opendir(root);
  if (dir) {
    while (struct dirent* ent = readdir(dir)) {
      if (ent->d_name[0] == '.') continue;
      std::string mdir = std::string(root) + "/" + ent->d_name;
      struct stat st{};
      if (stat(mdir.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) continue;
      gui2_pages::gugu_module_item item;
      item.id = ent->d_name;
      item.disabled = (access((mdir + "/disable").c_str(), F_OK) == 0);
      std::ifstream pf(mdir + "/module.prop");
      std::string line;
      while (std::getline(pf, line)) {
        if (line.rfind("name=", 0) == 0) item.name = line.substr(5);
        else if (line.rfind("version=", 0) == 0) item.version = line.substr(8);
        else if (line.rfind("author=", 0) == 0) item.author = line.substr(7);
      }
      list.push_back(std::move(item));
    }
    closedir(dir);
  }
  std::sort(list.begin(), list.end(),
            [](const auto& a, const auto& b) { return a.id < b.id; });
  std::lock_guard<std::mutex> lk(mu_);
  modules_ = std::move(list);
}

void gugu_services::start_refresh_modules_async() {
  schedule_bg_tasks(kBgModules);
}

std::vector<gui2_pages::gugu_module_item> gugu_services::modules() const {
  std::lock_guard<std::mutex> lk(mu_);
  return modules_;
}

void gugu_services::toggle_module(size_t index, bool enable) {
  std::string id;
  {
    std::lock_guard<std::mutex> lk(mu_);
    if (index >= modules_.size()) return;
    id = modules_[index].id;
    modules_[index].disabled = !enable;
    modules_banner_ = (enable ? "Enabled: " : "Disabled: ") + id;
  }
  std::string flag = "/data/adb/modules/" + id + "/disable";
  if (enable) {
    unlink(flag.c_str());
  } else {
    int fd = open(flag.c_str(), O_CREAT | O_WRONLY, 0644);
    if (fd >= 0) close(fd);
  }
}

void gugu_services::disable_all_modules() {
  int count = 0;
  {
    std::lock_guard<std::mutex> lk(mu_);
    for (auto& m : modules_) {
      std::string flag = "/data/adb/modules/" + m.id + "/disable";
      int fd = open(flag.c_str(), O_CREAT | O_WRONLY, 0644);
      if (fd >= 0) close(fd);
      m.disabled = true;
      ++count;
    }
    modules_banner_ = "Disabled all " + std::to_string(count) + " module(s) (Anti-Bootloop Safe)";
  }
}

std::string gugu_services::modules_banner() const {
  std::lock_guard<std::mutex> lk(mu_);
  return modules_banner_;
}

void gugu_services::push_edl_log(const std::string& line) {
  std::lock_guard<std::mutex> lk(mu_);
  edl_logs_.push_back(line);
  if (edl_logs_.size() > 64) edl_logs_.erase(edl_logs_.begin());
  dirty_.store(true);
}

void gugu_services::push_pack_log(const std::string& line) {
  std::lock_guard<std::mutex> lk(mu_);
  pack_logs_.push_back(line);
  if (pack_logs_.size() > 64) pack_logs_.erase(pack_logs_.begin());
  dirty_.store(true);
}

void gugu_services::refresh_edl_packages() {
  auto pkgs = gugu_edl::scan_9008_packages();
  std::vector<gui2_pages::gugu_edl_pkg_row> rows;
  for (const auto& p : pkgs) {
    gui2_pages::gugu_edl_pkg_row r;
    r.name = p.display_name;
    r.path = p.source_path;
    r.summary = "XML: " + std::to_string(p.xml_files.size()) + " · 核心分区: " +
                std::to_string(p.core_count) + " (" +
                std::to_string(p.total_core_bytes / (1024 * 1024)) + " MiB) · 底层固件: " +
                std::to_string(p.firmware_count) + " · 已保护跳过: " +
                std::to_string(p.skipped_protected);
    rows.push_back(std::move(r));
  }
  std::lock_guard<std::mutex> lk(mu_);
  edl_pkgs_ = std::move(rows);
  edl_loaded_ = true;
}

bool gugu_services::edl_loaded() const {
  std::lock_guard<std::mutex> lk(mu_);
  return edl_loaded_;
}

void gugu_services::start_refresh_edl_async(bool force) {
  if (!force && edl_loaded()) return;
  {
    std::lock_guard<std::mutex> lk(mu_);
    edl_banner_err_ = false;
    edl_banner_ = "正在后台扫描存储中的 9008 目录与压缩包 (.zip/.7z/.tar.gz)...";
  }
  schedule_bg_tasks(kBgEdl);
}

bool gugu_services::is_edl_9008_file(const std::string& path) const {
  auto pos = path.find_last_of('/');
  std::string base = (pos == std::string::npos) ? path : path.substr(pos + 1);
  std::string low = base;
  std::transform(low.begin(), low.end(), low.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (low.find("rawprogram") != std::string::npos && low.size() >= 4 &&
      low.substr(low.size() - 4) == ".xml") {
    return true;
  }
  struct stat st {};
  if (stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
    auto pkg = gugu_edl::inspect_package(path);
    return pkg.valid;
  }
  if (stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode) &&
      gugu_edl::is_supported_archive_ext(path)) {
    auto pkg = gugu_edl::inspect_package(path);
    return pkg.valid;
  }
  return false;
}

bool gugu_services::select_custom_edl_path(const std::string& path, int* out_index) {
  std::string target = path;
  struct stat st {};
  if (stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode) &&
      !gugu_edl::is_supported_archive_ext(path)) {
    auto slash = path.find_last_of('/');
    if (slash != std::string::npos) target = path.substr(0, slash);
  }
  auto pkg = gugu_edl::inspect_package(target);
  if (!pkg.valid) {
    std::lock_guard<std::mutex> lk(mu_);
    edl_banner_err_ = true;
    edl_banner_ = "所选目标不是有效 9008 包：" + (pkg.error.empty() ? target : pkg.error);
    return false;
  }
  gui2_pages::gugu_edl_pkg_row row;
  row.name = pkg.display_name + " (自选)";
  row.path = pkg.source_path;
  row.summary = "XML: " + std::to_string(pkg.xml_files.size()) + " · 核心分区: " +
                std::to_string(pkg.core_count) + " (" +
                std::to_string(pkg.total_core_bytes / (1024 * 1024)) + " MiB) · 底层固件: " +
                std::to_string(pkg.firmware_count) + " · 已保护跳过: " +
                std::to_string(pkg.skipped_protected);
  std::lock_guard<std::mutex> lk(mu_);
  for (size_t i = 0; i < edl_pkgs_.size(); ++i) {
    if (edl_pkgs_[i].path == row.path) {
      edl_pkgs_[i] = row;
      edl_banner_err_ = false;
      edl_banner_ = "已加载自选 9008 包：" + pkg.display_name;
      if (out_index) *out_index = static_cast<int>(i);
      return true;
    }
  }
  edl_pkgs_.insert(edl_pkgs_.begin(), std::move(row));
  edl_banner_err_ = false;
  edl_banner_ = "已加载自选 9008 包：" + pkg.display_name;
  if (out_index) *out_index = 0;
  return true;
}

std::vector<gui2_pages::gugu_edl_pkg_row> gugu_services::edl_packages() const {
  std::lock_guard<std::mutex> lk(mu_);
  return edl_pkgs_;
}

void gugu_services::start_edl_convert(int pkg_idx, bool include_fw, bool include_rec,
                                      bool replace_rec_gugu, bool both_slots, bool auto_avb,
                                      bool chained_mode) {
  if (busy_.exchange(true)) return;
  join_worker();
  std::string src_path;
  {
    std::lock_guard<std::mutex> lk(mu_);
    if (pkg_idx >= 0 && static_cast<size_t>(pkg_idx) < edl_pkgs_.size()) {
      src_path = edl_pkgs_[pkg_idx].path;
    }
    edl_logs_.clear();
  }
  worker_ = std::thread([this, src_path, include_fw, include_rec, replace_rec_gugu, both_slots,
                         auto_avb, chained_mode]() {
    if (src_path.empty()) {
      std::lock_guard<std::mutex> lk(mu_);
      edl_banner_err_ = true;
      edl_banner_ = "未选择 9008 线刷包目录（请放置到 /sdcard/Download/ 后点击扫描）";
    } else {
      gugu_edl::ConvertOptions opts;
      opts.include_firmware = include_fw;
      opts.include_recovery = include_rec;
      opts.replace_rec_with_gugu = replace_rec_gugu;
      opts.slot_suffix = active_slot_suffix();
      opts.block_dir = kBlockDir;
      opts.flash_both_slots = both_slots;
      opts.auto_avb_sign = auto_avb;
      opts.sign_mode = chained_mode ? gugu_avb::SignMode::CHAINED : gugu_avb::SignMode::NON_CHAINED;
      opts.log_cb = [this](const std::string& line) { push_edl_log(line); };
      auto res = gugu_edl::convert_to_flashable_zip(src_path, opts);
      std::lock_guard<std::mutex> lk(mu_);
      edl_banner_err_ = !res.ok;
      edl_banner_ = res.message;
    }
    busy_.store(false);
    dirty_.store(true);
  });
}

void gugu_services::start_edl_direct_flash(int pkg_idx, bool include_fw, bool protect_keep_rec,
                                           bool auto_reflash_gugu, bool both_slots, bool auto_avb,
                                           bool chained_mode) {
  if (busy_.exchange(true)) return;
  join_worker();
  std::string src_path;
  {
    std::lock_guard<std::mutex> lk(mu_);
    if (pkg_idx >= 0 && static_cast<size_t>(pkg_idx) < edl_pkgs_.size()) {
      src_path = edl_pkgs_[pkg_idx].path;
    }
    edl_logs_.clear();
  }
  worker_ = std::thread([this, src_path, include_fw, protect_keep_rec, auto_reflash_gugu,
                         both_slots, auto_avb, chained_mode]() {
    if (src_path.empty()) {
      std::lock_guard<std::mutex> lk(mu_);
      edl_banner_err_ = true;
      edl_banner_ = "未选择 9008 线刷包目录";
    } else {
      gugu_edl::DirectFlashOptions opts;
      opts.include_firmware = include_fw;
      opts.include_recovery = !protect_keep_rec;
      opts.protect_keep_gugu_rec = protect_keep_rec;
      opts.auto_reflash_gugu_after = auto_reflash_gugu;
      opts.flash_both_slots = both_slots;
      opts.auto_avb_sign = auto_avb;
      opts.sign_mode = chained_mode ? gugu_avb::SignMode::CHAINED : gugu_avb::SignMode::NON_CHAINED;
      opts.slot_suffix = active_slot_suffix();
      opts.block_dir = kBlockDir;
      opts.log_cb = [this](const std::string& line) { push_edl_log(line); };
      auto res = gugu_edl::direct_flash_9008(src_path, opts);
      std::lock_guard<std::mutex> lk(mu_);
      edl_banner_err_ = !res.ok;
      edl_banner_ = res.message;
    }
    busy_.store(false);
    dirty_.store(true);
  });
}

void gugu_services::start_pack_partitions(const std::vector<std::string>& partitions,
                                          const std::string& tag, bool both_slots,
                                          bool auto_fix_avb, bool chained_mode) {
  if (busy_.exchange(true)) return;
  join_worker();
  {
    std::lock_guard<std::mutex> lk(mu_);
    pack_logs_.clear();
    pack_avb_warnings_.clear();
  }
  worker_ = std::thread([this, partitions, tag, both_slots, auto_fix_avb, chained_mode]() {
    if (partitions.empty()) {
      std::lock_guard<std::mutex> lk(mu_);
      pack_banner_err_ = true;
      pack_banner_ = "请至少勾选一个分区后再制作卡刷包";
    } else {
      mkdir("/sdcard/Gugu-YARP", 0755);
      mkdir("/sdcard/Gugu-YARP/packed", 0755);
      time_t now = time(nullptr);
      struct tm lt {};
      localtime_r(&now, &lt);
      char ts[32];
      std::snprintf(ts, sizeof(ts), "%04d%02d%02d_%02d%02d%02d", lt.tm_year + 1900, lt.tm_mon + 1,
                    lt.tm_mday, lt.tm_hour, lt.tm_min, lt.tm_sec);
      gugu_edl::PackPartsOptions opts;
      opts.partitions = partitions;
      opts.slot_suffix = active_slot_suffix();
      opts.block_dir = kBlockDir;
      opts.flash_both_slots = both_slots;
      opts.verify_avb = true;
      opts.auto_fix_avb_sign = auto_fix_avb;
      opts.sign_mode = chained_mode ? gugu_avb::SignMode::CHAINED : gugu_avb::SignMode::NON_CHAINED;
      opts.output_zip_path = std::string("/sdcard/Gugu-YARP/packed/GuguPack_") +
                             (tag.empty() ? "custom" : tag) + "_" + ts + ".zip";
      opts.log_cb = [this](const std::string& line) { push_pack_log(line); };
      auto res = gugu_edl::pack_device_partitions_to_zip(opts);
      std::lock_guard<std::mutex> lk(mu_);
      pack_avb_warnings_ = res.avb_warnings;
      pack_banner_err_ = !res.ok || res.avb_warning_count > 0;
      pack_banner_ = res.message;
    }
    busy_.store(false);
    dirty_.store(true);
  });
}

void gugu_services::start_pack_preset(int preset_id, bool both_slots, bool auto_fix_avb,
                                      bool chained_mode) {
  switch (preset_id) {
    case 0:
      start_pack_partitions({"boot"}, "boot_kernel", both_slots, auto_fix_avb, chained_mode);
      break;
    case 1:
      start_pack_partitions({"init_boot", "vbmeta"}, "initboot_vbmeta", both_slots, auto_fix_avb,
                            chained_mode);
      break;
    case 2:
      start_pack_partitions({"boot", "init_boot", "vendor_boot", "dtbo", "vbmeta"},
                            "full_boot_5parts", both_slots, auto_fix_avb, chained_mode);
      break;
    case 3:
      start_pack_partitions({"recovery"}, "recovery_only", both_slots, auto_fix_avb, chained_mode);
      break;
    default:
      start_pack_partitions({"boot"}, "boot_kernel", both_slots, auto_fix_avb, chained_mode);
      break;
  }
}

std::string gugu_services::pack_banner(bool* is_err) const {
  std::lock_guard<std::mutex> lk(mu_);
  if (is_err) *is_err = pack_banner_err_;
  return pack_banner_;
}

std::vector<std::string> gugu_services::pack_avb_warnings() const {
  std::lock_guard<std::mutex> lk(mu_);
  return pack_avb_warnings_;
}

std::vector<std::string> gugu_services::pack_logs() const {
  std::lock_guard<std::mutex> lk(mu_);
  return pack_logs_;
}

std::string gugu_services::edl_banner(bool* is_err) const {
  std::lock_guard<std::mutex> lk(mu_);
  if (is_err) *is_err = edl_banner_err_;
  return edl_banner_;
}

std::vector<std::string> gugu_services::edl_logs() const {
  std::lock_guard<std::mutex> lk(mu_);
  return edl_logs_;
}

namespace {

int64_t batt_mono_ms() {
  struct timespec ts {};
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return static_cast<int64_t>(ts.tv_sec) * 1000LL + ts.tv_nsec / 1000000LL;
}

bool read_sysfs_token(const char* path, std::string* out) {
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) return false;
  char buf[128];
  ssize_t n = read(fd, buf, sizeof(buf) - 1);
  close(fd);
  if (n <= 0) return false;
  buf[n] = '\0';
  std::string s(buf);
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n'))
    s.erase(s.begin());
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n'))
    s.pop_back();
  if (s.empty()) return false;
  if (out) *out = s;
  return true;
}

bool read_sysfs_int(const char* path, int* out) {
  std::string tok;
  if (!read_sysfs_token(path, &tok)) return false;
  char* end = nullptr;
  long v = std::strtol(tok.c_str(), &end, 10);
  if (end == tok.c_str() || (end != nullptr && *end != '\0')) return false;
  if (out) *out = static_cast<int>(v);
  return true;
}

bool is_leap_year(int y) { return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0); }

int days_in_month(int y, int m) {
  static constexpr int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (m < 1 || m > 12) return 0;
  return (m == 2 && is_leap_year(y)) ? 29 : kDays[m - 1];
}

int64_t civil_days(int y, int m, int d) {
  y -= (m <= 2) ? 1 : 0;
  int era = (y >= 0 ? y : y - 399) / 400;
  int yoe = y - era * 400;
  int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return static_cast<int64_t>(era) * 146097LL + doe - 719468LL;
}

bool parse_factory_date(int raw, std::string* fmt_out, int64_t* days_out) {
  // Official Lenovo ADSP 0x6004c460 rule: YYMMDD decimal, year >= 2024, valid Gregorian calendar date
  if (raw < 240101 || raw > 991231) return false;
  int year = 2000 + (raw / 10000);
  int month = (raw / 100) % 100;
  int day = raw % 100;
  if (year <= 2023 || month < 1 || month > 12) return false;
  if (day < 1 || day > days_in_month(year, month)) return false;
  if (fmt_out) {
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d [%06d]", year, month, day, raw);
    *fmt_out = buf;
  }
  if (days_out) *days_out = civil_days(year, month, day);
  return true;
}

int normalize_mv(int raw) {
  if (raw <= 0) return raw;
  return raw > 100000 ? (raw / 1000) : raw;
}

bool is_valid_manu(const std::string& m) {
  return !m.empty() && m != "FAIL" && m != "-1" && m != "0";
}

std::string fmt_manu(const std::string& m) {
  if (m.empty() || m == "FAIL" || m == "-1") return "读取失败";
  if (m == "0") return "0（未知/无效）";
  return "厂商代码 " + m;
}

std::string translate_batt_status(const std::string& s) {
  if (s == "Charging") return "充电中";
  if (s == "Discharging") return "放电中";
  if (s == "Full") return "已充满";
  if (s == "Not charging") return "未充电";
  return s.empty() ? "未知" : s;
}

}  // namespace

void gugu_services::start_battery_read() {
  if (busy_.exchange(true)) return;
  join_worker();
  worker_ = std::thread([this]() {
    // 0. If ADSP remoteproc0 is still offline in Recovery, boot it on-demand so /sys/class/power_supply/battery
    //    and /sys/class/qcom-battery/* appear cleanly!
    if (access("/sys/class/power_supply/battery/capacity", R_OK) != 0) {
      std::string rstate;
      if (read_sysfs_token("/sys/class/remoteproc/remoteproc0/state", &rstate) &&
          rstate == "offline") {
        int rfd = open("/sys/class/remoteproc/remoteproc0/state", O_WRONLY | O_CLOEXEC);
        if (rfd >= 0) {
          if (write(rfd, "start\n", 6) > 0) {}
          close(rfd);
          for (int w = 0; w < 25; ++w) {
            if (access("/sys/class/qcom-battery/fg1_produce_date", R_OK) == 0 &&
                access("/sys/class/power_supply/battery/capacity", R_OK) == 0) {
              break;
            }
            usleep(100 * 1000);
          }
        }
      }
    }

    // 1. Safe general battery telemetry from /sys/class/power_supply/battery (ZERO Unseal!)
    int cap = -1, temp_t = -999, volt_raw = -1, curr_raw = 0, cycles = -1;
    int chg_full = -1, chg_design = -1, soh_sys = -1, usb = -1;
    std::string st_str, health_str, tech_str;
    read_sysfs_int("/sys/class/power_supply/battery/capacity", &cap);
    read_sysfs_int("/sys/class/power_supply/battery/temp", &temp_t);
    read_sysfs_int("/sys/class/power_supply/battery/voltage_now", &volt_raw);
    read_sysfs_int("/sys/class/power_supply/battery/current_now", &curr_raw);
    read_sysfs_int("/sys/class/power_supply/battery/cycle_count", &cycles);
    read_sysfs_int("/sys/class/power_supply/battery/charge_full", &chg_full);
    read_sysfs_int("/sys/class/power_supply/battery/charge_full_design", &chg_design);
    read_sysfs_int("/sys/class/qcom-battery/soh", &soh_sys);
    read_sysfs_int("/sys/class/power_supply/usb/online", &usb);
    read_sysfs_token("/sys/class/power_supply/battery/status", &st_str);
    read_sysfs_token("/sys/class/power_supply/battery/health", &health_str);
    read_sysfs_token("/sys/class/power_supply/battery/technology", &tech_str);

    // 2. Dual-cell voltages & manufacturer IDs (read-only)
    int v1_raw = -1, v2_raw = -1;
    std::string m1 = "FAIL", m2 = "FAIL";
    read_sysfs_int("/sys/class/qcom-battery/fg1_voltage", &v1_raw);
    read_sysfs_int("/sys/class/qcom-battery/fg2_voltage", &v2_raw);
    read_sysfs_token("/sys/class/qcom-battery/battery1_manufacturer", &m1);
    read_sysfs_token("/sys/class/qcom-battery/battery2_manufacturer", &m2);
    const int mv1 = normalize_mv(v1_raw);
    const int mv2 = normalize_mv(v2_raw);

    // 3. MM8013 DataFlash 0xF2 produce dates — strictly cached per boot + 300ms spacing + 30s failure cooldown!
    int d1 = -1, d2 = -1;
    bool from_cache = false;
    bool cooldown_hit = false;
    {
      std::lock_guard<std::mutex> lk(mu_);
      if (batt_date_cached_) {
        d1 = batt_cached_d1_;
        d2 = batt_cached_d2_;
        from_cache = true;
      } else {
        int64_t now = batt_mono_ms();
        if (batt_last_try_ms_ > 0 && now - batt_last_try_ms_ < 30000) {
          cooldown_hit = true;
        } else {
          batt_last_try_ms_ = now;
        }
      }
    }
    if (!from_cache && !cooldown_hit) {
      bool ok1 = read_sysfs_int("/sys/class/qcom-battery/fg1_produce_date", &d1);
      if (!ok1) d1 = -1;
      // Let FG1 complete Seal (0x0020) + 100ms ADSP settle cleanly before touching FG2
      usleep(300 * 1000);
      bool ok2 = read_sysfs_int("/sys/class/qcom-battery/fg2_produce_date", &d2);
      if (!ok2) d2 = -1;
      if (ok1 && ok2) {
        std::lock_guard<std::mutex> lk(mu_);
        batt_cached_d1_ = d1;
        batt_cached_d2_ = d2;
        batt_date_cached_ = true;
      }
    }

    // Evaluate against exact Lenovo ADSP (0x6004c790) & ZUXOS AP rules
    std::string fmt1, fmt2;
    int64_t day1 = 0, day2 = 0;
    bool d1_valid = parse_factory_date(d1, &fmt1, &day1);
    bool d2_valid = parse_factory_date(d2, &fmt2, &day2);
    if (!d1_valid) fmt1 = (d1 < 0) ? "读取失败" : ("非法值 (" + std::to_string(d1) + ")");
    if (!d2_valid) fmt2 = (d2 < 0) ? "读取失败" : ("非法值 (" + std::to_string(d2) + ")");

    int64_t day_diff = (d1_valid && d2_valid) ? std::llabs(day1 - day2) : -1;
    bool diff_adsp_ok = (day_diff >= 0 && day_diff <= 366);
    bool diff_ap_ok = (day_diff >= 0 && day_diff <= 365);
    bool manu_ok = is_valid_manu(m1) && is_valid_manu(m2) && (m1 == m2);
    bool volt_ok = (mv1 >= 3000 && mv2 >= 3000);

    int sev = 3;
    std::string headline, summary;
    if (cooldown_hit) {
      sev = 3;
      headline = "冷却保护中（30 秒内请勿重复触碰电量计）";
      summary = "上次 0xF2 读取未成功，为防止高频解锁电量计已启用 30 秒冷却，请稍后再试。";
    } else if (d1 < 0 || d2 < 0) {
      sev = 3;
      headline = "节点读取失败（未判定熔断）";
      summary = "未能读取 /sys/class/qcom-battery/fg{1,2}_produce_date（可能 Recovery 未加载高通电量计节点），常规电池参数已显示。";
    } else if (!d1_valid || !d2_valid || !diff_adsp_ok) {
      sev = 2;
      headline = "异常 · 符合原厂 STATE=3 熔断条件";
      summary = "双电芯生产日期非法或跨度超 366 天：FG1=" + fmt1 + " / FG2=" + fmt2;
    } else if (!manu_ok) {
      sev = 2;
      headline = "异常 · 符合原厂 STATE=2 厂商不一致熔断条件";
      summary = "FG1 与 FG2 电芯厂商不一致：" + m1 + " vs " + m2;
    } else if (!diff_ap_ok || !volt_ok) {
      sev = 1;
      headline = "警告 · 存在临界日期差或电芯电压偏低";
      summary = "FG1 " + fmt1 + " / FG2 " + fmt2 + "（差 " + std::to_string(day_diff) + " 天）";
    } else {
      sev = 0;
      headline = "正常 · 未触发原厂熔断条件";
      summary = "FG1 " + fmt1 + " / FG2 " + fmt2 + "（差 " + std::to_string(day_diff) +
                " 天）· 双电芯日期、厂商与电压均通过原厂判定";
    }

    // Format telemetry strings
    int full_mah = (chg_full > 100000) ? (chg_full / 1000) : chg_full;
    int design_mah = (chg_design > 100000) ? (chg_design / 1000) : chg_design;
    char buf[96];
    std::string soh_s = "不可用";
    if (soh_sys > 0 && soh_sys <= 105) {
      soh_s = std::to_string(soh_sys) + "% (电量计 SOH)";
    } else if (full_mah > 0 && design_mah > 0) {
      double pct = 100.0 * static_cast<double>(full_mah) / static_cast<double>(design_mah);
      std::snprintf(buf, sizeof(buf), "%.1f%%", pct);
      soh_s = buf;
    }
    std::string cap_s = (cap >= 0 ? (std::to_string(cap) + "%") : "--") + " · " +
                        translate_batt_status(st_str);
    std::string mah_s = (full_mah > 0 ? std::to_string(full_mah) : "--") + " / " +
                        (design_mah > 0 ? std::to_string(design_mah) : "--") + " mAh";
    std::string cyc_s = (cycles >= 0) ? (std::to_string(cycles) + " 次") : "节点不可用";
    std::string tmp_s = "--";
    if (temp_t > -500) {
      std::snprintf(buf, sizeof(buf), "%.1f °C", temp_t / 10.0);
      tmp_s = buf;
    }
    int v_mv = normalize_mv(volt_raw);
    std::string v_s = (v_mv > 0) ? (std::to_string(v_mv) + " mV") : "--";
    int c_ma = (std::abs(curr_raw) > 50000) ? (curr_raw / 1000) : curr_raw;
    std::string c_s = std::to_string(c_ma) + " mA";
    std::string sh_s = (health_str.empty() ? "未知" : health_str) + " · " +
                       (tech_str.empty() ? "Li-ion" : tech_str) +
                       (usb == 1 ? " · 已插电 (1.5s 轮询)"
                                 : (usb == 0 ? " · 未插电 (5s 低频安全)" : ""));

    std::string diff_s =
        (day_diff >= 0)
            ? ("相差 " + std::to_string(day_diff) + " 天" +
               (diff_ap_ok ? "（ADSP <=366 / ZUXOS <=365 通过）"
                           : (diff_adsp_ok ? "（临界：ADSP 通过，ZUXOS >365 弹窗）"
                                           : "（超限 >366 天 -> STATE=3 熔断）")))
            : "无法计算（存在非法或不可读日期）";
    std::string manu_s = "FG1 " + fmt_manu(m1) + " / FG2 " + fmt_manu(m2) +
                         (manu_ok ? "（一致）" : "（异常）");
    std::string cv_s = "FG1 " + (mv1 > 0 ? (std::to_string(mv1) + " mV") : "不可读") + " / FG2 " +
                       (mv2 > 0 ? (std::to_string(mv2) + " mV") : "不可读");

    std::string audit;
    audit += std::string(d1_valid && d2_valid ? "[通过] " : "[异常] ") +
             "1. 日期合法性 (ADSP 0x6004c460)：双电芯 0xF2 须为有效 YYMMDD 且年份 >=2024\n";
    audit += std::string(diff_adsp_ok && diff_ap_ok ? "[通过] " : (diff_adsp_ok ? "[临界] " : "[异常] ")) +
             "2. 双电芯日期跨度：ADSP 阈值 <=366 天 / 原厂 ZUXOS 弹窗阈值 <=365 天\n";
    audit += std::string(manu_ok ? "[通过] " : "[异常] ") +
             "3. 双电芯厂商一致性 (ADSP STATE=2)：FG1 与 FG2 厂商 ID 须有效且一致\n";
    audit += std::string(volt_ok ? "[通过] " : "[提示] ") +
             "4. 双电芯在线电压 (AP 复核)：双电芯实时电压须均 >= 3000 mV\n";
    audit += std::string("读取来源：") +
             (from_cache ? "本次开机内存缓存（未二次解锁电量计）"
                         : "本次单次只读查询（成功后已自动缓存至内存）");

    {
      std::lock_guard<std::mutex> lk(mu_);
      batt_has_result_ = true;
      batt_severity_ = sev;
      batt_verdict_headline_ = std::move(headline);
      batt_verdict_summary_ = std::move(summary);
      batt_capacity_text_ = std::move(cap_s);
      batt_soh_text_ = std::move(soh_s);
      batt_cycle_text_ = std::move(cyc_s);
      batt_temp_text_ = std::move(tmp_s);
      batt_voltage_text_ = std::move(v_s);
      batt_current_text_ = std::move(c_s);
      batt_status_health_text_ = std::move(sh_s);
      batt_capacity_mah_text_ = std::move(mah_s);
      batt_fg1_date_text_ = std::move(fmt1);
      batt_fg2_date_text_ = std::move(fmt2);
      batt_day_diff_text_ = std::move(diff_s);
      batt_manu_text_ = std::move(manu_s);
      batt_cell_volt_text_ = std::move(cv_s);
      batt_rule_audit_text_ = std::move(audit);
    }
    busy_.store(false);
    dirty_.store(true);
  });
}

void gugu_services::fill_battery_page(gui2_pages::gugu_battery_page_options* out) const {
  if (!out) return;
  // Safe ZERO-Unseal usb_online precheck only!
  int usb = -1;
  read_sysfs_int("/sys/class/power_supply/usb/online", &usb);
  std::lock_guard<std::mutex> lk(mu_);
  out->busy = busy_.load();
  out->usb_online = usb;
  out->date_cached = batt_date_cached_;
  out->has_result = batt_has_result_;
  out->severity = batt_severity_;
  out->verdict_headline = batt_verdict_headline_;
  out->verdict_summary = batt_verdict_summary_;
  out->capacity_text = batt_capacity_text_;
  out->soh_text = batt_soh_text_;
  out->cycle_text = batt_cycle_text_;
  out->temp_text = batt_temp_text_;
  out->voltage_text = batt_voltage_text_;
  out->current_text = batt_current_text_;
  out->status_health_text = batt_status_health_text_;
  out->capacity_mah_text = batt_capacity_mah_text_;
  out->fg1_date_text = batt_fg1_date_text_;
  out->fg2_date_text = batt_fg2_date_text_;
  out->day_diff_text = batt_day_diff_text_;
  out->manu_text = batt_manu_text_;
  out->cell_volt_text = batt_cell_volt_text_;
  out->rule_audit_text = batt_rule_audit_text_;
}

}  // namespace gui2_backend
