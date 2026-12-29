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

// Strict Input-Image Anti-Mismatch Guard: blocks picking the wrong .img file for a partition
// (e.g. init_boot into boot, boot into dtbo/vendor_boot, vbmeta_system into master vbmeta).
bool validate_source_image_for_partition(const std::string& path, const std::string& part,
                                         std::string* err) {
  int fd = open(path.c_str(), O_RDONLY);
  if (fd < 0) {
    if (err) *err = "无法打开镜像文件：" + path;
    return false;
  }
  uint8_t hdr[16] = {};
  ssize_t n = read(fd, hdr, sizeof(hdr));
  struct stat st {};
  fstat(fd, &st);
  close(fd);
  if (n < 8) {
    if (err) *err = "防错选拦截：所选文件过小或已损坏（" + part + "）";
    return false;
  }
  const uint64_t fsz = static_cast<uint64_t>(st.st_size);
  const bool is_avb0 = (std::memcmp(hdr, "AVB0", 4) == 0);
  const bool is_android = (std::memcmp(hdr, "ANDROID!", 8) == 0);
  const bool is_vndrboot = (std::memcmp(hdr, "VNDRBOOT", 8) == 0);
  const bool is_dtbo = (hdr[0] == 0xD7 && hdr[1] == 0xB7 && hdr[2] == 0xAB && hdr[3] == 0x1E) ||
                       (hdr[0] == 0xD0 && hdr[1] == 0x0D && hdr[2] == 0xFE && hdr[3] == 0xED);

  if (part == "vbmeta" || part == "vbmeta_system" || part == "vbmeta_vendor") {
    if (!is_avb0 || fsz > 1024ULL * 1024ULL) {
      if (err) *err = "防错选拦截：" + part + " 必须是独立 AVB0 校验表文件（所选文件头不匹配）";
      return false;
    }
    auto info = gugu_avb::inspect_image(path);
    if (!info.has_avb || info.is_footer) {
      if (err) *err = "防错选拦截：" + part + " 不是有效的独立 AVB0 校验表";
      return false;
    }
    if (part == "vbmeta") {
      bool has_boot_or_rec = false;
      for (const auto& d : info.descriptors) {
        if ((d.tag == 4 || d.tag == 2) &&
            (d.partition_name == "boot" || d.partition_name == "recovery")) {
          has_boot_or_rec = true;
          break;
        }
      }
      if (!has_boot_or_rec) {
        if (err)
          *err = "防错选拦截：所选主 vbmeta 不含 boot/recovery 描述符（疑似误选了 vbmeta_system 或 vbmeta_vendor）！";
        return false;
      }
    } else if (part == "vbmeta_system") {
      for (const auto& d : info.descriptors) {
        if (d.tag == 4 && (d.partition_name == "boot" || d.partition_name == "recovery")) {
          if (err)
            *err = "防错选拦截：所选 vbmeta_system 含 boot/recovery 链（疑似误选了主 vbmeta）！";
          return false;
        }
      }
    }
    return true;
  }

  if (is_avb0) {
    if (err) *err = "防错选拦截：所选文件是 vbmeta 校验表，不能签入 " + part + " 分区！";
    return false;
  }
  if (part == "boot" || part == "init_boot" || part == "recovery") {
    if (!is_android) {
      if (err) *err = "防错选拦截：" + part + " 镜像缺少 ANDROID! 文件头（疑似选错镜像文件）";
      return false;
    }
  } else if (part == "vendor_boot") {
    if (!is_vndrboot) {
      if (err) *err = "防错选拦截：vendor_boot 镜像缺少 VNDRBOOT 文件头（疑似选错镜像文件）";
      return false;
    }
  } else if (part == "dtbo") {
    if (!is_dtbo) {
      if (err) *err = "防错选拦截：dtbo 镜像缺少 DTBO/FDT 文件头（疑似选错镜像文件）";
      return false;
    }
  }

  const uint64_t limit = gugu_avb::default_y700_partition_size(part);
  if (limit > 0 && fsz > limit) {
    if (err)
      *err = "防错选拦截：所选文件体积 (" + std::to_string(fsz / (1024 * 1024)) +
             " MiB) 超过 " + part + " 分区上限 (" + std::to_string(limit / (1024 * 1024)) +
             " MiB)，疑似选错镜像！";
    return false;
  }

  auto info = gugu_avb::inspect_image(path);
  if (info.has_avb && info.is_footer) {
    for (const auto& d : info.descriptors) {
      if (d.tag == 2 && !d.partition_name.empty() && d.partition_name != part) {
        if (err)
          *err = "防错选拦截：所选文件内置 AVB 分区标记为 「" + d.partition_name +
                 "」，与目标分区 「" + part + "」 不一致，严禁跨分区错签！";
        return false;
      }
    }
  }

  if (is_android && n >= 16) {
    const uint32_t kernel_sz = static_cast<uint32_t>(hdr[8]) |
                               (static_cast<uint32_t>(hdr[9]) << 8) |
                               (static_cast<uint32_t>(hdr[10]) << 16) |
                               (static_cast<uint32_t>(hdr[11]) << 24);
    if (part == "boot" && kernel_sz == 0) {
      if (err)
        *err = "防错选拦截：所选 ANDROID! 镜像 kernel_size=0（无内核，疑似 init_boot/recovery），严禁签入 boot！";
      return false;
    }
    if ((part == "init_boot" || part == "recovery") && kernel_sz > 0) {
      if (err)
        *err = "防错选拦截：所选 ANDROID! 镜像含独立内核（疑似 boot 镜像），严禁签入 " + part + "！";
      return false;
    }
  }
  return true;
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
  for (const char* p : kAvbParts) {
    std::string blk = resolve_block(p, suf);
    if (blk.empty()) continue;
    auto pf = gugu_avb::preflight_check(blk, p, vbm, blk);
    if (pf.verdict != gugu_avb::PreflightVerdict::SAFE_GREEN) {
      if (out_warning) {
        *out_warning = std::string("AVB 爆红风险 (") + p + suf + "): " + pf.summary;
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
  auto arb = gugu_avb::inspect_arb(suf, kBlockDir);

  for (const char* p : kAvbParts) {
    gui2_pages::gugu_avb_part_row row;
    row.name = std::string(p) + suf;
    std::string blk = resolve_block(p, suf);
    if (blk.empty()) {
      row.badge = "N/A";
      row.detail = "未检测到该分区";
      row.warning = true;
    } else {
      auto pf = gugu_avb::preflight_check(blk, p, vbm, blk);
      // Special check: if init_boot isn't in vbmeta because device is on unmodified A17/358
      // vbmeta_system layout, verify init_boot against vbmeta_system so stock A17 shows accurate state!
      if (std::string(p) == "init_boot" && pf.verdict != gugu_avb::PreflightVerdict::SAFE_GREEN &&
          arb.a17_358_vbmeta_system_layout) {
        const std::string vbs = resolve_block("vbmeta_system", suf);
        std::string vdet;
        if (!vbs.empty() && gugu_avb::verify_parent_child(vbs, blk, "init_boot", &vdet)) {
          pf.verdict = gugu_avb::PreflightVerdict::SAFE_GREEN;
          pf.summary = "A17/358 布局：匹配 vbmeta_system (" + vdet + ")";
        }
      }
      row.safe = (pf.verdict == gugu_avb::PreflightVerdict::SAFE_GREEN);
      row.warning = (pf.verdict == gugu_avb::PreflightVerdict::NEEDS_SIGN_CHAINED ||
                     pf.verdict == gugu_avb::PreflightVerdict::NEEDS_SIGN_NONCHAINED);
      row.badge = row.safe ? "SAFE" : (row.warning ? "SIGN" : "RISK");
      row.detail = pf.summary;
      if (!row.safe && reboot_safe) {
        reboot_safe = false;
        reboot_warn = std::string("AVB 爆红风险 (") + p + suf + "): " + pf.summary;
      }
    }
    rows.push_back(std::move(row));
  }
  if (!arb.abl.is_legacy_aosp_compatible && arb.abl.present && reboot_safe) {
    // Warn if newer A17/358 ABL is paired with AOSP testkey vbmeta
    auto vinfo = gugu_avb::inspect_image(vbm);
    if (vinfo.has_avb && vinfo.is_aosp_testkey) {
      reboot_warn = "警告：检测到新版 A17/358 ABL 与 AOSP testkey 共存，请确认 ABL 兼容性！";
    }
  }
  std::lock_guard<std::mutex> lk(mu_);
  avb_rows_ = std::move(rows);
  avb_abl_compatible_ = arb.abl.is_legacy_aosp_compatible;
  avb_abl_summary_ = arb.abl.summary;
  avb_arb_summary_ = arb.summary;
  avb_a17_layout_ = arb.a17_358_vbmeta_system_layout;
  home_avb_safe_ = reboot_safe;
  home_avb_warning_ = std::move(reboot_warn);
  if (!reboot_safe && !home_avb_warning_.empty()) {
    avb_banner_err_ = true;
    avb_banner_ = home_avb_warning_;
  } else if (avb_banner_err_ && avb_banner_.rfind("AVB 爆红风险", 0) == 0) {
    avb_banner_err_ = false;
    avb_banner_.clear();
  }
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
    static constexpr const char* kSchemeZh[4] = {"链式签名", "非链签名", "AOSP标准", "自定义混合"};

    const uint32_t mask = req.part_mask & 0xFFu;
    const std::string suf = active_slot_suffix();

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

    if (mask == 0) {
      finish(false, "请至少选择一个目标分区");
      return;
    }

    std::vector<int> child_indices;
    std::vector<int> extra_vbm_indices;
    for (int i = 0; i <= 4; ++i) {
      if ((mask & (1u << i)) != 0) child_indices.push_back(i);
    }
    for (int i = 6; i <= 7; ++i) {
      if ((mask & (1u << i)) != 0) extra_vbm_indices.push_back(i);
    }
    const bool explicit_vbmeta = (mask & (1u << 5)) != 0;
    const bool need_vbmeta = !child_indices.empty() || explicit_vbmeta;

    int sc = std::clamp(req.scheme, 0, 3);
    if (!gui2_pages::gugu_avb_scheme_enabled(mask, sc)) {
      sc = gui2_pages::gugu_avb_auto_scheme_for_mask(mask);
    }

    mkdir("/tmp/gugu_avb_manual", 0755);

    auto resolve_source = [&](int idx, std::string* out_path, std::string* err) -> bool {
      const std::string part = kAllParts[idx];
      if (req.use_device[idx]) {
        const std::string blk = resolve_block(part, suf);
        if (blk.empty()) {
          *err = "未找到本机当前槽位分区：" + part + suf + "（请取消勾选本机镜像并选择本地文件）";
          return false;
        }
        const std::string tmp_src = "/tmp/gugu_avb_manual/" + part + "_dev_src.img";
        if (!copy_raw_file(blk, tmp_src)) {
          *err = "读取本机分区失败：" + blk;
          return false;
        }
        if (!validate_source_image_for_partition(tmp_src, part, err)) return false;
        *out_path = tmp_src;
        return true;
      }
      if (req.part_imgs[idx].empty() || access(req.part_imgs[idx].c_str(), R_OK) != 0) {
        *err = "请先为 " + part + " 选择本地 .img 文件（或勾选右侧「本机镜像」）";
        return false;
      }
      if (!validate_source_image_for_partition(req.part_imgs[idx], part, err)) return false;
      *out_path = req.part_imgs[idx];
      return true;
    };

    // 1. Validate & stage all input sources upfront before signing anything
    std::array<std::string, 8> src_paths;
    std::string err;
    for (int idx : child_indices) {
      if (!resolve_source(idx, &src_paths[idx], &err)) {
        finish(false, err);
        return;
      }
    }
    for (int idx : extra_vbm_indices) {
      if (!resolve_source(idx, &src_paths[idx], &err)) {
        finish(false, err);
        return;
      }
    }
    std::string orig_vbm;
    std::string cur_vbm;
    bool vbm_dirty = false;
    bool force_resign_vbm = false;
    int vbm_step = 0;
    if (need_vbmeta) {
      if (!resolve_source(5, &src_paths[5], &err)) {
        finish(false, err);
        return;
      }
      orig_vbm = "/tmp/gugu_avb_manual/vbmeta_orig.img";
      if (!copy_raw_file(src_paths[5], orig_vbm)) {
        finish(false, "复制基准 vbmeta 失败");
        return;
      }
      auto vchk = gugu_avb::inspect_image(orig_vbm);
      if (!vchk.has_avb || vchk.is_footer) {
        finish(false, "所选 vbmeta 不是有效的独立 AVB0 校验表");
        return;
      }
      cur_vbm = orig_vbm;
    }

    std::vector<gugu_signed_item> staged;
    std::string mig_vbs_tmp;

    // 2. Re-sign any standalone secondary vbmeta tables (vbmeta_system / vbmeta_vendor)
    for (int idx : extra_vbm_indices) {
      const std::string part = kAllParts[idx];
      const std::string tmp_out = "/tmp/gugu_avb_manual/" + part + "_signed.img";
      unlink(tmp_out.c_str());
      auto res = gugu_avb::resign_vbmeta(src_paths[idx], tmp_out, "", 0, -1);
      if (!res.ok) {
        finish(false, "重签 " + part + " 失败：" + res.message);
        return;
      }
      auto chk = gugu_avb::inspect_image(tmp_out);
      if (!chk.has_avb || !chk.sig_verified) {
        finish(false, "重签后自校验失败：" + part);
        return;
      }
      const std::string kshort =
          res.public_key_sha1.size() >= 8 ? res.public_key_sha1.substr(0, 8) : res.public_key_sha1;
      gugu_signed_item item;
      item.partition = part;
      item.signed_path = tmp_out;
      item.mode_label = "独立表";
      item.verify_detail = "SIG OK (key=" + kshort + ")";
      item.is_vbmeta_table = true;
      staged.push_back(std::move(item));

      if (idx == 6 && need_vbmeta) {
        auto vinfo = gugu_avb::inspect_image(cur_vbm);
        for (const auto& d : vinfo.descriptors) {
          if (d.tag == 4 && d.partition_name == "vbmeta_system" &&
              d.public_key_sha1 != res.public_key_sha1) {
            force_resign_vbm = true;
            break;
          }
        }
      }
    }

    // 3. Sign every selected child partition sequentially, accumulating updates into ONE cur_vbm!
    for (int idx : child_indices) {
      const std::string part = kAllParts[idx];
      const std::string tmp_part_out = "/tmp/gugu_avb_manual/" + part + "_signed.img";
      unlink(tmp_part_out.c_str());

      bool use_chained = false;
      if (sc == 0) {
        use_chained = true;
      } else if (sc == 1) {
        use_chained = false;
      } else {
        // AOSP 标准 (2) or 自定义混合 (3): strictly match cur_vbm's chain/hash topology
        use_chained = resolve_safe_chained_for_vbmeta(cur_vbm, part,
                                                      gui2_pages::gugu_avb_part_is_chained_child(idx));
      }

      bool already_chained_same_key = false;
      if (use_chained) {
        auto vinfo = gugu_avb::inspect_image(cur_vbm);
        for (const auto& d : vinfo.descriptors) {
          if (d.tag == 4 && d.partition_name == part &&
              d.public_key_sha1 == "2597c218aae470a130f61162feaae70afd97f011") {
            already_chained_same_key = true;
            break;
          }
        }
      }

      std::string next_vbm;
      gugu_avb::SignOptions sopts;
      sopts.mode = use_chained ? gugu_avb::SignMode::CHAINED : gugu_avb::SignMode::NON_CHAINED;
      sopts.partition_name = part;
      sopts.ref_image_path = resolve_block(part, suf);
      sopts.flags_override = 0;
      sopts.allow_unsafe_topology_change = false;  // Hard anti-red-state topology lock ALWAYS on!
      if (!already_chained_same_key) {
        next_vbm = "/tmp/gugu_avb_manual/vbmeta_step_" + std::to_string(++vbm_step) + ".img";
        unlink(next_vbm.c_str());
        sopts.vbmeta_in_path = cur_vbm;
        sopts.vbmeta_out_path = next_vbm;
      }

      auto res = gugu_avb::sign_image(src_paths[idx], tmp_part_out, sopts);
      if (!res.ok) {
        finish(false, "签名失败 (" + part + ")：" + res.message);
        return;
      }
      if (res.vbmeta_updated) {
        cur_vbm = next_vbm;
        vbm_dirty = true;
      }

      // Auto-handle ZUX A17 / A16-358 vbmeta_system init_boot migration while preserving cur_vbm!
      if (part == "init_boot" && req.use_device[5]) {
        std::string vbs_in = resolve_block("vbmeta_system", suf);
        for (const auto& s : staged) {
          if (s.partition == "vbmeta_system") {
            vbs_in = s.signed_path;
            break;
          }
        }
        if (!vbs_in.empty() && gugu_avb::vbmeta_system_owns_init_boot(vbs_in)) {
          std::string tmp_vbs = "/tmp/gugu_avb_manual/vbmeta_system_migrated.img";
          std::string mig_vbm =
              "/tmp/gugu_avb_manual/vbmeta_step_" + std::to_string(++vbm_step) + ".img";
          auto mr = gugu_avb::migrate_init_boot_from_vbmeta_system(vbs_in, tmp_vbs, cur_vbm,
                                                                   mig_vbm, tmp_part_out);
          if (mr.ok) {
            cur_vbm = mig_vbm;
            vbm_dirty = true;
            mig_vbs_tmp = tmp_vbs;
            for (auto& s : staged) {
              if (s.partition == "vbmeta_system") {
                s.signed_path = tmp_vbs;
                s.verify_detail = "A17 MIGRATED + SIG OK";
              }
            }
          }
        }
      }

      gugu_signed_item item;
      item.partition = part;
      item.signed_path = tmp_part_out;
      item.mode_label = use_chained ? "链式" : "非链";
      item.is_vbmeta_table = false;
      staged.push_back(std::move(item));
    }

    // 4. If user explicitly checked vbmeta (or chain keys needed re-keying) and cur_vbm wasn't
    //    rewritten yet, explicitly re-sign vbmeta so vbmeta_signed.img is produced cleanly.
    if (need_vbmeta && (explicit_vbmeta || force_resign_vbm) && !vbm_dirty) {
      std::string next_vbm =
          "/tmp/gugu_avb_manual/vbmeta_step_" + std::to_string(++vbm_step) + ".img";
      unlink(next_vbm.c_str());
      auto res = gugu_avb::resign_vbmeta(cur_vbm, next_vbm, "", 0, -1);
      if (!res.ok) {
        finish(false, "重签 vbmeta 失败：" + res.message);
        return;
      }
      cur_vbm = next_vbm;
      vbm_dirty = true;
    }

    // 5. FULL cross-verification pass against the FINAL shared cur_vbm before exporting!
    std::string combined_verify;
    if (need_vbmeta) {
      auto vchk = gugu_avb::inspect_image(cur_vbm);
      if (!vchk.has_avb || vchk.is_footer || !vchk.sig_verified) {
        finish(false, "最终 vbmeta 签名自校验失败（已拦截）");
        return;
      }
      std::string terr;
      if (!vbmeta_preserves_tb322fc_chains(orig_vbm, cur_vbm, &terr)) {
        finish(false, "最终 vbmeta 拓扑防爆红拦截：" + terr);
        return;
      }
      for (auto& item : staged) {
        if (item.is_vbmeta_table) continue;
        std::string vdet;
        if (!gugu_avb::verify_parent_child(cur_vbm, item.signed_path, item.partition, &vdet)) {
          finish(false, "批量交叉验签未通过 (" + item.partition + ")：" + vdet);
          return;
        }
        item.verify_detail = vdet;
      }
      const std::string kshort =
          vchk.public_key_sha1.size() >= 8 ? vchk.public_key_sha1.substr(0, 8) : vchk.public_key_sha1;
      if (child_indices.empty()) {
        combined_verify = "vbmeta SIG OK (key=" + kshort + ")";
      } else if (staged.size() == 1) {
        combined_verify = staged[0].verify_detail;
      } else {
        combined_verify = "全部 " + std::to_string(staged.size()) +
                          " 项与统一 vbmeta 双向交叉验签通过 (key=" + kshort + ")";
      }
    } else if (!staged.empty()) {
      combined_verify = staged.size() == 1 ? staged[0].verify_detail
                                           : ("全部 " + std::to_string(staged.size()) + " 项校验表验签通过");
    }

    // 6. Export ALL verified signed images into ONE dated folder under /sdcard/Download/gugu/
    char tsbuf[32] = {};
    time_t now = time(nullptr);
    struct tm tmv {};
    localtime_r(&now, &tmv);
    strftime(tsbuf, sizeof(tsbuf), "%Y%m%d_%H%M%S", &tmv);

    std::string root = "/sdcard/Download/gugu";
    if (access("/sdcard", W_OK) == 0) {
      mkdir("/sdcard/Download", 0775);
      mkdir(root.c_str(), 0775);
    } else {
      root = "/tmp/gugu";
      mkdir(root.c_str(), 0775);
    }

    const int total_out_parts = static_cast<int>(staged.size()) + (vbm_dirty && staged.empty() ? 1 : 0);
    std::string dir_tag;
    if (staged.size() == 1 && !explicit_vbmeta) {
      dir_tag = staged[0].partition;
    } else if (staged.empty() && vbm_dirty) {
      dir_tag = "vbmeta";
    } else {
      dir_tag = "Multi" + std::to_string(total_out_parts + (vbm_dirty && !staged.empty() ? 1 : 0)) +
                "parts";
    }
    const std::string dir = root + "/AVB_" + dir_tag + "_" + kSchemeTags[sc] + "_" + tsbuf;
    mkdir(dir.c_str(), 0775);

    std::vector<gugu_signed_item> exported_items;
    std::string file_list;
    std::string target_summary;
    bool has_vbs_in_items = false;
    for (const auto& s : staged) {
      const std::string exp_path = dir + "/" + s.partition + "_signed.img";
      if (!copy_raw_file(s.signed_path, exp_path)) {
        finish(false, "导出签名镜像失败：" + exp_path);
        return;
      }
      gugu_signed_item ex = s;
      ex.signed_path = exp_path;
      exported_items.push_back(std::move(ex));
      if (s.partition == "vbmeta_system") has_vbs_in_items = true;
      if (!file_list.empty()) file_list += " + ";
      file_list += s.partition + "_signed.img";
      if (!target_summary.empty()) target_summary += " + ";
      target_summary += s.partition + suf + "(" + s.mode_label + ")";
    }

    std::string exp_vbm;
    if (vbm_dirty) {
      exp_vbm = dir + "/vbmeta_signed.img";
      if (!copy_raw_file(cur_vbm, exp_vbm)) {
        finish(false, "导出 vbmeta_signed.img 失败：" + exp_vbm);
        return;
      }
      if (!file_list.empty()) file_list += " + ";
      file_list += "vbmeta_signed.img";
      if (!target_summary.empty()) target_summary += " + ";
      target_summary += "vbmeta" + suf;
    }

    std::string exp_vbs;
    if (!mig_vbs_tmp.empty() && !has_vbs_in_items) {
      exp_vbs = dir + "/vbmeta_system_migrated.img";
      if (!copy_raw_file(mig_vbs_tmp, exp_vbs)) {
        finish(false, "导出 vbmeta_system_migrated.img 失败：" + exp_vbs);
        return;
      }
      if (!file_list.empty()) file_list += " + ";
      file_list += "vbmeta_system_migrated.img";
      if (!target_summary.empty()) target_summary += " + ";
      target_summary += "vbmeta_system" + suf;
    }

    {
      std::lock_guard<std::mutex> lk(mu_);
      last_signed_ = gugu_signed_artifact{};
      last_signed_.valid = true;
      last_signed_.slot = suf;
      last_signed_.summary_targets = target_summary;
      last_signed_.scheme_desc = kSchemeZh[sc];
      last_signed_.verify_detail = combined_verify;
      last_signed_.out_dir = dir;
      last_signed_.items = std::move(exported_items);
      last_signed_.signed_vbmeta_path = exp_vbm;
      last_signed_.migrated_vbs_path = exp_vbs;
    }
    finish(true, "[签名完成] " + file_list + " (" + kSchemeZh[sc] + " · " + combined_verify +
                     ")\n已输出至：" + dir);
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

    if (!art.valid || (art.items.empty() && art.signed_vbmeta_path.empty())) {
      finish(false, "未找到可刷入的已签名镜像，请先执行签名");
      return;
    }
    const std::string suf = active_slot_suffix();
    const std::string live_vbm = resolve_block("vbmeta", suf);

    // 1. Pre-flash full cryptographic & topology verification BEFORE writing any block!
    if (!art.signed_vbmeta_path.empty()) {
      if (access(art.signed_vbmeta_path.c_str(), R_OK) != 0) {
        finish(false, "找不到已签名文件：" + art.signed_vbmeta_path);
        return;
      }
      auto chk = gugu_avb::inspect_image(art.signed_vbmeta_path);
      if (!chk.has_avb || chk.is_footer || !chk.sig_verified) {
        finish(false, "刷前复检失败：vbmeta_signed.img 签名异常（已拦截）");
        return;
      }
      if (!live_vbm.empty()) {
        std::string terr;
        if (!vbmeta_preserves_tb322fc_chains(live_vbm, art.signed_vbmeta_path, &terr)) {
          finish(false, "刷前拓扑拦截防爆红：" + terr);
          return;
        }
      }
    }

    const std::string vbm_ref =
        !art.signed_vbmeta_path.empty() ? art.signed_vbmeta_path : live_vbm;
    for (const auto& item : art.items) {
      if (access(item.signed_path.c_str(), R_OK) != 0) {
        finish(false, "找不到已签名文件：" + item.signed_path);
        return;
      }
      if (resolve_block(item.partition, suf).empty()) {
        finish(false, "未找到目标分区块设备：" + item.partition + suf);
        return;
      }
      if (item.is_vbmeta_table) {
        auto chk = gugu_avb::inspect_image(item.signed_path);
        if (!chk.has_avb || chk.is_footer || !chk.sig_verified) {
          finish(false, "刷前复检失败：" + item.partition + " 签名异常（已拦截）");
          return;
        }
      } else if (!vbm_ref.empty()) {
        std::string detail;
        if (!gugu_avb::verify_parent_child(vbm_ref, item.signed_path, item.partition, &detail)) {
          finish(false, "刷前 AVB 复检未通过 (" + item.partition + "，已拦截防爆红)：" + detail);
          return;
        }
      }
    }
    if (!art.signed_vbmeta_path.empty() && live_vbm.empty()) {
      finish(false, "未找到本机 vbmeta" + suf + " 块设备");
      return;
    }

    // 2. Auto-backup ALL affected original partitions before writing a single byte!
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
      for (const auto& item : art.items) {
        const std::string blk = resolve_block(item.partition, suf);
        if (!blk.empty()) copy_raw_file(blk, bdir + "/" + item.partition + suf + "_orig.img");
      }
      if (!live_vbm.empty()) copy_raw_file(live_vbm, bdir + "/vbmeta" + suf + "_orig.img");
      if (!art.migrated_vbs_path.empty()) {
        const std::string vbs_blk = resolve_block("vbmeta_system", suf);
        if (!vbs_blk.empty()) copy_raw_file(vbs_blk, bdir + "/vbmeta_system" + suf + "_orig.img");
      }
    }

    // 3. Flash in safe order with byte-for-byte readback: child partitions -> secondary tables -> vbmeta
    std::string flashed_list;
    for (const auto& item : art.items) {
      if (item.is_vbmeta_table) continue;
      const std::string dst_blk = resolve_block(item.partition, suf);
      if (!flash_file_verified(item.signed_path, dst_blk)) {
        finish(false, "写入目标分区或回读校验失败：" + item.partition + suf);
        return;
      }
      if (!flashed_list.empty()) flashed_list += " + ";
      flashed_list += item.partition + suf;
    }
    for (const auto& item : art.items) {
      if (!item.is_vbmeta_table) continue;
      const std::string dst_blk = resolve_block(item.partition, suf);
      if (!flash_file_verified(item.signed_path, dst_blk)) {
        finish(false, "写入校验表分区或回读校验失败：" + item.partition + suf);
        return;
      }
      if (!flashed_list.empty()) flashed_list += " + ";
      flashed_list += item.partition + suf;
    }
    if (!art.migrated_vbs_path.empty()) {
      const std::string vbs_blk = resolve_block("vbmeta_system", suf);
      if (!vbs_blk.empty() && !flash_file_verified(art.migrated_vbs_path, vbs_blk)) {
        finish(false, "写入迁移后的 vbmeta_system" + suf + " 或回读校验失败");
        return;
      }
      if (!flashed_list.empty()) flashed_list += " + ";
      flashed_list += "vbmeta_system" + suf;
    }
    if (!art.signed_vbmeta_path.empty()) {
      if (!flash_file_verified(art.signed_vbmeta_path, live_vbm)) {
        finish(false, "写入同步后的 vbmeta" + suf + " 或回读校验失败");
        return;
      }
      if (!flashed_list.empty()) flashed_list += " + ";
      flashed_list += "vbmeta" + suf;
    }

    finish(true, "[已安全刷入并回读校验通过] " + flashed_list + " (" + art.scheme_desc + " · " +
                     art.verify_detail + ")");
  });
}

void gugu_services::start_resign_all_risky(bool /*chained_mode*/) {
  if (busy_.exchange(true)) return;
  join_worker();
  worker_ = std::thread([this]() {
    const std::string suf = active_slot_suffix();
    const std::string vbm = resolve_block("vbmeta", suf);
    if (vbm.empty()) {
      std::lock_guard<std::mutex> lk(mu_);
      avb_banner_err_ = true;
      avb_banner_ = "未找到当前槽位 vbmeta 分区";
      busy_.store(false);
      dirty_.store(true);
      return;
    }

    mkdir("/tmp/gugu_avb_work", 0755);
    std::string cur_vbm = "/tmp/gugu_avb_work/vbmeta_repair_0.img";
    if (!copy_raw_file(vbm, cur_vbm)) {
      std::lock_guard<std::mutex> lk(mu_);
      avb_banner_err_ = true;
      avb_banner_ = "读取本机 vbmeta 失败";
      busy_.store(false);
      dirty_.store(true);
      return;
    }

    // Check whether vbmeta itself has a broken topology (e.g. boot downgraded to hash,
    // init_boot promoted to loc>3, or flags!=0). If so, restore canonical TB322FC topology!
    auto vbm_pf = gugu_avb::preflight_check(vbm, "vbmeta", vbm, vbm);
    const bool need_topology_repair = (vbm_pf.verdict != gugu_avb::PreflightVerdict::SAFE_GREEN);

    struct FixTarget {
      const char* name;
      bool canonical_chained;
    };
    static constexpr FixTarget kTargets[5] = {
        {"boot", true},
        {"recovery", true},
        {"init_boot", false},
        {"vendor_boot", false},
        {"dtbo", false},
    };

    std::vector<std::pair<std::string, std::string>> to_flash;  // (part, signed_img)
    std::string last_err;
    int vbm_step = 0;
    bool vbm_changed = false;

    for (const auto& t : kTargets) {
      std::string blk = resolve_block(t.name, suf);
      if (blk.empty()) continue;
      auto pf = gugu_avb::preflight_check(blk, t.name, cur_vbm, blk);
      if (pf.verdict == gugu_avb::PreflightVerdict::SAFE_GREEN && !need_topology_repair) continue;

      std::string tmp_in = std::string("/tmp/gugu_avb_work/") + t.name + "_in.img";
      std::string tmp_out = std::string("/tmp/gugu_avb_work/") + t.name + "_signed.img";
      if (!copy_raw_file(blk, tmp_in)) {
        last_err = std::string("读取本机分区失败：") + t.name + suf;
        break;
      }
      if (!validate_source_image_for_partition(tmp_in, t.name, &last_err)) {
        break;
      }
      std::string next_vbm =
          "/tmp/gugu_avb_work/vbmeta_repair_" + std::to_string(++vbm_step) + ".img";
      gugu_avb::SignOptions sopts;
      sopts.mode = t.canonical_chained ? gugu_avb::SignMode::CHAINED
                                       : gugu_avb::SignMode::NON_CHAINED;
      sopts.partition_name = t.name;
      sopts.ref_image_path = blk;
      sopts.flags_override = 0;
      sopts.vbmeta_in_path = cur_vbm;
      sopts.vbmeta_out_path = next_vbm;
      // Allow restoring a previously corrupted vbmeta back TO canonical TB322FC topology only!
      sopts.allow_unsafe_topology_change = need_topology_repair;

      auto res = gugu_avb::sign_image(tmp_in, tmp_out, sopts);
      if (!res.ok) {
        last_err = std::string("修复 ") + t.name + " 失败：" + res.message;
        break;
      }
      if (res.vbmeta_updated) {
        cur_vbm = next_vbm;
        vbm_changed = true;
      }
      to_flash.emplace_back(t.name, tmp_out);
    }

    // If vbmeta was broken (e.g. flags=2) and none of the 5 children triggered a rewrite, resign it.
    if (last_err.empty() && need_topology_repair && !vbm_changed) {
      std::string next_vbm =
          "/tmp/gugu_avb_work/vbmeta_repair_" + std::to_string(++vbm_step) + ".img";
      auto res = gugu_avb::resign_vbmeta(cur_vbm, next_vbm, "", 0, -1);
      if (!res.ok) {
        last_err = "重签主 vbmeta 失败：" + res.message;
      } else {
        cur_vbm = next_vbm;
        vbm_changed = true;
      }
    }

    // Final hard safety gate BEFORE touching any block device: repaired vbmeta MUST pass full
    // TB322FC topology audit AND every staged child must verify against it!
    if (last_err.empty() && (!to_flash.empty() || vbm_changed)) {
      auto final_vpf = gugu_avb::preflight_check(cur_vbm, "vbmeta", cur_vbm, vbm);
      if (final_vpf.verdict != gugu_avb::PreflightVerdict::SAFE_GREEN) {
        last_err = "修复后 vbmeta 未通过 TB322FC 拓扑校验（已拦截不刷盘）：" + final_vpf.summary;
      } else {
        for (const auto& kv : to_flash) {
          std::string det;
          if (!gugu_avb::verify_parent_child(cur_vbm, kv.second, kv.first, &det)) {
            last_err = "修复后交叉验签失败 (" + kv.first + ")：" + det;
            break;
          }
        }
      }
    }

    int fixed = 0;
    if (last_err.empty() && (!to_flash.empty() || vbm_changed)) {
      // Auto-backup all originals to /sdcard/Download/gugu/AutoBackup_... before writing!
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
        copy_raw_file(vbm, bdir + "/vbmeta" + suf + "_orig.img");
        for (const auto& kv : to_flash) {
          std::string blk = resolve_block(kv.first, suf);
          if (!blk.empty()) copy_raw_file(blk, bdir + "/" + kv.first + suf + "_orig.img");
        }
      }

      for (const auto& kv : to_flash) {
        std::string blk = resolve_block(kv.first, suf);
        if (!flash_file_verified(kv.second, blk)) {
          last_err = "写入或回读校验失败：" + kv.first + suf;
          break;
        }
        ++fixed;
      }
      if (last_err.empty() && vbm_changed) {
        if (!flash_file_verified(cur_vbm, vbm)) {
          last_err = "写入修复后的 vbmeta" + suf + " 或回读校验失败";
        } else if (fixed == 0) {
          fixed = 1;
        }
      }
    }

    {
      std::lock_guard<std::mutex> lk(mu_);
      avb_banner_err_ = !last_err.empty();
      avb_banner_ = last_err.empty()
                        ? (fixed > 0 ? ("已安全修复并回读校验通过 " + std::to_string(fixed) + " 个分区")
                                     : "当前槽位全部 7 个受保护分区拓扑与签名均为安全绿标 (SAFE)")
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
    if (res.ok && res.flashed) {
      refresh_avb_status();
      home_dirty_.store(true);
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
    // 0. If ADSP remoteproc is still offline in Recovery, scan remoteproc* for *adsp*
    //    (remoteproc0 on Linux 6.6 AND remoteproc1 on Linux 6.18!) and boot it on-demand.
    if (access("/sys/class/power_supply/battery/capacity", R_OK) != 0) {
      DIR* rdir = opendir("/sys/class/remoteproc");
      if (rdir != nullptr) {
        bool started_adsp = false;
        while (struct dirent* ent = readdir(rdir)) {
          if (std::strncmp(ent->d_name, "remoteproc", 10) != 0) continue;
          std::string base = std::string("/sys/class/remoteproc/") + ent->d_name;
          std::string rname, rstate;
          if (!read_sysfs_token((base + "/name").c_str(), &rname)) continue;
          std::string rlow = rname;
          std::transform(rlow.begin(), rlow.end(), rlow.begin(),
                         [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
          if (rlow.find("adsp") == std::string::npos) continue;
          if (read_sysfs_token((base + "/state").c_str(), &rstate) && rstate == "offline") {
            int rfd = open((base + "/state").c_str(), O_WRONLY | O_CLOEXEC);
            if (rfd >= 0) {
              if (write(rfd, "start\n", 6) > 0) started_adsp = true;
              close(rfd);
            }
          }
        }
        closedir(rdir);
        if (started_adsp) {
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
