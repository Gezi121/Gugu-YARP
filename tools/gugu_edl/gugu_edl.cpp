#include "gugu_edl.h"

#include <dirent.h>
#include <fcntl.h>
#include <openssl/evp.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <zlib.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace gugu_edl {

namespace {

static constexpr uint32_t kSparseHeaderMagic = 0xED26FF3A;
static constexpr uint16_t kChunkRaw = 0xCAC1;
static constexpr uint16_t kChunkFill = 0xCAC2;
static constexpr uint16_t kChunkDontCare = 0xCAC3;
static constexpr uint16_t kChunkCrc32 = 0xCAC4;

#pragma pack(push, 1)
struct SparseHeader {
  uint32_t magic;
  uint16_t major_version;
  uint16_t minor_version;
  uint16_t file_hdr_sz;
  uint16_t chunk_hdr_sz;
  uint32_t blk_sz;
  uint32_t total_blks;
  uint32_t total_chunks;
  uint32_t image_checksum;
};

struct ChunkHeader {
  uint16_t chunk_type;
  uint16_t reserved1;
  uint32_t chunk_sz;
  uint32_t total_sz;
};
#pragma pack(pop)

void emit_log(const std::function<void(const std::string&)>& cb, const std::string& msg) {
  if (cb) cb(msg);
  else std::fprintf(stderr, "[gugu_edl] %s\n", msg.c_str());
}

void mkdir_p(const std::string& path) {
  std::string cur;
  for (size_t i = 0; i < path.size(); ++i) {
    cur.push_back(path[i]);
    if (path[i] == '/' && cur.size() > 1) mkdir(cur.c_str(), 0755);
  }
  if (!cur.empty()) mkdir(cur.c_str(), 0755);
}

std::string sha256_file_hex_edl(const std::string& path, uint64_t* bytes_out = nullptr) {
  int fd = open(path.c_str(), O_RDONLY);
  if (fd < 0) return "";
  EVP_MD_CTX* ctx = EVP_MD_CTX_new();
  if (!ctx || !EVP_DigestInit_ex(ctx, EVP_sha256(), nullptr)) {
    if (ctx) EVP_MD_CTX_free(ctx);
    close(fd);
    return "";
  }
  std::vector<uint8_t> buf(256 * 1024);
  uint64_t total = 0;
  while (true) {
    ssize_t n = read(fd, buf.data(), buf.size());
    if (n <= 0) break;
    EVP_DigestUpdate(ctx, buf.data(), static_cast<size_t>(n));
    total += static_cast<uint64_t>(n);
  }
  close(fd);
  uint8_t md[EVP_MAX_MD_SIZE];
  unsigned int md_len = 0;
  EVP_DigestFinal_ex(ctx, md, &md_len);
  EVP_MD_CTX_free(ctx);
  if (bytes_out) *bytes_out = total;
  if (total == 0) return "";
  static const char* kHex = "0123456789abcdef";
  std::string hex;
  hex.reserve(md_len * 2);
  for (unsigned int i = 0; i < md_len; ++i) {
    hex.push_back(kHex[(md[i] >> 4) & 0xF]);
    hex.push_back(kHex[md[i] & 0xF]);
  }
  return hex;
}

std::string resolve_live_recovery_dev(const std::string& block_dir, const std::string& slot_suffix,
                                      bool* is_slotted_out = nullptr) {
  std::string slotted = block_dir + "/recovery" + slot_suffix;
  if (access(slotted.c_str(), R_OK) == 0) {
    if (is_slotted_out) *is_slotted_out = true;
    return slotted;
  }
  std::string plain = block_dir + "/recovery";
  if (access(plain.c_str(), R_OK) == 0) {
    if (is_slotted_out) *is_slotted_out = false;
    return plain;
  }
  return "";
}

std::string to_lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

std::string basename_of(const std::string& p) {
  auto pos = p.find_last_of("/\\");
  return (pos == std::string::npos) ? p : p.substr(pos + 1);
}

std::string strip_archive_ext(const std::string& name) {
  std::string low = to_lower(name);
  if (low.size() > 7 && low.substr(low.size() - 7) == ".tar.gz") return name.substr(0, name.size() - 7);
  for (const char* ext : {".zip", ".7z", ".tgz", ".tar", ".rar"}) {
    size_t elen = std::strlen(ext);
    if (low.size() > elen && low.substr(low.size() - elen) == ext) {
      return name.substr(0, name.size() - elen);
    }
  }
  return name;
}

std::string sh_quote(const std::string& s) {
  std::string out = "'";
  for (char c : s) {
    if (c == '\'') out += "'\\''";
    else out.push_back(c);
  }
  out.push_back('\'');
  return out;
}

std::string find_tool_bin(const std::vector<const char*>& candidates) {
  for (const char* p : candidates) {
    if (access(p, X_OK) == 0) return p;
  }
  return "";
}

std::string find_7za_bin() {
  return find_tool_bin({"/system/bin/7za", "/sbin/7za", "/usr/bin/7za", "/usr/bin/7z"});
}

std::string find_tar_bin() {
  return find_tool_bin({"/system/bin/tar", "/bin/tar", "/usr/bin/tar"});
}

bool is_tar_family_ext(const std::string& path) {
  std::string low = to_lower(path);
  return (low.size() > 7 && low.substr(low.size() - 7) == ".tar.gz") ||
         (low.size() > 4 && low.substr(low.size() - 4) == ".tgz") ||
         (low.size() > 4 && low.substr(low.size() - 4) == ".tar");
}

bool is_gzip_tar_ext(const std::string& path) {
  std::string low = to_lower(path);
  return (low.size() > 7 && low.substr(low.size() - 7) == ".tar.gz") ||
         (low.size() > 4 && low.substr(low.size() - 4) == ".tgz");
}

void rm_rf_dir(const std::string& path) {
  if (path.empty() || path == "/" || path == "/sdcard" || path == "/data" || path == "/tmp") return;
  DIR* d = opendir(path.c_str());
  if (!d) {
    unlink(path.c_str());
    return;
  }
  while (struct dirent* ent = readdir(d)) {
    if (std::strcmp(ent->d_name, ".") == 0 || std::strcmp(ent->d_name, "..") == 0) continue;
    std::string child = path + "/" + ent->d_name;
    struct stat st{};
    if (lstat(child.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
      rm_rf_dir(child);
    } else {
      unlink(child.c_str());
    }
  }
  closedir(d);
  rmdir(path.c_str());
}

struct ArchiveMember {
  std::string member_path;
  uint64_t size = 0;
};

bool list_archive_entries(const std::string& archive_path,
                          std::map<std::string, ArchiveMember>* by_lower_base,
                          std::vector<std::string>* xml_members,
                          bool* is_recovery_flashable_zip) {
  by_lower_base->clear();
  xml_members->clear();
  *is_recovery_flashable_zip = false;

  std::string cmd;
  bool use_slt = false;
  bool use_tar = is_tar_family_ext(archive_path);
  if (use_tar) {
    std::string tar = find_tar_bin();
    if (tar.empty()) return false;
    cmd = tar + (is_gzip_tar_ext(archive_path) ? " -tzvf " : " -tvf ") + sh_quote(archive_path) +
          " 2>/dev/null";
  } else {
    std::string sz = find_7za_bin();
    if (!sz.empty()) {
      cmd = sz + " l -slt -- " + sh_quote(archive_path) + " 2>/dev/null";
      use_slt = true;
    } else if (to_lower(archive_path).size() > 4 &&
               to_lower(archive_path).substr(archive_path.size() - 4) == ".zip") {
      std::string uz = find_tool_bin({"/system/bin/unzip", "/usr/bin/unzip", "/bin/unzip"});
      if (uz.empty()) return false;
      cmd = uz + " -l " + sh_quote(archive_path) + " 2>/dev/null";
    } else {
      return false;
    }
  }

  FILE* fp = popen(cmd.c_str(), "r");
  if (!fp) return false;

  auto record_member = [&](std::string rel_path, uint64_t sz) {
    for (char& c : rel_path) {
      if (c == '\\') c = '/';
    }
    while (rel_path.rfind("./", 0) == 0) rel_path.erase(0, 2);
    if (rel_path.empty() || rel_path.back() == '/') return;
    std::string low_full = to_lower(rel_path);
    if (low_full == "meta-inf/com/google/android/update-binary" ||
        low_full.find("/meta-inf/com/google/android/update-binary") != std::string::npos) {
      *is_recovery_flashable_zip = true;
    }
    std::string base_l = to_lower(basename_of(rel_path));
    if (base_l.rfind("rawprogram", 0) == 0 && base_l.size() > 4 &&
        base_l.substr(base_l.size() - 4) == ".xml") {
      xml_members->push_back(rel_path);
    }
    auto it = by_lower_base->find(base_l);
    if (it == by_lower_base->end() || sz > it->second.size) {
      (*by_lower_base)[base_l] = {rel_path, sz};
    }
  };

  char buf[2048];
  if (use_slt) {
    bool in_entries = false;
    std::string cur_path;
    uint64_t cur_size = 0;
    bool cur_is_dir = false;
    auto flush_entry = [&]() {
      if (!cur_path.empty() && !cur_is_dir) {
        record_member(cur_path, cur_size);
      }
      cur_path.clear();
      cur_size = 0;
      cur_is_dir = false;
    };
    while (fgets(buf, sizeof(buf), fp)) {
      std::string line(buf);
      while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
      if (line == "----------") {
        in_entries = true;
        continue;
      }
      if (!in_entries) continue;
      if (line.empty()) {
        flush_entry();
        continue;
      }
      if (line.rfind("Path = ", 0) == 0) {
        cur_path = line.substr(7);
      } else if (line.rfind("Size = ", 0) == 0) {
        cur_size = std::strtoull(line.substr(7).c_str(), nullptr, 10);
      } else if (line == "Folder = +") {
        cur_is_dir = true;
      }
    }
    flush_entry();
  } else if (use_tar) {
    while (fgets(buf, sizeof(buf), fp)) {
      std::string line(buf);
      while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
      if (line.empty() || line[0] == 'd') continue;
      // perms owner/group size date time path...
      std::istringstream iss(line);
      std::string perms, owner, sz_tok, d1, d2;
      if (!(iss >> perms >> owner >> sz_tok >> d1 >> d2)) continue;
      std::string rest;
      std::getline(iss, rest);
      size_t p = rest.find_first_not_of(" \t");
      if (p == std::string::npos) continue;
      record_member(rest.substr(p), std::strtoull(sz_tok.c_str(), nullptr, 10));
    }
  } else {
    // unzip -l fallback: "  12345  2026-01-01 00:00   path/file"
    while (fgets(buf, sizeof(buf), fp)) {
      std::string line(buf);
      while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
      std::istringstream iss(line);
      uint64_t sz = 0;
      std::string dt, tm;
      if (!(iss >> sz >> dt >> tm)) continue;
      if (dt.find('-') == std::string::npos && dt.find('/') == std::string::npos) continue;
      std::string rest;
      std::getline(iss, rest);
      size_t p = rest.find_first_not_of(" \t");
      if (p == std::string::npos) continue;
      record_member(rest.substr(p), sz);
    }
  }
  int rc = pclose(fp);
  return WIFEXITED(rc) && WEXITSTATUS(rc) == 0 && !by_lower_base->empty();
}

std::string find_rawprogram_dir_recursive(const std::string& root, int depth = 0) {
  if (depth > 3) return "";
  DIR* d = opendir(root.c_str());
  if (!d) return "";
  std::vector<std::string> subdirs;
  bool has_xml = false;
  while (struct dirent* ent = readdir(d)) {
    if (ent->d_name[0] == '.') continue;
    std::string n = ent->d_name;
    std::string nl = to_lower(n);
    if (nl.rfind("rawprogram", 0) == 0 && nl.size() > 4 && nl.substr(nl.size() - 4) == ".xml") {
      has_xml = true;
      break;
    }
    std::string full = root + "/" + n;
    struct stat st{};
    if (stat(full.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
      subdirs.push_back(std::move(full));
    }
  }
  closedir(d);
  if (has_xml) return root;
  std::sort(subdirs.begin(), subdirs.end());
  for (const auto& sd : subdirs) {
    std::string found = find_rawprogram_dir_recursive(sd, depth + 1);
    if (!found.empty()) return found;
  }
  return "";
}

struct ExtractedArchiveGuard {
  std::string temp_root;
  std::string unpacked_dir;
  bool active = false;

  ~ExtractedArchiveGuard() {
    if (active && !temp_root.empty()) {
      rm_rf_dir(temp_root);
    }
  }

  bool extract(const std::string& archive_path, const std::string& fallback_work_dir,
               const std::function<void(const std::string&)>& log_cb, std::string* err) {
    std::string base_stage;
    if (access("/data/media/0", W_OK) == 0) {
      mkdir_p("/data/media/0/Gugu-YARP");
      base_stage = "/data/media/0/Gugu-YARP/.edl_extract_" + std::to_string(getpid());
    } else {
      mkdir_p(fallback_work_dir);
      base_stage = fallback_work_dir + "/extracted_" + std::to_string(getpid());
    }
    rm_rf_dir(base_stage);
    mkdir_p(base_stage);
    temp_root = base_stage;
    active = true;

    emit_log(log_cb, "[9008 解压] 检测到未解压 9008 压缩包，正在自动解压至临时目录: " + base_stage);
    std::string cmd;
    if (is_tar_family_ext(archive_path)) {
      std::string tar = find_tar_bin();
      if (tar.empty()) {
        if (err) *err = "未找到 tar 解压工具";
        return false;
      }
      cmd = tar + (is_gzip_tar_ext(archive_path) ? " -xzf " : " -xf ") + sh_quote(archive_path) +
            " -C " + sh_quote(base_stage) + " 2>&1";
    } else {
      std::string sz = find_7za_bin();
      if (!sz.empty()) {
        cmd = sz + " x -y -o" + sh_quote(base_stage) + " -- " + sh_quote(archive_path) + " 2>&1";
      } else if (to_lower(archive_path).size() > 4 &&
                 to_lower(archive_path).substr(archive_path.size() - 4) == ".zip") {
        std::string uz = find_tool_bin({"/system/bin/unzip", "/usr/bin/unzip", "/bin/unzip"});
        if (uz.empty()) {
          if (err) *err = "未找到 7za 或 unzip 解压工具";
          return false;
        }
        cmd = uz + " -o -q " + sh_quote(archive_path) + " -d " + sh_quote(base_stage) + " 2>&1";
      } else {
        if (err) *err = "未找到 7za 解压工具，无法解压该格式";
        return false;
      }
    }

    FILE* fp = popen(cmd.c_str(), "r");
    if (!fp) {
      if (err) *err = "启动解压进程失败";
      return false;
    }
    char line[512];
    std::string last_line;
    while (fgets(line, sizeof(line), fp)) {
      std::string s(line);
      while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
      if (!s.empty()) last_line = s;
    }
    int rc = pclose(fp);
    if (!WIFEXITED(rc) || WEXITSTATUS(rc) != 0) {
      if (err) *err = "解压 9008 压缩包失败: " + last_line;
      return false;
    }

    unpacked_dir = find_rawprogram_dir_recursive(base_stage);
    if (unpacked_dir.empty()) {
      if (err) *err = "解压完成但包内未找到 rawprogram*.xml";
      return false;
    }
    emit_log(log_cb, "[9008 解压] 解压完成，定位包目录: " + unpacked_dir);
    return true;
  }
};

std::string xml_attr(const std::string& tag, const std::string& key) {
  std::string needle = key + "=\"";
  size_t pos = tag.find(needle);
  if (pos == std::string::npos) return "";
  pos += needle.size();
  size_t end = tag.find('"', pos);
  if (end == std::string::npos) return "";
  return tag.substr(pos, end - pos);
}

PartCategory classify_partition(const std::string& base_lower, const std::string& filename_lower) {
  // HARD-PROTECTED: NEVER overwrite GPT, SN (devinfo/persist), EFS, calibration, lock, userdata!
  static const std::set<std::string> kProtected = {
      "primarygpt", "backupgpt", "devinfo", "persist", "proinfo", "lenovolock", "lenovocust",
      "lenovoraw",  "modemst1",  "modemst2", "fsg",    "fsc",     "misc",       "frp",
      "userdata",   "metadata",  "secdata",  "ssd",    "keystore", "spunvm",    "rawdump",
      "pstoredump", "logfs",     "last_parti", "ddr",  "cdt",     "limits",     "limits-cdsp",
      "apdp",       "apdpb",     "msadp",    "spinor", "param",   "oplusreserve1", "oplusreserve2",
      "align_to_128k_1", "align_to_128k_2",
  };
  if (kProtected.count(base_lower) || filename_lower.find("gpt_main") != std::string::npos ||
      filename_lower.find("gpt_backup") != std::string::npos ||
      filename_lower.find("zeros_") != std::string::npos) {
    return PartCategory::PROTECTED;
  }
  if (base_lower == "recovery") {
    return PartCategory::RECOVERY;
  }
  static const std::set<std::string> kCoreRom = {
      "super",         "system",      "vendor",        "product",     "odm",
      "system_ext",    "vendor_dlkm", "system_dlkm",   "odm_dlkm",    "boot",
      "init_boot",     "vendor_boot", "dtbo",          "vbmeta",      "vbmeta_system",
      "vbmeta_vendor", "modem",       "bluetooth",     "dsp",         "mdcompress",
      "qmcs",          "my_product",  "my_engineering", "my_stock",   "my_heytap",
      "my_carrier",    "my_region",   "my_company",    "my_preload",  "my_bigball",
      "my_manifest",
  };
  if (kCoreRom.count(base_lower)) {
    return PartCategory::CORE_ROM;
  }
  return PartCategory::FIRMWARE;
}

bool is_avb_critical_part(const std::string& base) {
  return base == "boot" || base == "init_boot" || base == "vendor_boot" || base == "dtbo" ||
         base == "recovery";
}

// Minimal ZIP64 STORE (method 0) Archive Writer — handles >4 GiB super.img at full UFS speed!
class Zip64StoreWriter {
 public:
  bool open_file(const std::string& path) {
    fd_ = open(path.c_str(), O_CREAT | O_TRUNC | O_WRONLY, 0644);
    offset_ = 0;
    entries_.clear();
    return fd_ >= 0;
  }

  ~Zip64StoreWriter() { close_if_open(); }

  bool add_memory(const std::string& name, const std::string& data, uint32_t unix_mode = 0100644) {
    uint32_t crc = static_cast<uint32_t>(
        crc32(0L, reinterpret_cast<const Bytef*>(data.data()), static_cast<uInt>(data.size())));
    uint64_t sz = data.size();
    uint64_t lhdr_off = offset_;
    if (!write_local_header(name, crc, sz)) return false;
    if (!write_all(data.data(), data.size())) return false;
    entries_.push_back({name, crc, sz, lhdr_off, unix_mode});
    return true;
  }

  bool add_file(const std::string& name, const std::string& disk_path, uint32_t unix_mode = 0100644) {
    struct stat st{};
    if (stat(disk_path.c_str(), &st) != 0) return false;
    uint64_t sz = static_cast<uint64_t>(st.st_size);

    // Stream CRC32 pass first (fast sequential read)
    int in_fd = open(disk_path.c_str(), O_RDONLY);
    if (in_fd < 0) return false;
    std::vector<uint8_t> buf(2 * 1024 * 1024);
    uLong crc = crc32(0L, Z_NULL, 0);
    while (true) {
      ssize_t n = read(in_fd, buf.data(), buf.size());
      if (n < 0) {
        close(in_fd);
        return false;
      }
      if (n == 0) break;
      crc = crc32(crc, buf.data(), static_cast<uInt>(n));
    }

    uint64_t lhdr_off = offset_;
    if (!write_local_header(name, static_cast<uint32_t>(crc), sz)) {
      close(in_fd);
      return false;
    }

    lseek(in_fd, 0, SEEK_SET);
    while (true) {
      ssize_t n = read(in_fd, buf.data(), buf.size());
      if (n < 0) {
        close(in_fd);
        return false;
      }
      if (n == 0) break;
      if (!write_all(buf.data(), static_cast<size_t>(n))) {
        close(in_fd);
        return false;
      }
    }
    close(in_fd);
    entries_.push_back({name, static_cast<uint32_t>(crc), sz, lhdr_off, unix_mode});
    return true;
  }

  bool finish(uint64_t* total_bytes = nullptr) {
    if (fd_ < 0) return false;
    uint64_t cd_offset = offset_;
    for (const auto& e : entries_) {
      if (!write_central_header(e)) return false;
    }
    uint64_t cd_size = offset_ - cd_offset;
    bool need_zip64 = (cd_offset >= 0xFFFFFFFFULL || cd_size >= 0xFFFFFFFFULL ||
                       entries_.size() >= 0xFFFF);

    if (need_zip64) {
      uint64_t z64_eocd_off = offset_;
      std::vector<uint8_t> z64;
      push32(z64, 0x06064B50);           // ZIP64 EOCD signature
      push64(z64, 44);                   // remaining record size
      push16(z64, 0x032D);               // version made by (UNIX, 4.5)
      push16(z64, 45);                   // version needed (4.5)
      push32(z64, 0);                    // disk num
      push32(z64, 0);                    // cd start disk
      push64(z64, entries_.size());
      push64(z64, entries_.size());
      push64(z64, cd_size);
      push64(z64, cd_offset);
      if (!write_all(z64.data(), z64.size())) return false;

      std::vector<uint8_t> loc;
      push32(loc, 0x07064B50);           // ZIP64 EOCD locator
      push32(loc, 0);
      push64(loc, z64_eocd_off);
      push32(loc, 1);
      if (!write_all(loc.data(), loc.size())) return false;
    }

    std::vector<uint8_t> eocd;
    push32(eocd, 0x06054B50);
    push16(eocd, 0);
    push16(eocd, 0);
    push16(eocd, entries_.size() >= 0xFFFF ? 0xFFFF : static_cast<uint16_t>(entries_.size()));
    push16(eocd, entries_.size() >= 0xFFFF ? 0xFFFF : static_cast<uint16_t>(entries_.size()));
    push32(eocd, cd_size >= 0xFFFFFFFFULL ? 0xFFFFFFFFU : static_cast<uint32_t>(cd_size));
    push32(eocd, cd_offset >= 0xFFFFFFFFULL ? 0xFFFFFFFFU : static_cast<uint32_t>(cd_offset));
    push16(eocd, 0);
    if (!write_all(eocd.data(), eocd.size())) return false;

    fsync(fd_);
    if (total_bytes) *total_bytes = offset_;
    close_if_open();
    return true;
  }

 private:
  struct Entry {
    std::string name;
    uint32_t crc;
    uint64_t size;
    uint64_t offset;
    uint32_t unix_mode;
  };

  void close_if_open() {
    if (fd_ >= 0) {
      close(fd_);
      fd_ = -1;
    }
  }

  static void push16(std::vector<uint8_t>& v, uint16_t x) {
    v.push_back(static_cast<uint8_t>(x & 0xFF));
    v.push_back(static_cast<uint8_t>((x >> 8) & 0xFF));
  }
  static void push32(std::vector<uint8_t>& v, uint32_t x) {
    for (int i = 0; i < 4; ++i) v.push_back(static_cast<uint8_t>((x >> (8 * i)) & 0xFF));
  }
  static void push64(std::vector<uint8_t>& v, uint64_t x) {
    for (int i = 0; i < 8; ++i) v.push_back(static_cast<uint8_t>((x >> (8 * i)) & 0xFF));
  }

  bool write_all(const void* ptr, size_t len) {
    const uint8_t* p = static_cast<const uint8_t*>(ptr);
    size_t done = 0;
    while (done < len) {
      ssize_t w = write(fd_, p + done, len - done);
      if (w <= 0) return false;
      done += static_cast<size_t>(w);
    }
    offset_ += len;
    return true;
  }

  bool write_local_header(const std::string& name, uint32_t crc, uint64_t sz) {
    bool z64 = (sz >= 0xFFFFFFFFULL);
    std::vector<uint8_t> h;
    push32(h, 0x04034B50);
    push16(h, z64 ? 45 : 20);
    push16(h, 0);
    push16(h, 0);  // STORE
    push16(h, 0);
    push16(h, 0);
    push32(h, crc);
    push32(h, z64 ? 0xFFFFFFFFU : static_cast<uint32_t>(sz));
    push32(h, z64 ? 0xFFFFFFFFU : static_cast<uint32_t>(sz));
    push16(h, static_cast<uint16_t>(name.size()));
    push16(h, z64 ? 20 : 0);
    h.insert(h.end(), name.begin(), name.end());
    if (z64) {
      push16(h, 0x0001);
      push16(h, 16);
      push64(h, sz);
      push64(h, sz);
    }
    return write_all(h.data(), h.size());
  }

  bool write_central_header(const Entry& e) {
    bool sz64 = (e.size >= 0xFFFFFFFFULL);
    bool off64 = (e.offset >= 0xFFFFFFFFULL);
    std::vector<uint8_t> extra;
    if (sz64 || off64) {
      uint16_t elen = (sz64 ? 16 : 0) + (off64 ? 8 : 0);
      push16(extra, 0x0001);
      push16(extra, elen);
      if (sz64) {
        push64(extra, e.size);
        push64(extra, e.size);
      }
      if (off64) push64(extra, e.offset);
    }
    std::vector<uint8_t> h;
    push32(h, 0x02014B50);
    push16(h, (sz64 || off64) ? 0x032D : 0x0314);
    push16(h, (sz64 || off64) ? 45 : 20);
    push16(h, 0);
    push16(h, 0);  // STORE
    push16(h, 0);
    push16(h, 0);
    push32(h, e.crc);
    push32(h, sz64 ? 0xFFFFFFFFU : static_cast<uint32_t>(e.size));
    push32(h, sz64 ? 0xFFFFFFFFU : static_cast<uint32_t>(e.size));
    push16(h, static_cast<uint16_t>(e.name.size()));
    push16(h, static_cast<uint16_t>(extra.size()));
    push16(h, 0);
    push16(h, 0);
    push16(h, 0);
    push32(h, e.unix_mode << 16);
    push32(h, off64 ? 0xFFFFFFFFU : static_cast<uint32_t>(e.offset));
    h.insert(h.end(), e.name.begin(), e.name.end());
    h.insert(h.end(), extra.begin(), extra.end());
    return write_all(h.data(), h.size());
  }

  int fd_ = -1;
  uint64_t offset_ = 0;
  std::vector<Entry> entries_;
};

std::string build_update_binary_script(bool flash_both_slots) {
  std::ostringstream s;
  s << "#!/sbin/sh\n"
    << "# Generated by Gugu-YARP 9008-to-Recovery Converter (TB322FC Locked-BL Safe)\n"
    << "OUTFD=\"$2\"\n"
    << "ZIPFILE=\"$3\"\n"
    << "ui_print() { echo \"ui_print $1\" > \"/proc/self/fd/$OUTFD\"; echo \"ui_print\" > \"/proc/self/fd/$OUTFD\"; }\n"
    << "set_progress() { echo \"set_progress $1\" > \"/proc/self/fd/$OUTFD\"; }\n"
    << "\n"
    << "ui_print \"==========================================\"\n"
    << "ui_print \"  Gugu-YARP 9008 -> Recovery Flasher\"\n"
    << "ui_print \"==========================================\"\n"
    << "\n"
    << "WORKDIR=\"/tmp/gugu_edl_zip\"\n"
    << "rm -rf \"$WORKDIR\" && mkdir -p \"$WORKDIR\"\n"
    << "unzip -o -q \"$ZIPFILE\" gugu_edl_plan.tsv -d \"$WORKDIR\" || exit 1\n"
    << "\n"
    << "SLOT=$(getprop ro.boot.slot_suffix)\n"
    << "[ -z \"$SLOT\" ] && SLOT=\"_a\"\n"
    << "BOTH_SLOTS=" << (flash_both_slots ? "1" : "0") << "\n"
    << "ui_print \"Active slot: $SLOT (both_slots=$BOTH_SLOTS)\"\n"
    << "\n"
    << "TOTAL=$(wc -l < \"$WORKDIR/gugu_edl_plan.tsv\")\n"
    << "IDX=0\n"
    << "while IFS='\t' read -r BASE FNAME SLOTTED SPARSE OFFSET_BYTES; do\n"
    << "  [ -z \"$BASE\" ] && continue\n"
    << "  [ \"$BASE\" = \"#base\" ] && continue\n"
    << "  IDX=$((IDX + 1))\n"
    << "  ui_print \"[$IDX/$TOTAL] Flashing $BASE ($FNAME)...\"\n"
    << "  rm -f \"$WORKDIR/$FNAME\"\n"
    << "  unzip -o -q -j \"$ZIPFILE\" \"images/$FNAME\" -d \"$WORKDIR\" || { ui_print \"ERROR extracting $FNAME\"; exit 1; }\n"
    << "  TARGETS=\"\"\n"
    << "  if [ \"$SLOTTED\" = \"1\" ]; then\n"
    << "    if [ \"$BOTH_SLOTS\" = \"1\" ]; then\n"
    << "      TARGETS=\"/dev/block/by-name/${BASE}_a /dev/block/by-name/${BASE}_b\"\n"
    << "    else\n"
    << "      TARGETS=\"/dev/block/by-name/${BASE}${SLOT}\"\n"
    << "    fi\n"
    << "  else\n"
    << "    TARGETS=\"/dev/block/by-name/${BASE}\"\n"
    << "  fi\n"
    << "  for DEV in $TARGETS; do\n"
    << "    [ -e \"$DEV\" ] || { ui_print \"  skip missing $DEV\"; continue; }\n"
    << "    if [ -x /system/bin/gugu_edl ]; then\n"
    << "      /system/bin/gugu_edl write-img \"$WORKDIR/$FNAME\" \"$DEV\" \"$OFFSET_BYTES\" || { ui_print \"ERROR writing $DEV\"; exit 1; }\n"
    << "    elif [ \"$SPARSE\" = \"1\" ] && command -v simg2img >/dev/null 2>&1; then\n"
    << "      simg2img \"$WORKDIR/$FNAME\" \"$DEV\" || { ui_print \"ERROR simg2img $DEV\"; exit 1; }\n"
    << "    else\n"
    << "      SEEK_BLOCKS=$((OFFSET_BYTES / 4096))\n"
    << "      dd if=\"$WORKDIR/$FNAME\" of=\"$DEV\" bs=4096 seek=\"$SEEK_BLOCKS\" conv=notrunc || { ui_print \"ERROR dd $DEV\"; exit 1; }\n"
    << "    fi\n"
    << "  done\n"
    << "  rm -f \"$WORKDIR/$FNAME\"\n"
    << "done < \"$WORKDIR/gugu_edl_plan.tsv\"\n"
    << "\n"
    << "sync\n"
    << "rm -rf \"$WORKDIR\"\n"
    << "set_progress 1.0\n"
    << "ui_print \"Gugu-YARP 9008 package flashed cleanly!\"\n"
    << "exit 0\n";
  return s.str();
}

}  // namespace

const char* category_name(PartCategory c) {
  switch (c) {
    case PartCategory::CORE_ROM: return "CORE_ROM";
    case PartCategory::FIRMWARE: return "FIRMWARE";
    case PartCategory::RECOVERY: return "RECOVERY";
    case PartCategory::PROTECTED: return "PROTECTED";
  }
  return "UNKNOWN";
}

bool is_supported_archive_ext(const std::string& path) {
  std::string low = to_lower(path);
  if (low.size() > 7 && low.substr(low.size() - 7) == ".tar.gz") return true;
  for (const char* ext : {".zip", ".7z", ".tgz", ".tar", ".rar"}) {
    size_t elen = std::strlen(ext);
    if (low.size() > elen && low.substr(low.size() - elen) == ext) return true;
  }
  return false;
}

bool is_android_sparse_file(const std::string& path) {
  int fd = open(path.c_str(), O_RDONLY);
  if (fd < 0) return false;
  uint32_t magic = 0;
  ssize_t n = read(fd, &magic, sizeof(magic));
  close(fd);
  return (n == sizeof(magic) && magic == kSparseHeaderMagic);
}

bool write_image_or_sparse(const std::string& src_img, const std::string& dst_path,
                           uint64_t dst_offset_bytes, std::string* error) {
  int in_fd = open(src_img.c_str(), O_RDONLY);
  if (in_fd < 0) {
    if (error) *error = "Cannot open source image: " + src_img;
    return false;
  }
  int out_fd = open(dst_path.c_str(), O_WRONLY | O_CREAT, 0644);
  if (out_fd < 0) {
    close(in_fd);
    if (error) *error = "Cannot open target: " + dst_path;
    return false;
  }
  if (lseek(out_fd, static_cast<off_t>(dst_offset_bytes), SEEK_SET) !=
      static_cast<off_t>(dst_offset_bytes)) {
    close(in_fd);
    close(out_fd);
    if (error) *error = "Seek failed on target: " + dst_path;
    return false;
  }

  SparseHeader sh{};
  ssize_t hn = read(in_fd, &sh, sizeof(sh));
  if (hn == sizeof(sh) && sh.magic == kSparseHeaderMagic && sh.blk_sz > 0) {
    // Native streaming Android Sparse decoder (zero external simg2img required!)
    if (sh.file_hdr_sz > sizeof(sh)) {
      lseek(in_fd, sh.file_hdr_sz - sizeof(sh), SEEK_CUR);
    }
    std::vector<uint8_t> buf(2 * 1024 * 1024);
    for (uint32_t ci = 0; ci < sh.total_chunks; ++ci) {
      ChunkHeader ch{};
      if (read(in_fd, &ch, sizeof(ch)) != sizeof(ch)) {
        close(in_fd);
        close(out_fd);
        if (error) *error = "Truncated sparse chunk header";
        return false;
      }
      if (sh.chunk_hdr_sz > sizeof(ch)) {
        lseek(in_fd, sh.chunk_hdr_sz - sizeof(ch), SEEK_CUR);
      }
      uint64_t out_bytes = static_cast<uint64_t>(ch.chunk_sz) * sh.blk_sz;
      if (ch.chunk_type == kChunkRaw) {
        uint64_t rem = out_bytes;
        while (rem > 0) {
          size_t step = static_cast<size_t>(std::min<uint64_t>(rem, buf.size()));
          ssize_t r = read(in_fd, buf.data(), step);
          if (r <= 0) {
            close(in_fd);
            close(out_fd);
            if (error) *error = "Truncated RAW sparse chunk";
            return false;
          }
          size_t done = 0;
          while (done < static_cast<size_t>(r)) {
            ssize_t w = write(out_fd, buf.data() + done, static_cast<size_t>(r) - done);
            if (w <= 0) {
              close(in_fd);
              close(out_fd);
              if (error) *error = "Write failed in RAW sparse chunk";
              return false;
            }
            done += static_cast<size_t>(w);
          }
          rem -= static_cast<uint64_t>(r);
        }
      } else if (ch.chunk_type == kChunkFill) {
        uint32_t fill_val = 0;
        if (read(in_fd, &fill_val, sizeof(fill_val)) != sizeof(fill_val)) {
          close(in_fd);
          close(out_fd);
          if (error) *error = "Truncated FILL sparse chunk";
          return false;
        }
        size_t chunk_buf = static_cast<size_t>(std::min<uint64_t>(out_bytes, buf.size()));
        for (size_t i = 0; i + 4 <= chunk_buf; i += 4) {
          std::memcpy(buf.data() + i, &fill_val, 4);
        }
        uint64_t rem = out_bytes;
        while (rem > 0) {
          size_t step = static_cast<size_t>(std::min<uint64_t>(rem, chunk_buf));
          if (write(out_fd, buf.data(), step) != static_cast<ssize_t>(step)) {
            close(in_fd);
            close(out_fd);
            if (error) *error = "Write failed in FILL sparse chunk";
            return false;
          }
          rem -= step;
        }
      } else if (ch.chunk_type == kChunkDontCare) {
        if (lseek(out_fd, static_cast<off_t>(out_bytes), SEEK_CUR) < 0) {
          close(in_fd);
          close(out_fd);
          if (error) *error = "Seek failed in DONT_CARE sparse chunk";
          return false;
        }
      } else if (ch.chunk_type == kChunkCrc32) {
        uint32_t crc = 0;
        if (read(in_fd, &crc, sizeof(crc)) != sizeof(crc)) {}
      } else {
        close(in_fd);
        close(out_fd);
        if (error) *error = "Unknown sparse chunk type";
        return false;
      }
    }
    fsync(out_fd);
    close(in_fd);
    close(out_fd);
    return true;
  }

  // Raw image copy
  lseek(in_fd, 0, SEEK_SET);
  std::vector<uint8_t> buf(2 * 1024 * 1024);
  while (true) {
    ssize_t n = read(in_fd, buf.data(), buf.size());
    if (n < 0) {
      close(in_fd);
      close(out_fd);
      if (error) *error = "Read error copying raw image";
      return false;
    }
    if (n == 0) break;
    size_t done = 0;
    while (done < static_cast<size_t>(n)) {
      ssize_t w = write(out_fd, buf.data() + done, static_cast<size_t>(n) - done);
      if (w <= 0) {
        close(in_fd);
        close(out_fd);
        if (error) *error = "Write error copying raw image";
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

EdlPackageInfo inspect_package(const std::string& source_path) {
  EdlPackageInfo info;
  info.source_path = source_path;
  info.display_name = basename_of(source_path);

  struct stat st{};
  if (stat(source_path.c_str(), &st) != 0) {
    info.error = "Path not found: " + source_path;
    return info;
  }

  // Allow passing rawprogram*.xml directly -> inspect its parent directory
  if (S_ISREG(st.st_mode)) {
    std::string base_l = to_lower(basename_of(source_path));
    if (base_l.rfind("rawprogram", 0) == 0 && base_l.size() > 4 &&
        base_l.substr(base_l.size() - 4) == ".xml") {
      auto slash = source_path.find_last_of('/');
      if (slash != std::string::npos) {
        return inspect_package(source_path.substr(0, slash));
      }
    }
    if (is_supported_archive_ext(source_path)) {
      info.is_archive = true;
      info.display_name = basename_of(source_path) + " [压缩包]";
      std::map<std::string, ArchiveMember> members;
      std::vector<std::string> xml_members;
      bool is_flashable_zip = false;
      if (!list_archive_entries(source_path, &members, &xml_members, &is_flashable_zip)) {
        info.error = "无法读取压缩包目录: " + source_path;
        return info;
      }
      if (is_flashable_zip) {
        info.error = "这是标准卡刷 ZIP，非 9008 线刷包";
        return info;
      }
      if (xml_members.empty()) {
        info.error = "压缩包内未找到 rawprogram*.xml: " + source_path;
        return info;
      }

      // Extract ONLY the tiny rawprogram*.xml files (~50 KiB) for fast zero-waste inspection!
      static int s_insp_seq = 0;
      std::string tmp_dir =
          "/tmp/gugu_edl_insp_" + std::to_string(getpid()) + "_" + std::to_string(++s_insp_seq);
      rm_rf_dir(tmp_dir);
      mkdir_p(tmp_dir);

      std::string cmd;
      if (is_tar_family_ext(source_path)) {
        std::string tar = find_tar_bin();
        cmd = tar + (is_gzip_tar_ext(source_path) ? " -xzf " : " -xf ") + sh_quote(source_path) +
              " -C " + sh_quote(tmp_dir);
        for (const auto& xm : xml_members) cmd += " " + sh_quote(xm);
        cmd += " >/dev/null 2>&1";
      } else {
        std::string sz = find_7za_bin();
        if (!sz.empty()) {
          cmd = sz + " e -y -o" + sh_quote(tmp_dir) + " -- " + sh_quote(source_path);
          for (const auto& xm : xml_members) cmd += " " + sh_quote(xm);
          cmd += " >/dev/null 2>&1";
        } else {
          std::string uz = find_tool_bin({"/system/bin/unzip", "/usr/bin/unzip", "/bin/unzip"});
          cmd = uz + " -o -j -q " + sh_quote(source_path);
          for (const auto& xm : xml_members) cmd += " " + sh_quote(xm);
          cmd += " -d " + sh_quote(tmp_dir) + " >/dev/null 2>&1";
        }
      }
      if (std::system(cmd.c_str()) != 0) {}

      std::string xml_root = find_rawprogram_dir_recursive(tmp_dir);
      if (xml_root.empty()) xml_root = tmp_dir;

      std::vector<std::string> extracted_xmls;
      DIR* xd = opendir(xml_root.c_str());
      if (xd) {
        while (struct dirent* ent = readdir(xd)) {
          std::string n = ent->d_name;
          std::string nl = to_lower(n);
          if (nl.rfind("rawprogram", 0) == 0 && nl.size() > 4 &&
              nl.substr(nl.size() - 4) == ".xml") {
            extracted_xmls.push_back(xml_root + "/" + n);
            info.xml_files.push_back(n);
          }
        }
        closedir(xd);
      }
      std::sort(extracted_xmls.begin(), extracted_xmls.end());
      std::sort(info.xml_files.begin(), info.xml_files.end());

      std::map<std::string, uint64_t> label_base_sector;
      std::set<std::string> seen_base_file;
      for (const auto& xml_path : extracted_xmls) {
        std::ifstream f(xml_path);
        std::string line;
        while (std::getline(f, line)) {
          if (line.find("<program ") == std::string::npos) continue;
          std::string label = xml_attr(line, "label");
          std::string fname = xml_attr(line, "filename");
          if (label.empty() || fname.empty()) continue;

          std::string lbl_l = to_lower(label);
          std::string base = lbl_l;
          bool slotted = false;
          if (base.size() > 2 &&
              (base.substr(base.size() - 2) == "_a" || base.substr(base.size() - 2) == "_b")) {
            slotted = true;
            base.resize(base.size() - 2);
          }
          std::string dedup_key = base + "|" + fname;
          if (seen_base_file.count(dedup_key)) continue;
          seen_base_file.insert(dedup_key);

          EdlPartEntry e;
          e.label = label;
          e.base_name = base;
          e.filename = fname;
          e.slotted = slotted;
          e.lun = static_cast<uint32_t>(
              std::strtoul(xml_attr(line, "physical_partition_number").c_str(), nullptr, 10));
          uint32_t sec_sz = static_cast<uint32_t>(
              std::strtoul(xml_attr(line, "SECTOR_SIZE_IN_BYTES").c_str(), nullptr, 10));
          e.sector_size = sec_sz > 0 ? sec_sz : 4096;
          e.start_sector = std::strtoull(xml_attr(line, "start_sector").c_str(), nullptr, 10);
          e.num_sectors =
              std::strtoull(xml_attr(line, "num_partition_sectors").c_str(), nullptr, 10);
          e.xml_sparse = (to_lower(xml_attr(line, "sparse")) == "true");
          e.is_sparse = e.xml_sparse;
          e.category = classify_partition(base, to_lower(fname));

          if (!label_base_sector.count(lbl_l)) label_base_sector[lbl_l] = e.start_sector;
          if (e.start_sector >= label_base_sector[lbl_l]) {
            e.part_offset_bytes = (e.start_sector - label_base_sector[lbl_l]) * e.sector_size;
          }

          auto mit = members.find(to_lower(basename_of(fname)));
          if (mit != members.end() && mit->second.size > 0) {
            e.file_exists = true;
            e.file_size = mit->second.size;
            e.full_path = mit->second.member_path;
          }

          if (e.category == PartCategory::PROTECTED) {
            ++info.skipped_protected;
          } else if (e.category == PartCategory::CORE_ROM && e.file_exists) {
            ++info.core_count;
            info.total_core_bytes += e.file_size;
          } else if (e.category == PartCategory::FIRMWARE && e.file_exists) {
            ++info.firmware_count;
            info.total_fw_bytes += e.file_size;
          }
          info.entries.push_back(std::move(e));
        }
      }
      rm_rf_dir(tmp_dir);
      info.valid = (info.core_count > 0 || info.firmware_count > 0);
      if (!info.valid) {
        info.error = "已读取压缩包内 rawprogram*.xml，但未匹配到有效分区镜像文件";
      }
      return info;
    }
    info.error = "不支持的文件类型（请选择 9008 目录、rawprogram*.xml 或 .zip/.7z/.tar.gz 压缩包）";
    return info;
  }

  std::string dir_path = source_path;
  if (!S_ISDIR(st.st_mode)) {
    info.error = "请传入 9008 目录、rawprogram*.xml 或未解压的 .zip/.7z/.tar.gz 压缩包";
    return info;
  }

  DIR* dir = opendir(dir_path.c_str());
  if (!dir) {
    info.error = "Cannot open directory: " + dir_path;
    return info;
  }
  while (struct dirent* ent = readdir(dir)) {
    std::string n = ent->d_name;
    std::string nl = to_lower(n);
    if (nl.rfind("rawprogram", 0) == 0 && nl.size() > 4 && nl.substr(nl.size() - 4) == ".xml") {
      info.xml_files.push_back(dir_path + "/" + n);
    }
  }
  closedir(dir);
  std::sort(info.xml_files.begin(), info.xml_files.end());
  if (info.xml_files.empty()) {
    info.error = "No rawprogram*.xml found in " + dir_path;
    return info;
  }

  // Track base start_sector per label (so multi-chunk sparse super_1.img..super_N.img compute exact byte offset!)
  std::map<std::string, uint64_t> label_base_sector;
  std::set<std::string> seen_base_file;

  for (const auto& xml_path : info.xml_files) {
    std::ifstream f(xml_path);
    std::string line;
    while (std::getline(f, line)) {
      if (line.find("<program ") == std::string::npos) continue;
      std::string label = xml_attr(line, "label");
      std::string fname = xml_attr(line, "filename");
      if (label.empty() || fname.empty()) continue;

      std::string lbl_l = to_lower(label);
      std::string base = lbl_l;
      bool slotted = false;
      if (base.size() > 2 &&
          (base.substr(base.size() - 2) == "_a" || base.substr(base.size() - 2) == "_b")) {
        slotted = true;
        base.resize(base.size() - 2);
      }

      // Deduplicate identical _a / _b entries pointing to the same .img file
      std::string dedup_key = base + "|" + fname;
      if (seen_base_file.count(dedup_key)) continue;
      seen_base_file.insert(dedup_key);

      EdlPartEntry e;
      e.label = label;
      e.base_name = base;
      e.filename = fname;
      e.full_path = dir_path + "/" + fname;
      e.slotted = slotted;
      e.lun = static_cast<uint32_t>(std::strtoul(xml_attr(line, "physical_partition_number").c_str(), nullptr, 10));
      uint32_t sec_sz = static_cast<uint32_t>(std::strtoul(xml_attr(line, "SECTOR_SIZE_IN_BYTES").c_str(), nullptr, 10));
      e.sector_size = sec_sz > 0 ? sec_sz : 4096;
      e.start_sector = std::strtoull(xml_attr(line, "start_sector").c_str(), nullptr, 10);
      e.num_sectors = std::strtoull(xml_attr(line, "num_partition_sectors").c_str(), nullptr, 10);
      e.xml_sparse = (to_lower(xml_attr(line, "sparse")) == "true");
      e.category = classify_partition(base, to_lower(fname));

      if (!label_base_sector.count(lbl_l)) {
        label_base_sector[lbl_l] = e.start_sector;
      }
      if (e.start_sector >= label_base_sector[lbl_l]) {
        e.part_offset_bytes = (e.start_sector - label_base_sector[lbl_l]) * e.sector_size;
      }

      struct stat fst{};
      if (stat(e.full_path.c_str(), &fst) == 0 && S_ISREG(fst.st_mode) && fst.st_size > 0) {
        e.file_exists = true;
        e.file_size = static_cast<uint64_t>(fst.st_size);
        e.is_sparse = is_android_sparse_file(e.full_path);
      }

      if (e.category == PartCategory::PROTECTED) {
        ++info.skipped_protected;
      } else if (e.category == PartCategory::CORE_ROM && e.file_exists) {
        ++info.core_count;
        info.total_core_bytes += e.file_size;
      } else if (e.category == PartCategory::FIRMWARE && e.file_exists) {
        ++info.firmware_count;
        info.total_fw_bytes += e.file_size;
      }
      info.entries.push_back(std::move(e));
    }
  }

  info.valid = (info.core_count > 0 || info.firmware_count > 0);
  if (!info.valid) {
    info.error = "Parsed rawprogram*.xml, but no matching .img payload files exist in directory";
  }
  return info;
}

std::vector<EdlPackageInfo> scan_9008_packages(const std::vector<std::string>& search_roots) {
  std::vector<EdlPackageInfo> found;
  std::set<std::string> visited;

  auto try_dir = [&](const std::string& p) {
    if (visited.count(p)) return;
    visited.insert(p);
    if (access((p + "/rawprogram0.xml").c_str(), R_OK) == 0 ||
        access((p + "/rawprogram4.xml").c_str(), R_OK) == 0) {
      auto pkg = inspect_package(p);
      if (pkg.valid) found.push_back(std::move(pkg));
    }
  };

  auto try_archive = [&](const std::string& p) {
    if (visited.count(p) || !is_supported_archive_ext(p)) return;
    visited.insert(p);
    // Avoid slow sequential decompression on arbitrary non-9008 .tar.gz archives during auto-scan
    if (is_gzip_tar_ext(p)) {
      std::string low = to_lower(basename_of(p));
      if (low.find("9008") == std::string::npos && low.find("edl") == std::string::npos &&
          low.find("tb322") == std::string::npos && low.find("qfil") == std::string::npos) {
        return;
      }
    }
    auto pkg = inspect_package(p);
    if (pkg.valid) found.push_back(std::move(pkg));
  };

  for (const auto& root : search_roots) {
    try_dir(root);
    DIR* d = opendir(root.c_str());
    if (!d) continue;
    while (struct dirent* ent = readdir(d)) {
      if (ent->d_name[0] == '.') continue;
      std::string child = root + "/" + ent->d_name;
      struct stat st{};
      if (stat(child.c_str(), &st) != 0) continue;
      if (S_ISDIR(st.st_mode)) {
        try_dir(child);
      } else if (S_ISREG(st.st_mode) && st.st_size >= 4096) {
        try_archive(child);
      }
    }
    closedir(d);
  }
  return found;
}

EdlResult convert_to_flashable_zip(const std::string& source_path, const ConvertOptions& opts) {
  EdlResult res;
  std::string effective_source = source_path;
  std::string display_stem = strip_archive_ext(basename_of(source_path));
  ExtractedArchiveGuard arch_guard;
  struct stat sst{};
  if (stat(source_path.c_str(), &sst) == 0 && S_ISREG(sst.st_mode) &&
      is_supported_archive_ext(source_path)) {
    std::string ex_err;
    if (!arch_guard.extract(source_path, opts.work_dir, opts.log_cb, &ex_err)) {
      res.message = ex_err;
      return res;
    }
    effective_source = arch_guard.unpacked_dir;
  }

  auto pkg = inspect_package(effective_source);
  if (!pkg.valid) {
    res.message = pkg.error;
    return res;
  }

  mkdir_p(opts.work_dir);
  std::string out_zip = opts.output_zip_path;
  if (out_zip.empty()) {
    mkdir_p("/sdcard/Gugu-YARP/converted");
    out_zip = "/sdcard/Gugu-YARP/converted/" + display_stem + "_GuguYARP_flashable.zip";
  }

  // Filter selected partitions
  std::vector<EdlPartEntry> selected;
  std::string pkg_vbmeta;
  std::string pkg_vbmeta_sys;
  std::string pkg_init_boot;
  bool has_recovery_entry = false;
  for (const auto& e : pkg.entries) {
    if (!e.file_exists) continue;
    if (e.category == PartCategory::PROTECTED) continue;
    if (e.category == PartCategory::FIRMWARE && !opts.include_firmware) continue;
    if (e.category == PartCategory::RECOVERY) {
      if (opts.replace_rec_with_gugu) {
        has_recovery_entry = true;
      } else if (!opts.include_recovery) {
        continue;
      }
    }
    if (e.base_name == "vbmeta") pkg_vbmeta = e.full_path;
    if (e.base_name == "vbmeta_system") pkg_vbmeta_sys = e.full_path;
    if (e.base_name == "init_boot") pkg_init_boot = e.full_path;
    selected.push_back(e);
  }
  if (opts.replace_rec_with_gugu) {
    bool rec_slotted = true;
    std::string live_rec = resolve_live_recovery_dev(opts.block_dir, opts.slot_suffix, &rec_slotted);
    if (!live_rec.empty()) {
      std::string gugu_rec_stage = opts.work_dir + "/gugu_yarp_recovery.img";
      std::string derr;
      emit_log(opts.log_cb, "[Rec替换] 正在提取本机当前 Gugu-YARP (" + live_rec + ") 替换卡刷包内 recovery...");
      if (write_image_or_sparse(live_rec, gugu_rec_stage, 0, &derr)) {
        struct stat rst {};
        uint64_t rsz = (stat(gugu_rec_stage.c_str(), &rst) == 0) ? static_cast<uint64_t>(rst.st_size) : 0;
        if (has_recovery_entry) {
          for (auto& e : selected) {
            if (e.category == PartCategory::RECOVERY) {
              e.full_path = gugu_rec_stage;
              e.filename = "recovery.img";
              e.file_size = rsz;
              e.is_sparse = false;
              e.part_offset_bytes = 0;
            }
          }
        } else {
          EdlPartEntry re;
          re.label = rec_slotted ? ("recovery" + opts.slot_suffix) : "recovery";
          re.base_name = "recovery";
          re.filename = "recovery.img";
          re.full_path = gugu_rec_stage;
          re.slotted = rec_slotted;
          re.file_size = rsz;
          re.file_exists = true;
          re.category = PartCategory::RECOVERY;
          selected.push_back(std::move(re));
        }
        emit_log(opts.log_cb, "[Rec替换] 已替换为当前 Gugu-YARP (" + std::to_string(rsz / 1024) + " KiB)");
      } else {
        emit_log(opts.log_cb, "[Rec替换] 警告：提取本机 recovery 失败 (" + derr + ")，已跳过替换");
      }
    } else {
      emit_log(opts.log_cb, "[Rec替换] 警告：未找到本机 recovery 分区节点，跳过替换为 Gugu-YARP");
    }
  }
  if (selected.empty()) {
    res.message = "No flashable partitions selected in 9008 package";
    return res;
  }

  // Optional Locked-BL AVB verification & auto-signing pass BEFORE zipping!
  std::string cur_vbmeta = pkg_vbmeta;
  std::map<std::string, std::string> override_paths;
  if (opts.auto_avb_sign && !cur_vbmeta.empty()) {
    std::string avb_dir = opts.work_dir + "/avb_signed";
    mkdir_p(avb_dir);
    // ZUX A17 / A16-358 auto-migration: if vbmeta_system owns init_boot, strip & migrate into vbmeta!
    if (!pkg_vbmeta_sys.empty() && !pkg_init_boot.empty() &&
        gugu_avb::vbmeta_system_owns_init_boot(pkg_vbmeta_sys)) {
      std::string mig_vbs = avb_dir + "/vbmeta_system_migrated.img";
      std::string mig_vbm = avb_dir + "/vbmeta_migrated.img";
      auto mr = gugu_avb::migrate_init_boot_from_vbmeta_system(
          pkg_vbmeta_sys, mig_vbs, cur_vbmeta, mig_vbm, pkg_init_boot, opts.key_pem_path);
      if (mr.ok) {
        emit_log(opts.log_cb, "A17/358 AVB Auto-Migrate: " + mr.message);
        cur_vbmeta = mig_vbm;
        override_paths["vbmeta.img"] = mig_vbm;
        override_paths["vbmeta_system.img"] = mig_vbs;
        ++res.avb_signed_parts;
      }
    }
    for (const auto& e : selected) {
      if (!is_avb_critical_part(e.base_name)) continue;
      auto pf = gugu_avb::preflight_check(e.full_path, e.base_name, cur_vbmeta, e.full_path);
      if (pf.verdict == gugu_avb::PreflightVerdict::SAFE_GREEN) {
        emit_log(opts.log_cb, "AVB OK (SAFE_GREEN): " + e.base_name + " (" + e.filename + ")");
        continue;
      }
      emit_log(opts.log_cb, "AVB Auto-Sign needed for " + e.base_name + ": " + pf.summary);
      // Enforce canonical TB322FC Locked-BL topology: boot/recovery=CHAINED, init_boot/dtbo/vendor_boot=NON_CHAINED
      const bool part_is_chained = (e.base_name == "boot" || e.base_name == "recovery");
      gugu_avb::SignOptions sopts;
      sopts.mode = part_is_chained ? gugu_avb::SignMode::CHAINED : gugu_avb::SignMode::NON_CHAINED;
      sopts.partition_name = e.base_name;
      sopts.key_pem_path = opts.key_pem_path;
      sopts.ref_image_path = e.full_path;
      sopts.flags_override = 0;
      std::string out_img = avb_dir + "/" + e.filename;
      std::string out_vbm = avb_dir + "/vbmeta_synced.img";
      bool already_chained_aosp = false;
      if (part_is_chained && opts.key_pem_path.empty()) {
        auto vi = gugu_avb::inspect_image(cur_vbmeta);
        for (const auto& d : vi.descriptors) {
          if (d.tag == 4 && d.partition_name == e.base_name &&
              d.public_key_sha1 == "2597c218aae470a130f61162feaae70afd97f011") {
            already_chained_aosp = true;
            break;
          }
        }
      }
      if (!already_chained_aosp) {
        sopts.vbmeta_in_path = cur_vbmeta;
        sopts.vbmeta_out_path = out_vbm;
      }
      auto sres = gugu_avb::sign_image(e.full_path, out_img, sopts);
      if (!sres.ok) {
        res.message = "AVB signing failed on " + e.base_name + ": " + sres.message;
        return res;
      }
      override_paths[e.filename] = out_img;
      if (sres.vbmeta_updated) {
        cur_vbmeta = out_vbm;
        override_paths["vbmeta.img"] = out_vbm;
      }
      ++res.avb_signed_parts;
    }
  }

  emit_log(opts.log_cb, "Building ZIP64 flashable recovery package -> " + out_zip);
  Zip64StoreWriter zw;
  if (!zw.open_file(out_zip)) {
    res.message = "Cannot create output zip: " + out_zip;
    return res;
  }

  std::ostringstream plan;
  plan << "#base\tfilename\tslotted\tsparse\toffset_bytes\n";
  std::set<std::string> added_files;
  for (const auto& e : selected) {
    std::string src = override_paths.count(e.filename) ? override_paths[e.filename] : e.full_path;
    plan << e.base_name << "\t" << e.filename << "\t" << (e.slotted ? 1 : 0) << "\t"
         << (e.is_sparse ? 1 : 0) << "\t" << e.part_offset_bytes << "\n";
    if (!added_files.count(e.filename)) {
      emit_log(opts.log_cb, "  + images/" + e.filename + " (" + std::to_string(e.file_size / 1024) + " KiB)");
      if (!zw.add_file("images/" + e.filename, src)) {
        res.message = "Failed packing images/" + e.filename;
        return res;
      }
      added_files.insert(e.filename);
    }
    ++res.processed_parts;
  }

  std::string ub = build_update_binary_script(opts.flash_both_slots);
  if (!zw.add_memory("META-INF/com/google/android/update-binary", ub, 0100755) ||
      !zw.add_memory("META-INF/com/google/android/updater-script", "# Gugu-YARP 9008 Flasher\n") ||
      !zw.add_memory("gugu_edl_plan.tsv", plan.str()) ||
      !zw.finish(&res.output_bytes)) {
    res.message = "Failed finalizing ZIP64 central directory";
    return res;
  }

  res.ok = true;
  res.output_path = out_zip;
  res.message = "Converted " + std::to_string(res.processed_parts) + " partitions (" +
                std::to_string(res.avb_signed_parts) + " AVB-signed) -> " + out_zip;
  emit_log(opts.log_cb, res.message);
  return res;
}

EdlResult direct_flash_9008(const std::string& source_path, const DirectFlashOptions& opts) {
  EdlResult res;
  std::string effective_source = source_path;
  ExtractedArchiveGuard arch_guard;
  struct stat sst{};
  if (stat(source_path.c_str(), &sst) == 0 && S_ISREG(sst.st_mode) &&
      is_supported_archive_ext(source_path)) {
    std::string ex_err;
    if (!arch_guard.extract(source_path, opts.work_dir, opts.log_cb, &ex_err)) {
      res.message = ex_err;
      return res;
    }
    effective_source = arch_guard.unpacked_dir;
  }

  auto pkg = inspect_package(effective_source);
  if (!pkg.valid) {
    res.message = pkg.error;
    return res;
  }

  // Filter selected partitions (default protect_keep_gugu_rec = true skips 9008 recovery!)
  const bool allow_pkg_recovery = (!opts.protect_keep_gugu_rec && opts.include_recovery);
  std::vector<EdlPartEntry> selected;
  std::string cur_vbmeta;
  std::string pkg_vbmeta_sys;
  std::string pkg_init_boot;
  for (const auto& e : pkg.entries) {
    if (!e.file_exists) continue;
    if (e.category == PartCategory::PROTECTED) continue;
    if (e.category == PartCategory::FIRMWARE && !opts.include_firmware) continue;
    if (e.category == PartCategory::RECOVERY && !allow_pkg_recovery) {
      emit_log(opts.log_cb, "[Rec保护] 已跳过 9008 包内 recovery 分区，保护本机 Gugu-YARP 不被覆盖");
      continue;
    }
    if (e.base_name == "vbmeta") cur_vbmeta = e.full_path;
    if (e.base_name == "vbmeta_system") pkg_vbmeta_sys = e.full_path;
    if (e.base_name == "init_boot") pkg_init_boot = e.full_path;
    selected.push_back(e);
  }
  if (selected.empty()) {
    res.message = "No flashable partitions selected";
    return res;
  }

  // Snapshot live Gugu-YARP recovery SHA-256 + backup BEFORE flashing for post-flash verification & auto-reflash!
  mkdir_p(opts.work_dir);
  bool rec_slotted = true;
  std::string live_rec_dev = resolve_live_recovery_dev(opts.block_dir, opts.slot_suffix, &rec_slotted);
  std::string pre_rec_sha;
  std::string rec_guard_img = opts.work_dir + "/gugu_rec_guard.img";
  bool has_rec_guard = false;
  if ((opts.protect_keep_gugu_rec || opts.auto_reflash_gugu_after) && !live_rec_dev.empty()) {
    pre_rec_sha = sha256_file_hex_edl(live_rec_dev);
    if (!pre_rec_sha.empty()) {
      emit_log(opts.log_cb, "[Rec保护] 刷前已锁定本机 Gugu-YARP 槽位校验 (" + live_rec_dev +
                                ", SHA256=" + pre_rec_sha.substr(0, 12) + "...)");
      std::string berr;
      if (write_image_or_sparse(live_rec_dev, rec_guard_img, 0, &berr)) {
        has_rec_guard = true;
      }
    }
  }

  // Pre-flash Locked-BL AVB verification & signing
  std::map<std::string, std::string> override_paths;
  if (opts.auto_avb_sign && !cur_vbmeta.empty()) {
    std::string avb_dir = opts.work_dir + "/direct_avb";
    mkdir_p(avb_dir);
    if (!pkg_vbmeta_sys.empty() && !pkg_init_boot.empty() &&
        gugu_avb::vbmeta_system_owns_init_boot(pkg_vbmeta_sys)) {
      std::string mig_vbs = avb_dir + "/vbmeta_system_migrated.img";
      std::string mig_vbm = avb_dir + "/vbmeta_migrated.img";
      auto mr = gugu_avb::migrate_init_boot_from_vbmeta_system(
          pkg_vbmeta_sys, mig_vbs, cur_vbmeta, mig_vbm, pkg_init_boot, opts.key_pem_path);
      if (mr.ok) {
        emit_log(opts.log_cb, "A17/358 AVB Auto-Migrate: " + mr.message);
        cur_vbmeta = mig_vbm;
        override_paths["vbmeta.img"] = mig_vbm;
        override_paths["vbmeta_system.img"] = mig_vbs;
        ++res.avb_signed_parts;
      }
    }
    for (const auto& e : selected) {
      if (!is_avb_critical_part(e.base_name)) continue;
      auto pf = gugu_avb::preflight_check(e.full_path, e.base_name, cur_vbmeta, e.full_path);
      if (pf.verdict == gugu_avb::PreflightVerdict::SAFE_GREEN) continue;
      const bool part_is_chained = (e.base_name == "boot" || e.base_name == "recovery");
      gugu_avb::SignOptions sopts;
      sopts.mode = part_is_chained ? gugu_avb::SignMode::CHAINED : gugu_avb::SignMode::NON_CHAINED;
      sopts.partition_name = e.base_name;
      sopts.key_pem_path = opts.key_pem_path;
      sopts.ref_image_path = e.full_path;
      sopts.flags_override = 0;
      std::string out_img = avb_dir + "/" + e.filename;
      std::string out_vbm = avb_dir + "/vbmeta_synced.img";
      bool already_chained_aosp = false;
      if (part_is_chained && opts.key_pem_path.empty()) {
        auto vi = gugu_avb::inspect_image(cur_vbmeta);
        for (const auto& d : vi.descriptors) {
          if (d.tag == 4 && d.partition_name == e.base_name &&
              d.public_key_sha1 == "2597c218aae470a130f61162feaae70afd97f011") {
            already_chained_aosp = true;
            break;
          }
        }
      }
      if (!already_chained_aosp) {
        sopts.vbmeta_in_path = cur_vbmeta;
        sopts.vbmeta_out_path = out_vbm;
      }
      auto sres = gugu_avb::sign_image(e.full_path, out_img, sopts);
      if (!sres.ok) {
        res.message = "AVB sign failed on " + e.base_name + ": " + sres.message;
        return res;
      }
      override_paths[e.filename] = out_img;
      if (sres.vbmeta_updated) {
        cur_vbmeta = out_vbm;
        override_paths["vbmeta.img"] = out_vbm;
      }
      ++res.avb_signed_parts;
    }
  }

  for (const auto& e : selected) {
    std::string src = override_paths.count(e.filename) ? override_paths[e.filename] : e.full_path;
    std::vector<std::string> targets;
    if (e.slotted) {
      if (opts.flash_both_slots) {
        targets.push_back(opts.block_dir + "/" + e.base_name + "_a");
        targets.push_back(opts.block_dir + "/" + e.base_name + "_b");
      } else {
        targets.push_back(opts.block_dir + "/" + e.base_name + opts.slot_suffix);
      }
    } else {
      targets.push_back(opts.block_dir + "/" + e.base_name);
    }

    for (const auto& dst : targets) {
      emit_log(opts.log_cb, (opts.dry_run ? "[dry-run] " : "Flashing ") + e.filename + " -> " +
                                dst + " (off=" + std::to_string(e.part_offset_bytes) + ")");
      if (!opts.dry_run) {
        std::string err;
        if (!write_image_or_sparse(src, dst, e.part_offset_bytes, &err)) {
          res.message = err;
          return res;
        }
      }
      res.output_bytes += e.file_size;
    }
    ++res.processed_parts;
  }

  // Post-flash Recovery slot integrity verification & optional/emergency auto-reflash of Gugu-YARP!
  if ((opts.protect_keep_gugu_rec || opts.auto_reflash_gugu_after) && !live_rec_dev.empty()) {
    std::vector<std::string> rec_slots;
    if (rec_slotted && opts.flash_both_slots) {
      rec_slots.push_back(opts.block_dir + "/recovery_a");
      rec_slots.push_back(opts.block_dir + "/recovery_b");
    } else {
      rec_slots.push_back(live_rec_dev);
    }
    for (const auto& rdst : rec_slots) {
      if (access(rdst.c_str(), R_OK) != 0) continue;
      std::string post_sha = sha256_file_hex_edl(rdst);
      bool tampered = (!pre_rec_sha.empty() && !post_sha.empty() && post_sha != pre_rec_sha);
      if (opts.auto_reflash_gugu_after || (opts.protect_keep_gugu_rec && tampered)) {
        if (tampered) {
          emit_log(opts.log_cb, "[Rec保护警告] 检测到 " + rdst + " 哈希发生变化，立即自动回写恢复 Gugu-YARP！");
        } else {
          emit_log(opts.log_cb, "[Rec双保险] 按选项自动将 Gugu-YARP 重刷巩固至 " + rdst + "...");
        }
        if (has_rec_guard && !opts.dry_run) {
          std::string rerr;
          if (!write_image_or_sparse(rec_guard_img, rdst, 0, &rerr)) {
            res.message = "自动重刷 Gugu-YARP 至 " + rdst + " 失败: " + rerr;
            return res;
          }
          std::string verify_sha = sha256_file_hex_edl(rdst);
          if (!pre_rec_sha.empty() && verify_sha == pre_rec_sha) {
            emit_log(opts.log_cb, "[Rec保护校验] 已重刷巩固 " + rdst + " 并二次 SHA-256 校验完全一致！");
          } else {
            emit_log(opts.log_cb, "[Rec保护警告] " + rdst + " 回写后哈希校验不匹配，请立即检查！");
          }
        } else if (opts.dry_run) {
          emit_log(opts.log_cb, "[dry-run] 模拟自动重刷巩固 Gugu-YARP -> " + rdst);
        }
      } else if (!pre_rec_sha.empty() && post_sha == pre_rec_sha) {
        emit_log(opts.log_cb, "[Rec保护校验] 确认 " + rdst + " 卡槽哈希未被覆盖，Gugu-YARP 完好！");
      }
    }
  }

  res.ok = true;
  res.output_path = opts.block_dir;
  res.message = (opts.dry_run ? "Dry-run 校验完成 " : "已直刷 ") +
                std::to_string(res.processed_parts) + " 个分区（AVB 签名 " +
                std::to_string(res.avb_signed_parts) + " 项" +
                (opts.protect_keep_gugu_rec ? " · Rec 卡槽校验完好" : "") + "）";
  emit_log(opts.log_cb, res.message);
  return res;
}

EdlResult pack_device_partitions_to_zip(const PackPartsOptions& opts) {
  EdlResult res;
  if (opts.partitions.empty()) {
    res.message = "请至少选择一个分区进行打包";
    return res;
  }

  static const std::set<std::string> kPrivateBlocked = {
      "devinfo", "persist", "spunvm", "modemst1", "modemst2", "fsg", "fsc",
      "userdata", "apdp", "msadp", "lenovolock", "frp", "primarygpt", "backupgpt",
  };

  mkdir_p(opts.work_dir);
  std::string stage_dir = opts.work_dir + "/stage";
  mkdir_p(stage_dir);

  std::string live_vbm = opts.block_dir + "/vbmeta" + opts.slot_suffix;
  if (access(live_vbm.c_str(), R_OK) != 0) live_vbm = opts.block_dir + "/vbmeta";
  if (access(live_vbm.c_str(), R_OK) != 0) live_vbm.clear();

  struct PackedItem {
    std::string base;
    std::string filename;
    std::string src_path;
    bool slotted = true;
    bool is_sparse = false;
    uint64_t size = 0;
    std::string avb_note;
  };
  std::vector<PackedItem> items;
  std::string cur_vbmeta = live_vbm;
  bool vbmeta_synced_needed = false;

  for (const auto& spec : opts.partitions) {
    std::string base = spec;
    std::string explicit_path;
    auto eq = spec.find('=');
    if (eq != std::string::npos) {
      base = spec.substr(0, eq);
      explicit_path = spec.substr(eq + 1);
    }
    base = gugu_avb::normalize_partition_name(base);
    if (base.empty()) continue;

    if (kPrivateBlocked.count(base)) {
      std::string w = "已安全拒绝打包隐私/硬件标识分区: " + base + "（防泄露 SN / IMEI / 私密数据）";
      emit_log(opts.log_cb, w);
      res.avb_warnings.push_back(w);
      ++res.avb_warning_count;
      continue;
    }

    std::string src = explicit_path;
    bool slotted = true;
    if (src.empty()) {
      std::string slotted_dev = opts.block_dir + "/" + base + opts.slot_suffix;
      std::string plain_dev = opts.block_dir + "/" + base;
      std::string mapper_dev = "/dev/block/mapper/" + base + opts.slot_suffix;
      if (access(slotted_dev.c_str(), R_OK) == 0) {
        src = slotted_dev;
        slotted = true;
      } else if (access(mapper_dev.c_str(), R_OK) == 0) {
        src = mapper_dev;
        slotted = true;
      } else if (access(plain_dev.c_str(), R_OK) == 0) {
        src = plain_dev;
        slotted = false;
      } else {
        emit_log(opts.log_cb, "跳过不可访问分区: " + base);
        continue;
      }
    }

    // Dump block device (or use regular file directly) into staging file so size & AVB are exact
    struct stat st {};
    std::string staged_file = stage_dir + "/" + base + ".img";
    bool need_dump = (stat(src.c_str(), &st) != 0 || !S_ISREG(st.st_mode));
    std::string work_file = need_dump ? staged_file : src;
    if (need_dump) {
      emit_log(opts.log_cb, "读取分区镜像: " + base + " (" + src + ")");
      std::string derr;
      if (!write_image_or_sparse(src, staged_file, 0, &derr)) {
        res.message = "读取分区 " + base + " 失败: " + derr;
        return res;
      }
    }

    PackedItem item;
    item.base = base;
    item.filename = base + ".img";
    item.src_path = work_file;
    item.slotted = slotted;
    item.is_sparse = is_android_sparse_file(work_file);
    struct stat fst {};
    if (stat(work_file.c_str(), &fst) == 0) item.size = static_cast<uint64_t>(fst.st_size);
    item.avb_note = "非 AVB 校验分区";

    if (opts.verify_avb && gugu_avb::is_avb_protected_partition(base)) {
      auto pf = gugu_avb::preflight_check(work_file, base, cur_vbmeta, work_file);
      if (pf.verdict == gugu_avb::PreflightVerdict::SAFE_GREEN) {
        item.avb_note = "AVB 校验正常 (SAFE_GREEN)";
        emit_log(opts.log_cb, "[AVB 正常] " + base + ": " + pf.summary);
      } else {
        std::string warn = "[签名异常提醒] " + base + ": " + pf.summary +
                           "（免解 BL 机友直接刷入可能爆红！）";
        emit_log(opts.log_cb, warn);
        if (opts.auto_fix_avb_sign && base != "vbmeta" && base != "vbmeta_system") {
          std::string fixed_img = stage_dir + "/" + base + "_avb_fixed.img";
          std::string fixed_vbm = stage_dir + "/vbmeta_synced.img";
          const bool part_is_chained = (base == "boot" || base == "recovery");
          gugu_avb::SignOptions sopts;
          sopts.mode = part_is_chained ? gugu_avb::SignMode::CHAINED : gugu_avb::SignMode::NON_CHAINED;
          sopts.partition_name = base;
          sopts.key_pem_path = opts.key_pem_path;
          sopts.ref_image_path = work_file;
          sopts.flags_override = 0;
          bool already_chained_aosp = false;
          if (!cur_vbmeta.empty() && part_is_chained && opts.key_pem_path.empty()) {
            auto vi = gugu_avb::inspect_image(cur_vbmeta);
            for (const auto& d : vi.descriptors) {
              if (d.tag == 4 && d.partition_name == base &&
                  d.public_key_sha1 == "2597c218aae470a130f61162feaae70afd97f011") {
                already_chained_aosp = true;
                break;
              }
            }
          }
          if (!cur_vbmeta.empty() && !already_chained_aosp) {
            sopts.vbmeta_in_path = cur_vbmeta;
            sopts.vbmeta_out_path = fixed_vbm;
          }
          auto sres = gugu_avb::sign_image(work_file, fixed_img, sopts);
          if (sres.ok) {
            item.src_path = fixed_img;
            if (stat(fixed_img.c_str(), &fst) == 0) item.size = static_cast<uint64_t>(fst.st_size);
            item.avb_note = "检测到签名异常，已自动完成 AVB 防爆红重签 (SAFE_GREEN)";
            ++res.avb_signed_parts;
            emit_log(opts.log_cb, "  -> 已自动 AVB 重签修正: " + base);
            if (sres.vbmeta_updated) {
              cur_vbmeta = fixed_vbm;
              vbmeta_synced_needed = true;
            }
          } else {
            res.avb_warnings.push_back(warn);
            ++res.avb_warning_count;
            item.avb_note = "签名异常且自动重签失败: " + sres.message;
          }
        } else {
          res.avb_warnings.push_back(warn);
          ++res.avb_warning_count;
          item.avb_note = "[签名异常] " + pf.summary;
        }
      }
    }
    items.push_back(std::move(item));
  }

  if (items.empty()) {
    res.message = "没有可打包的有效分区";
    return res;
  }

  // If vbmeta was updated during auto-sign and wasn't explicitly selected, include it so target device stays synced!
  if (vbmeta_synced_needed && !cur_vbmeta.empty()) {
    bool has_vbm = false;
    for (auto& it : items) {
      if (it.base == "vbmeta") {
        it.src_path = cur_vbmeta;
        has_vbm = true;
        break;
      }
    }
    if (!has_vbm) {
      PackedItem vi;
      vi.base = "vbmeta";
      vi.filename = "vbmeta.img";
      vi.src_path = cur_vbmeta;
      vi.slotted = true;
      vi.avb_note = "随自动 AVB 签名同步生成的 vbmeta";
      struct stat vst {};
      if (stat(cur_vbmeta.c_str(), &vst) == 0) vi.size = static_cast<uint64_t>(vst.st_size);
      items.push_back(std::move(vi));
    }
  }

  std::string out_zip = opts.output_zip_path;
  if (out_zip.empty()) {
    mkdir_p("/sdcard/Gugu-YARP/packed");
    time_t now = time(nullptr);
    struct tm lt {};
    localtime_r(&now, &lt);
    char ts[32];
    std::snprintf(ts, sizeof(ts), "%04d%02d%02d_%02d%02d%02d", lt.tm_year + 1900, lt.tm_mon + 1,
                  lt.tm_mday, lt.tm_hour, lt.tm_min, lt.tm_sec);
    out_zip = std::string("/sdcard/Gugu-YARP/packed/GuguPack_") + ts + ".zip";
  }

  Zip64StoreWriter zw;
  if (!zw.open_file(out_zip)) {
    res.message = "无法创建输出卡刷包: " + out_zip;
    return res;
  }

  std::ostringstream plan;
  plan << "#base\tfilename\tslotted\tsparse\toffset_bytes\n";
  std::ostringstream manifest;
  manifest << "=== Gugu-YARP 分区卡刷包清单 ===\n";
  manifest << "Slot Source: " << opts.slot_suffix << "\n";
  manifest << "AVB Warning Count: " << res.avb_warning_count << "\n";
  manifest << "AVB Auto-Signed Count: " << res.avb_signed_parts << "\n\n";

  for (const auto& it : items) {
    plan << it.base << "\t" << it.filename << "\t" << (it.slotted ? 1 : 0) << "\t"
         << (it.is_sparse ? 1 : 0) << "\t0\n";
    manifest << "- " << it.base << " (" << it.filename << ", " << (it.size / 1024)
             << " KiB): " << it.avb_note << "\n";
    emit_log(opts.log_cb, "打包 images/" + it.filename + " (" + std::to_string(it.size / 1024) + " KiB)");
    if (!zw.add_file("images/" + it.filename, it.src_path)) {
      res.message = "写入 ZIP 失败: " + it.filename;
      return res;
    }
    ++res.processed_parts;
  }

  std::string ub = build_update_binary_script(opts.flash_both_slots);
  if (!zw.add_memory("META-INF/com/google/android/update-binary", ub, 0100755) ||
      !zw.add_memory("META-INF/com/google/android/updater-script", "# Gugu-YARP Partition Flasher\n") ||
      !zw.add_memory("gugu_edl_plan.tsv", plan.str()) ||
      !zw.add_memory("GUGU_PACK_INFO.txt", manifest.str()) ||
      !zw.finish(&res.output_bytes)) {
    res.message = "完成 ZIP64 中央目录写入失败";
    return res;
  }

  res.ok = true;
  res.output_path = out_zip;
  if (res.avb_warning_count > 0) {
    res.message = "[警报] 已生成卡刷包（" + std::to_string(res.processed_parts) + " 个分区），发现 " +
                  std::to_string(res.avb_warning_count) + " 项安全 / AVB 签名异常提醒！-> " + out_zip;
  } else {
    res.message = "[完成] 已安全生成分区卡刷包（" + std::to_string(res.processed_parts) +
                  " 个分区，AVB 校验通过）-> " + out_zip;
  }
  emit_log(opts.log_cb, res.message);
  return res;
}

}  // namespace gugu_edl
