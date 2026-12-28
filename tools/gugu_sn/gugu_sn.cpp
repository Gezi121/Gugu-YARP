#include "gugu_sn.h"

#include <dirent.h>
#include <fcntl.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <openssl/sha.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <sstream>

namespace gugu_sn {

namespace {

static constexpr const char* kDevinfoMagic = "ANDROID-BOOT!";
static constexpr const char* kDefaultModel = "TB322FC";
static constexpr const char* kDefaultRegion = "CNXX";
static constexpr const char* kDefaultSw = "TB322FC_CN_OPEN_USER_Q00041.1_W_ZUXOS";
static constexpr const char* kSkuNormal = "TB322FC_SM8750P_16+512";
static constexpr const char* kSkuUnicorn = "TB322FC_SM8750P_16+512_UNICORN";
static constexpr const char* kPsnPrefixNormal = "8SSP69A6R5W7";
static constexpr const char* kPsnPrefixUnicorn = "8SSP69U8N5W7";

void mkdir_p(const std::string& path) {
  std::string cur;
  for (size_t i = 0; i < path.size(); ++i) {
    cur.push_back(path[i]);
    if (path[i] == '/' && cur.size() > 1) mkdir(cur.c_str(), 0755);
  }
  if (!cur.empty()) mkdir(cur.c_str(), 0755);
}

bool read_file_bytes(const std::string& path, std::vector<uint8_t>* out, size_t max_bytes = 0) {
  int fd = open(path.c_str(), O_RDONLY);
  if (fd < 0) return false;
  out->clear();
  uint8_t buf[65536];
  while (true) {
    size_t want = sizeof(buf);
    if (max_bytes > 0 && out->size() + want > max_bytes) want = max_bytes - out->size();
    if (want == 0) break;
    ssize_t n = read(fd, buf, want);
    if (n < 0) {
      close(fd);
      return false;
    }
    if (n == 0) break;
    out->insert(out->end(), buf, buf + n);
  }
  close(fd);
  return !out->empty();
}

bool write_file_bytes(const std::string& path, const uint8_t* data, size_t len, mode_t mode = 0644) {
  int fd = open(path.c_str(), O_CREAT | O_TRUNC | O_WRONLY, mode);
  if (fd < 0) return false;
  size_t done = 0;
  while (done < len) {
    ssize_t w = write(fd, data + done, len - done);
    if (w <= 0) {
      close(fd);
      return false;
    }
    done += static_cast<size_t>(w);
  }
  fsync(fd);
  close(fd);
  return true;
}

bool copy_file_raw(const std::string& src, const std::string& dst) {
  int in_fd = open(src.c_str(), O_RDONLY);
  if (in_fd < 0) return false;
  int out_fd = open(dst.c_str(), O_CREAT | O_TRUNC | O_WRONLY, 0644);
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

std::string sha256_file_hex(const std::string& path) {
  int fd = open(path.c_str(), O_RDONLY);
  if (fd < 0) return "";
  SHA256_CTX ctx;
  SHA256_Init(&ctx);
  uint8_t buf[65536];
  while (true) {
    ssize_t n = read(fd, buf, sizeof(buf));
    if (n <= 0) break;
    SHA256_Update(&ctx, buf, static_cast<size_t>(n));
  }
  close(fd);
  uint8_t digest[SHA256_DIGEST_LENGTH];
  SHA256_Final(digest, &ctx);
  char hex[SHA256_DIGEST_LENGTH * 2 + 1];
  for (int i = 0; i < SHA256_DIGEST_LENGTH; ++i) {
    std::snprintf(hex + i * 2, 3, "%02x", digest[i]);
  }
  return std::string(hex);
}

std::string read_cstr_bounded(const std::vector<uint8_t>& buf, size_t off, size_t max_len) {
  if (off >= buf.size()) return "";
  size_t lim = std::min(buf.size() - off, max_len);
  std::string s;
  for (size_t i = 0; i < lim; ++i) {
    uint8_t c = buf[off + i];
    if (c == 0) break;
    if (c < 0x20 || c > 0x7e) break;
    s.push_back(static_cast<char>(c));
  }
  return s;
}

bool is_valid_gsn_str(const std::string& s) {
  if (s.size() != kDevinfoGsnLen) return false;
  if (s[0] != 'H' || s[1] != 'A') return false;
  for (size_t i = 2; i < s.size(); ++i) {
    unsigned char c = static_cast<unsigned char>(s[i]);
    if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z'))) return false;
  }
  return true;
}

std::string timestamp_tag() {
  std::time_t now = std::time(nullptr);
  std::tm t{};
  localtime_r(&now, &t);
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%04d%02d%02d_%02d%02d%02d", t.tm_year + 1900, t.tm_mon + 1,
                t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec);
  return buf;
}

std::string read_android_prop(const char* name) {
  // Fast zero-fork path for boot serialno from /proc/cmdline
  if (std::strcmp(name, "ro.boot.serialno") == 0) {
    std::ifstream cf("/proc/cmdline");
    std::string line;
    if (std::getline(cf, line)) {
      const std::string key = "androidboot.serialno=";
      size_t pos = line.find(key);
      if (pos != std::string::npos) {
        pos += key.size();
        size_t end = line.find_first_of(" \t\r\n", pos);
        return line.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
      }
    }
  }
  std::string cmd = std::string("getprop ") + name + " 2>/dev/null";
  FILE* p = popen(cmd.c_str(), "r");
  if (!p) return "";
  char buf[128] = {};
  std::string out;
  if (fgets(buf, sizeof(buf), p)) out = buf;
  pclose(p);
  while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == ' ')) {
    out.pop_back();
  }
  return out;
}

bool is_persist_dir_healthy(const std::string& mount_dir) {
  for (const char* sub : {"secnvm", "sensors", "rfs", "data", "hlos_rfs", "bluetooth", "time"}) {
    struct stat st{};
    if (stat((mount_dir + "/" + sub).c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
      return true;
    }
  }
  return false;
}

bool is_ext4_image_valid(const std::string& path) {
  int fd = open(path.c_str(), O_RDONLY);
  if (fd < 0) return false;
  uint8_t magic[2] = {};
  bool ok = (pread(fd, magic, sizeof(magic), 0x438) == 2 && magic[0] == 0x53 && magic[1] == 0xEF);
  close(fd);
  return ok;
}

int run_shell_cmd(const std::string& cmd, std::string* output = nullptr) {
  FILE* p = popen((cmd + " 2>&1").c_str(), "r");
  if (!p) return -1;
  char buf[512];
  while (fgets(buf, sizeof(buf), p)) {
    if (output) *output += buf;
  }
  int st = pclose(p);
  return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

bool parse_devinfo_buf(const std::vector<uint8_t>& buf, DevinfoSnInfo* info) {
  if (buf.size() < kDevinfoSize) return false;
  info->valid_magic = (std::memcmp(buf.data(), kDevinfoMagic, std::strlen(kDevinfoMagic)) == 0);
  info->unlocked_flag = (buf[0x000d] != 0);
  info->gsn = read_cstr_bounded(buf, kDevinfoGsnOffset, kDevinfoGsnLen);
  info->psn = read_cstr_bounded(buf, kDevinfoPsnOffset, kDevinfoPsnLen);
  info->region = read_cstr_bounded(buf, kDevinfoRegionOffset, 10);
  info->sw_version = read_cstr_bounded(buf, kDevinfoSwOffset, 96);
  info->model = read_cstr_bounded(buf, kDevinfoModelOffset, 32);
  info->sku = read_cstr_bounded(buf, kDevinfoSkuOffset, 64);

  std::string sku_l = info->sku;
  std::transform(sku_l.begin(), sku_l.end(), sku_l.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (sku_l.find("unicorn") != std::string::npos ||
      info->psn.rfind(kPsnPrefixUnicorn, 0) == 0) {
    info->detected_edition = SnEdition::UNICORN;
  } else {
    info->detected_edition = SnEdition::NORMAL;
  }
  return true;
}

bool parse_sn_bin_buf(const std::vector<uint8_t>& buf, PersistSnInfo* info) {
  if (buf.size() < 64) return false;
  info->psn = read_cstr_bounded(buf, kPersistPsnOffset, 32);
  info->gsn = read_cstr_bounded(buf, kPersistGsnOffset, 32);
  info->present = !info->gsn.empty() || !info->psn.empty();
  return true;
}

// Parse .sn.bin directly from an ext4 persist.img without needing root mount:
// First tries debugfs if installed, else scans aligned 4096-byte ext4 blocks for the exact 128-byte
// .sn.bin layout (PSN "8SSP..." at +0x00, zeros, GSN "HAXXXXXX" at +0x20, trailing zeros to +0x80).
bool extract_sn_bin_from_persist_img(const std::string& persist_img, std::vector<uint8_t>* out_bin,
                                     size_t* found_img_offset = nullptr) {
  // Fast path 1: scan 4096-byte aligned blocks for exact .sn.bin block signature
  int fd = open(persist_img.c_str(), O_RDONLY);
  if (fd < 0) return false;
  uint8_t blk[4096];
  size_t off = 0;
  bool found = false;
  while (true) {
    ssize_t n = read(fd, blk, sizeof(blk));
    if (n < 128) break;
    // Check .sn.bin pattern: 0x00..0x17 printable PSN (len 16..28), 0x1F == 0,
    // 0x20..0x27 == "HA[0-9A-Z]{6}", 0x28..0x7F == all zeros!
    if (blk[0x20] == 'H' && blk[0x21] == 'A' && blk[0x1f] == 0) {
      std::string gsn(reinterpret_cast<const char*>(blk + 0x20), 8);
      if (is_valid_gsn_str(gsn)) {
        bool tail_zero = true;
        for (size_t i = 0x28; i < 0x80; ++i) {
          if (blk[i] != 0) {
            tail_zero = false;
            break;
          }
        }
        bool psn_ok = true;
        size_t psn_len = 0;
        for (size_t i = 0; i < 32; ++i) {
          if (blk[i] == 0) break;
          if (!std::isalnum(static_cast<unsigned char>(blk[i]))) {
            psn_ok = false;
            break;
          }
          ++psn_len;
        }
        if (tail_zero && psn_ok && psn_len >= 12) {
          out_bin->assign(blk, blk + kPersistSnBinSize);
          if (found_img_offset) *found_img_offset = off;
          found = true;
          break;
        }
      }
    }
    off += static_cast<size_t>(n);
  }
  close(fd);
  if (found) return true;

  // Fallback path 2: use debugfs if present on host/recovery
  std::string tmp_out = "/tmp/gugu_sn_dump_" + std::to_string(getpid()) + ".bin";
  std::string cmd = "debugfs -R 'dump /.sn.bin " + tmp_out + "' '" + persist_img + "' >/dev/null 2>&1";
  if (run_shell_cmd(cmd) == 0 && read_file_bytes(tmp_out, out_bin, kPersistSnBinSize)) {
    unlink(tmp_out.c_str());
    return out_bin->size() >= 64;
  }
  unlink(tmp_out.c_str());
  return false;
}

std::string build_psn_for_edition(SnEdition edition, const std::string& gsn,
                                  const std::string& existing_psn) {
  // If user already has a valid 23-char PSN and isn't switching edition prefix, preserve hardware PSN!
  const char* want_prefix =
      (edition == SnEdition::UNICORN) ? kPsnPrefixUnicorn : kPsnPrefixNormal;
  if (existing_psn.size() == kDevinfoPsnLen && existing_psn.rfind(want_prefix, 0) == 0) {
    return existing_psn;
  }
  // Construct clean 23-byte Lenovo-format PSN: 12-char edition prefix + 8-char GSN + 3-char suffix
  // (Matches exact 23-byte length of "8SSP69A6R5W7HA1255C00KM")
  std::string psn = std::string(want_prefix) + gsn + "0KM";
  psn.resize(kDevinfoPsnLen, '0');
  return psn;
}

void build_sn_bin_payload(const std::string& psn, const std::string& gsn,
                          std::vector<uint8_t>* out) {
  out->assign(kPersistSnBinSize, 0);
  size_t plen = std::min<size_t>(psn.size(), 31);
  size_t glen = std::min<size_t>(gsn.size(), 31);
  std::memcpy(out->data() + kPersistPsnOffset, psn.data(), plen);
  std::memcpy(out->data() + kPersistGsnOffset, gsn.data(), glen);
}

void patch_devinfo_payload(std::vector<uint8_t>* buf, const std::string& gsn,
                           const std::string& psn, SnEdition edition) {
  bool was_valid =
      buf->size() >= kDevinfoSize &&
      std::memcmp(buf->data(), kDevinfoMagic, std::strlen(kDevinfoMagic)) == 0;
  if (!was_valid) {
    buf->assign(kDevinfoSize, 0);
    std::memcpy(buf->data() + kDevinfoMagicOffset, kDevinfoMagic, std::strlen(kDevinfoMagic));
    std::memcpy(buf->data() + kDevinfoRegionOffset, kDefaultRegion, std::strlen(kDefaultRegion));
    std::memcpy(buf->data() + kDevinfoSwOffset, kDefaultSw, std::strlen(kDefaultSw));
    std::memcpy(buf->data() + kDevinfoModelOffset, kDefaultModel, std::strlen(kDefaultModel));
  }
  // Preserve 0x0000..0x0dab untouched (BL lock flags & ABL crypto header)!
  std::memset(buf->data() + kDevinfoGsnOffset, 0, kDevinfoGsnLen + kDevinfoPsnLen);
  std::memcpy(buf->data() + kDevinfoGsnOffset, gsn.data(), std::min(gsn.size(), kDevinfoGsnLen));
  std::memcpy(buf->data() + kDevinfoPsnOffset, psn.data(), std::min(psn.size(), kDevinfoPsnLen));

  // Ensure model & region are populated if previously wiped
  if ((*buf)[kDevinfoRegionOffset] == 0) {
    std::memcpy(buf->data() + kDevinfoRegionOffset, kDefaultRegion, std::strlen(kDefaultRegion));
  }
  if ((*buf)[kDevinfoModelOffset] == 0) {
    std::memcpy(buf->data() + kDevinfoModelOffset, kDefaultModel, std::strlen(kDefaultModel));
  }
  const char* sku = (edition == SnEdition::UNICORN) ? kSkuUnicorn : kSkuNormal;
  std::memset(buf->data() + kDevinfoSkuOffset, 0, 48);
  std::memcpy(buf->data() + kDevinfoSkuOffset, sku, std::strlen(sku));
}

bool ensure_persist_mounted(const std::string& persist_block, const std::string& mount_dir,
                            bool read_write, bool* mounted_by_us) {
  *mounted_by_us = false;
  std::string sn_path = mount_dir + "/.sn.bin";
  if (!read_write && access(sn_path.c_str(), R_OK) == 0) return true;
  if (read_write && access(mount_dir.c_str(), W_OK) == 0 && access(sn_path.c_str(), F_OK) == 0) {
    // Remount rw just in case
    mount(nullptr, mount_dir.c_str(), nullptr, MS_REMOUNT, nullptr);
    return true;
  }
  mkdir_p(mount_dir);
  unsigned long flags = read_write ? 0 : MS_RDONLY;
  if (mount(persist_block.c_str(), mount_dir.c_str(), "ext4", flags, nullptr) == 0) {
    *mounted_by_us = true;
    return true;
  }
  // Might already be mounted RO — attempt remount RW if requested
  if (read_write && mount(nullptr, mount_dir.c_str(), nullptr, MS_REMOUNT, nullptr) == 0) {
    return true;
  }
  return access(mount_dir.c_str(), R_OK) == 0;
}

void finalize_audit_verdict(SnAuditReport* rep) {
  bool dev_ok = rep->devinfo.valid_magic && is_valid_gsn_str(rep->devinfo.gsn);
  bool per_ok = rep->persist.present && is_valid_gsn_str(rep->persist.gsn);

  if (!rep->devinfo.valid_magic && !rep->persist.present) {
    rep->health = SnHealth::WIPED;
    rep->summary = "SN WIPED: both devinfo and persist/.sn.bin are missing or corrupted!";
    rep->recommendation =
        "Restore from backup or run Gugu-YARP SN Rescue (enter box SN or random HA+6).";
    return;
  }
  if (dev_ok && per_ok) {
    if (rep->devinfo.gsn == rep->persist.gsn &&
        (rep->devinfo.psn.empty() || rep->persist.psn.empty() ||
         rep->devinfo.psn == rep->persist.psn)) {
      rep->health = SnHealth::INTACT;
      rep->summary = "SN INTACT: " + rep->devinfo.gsn + " (" +
                     edition_name(rep->devinfo.detected_edition) + ", devinfo & persist match)";
      rep->recommendation = "Recommended: click Backup SN to archive devinfo + persist safely.";
    } else {
      rep->health = SnHealth::MISMATCH;
      rep->summary = "SN MISMATCH: devinfo=" + rep->devinfo.gsn + " vs persist=" + rep->persist.gsn;
      rep->recommendation =
          "Run SN Rescue with your original GSN to synchronize devinfo & persist/.sn.bin.";
    }
    return;
  }
  if (dev_ok && !per_ok) {
    // Stock factory Y700 Gen 4 stores SN in devinfo and does NOT create persist/.sn.bin unless
    // written by an SN override tool. When devinfo is valid and persist ext4 is healthy with no
    // conflicting .sn.bin, the device SN is completely INTACT!
    if (!rep->persist.present && rep->persist.partition_healthy) {
      rep->health = SnHealth::INTACT;
      rep->summary = "SN 正常: " + rep->devinfo.gsn + " (" +
                     edition_name(rep->devinfo.detected_edition) +
                     ", devinfo 完好 · persist 分区正常，原厂无 .sn.bin)";
      rep->recommendation = "本机原厂序列号与 persist 分区完好；建议点击一键备份 SN 留档。";
      return;
    }
    rep->health = SnHealth::MISMATCH;
    rep->summary = rep->persist.present
                       ? ("persist/.sn.bin 内容异常 (devinfo=" + rep->devinfo.gsn + ")")
                       : ("persist 分区异常或 .sn.bin 缺失 (devinfo=" + rep->devinfo.gsn + ")");
    rep->recommendation = "Use SN Rescue with " + rep->devinfo.gsn + " to repair persist/.sn.bin.";
    return;
  }
  if (!dev_ok && per_ok) {
    rep->health = SnHealth::MISMATCH;
    rep->summary = "devinfo SN missing/corrupt (persist/.sn.bin has " + rep->persist.gsn + ")";
    rep->recommendation = "Use SN Rescue with " + rep->persist.gsn + " to repair devinfo.";
    return;
  }
  rep->health = SnHealth::WIPED;
  rep->summary = "SN INVALID/WIPED (devinfo='" + rep->devinfo.gsn + "', persist='" +
                 rep->persist.gsn + "')";
  rep->recommendation = "Use SN Rescue to restore original HAXXXXXX serial number.";
}

}  // namespace

const char* health_name(SnHealth h) {
  switch (h) {
    case SnHealth::INTACT: return "INTACT";
    case SnHealth::MISMATCH: return "MISMATCH";
    case SnHealth::WIPED: return "WIPED";
    case SnHealth::UNAVAILABLE: return "UNAVAILABLE";
  }
  return "UNKNOWN";
}

const char* edition_name(SnEdition e) {
  return (e == SnEdition::UNICORN) ? "Platinum Unicorn" : "Standard";
}

bool normalize_and_validate_gsn(const std::string& input, std::string* out_gsn,
                                std::string* error) {
  std::string s;
  for (char c : input) {
    if (!std::isspace(static_cast<unsigned char>(c))) {
      s.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    }
  }
  if (s.size() == 6) {
    s = "HA" + s;
  }
  if (!is_valid_gsn_str(s)) {
    if (error) {
      *error = "Invalid Y700 SN '" + input +
               "': expected 6 alphanumeric chars after HA (e.g. 2DEMO8 or HA2DEMO8)";
    }
    return false;
  }
  *out_gsn = s;
  return true;
}

std::string generate_random_gsn() {
  static constexpr const char kAlphabet[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
  static constexpr size_t kAlphaLen = sizeof(kAlphabet) - 1;  // 36
  uint8_t rnd[6] = {};
  int fd = open("/dev/urandom", O_RDONLY);
  if (fd >= 0) {
    ssize_t n = read(fd, rnd, sizeof(rnd));
    close(fd);
    if (n != sizeof(rnd)) {
      std::srand(static_cast<unsigned>(std::time(nullptr) ^ getpid()));
      for (auto& b : rnd) b = static_cast<uint8_t>(std::rand() & 0xff);
    }
  } else {
    std::srand(static_cast<unsigned>(std::time(nullptr) ^ getpid()));
    for (auto& b : rnd) b = static_cast<uint8_t>(std::rand() & 0xff);
  }
  std::string gsn = "HA";
  // First digit after HA is typically '2' on Y700 Gen 4 (synthetic examples: HA2DEMO8 / HA25WXPW)
  gsn.push_back('2');
  for (int i = 1; i < 6; ++i) {
    gsn.push_back(kAlphabet[rnd[i] % kAlphaLen]);
  }
  return gsn;
}

SnAuditReport inspect_images(const std::string& devinfo_img_path,
                             const std::string& persist_img_or_snbin_path) {
  SnAuditReport rep;
  bool any_read = false;

  if (!devinfo_img_path.empty()) {
    std::vector<uint8_t> buf;
    if (read_file_bytes(devinfo_img_path, &buf, kDevinfoSize)) {
      parse_devinfo_buf(buf, &rep.devinfo);
      any_read = true;
    }
  }

  if (!persist_img_or_snbin_path.empty()) {
    struct stat st{};
    if (stat(persist_img_or_snbin_path.c_str(), &st) == 0) {
      std::vector<uint8_t> snbin;
      if (st.st_size <= 4096) {
        if (read_file_bytes(persist_img_or_snbin_path, &snbin, kPersistSnBinSize)) {
          parse_sn_bin_buf(snbin, &rep.persist);
          rep.persist.source_path = persist_img_or_snbin_path;
          any_read = true;
        }
      } else {
        if (extract_sn_bin_from_persist_img(persist_img_or_snbin_path, &snbin)) {
          parse_sn_bin_buf(snbin, &rep.persist);
          rep.persist.partition_healthy = true;
          rep.persist.source_path = persist_img_or_snbin_path + " (//.sn.bin)";
          any_read = true;
        } else {
          rep.persist.partition_healthy = is_ext4_image_valid(persist_img_or_snbin_path);
          any_read = true;  // persist image was readable, just had no valid .sn.bin
        }
      }
    }
  }

  if (!any_read) {
    rep.health = SnHealth::UNAVAILABLE;
    rep.summary = "Cannot read devinfo or persist image";
    return rep;
  }
  finalize_audit_verdict(&rep);
  return rep;
}

SnAuditReport inspect_device(const std::string& devinfo_path,
                             const std::string& persist_mount_dir,
                             const std::string& persist_block_path) {
  SnAuditReport rep;
  rep.prop_serialno = read_android_prop("ro.boot.serialno");
  if (rep.prop_serialno.empty()) rep.prop_serialno = read_android_prop("ro.serialno");

  bool any_read = false;
  std::vector<uint8_t> dbuf;
  if (read_file_bytes(devinfo_path, &dbuf, kDevinfoSize)) {
    parse_devinfo_buf(dbuf, &rep.devinfo);
    any_read = true;
  }

  bool mounted_by_us = false;
  std::string sn_file = persist_mount_dir + "/.sn.bin";
  if (ensure_persist_mounted(persist_block_path, persist_mount_dir, false, &mounted_by_us)) {
    rep.persist.partition_healthy = is_persist_dir_healthy(persist_mount_dir);
    if (rep.persist.partition_healthy) any_read = true;
    std::vector<uint8_t> pbuf;
    if (read_file_bytes(sn_file, &pbuf, kPersistSnBinSize)) {
      parse_sn_bin_buf(pbuf, &rep.persist);
      rep.persist.source_path = sn_file;
      any_read = true;
    }
    if (mounted_by_us) umount(persist_mount_dir.c_str());
  } else if (access(persist_block_path.c_str(), R_OK) == 0) {
    rep.persist.partition_healthy = is_ext4_image_valid(persist_block_path);
    if (rep.persist.partition_healthy) any_read = true;
    std::vector<uint8_t> pbuf;
    if (extract_sn_bin_from_persist_img(persist_block_path, &pbuf)) {
      parse_sn_bin_buf(pbuf, &rep.persist);
      rep.persist.source_path = persist_block_path + " (//.sn.bin)";
      any_read = true;
    }
  }

  if (!any_read) {
    rep.health = SnHealth::UNAVAILABLE;
    rep.summary = "Device devinfo/persist partitions are not accessible";
    return rep;
  }
  finalize_audit_verdict(&rep);
  return rep;
}

OperationResult backup_device_sn(const std::string& backup_root, bool include_full_persist,
                                 const std::string& devinfo_path,
                                 const std::string& persist_mount_dir,
                                 const std::string& persist_block_path) {
  OperationResult res;
  auto audit = inspect_device(devinfo_path, persist_mount_dir, persist_block_path);
  std::string tag_sn = !audit.devinfo.gsn.empty() ? audit.devinfo.gsn
                       : (!audit.persist.gsn.empty() ? audit.persist.gsn : "UNKNOWN");
  std::string ts = timestamp_tag();
  std::string bdir = backup_root + "/" + tag_sn + "_" + ts;
  mkdir_p(bdir);

  bool backed_any = false;
  std::ostringstream manifest;
  manifest << "gugu_yarp_sn_backup=1\n";
  manifest << "timestamp=" << ts << "\n";
  manifest << "gsn=" << tag_sn << "\n";
  manifest << "psn=" << audit.devinfo.psn << "\n";
  manifest << "edition=" << edition_name(audit.devinfo.detected_edition) << "\n";
  manifest << "model=" << audit.devinfo.model << "\n";
  manifest << "sku=" << audit.devinfo.sku << "\n";

  // 1. Backup devinfo
  std::vector<uint8_t> dbuf;
  if (read_file_bytes(devinfo_path, &dbuf, kDevinfoSize)) {
    std::string dst = bdir + "/devinfo.img";
    if (write_file_bytes(dst, dbuf.data(), dbuf.size())) {
      manifest << "devinfo_sha256=" << sha256_file_hex(dst) << "\n";
      backed_any = true;
    }
  }

  // 2. Backup persist/.sn.bin
  bool mounted_by_us = false;
  if (ensure_persist_mounted(persist_block_path, persist_mount_dir, false, &mounted_by_us)) {
    std::vector<uint8_t> sbuf;
    if (read_file_bytes(persist_mount_dir + "/.sn.bin", &sbuf, kPersistSnBinSize)) {
      std::string dst = bdir + "/persist_sn.bin";
      if (write_file_bytes(dst, sbuf.data(), sbuf.size())) {
        manifest << "persist_sn_sha256=" << sha256_file_hex(dst) << "\n";
        backed_any = true;
      }
    }
    if (mounted_by_us) umount(persist_mount_dir.c_str());
  }

  // 3. Optional full persist.img raw backup (preserves SPU secnvm/spudc/Wi-Fi MAC!)
  if (include_full_persist && access(persist_block_path.c_str(), R_OK) == 0) {
    std::string dst = bdir + "/persist.img";
    if (copy_file_raw(persist_block_path, dst)) {
      manifest << "persist_full_sha256=" << sha256_file_hex(dst) << "\n";
      backed_any = true;
    }
  }

  if (!backed_any) {
    res.message = "Backup failed: could not read devinfo or persist";
    return res;
  }

  std::string mstr = manifest.str();
  write_file_bytes(bdir + "/manifest.txt", reinterpret_cast<const uint8_t*>(mstr.data()),
                   mstr.size());
  res.ok = true;
  res.generated_gsn = tag_sn;
  res.backup_path = bdir;
  res.output_path = bdir;
  res.message = "SN backup saved to " + bdir;
  return res;
}

std::vector<BackupEntry> list_backups(const std::string& backup_root) {
  std::vector<BackupEntry> entries;
  DIR* dir = opendir(backup_root.c_str());
  if (!dir) return entries;
  while (struct dirent* ent = readdir(dir)) {
    if (ent->d_name[0] == '.') continue;
    std::string full = backup_root + "/" + ent->d_name;
    struct stat st{};
    if (stat(full.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) continue;
    BackupEntry e;
    e.dir_name = ent->d_name;
    e.full_path = full;
    e.has_devinfo = (access((full + "/devinfo.img").c_str(), R_OK) == 0);
    e.has_persist_sn = (access((full + "/persist_sn.bin").c_str(), R_OK) == 0);
    e.has_persist_full = (access((full + "/persist.img").c_str(), R_OK) == 0);
    std::ifstream mf(full + "/manifest.txt");
    std::string line;
    while (std::getline(mf, line)) {
      if (line.rfind("gsn=", 0) == 0) e.gsn = line.substr(4);
      if (line.rfind("timestamp=", 0) == 0) e.timestamp = line.substr(10);
    }
    if (e.has_devinfo || e.has_persist_sn || e.has_persist_full) {
      entries.push_back(std::move(e));
    }
  }
  closedir(dir);
  std::sort(entries.begin(), entries.end(),
            [](const BackupEntry& a, const BackupEntry& b) { return a.dir_name > b.dir_name; });
  return entries;
}

OperationResult restore_device_sn(const std::string& backup_dir, bool restore_full_persist,
                                  const std::string& devinfo_path,
                                  const std::string& persist_mount_dir,
                                  const std::string& persist_block_path) {
  OperationResult res;
  std::string dev_src = backup_dir + "/devinfo.img";
  std::string sn_src = backup_dir + "/persist_sn.bin";
  std::string per_src = backup_dir + "/persist.img";

  if (access(dev_src.c_str(), R_OK) != 0 && access(sn_src.c_str(), R_OK) != 0 &&
      (!restore_full_persist || access(per_src.c_str(), R_OK) != 0)) {
    res.message = "Backup directory has no restorable SN files: " + backup_dir;
    return res;
  }

  // Verify SHA-256 against manifest if present
  std::ifstream mf(backup_dir + "/manifest.txt");
  std::string line, exp_dev, exp_sn, exp_per;
  while (std::getline(mf, line)) {
    if (line.rfind("devinfo_sha256=", 0) == 0) exp_dev = line.substr(15);
    if (line.rfind("persist_sn_sha256=", 0) == 0) exp_sn = line.substr(18);
    if (line.rfind("persist_full_sha256=", 0) == 0) exp_per = line.substr(20);
  }
  if (!exp_dev.empty() && access(dev_src.c_str(), R_OK) == 0 &&
      sha256_file_hex(dev_src) != exp_dev) {
    res.message = "Integrity check failed: devinfo.img SHA-256 mismatch!";
    return res;
  }
  if (!exp_sn.empty() && access(sn_src.c_str(), R_OK) == 0 &&
      sha256_file_hex(sn_src) != exp_sn) {
    res.message = "Integrity check failed: persist_sn.bin SHA-256 mismatch!";
    return res;
  }
  if (restore_full_persist && !exp_per.empty() && access(per_src.c_str(), R_OK) == 0 &&
      sha256_file_hex(per_src) != exp_per) {
    res.message = "Integrity check failed: persist.img SHA-256 mismatch!";
    return res;
  }

  if (access(dev_src.c_str(), R_OK) == 0) {
    std::vector<uint8_t> dbuf;
    if (!read_file_bytes(dev_src, &dbuf, kDevinfoSize) ||
        !write_file_bytes(devinfo_path, dbuf.data(), dbuf.size())) {
      res.message = "Failed restoring devinfo to " + devinfo_path;
      return res;
    }
  }

  if (restore_full_persist && access(per_src.c_str(), R_OK) == 0) {
    umount(persist_mount_dir.c_str());
    if (!copy_file_raw(per_src, persist_block_path)) {
      res.message = "Failed restoring full persist.img to " + persist_block_path;
      return res;
    }
  } else if (access(sn_src.c_str(), R_OK) == 0) {
    bool mounted_by_us = false;
    if (!ensure_persist_mounted(persist_block_path, persist_mount_dir, true, &mounted_by_us)) {
      res.message = "Failed mounting persist read-write at " + persist_mount_dir;
      return res;
    }
    std::vector<uint8_t> sbuf;
    std::string dst_sn = persist_mount_dir + "/.sn.bin";
    bool ok = read_file_bytes(sn_src, &sbuf, kPersistSnBinSize) &&
              write_file_bytes(dst_sn, sbuf.data(), sbuf.size(), 0664);
    if (ok) {
      chmod(dst_sn.c_str(), 0664);
      if (chown(dst_sn.c_str(), 1000, 1000) != 0) {}
    }
    sync();
    if (mounted_by_us) umount(persist_mount_dir.c_str());
    if (!ok) {
      res.message = "Failed restoring " + dst_sn;
      return res;
    }
  }

  res.ok = true;
  res.message = "Restored SN safely from " + backup_dir;
  return res;
}

OperationResult generate_and_rescue(const GenerateRequest& req) {
  OperationResult res;
  std::string target_gsn;
  if (req.gen_mode == SnGenMode::RANDOM_HA6) {
    target_gsn = generate_random_gsn();
  } else {
    std::string err;
    if (!normalize_and_validate_gsn(req.custom_sn, &target_gsn, &err)) {
      res.message = err;
      return res;
    }
  }
  res.generated_gsn = target_gsn;

  // Load baseline devinfo (from template, live device, or fresh clean TB322FC skeleton)
  std::vector<uint8_t> devinfo_buf;
  std::string base_dev_path =
      !req.template_devinfo_path.empty() ? req.template_devinfo_path : req.devinfo_path;
  read_file_bytes(base_dev_path, &devinfo_buf, kDevinfoSize);

  DevinfoSnInfo existing_info;
  parse_devinfo_buf(devinfo_buf, &existing_info);
  std::string target_psn = build_psn_for_edition(req.edition, target_gsn, existing_info.psn);

  patch_devinfo_payload(&devinfo_buf, target_gsn, target_psn, req.edition);
  std::vector<uint8_t> sn_bin_buf;
  build_sn_bin_payload(target_psn, target_gsn, &sn_bin_buf);

  if (req.apply_to_device) {
    // 1. Always auto-backup current device SN to BOTH sn_backup AND /sdcard/Download/ before modifying!
    auto bak = backup_device_sn(req.backup_root, req.include_full_persist_backup, req.devinfo_path,
                                req.persist_mount_dir, req.persist_block_path);
    if (bak.ok) res.backup_path = bak.backup_path;
    std::string dl_bak_path;
    if (!req.download_backup_root.empty()) {
      auto dlbak = backup_device_sn(req.download_backup_root, req.include_full_persist_backup,
                                    req.devinfo_path, req.persist_mount_dir, req.persist_block_path);
      if (dlbak.ok) dl_bak_path = dlbak.backup_path;
    }

    // 2. Write patched devinfo (preserving BL flags 0x0000..0x0dab!)
    if (!write_file_bytes(req.devinfo_path, devinfo_buf.data(), devinfo_buf.size())) {
      res.message = "Failed writing devinfo to " + req.devinfo_path;
      return res;
    }

    // 3. Mount persist RW & update ONLY /.sn.bin (128 bytes) — preserves secnvm/spudc/Wi-Fi MAC!
    bool mounted_by_us = false;
    if (!ensure_persist_mounted(req.persist_block_path, req.persist_mount_dir, true,
                                &mounted_by_us)) {
      res.message = "devinfo updated, but failed mounting persist RW at " + req.persist_mount_dir;
      return res;
    }
    std::string sn_dst = req.persist_mount_dir + "/.sn.bin";
    bool ok = write_file_bytes(sn_dst, sn_bin_buf.data(), sn_bin_buf.size(), 0664);
    if (ok) {
      chmod(sn_dst.c_str(), 0664);
      if (chown(sn_dst.c_str(), 1000, 1000) != 0) {}
    }
    sync();
    if (mounted_by_us) umount(req.persist_mount_dir.c_str());
    if (!ok) {
      res.message = "Failed writing " + sn_dst;
      return res;
    }

    res.ok = true;
    res.output_path = req.devinfo_path;
    res.message = "已自救写入序列号 -> " + target_gsn + "（" + edition_name(req.edition) +
                  "）· 重要：序列号已变动，请务必执行双清后再重启进系统！" +
                  (dl_bak_path.empty() ? "" : ("（原机已自动备份至 " + dl_bak_path + "）"));
    return res;
  }

  // Export mode: write standalone devinfo.img + .sn.bin (+ optional patched copy of template persist.img)
  std::string ed_tag = (req.edition == SnEdition::UNICORN) ? "unicorn" : "normal";
  std::string out_dir = req.output_root + "/gen4_" + ed_tag + "_" + target_gsn;
  mkdir_p(out_dir);

  if (!write_file_bytes(out_dir + "/devinfo.img", devinfo_buf.data(), devinfo_buf.size())) {
    res.message = "Failed writing " + out_dir + "/devinfo.img";
    return res;
  }
  if (!write_file_bytes(out_dir + "/persist_sn.bin", sn_bin_buf.data(), sn_bin_buf.size(), 0664)) {
    res.message = "Failed writing " + out_dir + "/persist_sn.bin";
    return res;
  }

  // If a template persist.img was provided, copy it and patch its .sn.bin block cleanly!
  if (!req.template_persist_path.empty() && access(req.template_persist_path.c_str(), R_OK) == 0) {
    std::string out_persist = out_dir + "/persist.img";
    if (copy_file_raw(req.template_persist_path, out_persist)) {
      std::vector<uint8_t> old_sn;
      size_t blk_off = 0;
      if (extract_sn_bin_from_persist_img(out_persist, &old_sn, &blk_off) && blk_off > 0) {
        int pfd = open(out_persist.c_str(), O_RDWR);
        if (pfd >= 0) {
          if (lseek(pfd, static_cast<off_t>(blk_off), SEEK_SET) == static_cast<off_t>(blk_off)) {
            if (write(pfd, sn_bin_buf.data(), sn_bin_buf.size()) ==
                static_cast<ssize_t>(sn_bin_buf.size())) {
              fsync(pfd);
            }
          }
          close(pfd);
        }
      }
    }
  }

  res.ok = true;
  res.output_path = out_dir;
  res.message = "Generated " + target_gsn + " (" + edition_name(req.edition) + ") -> " + out_dir;
  return res;
}

}  // namespace gugu_sn
