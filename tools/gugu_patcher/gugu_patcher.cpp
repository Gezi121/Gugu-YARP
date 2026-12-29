#include "gugu_patcher.h"

#include <fcntl.h>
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
#include <regex>
#include <set>
#include <sstream>

namespace gugu_patcher {

namespace {

void log_line(const PatchRequest& req, const std::string& msg) {
  if (req.log_cb) {
    req.log_cb(msg);
  } else {
    std::fprintf(stderr, "[gugu_patcher] %s\n", msg.c_str());
  }
}

void mkdir_p(const std::string& path) {
  std::string cur;
  for (size_t i = 0; i < path.size(); ++i) {
    cur.push_back(path[i]);
    if (path[i] == '/' && cur.size() > 1) mkdir(cur.c_str(), 0755);
  }
  if (!cur.empty()) mkdir(cur.c_str(), 0755);
}

std::string sha256_file_hex(const std::string& path, uint64_t max_bytes = 0) {
  int fd = open(path.c_str(), O_RDONLY);
  if (fd < 0) return "";
  SHA256_CTX ctx;
  SHA256_Init(&ctx);
  std::vector<uint8_t> buf(256 * 1024);
  uint64_t total = 0;
  while (true) {
    size_t want = buf.size();
    if (max_bytes > 0) {
      if (total >= max_bytes) break;
      want = static_cast<size_t>(std::min<uint64_t>(want, max_bytes - total));
    }
    ssize_t n = read(fd, buf.data(), want);
    if (n < 0) {
      close(fd);
      return "";
    }
    if (n == 0) break;
    SHA256_Update(&ctx, buf.data(), static_cast<size_t>(n));
    total += static_cast<uint64_t>(n);
  }
  close(fd);
  if (max_bytes > 0 && total != max_bytes) return "";
  uint8_t digest[SHA256_DIGEST_LENGTH];
  SHA256_Final(digest, &ctx);
  char hex[SHA256_DIGEST_LENGTH * 2 + 1];
  for (int i = 0; i < SHA256_DIGEST_LENGTH; ++i) {
    std::snprintf(hex + i * 2, 3, "%02x", digest[i]);
  }
  return std::string(hex);
}

bool validate_boot_header(const std::string& path, const std::string& partition, std::string* err) {
  struct stat st{};
  if (stat(path.c_str(), &st) != 0 || st.st_size < 4096) {
    if (err) *err = "镜像不存在或体积异常过小 (" + path + ")";
    return false;
  }
  int fd = open(path.c_str(), O_RDONLY);
  if (fd < 0) {
    if (err) *err = "无法打开镜像读取文件头: " + path;
    return false;
  }
  uint8_t hdr[16] = {};
  ssize_t n = read(fd, hdr, sizeof(hdr));
  close(fd);
  if (n < 16 || std::memcmp(hdr, "ANDROID!", 8) != 0) {
    if (err) *err = partition + " 镜像缺少有效 ANDROID! 引导头（可能选择了错误分区镜像）";
    return false;
  }
  const uint32_t kernel_size = static_cast<uint32_t>(hdr[8]) |
                               (static_cast<uint32_t>(hdr[9]) << 8) |
                               (static_cast<uint32_t>(hdr[10]) << 16) |
                               (static_cast<uint32_t>(hdr[11]) << 24);
  if (partition == "boot" && kernel_size == 0) {
    if (err) *err = "所选镜像无内核载荷 (kernel_size=0)，疑似 init_boot 而非 boot 镜像";
    return false;
  }
  if (partition == "init_boot" && kernel_size > 0) {
    if (err) *err = "所选镜像含独立内核 (kernel_size=" + std::to_string(kernel_size) +
                    ")，疑似 boot 而非 init_boot 镜像";
    return false;
  }
  return true;
}

std::string extract_vermagic_from_ko(const std::string& ko_path) {
  std::ifstream f(ko_path, std::ios::binary);
  if (!f) return "";
  std::string data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  const std::string needle = "vermagic=";
  size_t pos = data.find(needle);
  if (pos == std::string::npos) return "";
  pos += needle.size();
  size_t end = pos;
  while (end < data.size() && data[end] != '\0' && end - pos < 160) ++end;
  return data.substr(pos, end - pos);
}

bool ko_vermagic_matches_kmi(const std::string& vermagic, const std::string& kmi) {
  if (vermagic.empty() || kmi.empty()) return true;
  auto dash = kmi.find('-');
  if (dash == std::string::npos) return true;
  std::string android_ver = kmi.substr(0, dash);  // e.g. "android15" or "android17"
  std::string kern_ver = kmi.substr(dash + 1);    // e.g. "6.6" or "6.18"
  bool kern_ok = (vermagic.find(kern_ver + ".") != std::string::npos ||
                  vermagic.find(kern_ver + "-") != std::string::npos);
  if (!kern_ok) return false;
  // Note: official tiann/KernelSU v3.3.2 android17-6.18 LKM uses vermagic
  // "6.18.32-4k-g47cc22554442-dirty ..." (omitting "android17" in vermagic!).
  // Only enforce android_ver substring match when vermagic actually carries "android<N>".
  if (vermagic.find("android") != std::string::npos) {
    return vermagic.find(android_ver) != std::string::npos;
  }
  return true;
}

bool parse_newc_cpio_names(const std::string& cpio_path, std::set<std::string>* names_out) {
  std::ifstream f(cpio_path, std::ios::binary);
  if (!f) return false;
  std::string data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  if (data.size() < 110) return false;
  if (data.compare(0, 6, "070701") != 0 && data.compare(0, 6, "070702") != 0) return false;

  size_t off = 0;
  auto hex8 = [&](size_t p) -> uint32_t {
    uint32_t v = 0;
    for (size_t i = 0; i < 8 && p + i < data.size(); ++i) {
      char c = data[p + i];
      v <<= 4;
      if (c >= '0' && c <= '9') v |= static_cast<uint32_t>(c - '0');
      else if (c >= 'a' && c <= 'f') v |= static_cast<uint32_t>(10 + c - 'a');
      else if (c >= 'A' && c <= 'F') v |= static_cast<uint32_t>(10 + c - 'A');
    }
    return v;
  };

  while (off + 110 <= data.size()) {
    if (data.compare(off, 6, "070701") != 0 && data.compare(off, 6, "070702") != 0) break;
    uint32_t filesize = hex8(off + 54);
    uint32_t namesize = hex8(off + 94);
    if (namesize == 0 || off + 110 + namesize > data.size()) break;
    std::string name(data.data() + off + 110, namesize);
    while (!name.empty() && name.back() == '\0') name.pop_back();
    if (name == "TRAILER!!!") return true;
    while (name.rfind("./", 0) == 0) name.erase(0, 2);
    while (!name.empty() && name.front() == '/') name.erase(0, 1);
    if (!name.empty()) names_out->insert(name);
    size_t hdr_name = (110 + namesize + 3u) & ~size_t(3u);
    size_t body_pad = (static_cast<size_t>(filesize) + 3u) & ~size_t(3u);
    if (off + hdr_name + body_pad <= off) break;
    off += hdr_name + body_pad;
  }
  return !names_out->empty();
}

bool copy_file(const std::string& src, const std::string& dst) {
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

bool flash_verified_file(const std::string& src_path, const std::string& dst_path,
                         std::string* sha_out, std::string* err) {
  struct stat st{};
  if (stat(src_path.c_str(), &st) != 0 || st.st_size <= 0) {
    if (err) *err = "待写入镜像不存在或为空: " + src_path;
    return false;
  }
  const uint64_t sz = static_cast<uint64_t>(st.st_size);
  const std::string exp_sha = sha256_file_hex(src_path, sz);
  if (exp_sha.empty()) {
    if (err) *err = "计算源镜像 SHA-256 失败: " + src_path;
    return false;
  }
  if (!copy_file(src_path, dst_path)) {
    if (err) *err = "写入分区失败: " + dst_path;
    return false;
  }
  const std::string got_sha = sha256_file_hex(dst_path, sz);
  if (got_sha != exp_sha) {
    if (err) *err = "写入后 SHA-256 回读不一致 (期望 " + exp_sha.substr(0, 12) + ", 实际 " +
                    (got_sha.empty() ? "<读取失败>" : got_sha.substr(0, 12)) + ")";
    return false;
  }
  if (sha_out) *sha_out = exp_sha;
  return true;
}

int run_cmd(const std::string& cmd, std::string* output = nullptr) {
  FILE* pipe = popen((cmd + " 2>&1").c_str(), "r");
  if (!pipe) return -1;
  char buf[512];
  while (fgets(buf, sizeof(buf), pipe) != nullptr) {
    if (output) *output += buf;
  }
  int st = pclose(pipe);
  return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

std::string json_unescape(const std::string& s) {
  std::string out;
  out.reserve(s.size());
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '\\' && i + 1 < s.size()) {
      char n = s[++i];
      if (n == '"' || n == '\\' || n == '/') out.push_back(n);
      else if (n == 'n') out.push_back('\n');
      else if (n == 'r') out.push_back('\r');
      else if (n == 't') out.push_back('\t');
      else out.push_back(n);
    } else {
      out.push_back(s[i]);
    }
  }
  return out;
}

// Extract top-level JSON string field value `"key": "value"`.
std::string json_find_string(const std::string& json, const std::string& key, size_t start = 0) {
  std::string needle = "\"" + key + "\"";
  size_t pos = json.find(needle, start);
  if (pos == std::string::npos) return "";
  pos = json.find(':', pos + needle.size());
  if (pos == std::string::npos) return "";
  ++pos;
  while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
  if (pos >= json.size() || json[pos] != '"') return "";
  ++pos;
  std::string val;
  while (pos < json.size()) {
    if (json[pos] == '\\' && pos + 1 < json.size()) {
      val.push_back(json[pos]);
      val.push_back(json[pos + 1]);
      pos += 2;
      continue;
    }
    if (json[pos] == '"') break;
    val.push_back(json[pos++]);
  }
  return json_unescape(val);
}

uint64_t json_find_uint(const std::string& json, const std::string& key, size_t start = 0) {
  std::string needle = "\"" + key + "\"";
  size_t pos = json.find(needle, start);
  if (pos == std::string::npos) return 0;
  pos = json.find(':', pos + needle.size());
  if (pos == std::string::npos) return 0;
  ++pos;
  while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
  return std::strtoull(json.c_str() + pos, nullptr, 10);
}

void parse_release_assets(const std::string& json, std::vector<ReleaseAsset>* assets) {
  size_t apos = json.find("\"assets\"");
  if (apos == std::string::npos) return;
  apos = json.find('[', apos);
  if (apos == std::string::npos) return;

  size_t cur = apos + 1;
  while (cur < json.size()) {
    size_t dl_pos = json.find("\"browser_download_url\"", cur);
    if (dl_pos == std::string::npos) break;
    // Walk back slightly to find the asset's "name" and "size" inside the same object.
    size_t obj_start = json.rfind('{', dl_pos);
    // In GitHub API, each asset object contains a nested "uploader":{...} before "size"/"browser_download_url";
    // find the enclosing asset object that holds "content_type" or "state".
    size_t ct_pos = json.rfind("\"content_type\"", dl_pos);
    size_t name_anchor = (ct_pos != std::string::npos && ct_pos > apos)
                             ? json.rfind("\"name\"", ct_pos)
                             : obj_start;
    ReleaseAsset a;
    if (name_anchor != std::string::npos && name_anchor > apos) {
      // Back up past uploader's name if needed: look for `"label"` which immediately follows asset `"name"`.
      size_t label_pos = json.rfind("\"label\"", dl_pos);
      if (label_pos != std::string::npos && label_pos > apos) {
        size_t npos = json.rfind("\"name\"", label_pos);
        if (npos != std::string::npos) a.name = json_find_string(json, "name", npos);
      }
    }
    a.download_url = json_find_string(json, "browser_download_url", dl_pos);
    size_t sz_pos = json.rfind("\"size\"", dl_pos);
    if (sz_pos != std::string::npos && sz_pos > apos) {
      a.size = json_find_uint(json, "size", sz_pos);
    }
    if (a.name.empty() && !a.download_url.empty()) {
      auto sl = a.download_url.find_last_of('/');
      if (sl != std::string::npos) a.name = a.download_url.substr(sl + 1);
    }
    if (!a.download_url.empty()) assets->push_back(std::move(a));
    cur = dl_pos + 22;
  }
}

std::string timestamp_tag() {
  std::time_t now = std::time(nullptr);
  std::tm tm_val{};
  localtime_r(&now, &tm_val);
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%04d%02d%02d_%02d%02d%02d", tm_val.tm_year + 1900,
                tm_val.tm_mon + 1, tm_val.tm_mday, tm_val.tm_hour, tm_val.tm_min, tm_val.tm_sec);
  return buf;
}

std::string find_tool(const char* name) {
  const char* dirs[] = {"/system/bin", "/sbin", "/vendor/bin", "/usr/bin", "/usr/local/bin"};
  for (const char* d : dirs) {
    std::string p = std::string(d) + "/" + name;
    if (access(p.c_str(), X_OK) == 0) return p;
  }
  return "";
}

enum class AssetMagic { ANY = 0, ELF = 1, ZIP = 2 };

bool verify_downloaded_magic(const std::string& path, AssetMagic magic, uint64_t expected_size,
                             std::string* why) {
  struct stat st{};
  if (stat(path.c_str(), &st) != 0 || st.st_size < 4096) {
    if (why) *why = "file too small (" + std::to_string(st.st_size) + " B)";
    return false;
  }
  if (expected_size > 0 && static_cast<uint64_t>(st.st_size) != expected_size) {
    if (why) {
      *why = "incomplete download (" + std::to_string(st.st_size) + "/" +
             std::to_string(expected_size) + " B)";
    }
    return false;
  }
  if (magic == AssetMagic::ANY) return true;
  uint8_t hdr[4] = {};
  int fd = open(path.c_str(), O_RDONLY);
  if (fd < 0) return false;
  ssize_t n = read(fd, hdr, 4);
  close(fd);
  if (n != 4) return false;
  if (magic == AssetMagic::ELF) {
    if (hdr[0] == 0x7F && hdr[1] == 'E' && hdr[2] == 'L' && hdr[3] == 'F') return true;
    if (why) *why = "not an ELF binary (mirror likely returned HTML error page)";
    return false;
  }
  if (magic == AssetMagic::ZIP) {
    if (hdr[0] == 'P' && hdr[1] == 'K' && hdr[2] == 0x03 && hdr[3] == 0x04) return true;
    if (why) *why = "not a valid ZIP/APK archive (mirror likely returned HTML error page)";
    return false;
  }
  return true;
}

std::string strip_mirror_prefix(const std::string& url) {
  auto pos = url.find("https://github.com/");
  if (pos != std::string::npos && pos > 0) return url.substr(pos);
  pos = url.find("https://objects.githubusercontent.com/");
  if (pos != std::string::npos && pos > 0) return url.substr(pos);
  return url;
}

bool download_with_failover(const PatchRequest& req, const std::string& raw_or_mirrored_url,
                            const std::string& dst_path, AssetMagic magic,
                            std::string* err_out, uint64_t expected_size = 0) {
  const std::string base_url = strip_mirror_prefix(raw_or_mirrored_url);
  std::vector<gugu_http::MirrorMode> order;
  order.push_back(req.mirror);
  for (gugu_http::MirrorMode m :
       {gugu_http::MirrorMode::GHFAST_TOP, gugu_http::MirrorMode::GH_PROXY_ORG,
        gugu_http::MirrorMode::DIRECT}) {
    if (std::find(order.begin(), order.end(), m) == order.end()) order.push_back(m);
  }

  gugu_http::HttpOptions dl_opts;
  dl_opts.timeout_sec = 45;
  dl_opts.max_retries = 2;
  dl_opts.proxy_url = req.proxy_url;

  std::string last_err;
  for (size_t i = 0; i < order.size(); ++i) {
    const std::string try_url = gugu_http::apply_mirror(base_url, order[i], req.custom_mirror);
    if (i > 0) {
      log_line(req, "主线路下载失败 (" + last_err + ")，自动切换备用线路重试 -> " +
                        try_url.substr(0, 72));
    }
    auto dl = gugu_http::download_file(try_url, dst_path, dl_opts);
    if (!dl.ok()) {
      last_err = dl.error.empty() ? ("HTTP " + std::to_string(dl.status_code)) : dl.error;
      unlink(dst_path.c_str());
      continue;
    }
    std::string why;
    if (!verify_downloaded_magic(dst_path, magic, expected_size, &why)) {
      last_err = why;
      unlink(dst_path.c_str());
      continue;
    }
    return true;
  }
  if (err_out) *err_out = last_err;
  return false;
}

bool fetch_release_via_html_mirror(const std::string& slug, gugu_http::MirrorMode mirror,
                                   const std::string& custom_mirror, const std::string& proxy_url,
                                   ReleaseInfo* out) {
  std::vector<gugu_http::MirrorMode> order;
  order.push_back(mirror);
  for (gugu_http::MirrorMode m :
       {gugu_http::MirrorMode::GHFAST_TOP, gugu_http::MirrorMode::GH_PROXY_ORG,
        gugu_http::MirrorMode::DIRECT}) {
    if (std::find(order.begin(), order.end(), m) == order.end()) order.push_back(m);
  }
  gugu_http::HttpOptions opts;
  opts.timeout_sec = 25;
  opts.proxy_url = proxy_url;

  std::string tag;
  for (gugu_http::MirrorMode m : order) {
    const std::string rel_url =
        gugu_http::apply_mirror("https://github.com/" + slug + "/releases/latest", m, custom_mirror);
    auto r = gugu_http::get_string(rel_url, opts);
    if (!r.ok()) continue;
    // Extract tag from final_url or HTML `/releases/tag/<TAG>` link
    std::regex tag_re("/" + slug + "/releases/tag/([^\"'?#&<>/\\s]+)");
    std::smatch sm;
    if (std::regex_search(r.final_url, sm, tag_re) || std::regex_search(r.body, sm, tag_re)) {
      tag = sm[1].str();
      break;
    }
  }
  if (tag.empty()) return false;

  for (gugu_http::MirrorMode m : order) {
    const std::string ea_url = gugu_http::apply_mirror(
        "https://github.com/" + slug + "/releases/expanded_assets/" + tag, m, custom_mirror);
    auto r = gugu_http::get_string(ea_url, opts);
    if (!r.ok()) continue;
    std::regex asset_re("href=\"(/" + slug + "/releases/download/[^\"]+)\"");
    std::set<std::string> seen;
    auto it = std::sregex_iterator(r.body.begin(), r.body.end(), asset_re);
    auto end = std::sregex_iterator();
    for (; it != end; ++it) {
      std::string rel_path = (*it)[1].str();
      if (!seen.insert(rel_path).second) continue;
      ReleaseAsset a;
      auto sl = rel_path.find_last_of('/');
      a.name = (sl == std::string::npos) ? rel_path : rel_path.substr(sl + 1);
      a.download_url =
          gugu_http::apply_mirror("https://github.com" + rel_path, mirror, custom_mirror);
      out->assets.push_back(std::move(a));
    }
    if (!out->assets.empty()) {
      out->tag_name = tag;
      out->release_name = tag;
      out->ok = true;
      return true;
    }
  }
  return false;
}

}  // namespace

const std::vector<RepoCatalogEntry>& repo_catalog() {
  static const std::vector<RepoCatalogEntry> kCatalog = {
      {RepoId::KERNELSU, "kernelsu", "KernelSU (Official)", "tiann/KernelSU", "init_boot",
       "Official KernelSU LKM init_boot patch + AVB sign"},
      {RepoId::SUKISU_NOVA, "sukisu", "SukiSU-Nova (Ultra)", "SukiSU-Nova/SukiSU-Nova",
       "init_boot", "SukiSU-Nova (formerly SukiSU-Ultra) KPM/SUSFS patch + AVB sign"},
      {RepoId::BAKASU, "bakasu", "BakaSU (ReSukiSU)", "Baka-SU/BakaSU", "init_boot",
       "BakaSU (formerly ReSukiSU) init_boot patch + AVB sign"},
      {RepoId::KERNELSU_NEXT, "ksun", "KernelSU-Next", "KernelSU-Next/KernelSU-Next", "init_boot",
       "KernelSU-Next init_boot LKM patch + AVB sign"},
      {RepoId::ANYKERNEL3, "anykernel3", "AnyKernel3 + Auto-Sign", "osm0sis/AnyKernel3", "boot",
       "Flash AnyKernel3 kernel zip & auto AVB-sign boot (prevent Red State)"},
      {RepoId::APATCH, "apatch", "APatch (KernelPatch)", "bmax121/APatch", "boot",
       "APatch KernelPatch boot patch + AVB sign"},
  };
  return kCatalog;
}

const RepoCatalogEntry& get_repo_entry(RepoId id) {
  const auto& cat = repo_catalog();
  size_t idx = static_cast<size_t>(id);
  if (idx >= cat.size()) idx = 0;
  return cat[idx];
}

bool parse_repo_id(const std::string& key, RepoId* out) {
  std::string lower = key;
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  for (const auto& e : repo_catalog()) {
    if (lower == e.key) {
      *out = e.id;
      return true;
    }
  }
  if (lower == "ksu") { *out = RepoId::KERNELSU; return true; }
  if (lower == "sksu" || lower == "sukisu-ultra" || lower == "sukisu-nova") {
    *out = RepoId::SUKISU_NOVA;
    return true;
  }
  if (lower == "baka" || lower == "resukisu") { *out = RepoId::BAKASU; return true; }
  if (lower == "ak3" || lower == "any") { *out = RepoId::ANYKERNEL3; return true; }
  return false;
}

ReleaseInfo fetch_latest_release(RepoId repo, gugu_http::MirrorMode mirror,
                                 const std::string& custom_mirror,
                                 const std::string& proxy_url) {
  ReleaseInfo info;
  const auto& entry = get_repo_entry(repo);
  info.repo_slug = entry.github_slug;

  std::string api_url =
      std::string("https://api.github.com/repos/") + entry.github_slug + "/releases/latest";
  gugu_http::HttpOptions opts;
  opts.proxy_url = proxy_url;
  if (mirror != gugu_http::MirrorMode::DIRECT) {
    // On CN mirrors, fail over briskly if api.github.com is slow/blocked instead of stalling 60s+.
    opts.timeout_sec = 8;
    opts.max_retries = 1;
  }
  auto r = gugu_http::get_string(api_url, opts);
  if (!r.ok() && mirror == gugu_http::MirrorMode::DIRECT) {
    // Fallback to /releases?per_page=1 (for repos like AnyKernel3 or pre-releases with no "latest")
    std::string fb_url =
        std::string("https://api.github.com/repos/") + entry.github_slug + "/releases?per_page=1";
    r = gugu_http::get_string(fb_url, opts);
  }
  if (!r.ok()) {
    // Fallback when api.github.com is rate-limited (403) or blocked/flaky on mainland Wi-Fi:
    // fetch /releases/latest + /releases/expanded_assets/<tag> via selected mirror (zero API limit!)
    if (fetch_release_via_html_mirror(entry.github_slug, mirror, custom_mirror, proxy_url, &info)) {
      return info;
    }
    info.error = "GitHub API request failed (HTTP " + std::to_string(r.status_code) + "): " + r.error;
    return info;
  }

  info.tag_name = json_find_string(r.body, "tag_name");
  info.release_name = json_find_string(r.body, "name");
  info.published_at = json_find_string(r.body, "published_at");
  parse_release_assets(r.body, &info.assets);

  for (auto& a : info.assets) {
    a.download_url = gugu_http::apply_mirror(a.download_url, mirror, custom_mirror);
  }

  if (info.tag_name.empty() && info.assets.empty()) {
    // Repo uses tags/branches (e.g. osm0sis/AnyKernel3) rather than GitHub Releases.
    info.tag_name = "master";
    info.release_name = entry.display_name;
    ReleaseAsset a;
    a.name = "AnyKernel3-master.zip";
    a.download_url = gugu_http::apply_mirror(
        std::string("https://github.com/") + entry.github_slug + "/archive/refs/heads/master.zip",
        mirror, custom_mirror);
    info.assets.push_back(std::move(a));
  }
  info.ok = true;
  return info;
}

namespace {

bool scan_file_for_kmi_and_ksu(const std::string& path, std::string* kmi_out,
                               bool* has_builtin_ksu_out = nullptr) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return false;
  std::vector<char> buf(4 * 1024 * 1024);
  std::regex re(R"(Linux version ([0-9]+\.[0-9]+)\.[0-9]+-(android[0-9]+)-)");
  bool found_kmi = false;
  bool found_ksu = false;
  while (f) {
    f.read(buf.data(), static_cast<std::streamsize>(buf.size()));
    std::streamsize n = f.gcount();
    if (n <= 0) break;
    std::string chunk(buf.data(), static_cast<size_t>(n));
    if (!found_kmi) {
      std::smatch m;
      if (std::regex_search(chunk, m, re)) {
        if (kmi_out) *kmi_out = m[2].str() + "-" + m[1].str();
        found_kmi = true;
      }
    }
    if (has_builtin_ksu_out && !found_ksu) {
      if (chunk.find("ksu_handle_execveat") != std::string::npos ||
          chunk.find("kernelsu_init") != std::string::npos ||
          chunk.find("ksu_is_allow_uid") != std::string::npos) {
        found_ksu = true;
      }
    }
    if (found_kmi && (!has_builtin_ksu_out || found_ksu)) break;
    if (n == static_cast<std::streamsize>(buf.size())) f.seekg(-128, std::ios::cur);
  }
  if (has_builtin_ksu_out) *has_builtin_ksu_out = found_ksu;
  return found_kmi;
}

bool probe_boot_kmi_and_gki_ksu(const std::string& boot_img_path, std::string* kmi_out,
                                bool* has_builtin_ksu_out) {
  if (boot_img_path.empty() || access(boot_img_path.c_str(), R_OK) != 0) return false;
  // 1. Decompress boot.img via `magiskboot unpack` FIRST so lz4/gzip-compressed Android boot
  //    kernels (e.g. 6.18 Image.lz4 or stock 6.6 Image.gz) reveal their REAL kernel banner
  //    instead of falsely falling back to Recovery's own /proc/version (6.6.89)!
  std::string mb = find_tool("magiskboot");
  if (!mb.empty()) {
    std::string tmp_dir = "/tmp/gugu_kmi_" + std::to_string(getpid());
    run_cmd("rm -rf '" + tmp_dir + "'");
    mkdir_p(tmp_dir);
    if (copy_file(boot_img_path, tmp_dir + "/boot.img")) {
      std::string out;
      if (run_cmd("cd '" + tmp_dir + "' && '" + mb + "' unpack boot.img", &out) == 0 &&
          access((tmp_dir + "/kernel").c_str(), R_OK) == 0) {
        bool ok = scan_file_for_kmi_and_ksu(tmp_dir + "/kernel", kmi_out, has_builtin_ksu_out);
        run_cmd("rm -rf '" + tmp_dir + "'");
        if (ok) return true;
      }
    }
    run_cmd("rm -rf '" + tmp_dir + "'");
  }
  // 2. Fallback: raw scan (uncompressed boot.img or host test without magiskboot)
  return scan_file_for_kmi_and_ksu(boot_img_path, kmi_out, has_builtin_ksu_out);
}

bool verify_patched_payload(RepoId repo, const std::string& target_partition,
                            const std::string& orig_path, const std::string& patched_path,
                            const std::string& kptools_bin, const std::string& wdir,
                            std::string* detail_out, std::string* err_out) {
  std::string herr;
  if (!validate_boot_header(patched_path, target_partition, &herr)) {
    if (err_out) *err_out = "修补后文件头校验失败: " + herr;
    return false;
  }
  const std::string orig_sha = sha256_file_hex(orig_path);
  const std::string patch_sha = sha256_file_hex(patched_path);
  if (orig_sha.empty() || patch_sha.empty()) {
    if (err_out) *err_out = "修补后哈希计算失败";
    return false;
  }
  if (orig_sha == patch_sha) {
    if (err_out) *err_out = "修补未生效：输出镜像与原镜像完全一致（SHA-256 未变化），已拦截不刷入！";
    return false;
  }

  const std::string mb = find_tool("magiskboot");
  const bool is_ksu_family =
      (repo == RepoId::KERNELSU || repo == RepoId::SUKISU_NOVA || repo == RepoId::BAKASU ||
       repo == RepoId::KERNELSU_NEXT);

  if (mb.empty()) {
    if (detail_out) {
      *detail_out = "ANDROID! 头校验通过 · SHA-256 已变更 (" + patch_sha.substr(0, 10) + ")";
    }
    return true;
  }

  std::string vdir = wdir + "/verify_patched";
  std::string odir = wdir + "/verify_orig";
  run_cmd("rm -rf '" + vdir + "' '" + odir + "'");
  mkdir_p(vdir);
  mkdir_p(odir);
  if (!copy_file(patched_path, vdir + "/target.img")) {
    if (err_out) *err_out = "无法复制修补产物进行拆包复核";
    return false;
  }
  std::string out;
  if (run_cmd("cd '" + vdir + "' && '" + mb + "' unpack target.img", &out) != 0) {
    if (err_out) *err_out = "修补产物拆包失败（镜像结构受损）: " + out.substr(0, 160);
    return false;
  }

  if (is_ksu_family) {
    std::string ramdisk = vdir + "/ramdisk.cpio";
    struct stat rst{};
    if (stat(ramdisk.c_str(), &rst) != 0 || rst.st_size < 1024) {
      if (err_out) *err_out = "修补后 ramdisk.cpio 缺失或异常为空，已拦截不刷入！";
      return false;
    }
    std::set<std::string> entries;
    if (!parse_newc_cpio_names(ramdisk, &entries)) {
      std::string dec = vdir + "/ramdisk_dec.cpio";
      if (run_cmd("'" + mb + "' decompress '" + ramdisk + "' '" + dec + "'", &out) == 0) {
        parse_newc_cpio_names(dec, &entries);
      }
    }
    bool has_init = entries.count("init") > 0;
    bool has_ksu_ko = false;
    bool has_init_backup = false;
    for (const auto& name : entries) {
      if (name.find("kernelsu") != std::string::npos && name.size() >= 3 &&
          name.substr(name.size() - 3) == ".ko") {
        has_ksu_ko = true;
      }
      if (name == "init.real" || name == "init.ksu" || name == "ksuinit" ||
          name.find("ksu") != std::string::npos) {
        has_init_backup = true;
      }
    }
    // Fallback via `magiskboot cpio exists` in case ramdisk uses an archive format not unpacked above
    if (entries.empty()) {
      std::string dummy;
      has_init = (run_cmd("'" + mb + "' cpio '" + ramdisk + "' 'exists init'", &dummy) == 0);
      has_ksu_ko = (run_cmd("'" + mb + "' cpio '" + ramdisk + "' 'exists kernelsu.ko'", &dummy) == 0);
      has_init_backup =
          (run_cmd("'" + mb + "' cpio '" + ramdisk + "' 'exists init.real'", &dummy) == 0);
    }
    if (!has_init || (!has_ksu_ko && !has_init_backup)) {
      if (err_out) {
        *err_out = "修补产物深检未通过：init_boot ramdisk 中未发现 kernelsu.ko / ksuinit 注入"
                   "（has_init=" + std::string(has_init ? "1" : "0") +
                   ", entries=" + std::to_string(entries.size()) + "），已拦截！";
      }
      return false;
    }
    // Also confirm ramdisk itself actually changed vs original init_boot!
    if (copy_file(orig_path, odir + "/orig.img") &&
        run_cmd("cd '" + odir + "' && '" + mb + "' unpack orig.img", &out) == 0 &&
        access((odir + "/ramdisk.cpio").c_str(), R_OK) == 0) {
      if (sha256_file_hex(ramdisk) == sha256_file_hex(odir + "/ramdisk.cpio")) {
        if (err_out) *err_out = "修补未生效：ramdisk.cpio 内容与原厂完全一致，已拦截！";
        return false;
      }
    }
    if (detail_out) {
      *detail_out = std::string("ramdisk 深检通过 (init + ") +
                    (has_ksu_ko ? "kernelsu.ko" : "ksuinit") + ", 共 " +
                    std::to_string(entries.size()) + " 项 · SHA256=" + patch_sha.substr(0, 10) + ")";
    }
    return true;
  }

  if (repo == RepoId::APATCH) {
    std::string kpath = vdir + "/kernel";
    struct stat kst{};
    if (stat(kpath.c_str(), &kst) != 0 || kst.st_size < 1024 * 1024) {
      if (err_out) *err_out = "APatch 修补后 kernel 载荷缺失或异常过小！";
      return false;
    }
    bool kp_ok = false;
    if (!kptools_bin.empty() && access(kptools_bin.c_str(), X_OK) == 0) {
      std::string lout;
      if (run_cmd("'" + kptools_bin + "' -l -i '" + kpath + "'", &lout) == 0 &&
          (lout.find("kpimg") != std::string::npos || lout.find("patched") != std::string::npos ||
           lout.find("version") != std::string::npos)) {
        kp_ok = true;
      }
    }
    if (!kp_ok) {
      std::ifstream kf(kpath, std::ios::binary);
      std::string kd((std::istreambuf_iterator<char>(kf)), std::istreambuf_iterator<char>());
      kp_ok = (kd.find("KP11") != std::string::npos || kd.find("kpatch") != std::string::npos);
    }
    if (!kp_ok) {
      if (err_out) *err_out = "APatch 深检未通过：内核中未检测到 KernelPatch (KP11) 注入标记！";
      return false;
    }
    if (detail_out) {
      *detail_out = "APatch KernelPatch 深检通过 (kernel=" +
                    std::to_string(kst.st_size / (1024 * 1024)) + " MiB · SHA256=" +
                    patch_sha.substr(0, 10) + ")";
    }
    return true;
  }

  // AnyKernel3 boot verification
  std::string kpath = vdir + "/kernel";
  struct stat kst{};
  if (stat(kpath.c_str(), &kst) != 0 || kst.st_size < 1024 * 1024) {
    if (err_out) *err_out = "AnyKernel3 重打包后 kernel 载荷缺失或异常过小！";
    return false;
  }
  std::string new_kmi;
  scan_file_for_kmi_and_ksu(kpath, &new_kmi, nullptr);
  if (detail_out) {
    *detail_out = "AnyKernel3 内核深检通过 (" +
                  (new_kmi.empty() ? "有效内核" : ("KMI=" + new_kmi)) + " · " +
                  std::to_string(kst.st_size / (1024 * 1024)) + " MiB · SHA256=" +
                  patch_sha.substr(0, 10) + ")";
  }
  return true;
}

}  // namespace

std::string detect_kmi_from_boot(const std::string& boot_img_path) {
  std::string kmi;
  if (!boot_img_path.empty() && probe_boot_kmi_and_gki_ksu(boot_img_path, &kmi, nullptr) &&
      !kmi.empty()) {
    return kmi;
  }
  std::string proc_kmi;
  scan_file_for_kmi_and_ksu("/proc/version", &proc_kmi, nullptr);
  return proc_kmi.empty() ? "android15-6.6" : proc_kmi;
}

PatchResult run_patch_and_sign(const PatchRequest& req) {
  PatchResult res;
  const auto& entry = get_repo_entry(req.repo);
  res.target_partition = entry.target_partition;

  std::string ts = timestamp_tag();
  std::string wdir = req.work_dir + "/" + entry.key + "_" + ts;
  std::string bdir = req.backup_dir + "/" + ts;
  mkdir_p(wdir);
  mkdir_p(bdir);

  auto resolve_part = [&](const std::string& name) -> std::string {
    std::string p1 = req.block_dir + "/" + name + req.slot_suffix;
    if (access(p1.c_str(), R_OK) == 0) return p1;
    std::string p2 = req.block_dir + "/" + name + ".img";
    if (access(p2.c_str(), R_OK) == 0) return p2;
    std::string p3 = req.block_dir + "/" + name;
    if (access(p3.c_str(), R_OK) == 0) return p3;
    return "";
  };

  const bool using_custom_img = !req.custom_source_image.empty();
  std::string src_target = using_custom_img ? req.custom_source_image : resolve_part(res.target_partition);
  std::string src_boot = (using_custom_img && res.target_partition == "boot")
                             ? req.custom_source_image
                             : resolve_part("boot");
  std::string src_vbmeta = resolve_part("vbmeta");
  if (src_target.empty() || access(src_target.c_str(), R_OK) != 0) {
    res.message = using_custom_img
                      ? ("无法读取自选本地镜像: " + req.custom_source_image)
                      : ("Cannot locate source partition '" + res.target_partition + "' in " + req.block_dir);
    return res;
  }

  log_line(req, using_custom_img ? ("[1/6] 使用自选本地镜像作为修补源: " + src_target)
                                 : ("[1/6] 从本机当前槽位提取 " + res.target_partition + " 并备份 -> " + bdir));
  std::string bak_target = bdir + "/" + res.target_partition + ".img";
  std::string bak_vbmeta = bdir + "/vbmeta.img";
  if (!copy_file(src_target, bak_target)) {
    res.message = "Backup/copy failed for " + src_target;
    return res;
  }
  std::string hdr_err;
  if (!validate_boot_header(bak_target, res.target_partition, &hdr_err)) {
    res.message = "源镜像校验拦截：" + hdr_err;
    return res;
  }
  if (!src_vbmeta.empty()) copy_file(src_vbmeta, bak_vbmeta);
  res.backup_path = bdir;

  bool boot_has_gki_ksu = false;
  if (req.kmi_override.empty()) {
    std::string probed_kmi;
    if (!src_boot.empty() && probe_boot_kmi_and_gki_ksu(src_boot, &probed_kmi, &boot_has_gki_ksu) &&
        !probed_kmi.empty()) {
      res.kmi_detected = probed_kmi;
    } else {
      res.kmi_detected = detect_kmi_from_boot(src_boot);
    }
  } else {
    res.kmi_detected = req.kmi_override;
  }
  log_line(req, "[1/6] 源镜像校验通过 · 实测系统 boot 内核 KMI: " + res.kmi_detected);
  if (boot_has_gki_ksu && res.target_partition == "init_boot") {
    log_line(req, "提示：检测到当前 boot 内核已内置 GKI 版 KernelSU；若只需 GKI Root 无需重复修补 init_boot LKM。");
  }

  std::string patched_raw = wdir + "/" + res.target_partition + "_patched_raw.img";
  std::string used_kptools_bin;

  if (req.repo == RepoId::ANYKERNEL3) {
    if (req.local_asset_path.empty()) {
      res.message = "Select a local AnyKernel3 .zip or boot .img to patch & auto-sign";
      return res;
    }
    res.release_tag = "local-ak3";
    std::string lower = req.local_asset_path;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (lower.size() > 4 && lower.substr(lower.size() - 4) == ".img") {
      if (!copy_file(req.local_asset_path, patched_raw)) {
        res.message = "Failed copying local boot image";
        return res;
      }
    } else {
      // Unpack AK3 zip and repack kernel Image into boot using magiskboot!
      std::string ak_dir = wdir + "/ak3";
      mkdir_p(ak_dir);
      std::string out;
      std::string unzip_bin = find_tool("unzip");
      std::string cmd = !unzip_bin.empty()
                            ? (unzip_bin + " -o -q '" + req.local_asset_path + "' -d '" + ak_dir + "'")
                            : ("7za x -y -o'" + ak_dir + "' '" + req.local_asset_path + "'");
      if (run_cmd(cmd, &out) != 0) {
        res.message = "Failed extracting AnyKernel3 zip: " + out.substr(0, 160);
        return res;
      }
      std::string img_in_zip;
      for (const char* cand : {"Image", "Image.gz", "Image.lz4", "Image.gz-dtb"}) {
        std::string p = ak_dir + "/" + cand;
        if (access(p.c_str(), R_OK) == 0) {
          img_in_zip = p;
          break;
        }
      }
      if (img_in_zip.empty()) {
        res.message = "No kernel Image found inside AnyKernel3 zip";
        return res;
      }
      std::string mb = find_tool("magiskboot");
      if (mb.empty()) {
        res.message = "magiskboot not found on system";
        return res;
      }
      std::string rdir = wdir + "/repack";
      mkdir_p(rdir);
      copy_file(bak_target, rdir + "/boot.img");
      std::string mb_out;
      if (run_cmd("cd '" + rdir + "' && '" + mb + "' unpack boot.img", &mb_out) != 0) {
        res.message = "magiskboot unpack failed: " + mb_out.substr(0, 160);
        return res;
      }
      copy_file(img_in_zip, rdir + "/kernel");
      if (run_cmd("cd '" + rdir + "' && '" + mb + "' repack boot.img '" + patched_raw + "'",
                  &mb_out) != 0) {
        res.message = "magiskboot repack failed: " + mb_out.substr(0, 160);
        return res;
      }
      log_line(req, "AnyKernel3 kernel repacked into boot payload cleanly.");
    }
  } else if (req.repo == RepoId::APATCH) {
    // APatch (bmax121/APatch): download APK or local APK/kptools -> extract libkptools.so + kpimg -> patch boot
    std::string pkg_file = req.local_asset_path;
    if (pkg_file.empty()) {
      log_line(req, std::string("Querying GitHub latest release for ") + entry.github_slug + "...");
      ReleaseInfo rel = fetch_latest_release(req.repo, req.mirror, req.custom_mirror, req.proxy_url);
      if (!rel.ok) {
        res.message = rel.error;
        return res;
      }
      res.release_tag = rel.tag_name;
      const ReleaseAsset* chosen = nullptr;
      for (const auto& a : rel.assets) {
        std::string nl = a.name;
        std::transform(nl.begin(), nl.end(), nl.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (nl.size() > 4 && nl.substr(nl.size() - 4) == ".apk" &&
            nl.find("debug") == std::string::npos) {
          chosen = &a;
          break;
        }
      }
      if (!chosen && !rel.assets.empty()) chosen = &rel.assets.front();
      if (!chosen) {
        res.message = "No APatch release APK found";
        return res;
      }
      pkg_file = wdir + "/" + chosen->name;
      log_line(req, "[2/6] 下载 " + chosen->name + " ...");
      std::string dl_err;
      if (!download_with_failover(req, chosen->download_url, pkg_file, AssetMagic::ZIP, &dl_err,
                                  chosen->size)) {
        res.message = "Download failed: " + dl_err;
        return res;
      }
    } else {
      res.release_tag = "local-apatch";
    }
    std::string ex_dir = wdir + "/apatch_ex";
    mkdir_p(ex_dir);
    std::string out;
    std::string unzip_bin = find_tool("unzip");
    std::string cmd = !unzip_bin.empty()
                          ? (unzip_bin + " -o -q '" + pkg_file + "' -d '" + ex_dir + "'")
                          : ("7za x -y -o'" + ex_dir + "' '" + pkg_file + "'");
    if (run_cmd(cmd, &out) != 0) {
      res.message = "Failed extracting APatch APK: " + out.substr(0, 160);
      return res;
    }
    std::string kptools = ex_dir + "/lib/arm64-v8a/libkptools.so";
    used_kptools_bin = kptools;
    std::string kpimg = ex_dir + "/assets/kpimg";
    std::string mb = find_tool("magiskboot");
    if (access(kptools.c_str(), R_OK) == 0) chmod(kptools.c_str(), 0755);
    if (access(kptools.c_str(), X_OK) != 0 || access(kpimg.c_str(), R_OK) != 0 || mb.empty()) {
      res.message = "Missing APatch tools (kptools=" + kptools + ", kpimg=" + kpimg +
                    ", magiskboot=" + mb + ")";
      return res;
    }
    std::string rdir = wdir + "/apatch_work";
    mkdir_p(rdir);
    copy_file(bak_target, rdir + "/boot.img");
    std::string mb_out;
    if (run_cmd("cd '" + rdir + "' && '" + mb + "' unpack boot.img", &mb_out) != 0) {
      res.message = "magiskboot unpack failed: " + mb_out.substr(0, 160);
      return res;
    }
    std::string skey = req.superkey.empty() ? "GuguYarp2026" : req.superkey;
    std::string kp_out;
    if (run_cmd("cd '" + rdir + "' && '" + kptools + "' -p -i kernel -k '" + kpimg +
                    "' -s '" + skey + "' -o kernel_patched",
                &kp_out) != 0) {
      res.message = "kptools patch failed: " + kp_out.substr(0, 200);
      return res;
    }
    copy_file(rdir + "/kernel_patched", rdir + "/kernel");
    if (run_cmd("cd '" + rdir + "' && '" + mb + "' repack boot.img '" + patched_raw + "'",
                &mb_out) != 0) {
      res.message = "magiskboot repack failed: " + mb_out.substr(0, 160);
      return res;
    }
    log_line(req, "APatch KernelPatch applied cleanly to boot payload.");
  } else {
    // KernelSU / SukiSU-Nova / BakaSU / KernelSU-Next
    // Supports BOTH:
    //   (A) Standalone release assets: ksud-aarch64-linux-android + *<KMI>*kernelsu*.ko (SukiSU-Nova, KernelSU-Next, KernelSU)
    //   (B) APK release assets: embeds lib/arm64-v8a/libksud.so + assets/*<KMI>*.ko (KernelSU, BakaSU)
    std::string ksud_bin;
    std::string ksuinit_bin;
    std::string lkm_ko;
    std::string pkg_file = req.local_asset_path;

    auto to_lower = [](std::string s) {
      std::transform(s.begin(), s.end(), s.begin(),
                     [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      return s;
    };

    if (pkg_file.empty()) {
      log_line(req, std::string("Querying GitHub latest release for ") + entry.github_slug + "...");
      ReleaseInfo rel = fetch_latest_release(req.repo, req.mirror, req.custom_mirror, req.proxy_url);
      if (!rel.ok) {
        res.message = rel.error;
        return res;
      }
      res.release_tag = rel.tag_name;
      log_line(req, "Found release " + rel.tag_name + " (" + std::to_string(rel.assets.size()) +
                        " assets)");

      // Check for direct standalone ksud-aarch64-linux-android + KMI .ko pair FIRST!
      const ReleaseAsset* ksud_asset = nullptr;
      const ReleaseAsset* ksud_musl_asset = nullptr;
      const ReleaseAsset* ksuinit_asset = nullptr;
      const ReleaseAsset* ko_asset = nullptr;
      const ReleaseAsset* apk_asset = nullptr;
      std::string kmi_l = to_lower(res.kmi_detected);

      for (const auto& a : rel.assets) {
        std::string nl = to_lower(a.name);
        if (nl.find("ksud") != std::string::npos &&
            (nl.find("aarch64") != std::string::npos || nl.find("arm64") != std::string::npos) &&
            nl.find("darwin") == std::string::npos && nl.find("windows") == std::string::npos &&
            nl.find(".exe") == std::string::npos && nl.find(".sha") == std::string::npos &&
            nl.find(".sig") == std::string::npos) {
          if (nl.find("android") != std::string::npos) {
            ksud_asset = &a;
          } else if (!ksud_musl_asset) {
            ksud_musl_asset = &a;
          }
        }
        if (nl.find("ksuinit") != std::string::npos &&
            (nl.find("aarch64") != std::string::npos || nl.find("arm64") != std::string::npos) &&
            nl.find(".sha") == std::string::npos && nl.find(".sig") == std::string::npos) {
          ksuinit_asset = &a;
        }
        if (nl.size() > 3 && nl.substr(nl.size() - 3) == ".ko" &&
            nl.find(kmi_l) != std::string::npos && nl.find("kernelsu") != std::string::npos &&
            nl.find("x86") == std::string::npos) {
          ko_asset = &a;
        }
        if (!apk_asset && nl.size() > 4 && nl.substr(nl.size() - 4) == ".apk" &&
            nl.find("debug") == std::string::npos && nl.find("wear") == std::string::npos &&
            (nl.find("arm64") != std::string::npos || nl.find("universal") != std::string::npos ||
             (nl.find("x86") == std::string::npos && nl.find("riscv") == std::string::npos &&
              nl.find("armeabi") == std::string::npos))) {
          apk_asset = &a;
        }
      }
      if (!ksud_asset) ksud_asset = ksud_musl_asset;

      if (ksud_asset && ko_asset) {
        log_line(req, "[2/6] 下载独立资产: " + ksud_asset->name + " + " + ko_asset->name);
        ksud_bin = wdir + "/ksud";
        lkm_ko = wdir + "/" + ko_asset->name;
        std::string dl_err;
        if (!download_with_failover(req, ksud_asset->download_url, ksud_bin, AssetMagic::ELF,
                                    &dl_err, ksud_asset->size)) {
          res.message = "Download ksud failed: " + dl_err;
          return res;
        }
        chmod(ksud_bin.c_str(), 0755);
        if (!download_with_failover(req, ko_asset->download_url, lkm_ko, AssetMagic::ELF,
                                    &dl_err, ko_asset->size)) {
          res.message = "Download KMI .ko failed: " + dl_err;
          return res;
        }
        if (ksuinit_asset) {
          ksuinit_bin = wdir + "/ksuinit";
          if (download_with_failover(req, ksuinit_asset->download_url, ksuinit_bin, AssetMagic::ELF,
                                     &dl_err, ksuinit_asset->size)) {
            chmod(ksuinit_bin.c_str(), 0755);
          } else {
            ksuinit_bin.clear();
          }
        }
      } else if (apk_asset) {
        pkg_file = wdir + "/" + apk_asset->name;
        log_line(req, "[2/6] 下载 " + apk_asset->name + " ...");
        std::string dl_err;
        if (!download_with_failover(req, apk_asset->download_url, pkg_file, AssetMagic::ZIP,
                                    &dl_err, apk_asset->size)) {
          res.message = "Download failed: " + dl_err;
          return res;
        }
        // If release also ships a standalone matching .ko (e.g. KernelSU-Next), grab it as fallback!
        if (ko_asset) {
          lkm_ko = wdir + "/" + ko_asset->name;
          if (!download_with_failover(req, ko_asset->download_url, lkm_ko, AssetMagic::ELF,
                                      &dl_err, ko_asset->size)) {
            lkm_ko.clear();
          }
        }
      } else {
        res.message = "该仓库 " + rel.tag_name + " 未提供适配当前内核 KMI (" + res.kmi_detected +
                      ") 的 .ko 或 APK 资产（若使用 6.18 等新内核，请使用 GKI 内置内核或等待上游适配）";
        return res;
      }
    } else {
      res.release_tag = "local-file";
    }

    // Handle local .img, local .ko, or APK/ZIP extraction if standalone pair wasn't downloaded.
    if (!pkg_file.empty()) {
      std::string lower = to_lower(pkg_file);
      if (lower.size() > 4 && lower.substr(lower.size() - 4) == ".img") {
        copy_file(pkg_file, patched_raw);
      } else if (lower.size() > 3 && lower.substr(lower.size() - 3) == ".ko") {
        lkm_ko = pkg_file;
        ksud_bin = find_tool("ksud");
      } else {
        std::string ex_dir = wdir + "/extracted";
        mkdir_p(ex_dir);
        std::string out;
        std::string unzip_bin = find_tool("unzip");
        std::string cmd = !unzip_bin.empty()
                              ? (unzip_bin + " -o -q '" + pkg_file + "' -d '" + ex_dir + "'")
                              : ("7za x -y -o'" + ex_dir + "' '" + pkg_file + "'");
        if (run_cmd(cmd, &out) != 0) {
          res.message = "Failed extracting package: " + out.substr(0, 160);
          return res;
        }

        if (ksud_bin.empty()) {
          std::string cand = ex_dir + "/lib/arm64-v8a/libksud.so";
          if (access(cand.c_str(), R_OK) == 0) {
            chmod(cand.c_str(), 0755);
            ksud_bin = cand;
          } else {
            ksud_bin = find_tool("ksud");
          }
        }
        if (lkm_ko.empty() || access(lkm_ko.c_str(), R_OK) != 0) {
          std::string cand_ko = ex_dir + "/assets/" + res.kmi_detected + "_kernelsu.ko";
          if (access(cand_ko.c_str(), R_OK) == 0) {
            lkm_ko = cand_ko;
          } else {
            std::string found_ko;
            run_cmd("ls '" + ex_dir + "/assets/'*" + res.kmi_detected + "*.ko 2>/dev/null | head -n 1",
                    &found_ko);
            while (!found_ko.empty() && (found_ko.back() == '\n' || found_ko.back() == '\r'))
              found_ko.pop_back();
            if (!found_ko.empty()) lkm_ko = found_ko;
          }
        }
      }
    }

    if (access(patched_raw.c_str(), R_OK) != 0) {
      std::string mb = find_tool("magiskboot");
      if (ksud_bin.empty() || access(ksud_bin.c_str(), X_OK) != 0 ||
          lkm_ko.empty() || access(lkm_ko.c_str(), R_OK) != 0) {
        res.message = "未找到适配本机 KMI (" + res.kmi_detected + ") 的修补组件 (ksud=" +
                      (ksud_bin.empty() ? "缺失" : "OK") + ", lkm=" +
                      (lkm_ko.empty() ? "缺失" : "OK") + ")";
        return res;
      }

      // Stage 2b: Verify downloaded/extracted .ko ELF vermagic actually matches the real boot KMI!
      const std::string ko_vm = extract_vermagic_from_ko(lkm_ko);
      if (!ko_vm.empty()) {
        log_line(req, "[2/6] 校验 LKM 内核模块 vermagic: " + ko_vm.substr(0, 64));
        if (!ko_vermagic_matches_kmi(ko_vm, res.kmi_detected)) {
          res.message = "LKM 模块与当前内核 KMI 不匹配！实测内核=" + res.kmi_detected +
                        "，但下载模块 vermagic=" + ko_vm.substr(0, 48) +
                        "（刷入将无法生效 Root，已拦截！）";
          return res;
        }
      }

      std::string pout_dir = wdir + "/ksud_out";
      mkdir_p(pout_dir);
      // Probe `ksud boot-patch --help` so both KernelSU v3+ (builtin boot patcher, no --magiskboot)
      // and legacy KernelSU v1 / KernelSU-Next / BakaSU (--magiskboot) work seamlessly!
      std::string help_out;
      run_cmd("'" + ksud_bin + "' boot-patch --help", &help_out);
      std::string patch_cmd = "cd '" + pout_dir + "' && TMPDIR='" + wdir + "' '" + ksud_bin +
                              "' boot-patch -b '" + bak_target + "' -m '" + lkm_ko + "'";
      if (help_out.find("--magiskboot") != std::string::npos && !mb.empty()) {
        patch_cmd += " --magiskboot '" + mb + "'";
      }
      if (!ksuinit_bin.empty() && access(ksuinit_bin.c_str(), R_OK) == 0 &&
          help_out.find("--init") != std::string::npos) {
        patch_cmd += " --init '" + ksuinit_bin + "'";
      }
      if (!res.kmi_detected.empty() && help_out.find("--kmi") != std::string::npos) {
        patch_cmd += " --kmi '" + res.kmi_detected + "'";
      }
      if (help_out.find("--out") != std::string::npos || help_out.find("-o,") != std::string::npos) {
        patch_cmd += " -o '" + pout_dir + "'";
      }
      log_line(req, "Patching " + res.target_partition + " with " + entry.display_name + "...");
      std::string pout;
      if (run_cmd(patch_cmd, &pout) != 0) {
        res.message = "ksud boot-patch failed: " + pout.substr(0, 240);
        return res;
      }
      std::string gen_img;
      run_cmd("ls '" + pout_dir + "'/*.img 2>/dev/null | head -n 1", &gen_img);
      while (!gen_img.empty() && (gen_img.back() == '\n' || gen_img.back() == '\r'))
        gen_img.pop_back();
      if (gen_img.empty() || !copy_file(gen_img, patched_raw)) {
        res.message = "ksud produced no output image";
        return res;
      }
    }
  }

  // Stage 3: Mandatory Post-Patch Structural Payload Verification BEFORE AVB Signing!
  std::string verify_detail;
  std::string verify_err;
  if (!verify_patched_payload(req.repo, res.target_partition, bak_target, patched_raw,
                              used_kptools_bin, wdir, &verify_detail, &verify_err)) {
    res.message = verify_err;
    return res;
  }
  res.patch_payload_verified = true;
  res.verify_summary = verify_detail;
  log_line(req, "[3/6] 修补产物深检通过: " + verify_detail);

  // Stage 4: Topology-Safe AVB Signing (Auto-Locked for Y700 Gen 4 Locked BL) & Cross-Verification!
  std::string signed_img = wdir + "/" + res.target_partition + "_signed.img";
  std::string signed_vbm = wdir + "/vbmeta_signed.img";
  std::string migrated_vbs;
  std::string src_vbs = resolve_part("vbmeta_system");
  std::string bak_vbs = bdir + "/vbmeta_system.img";

  // Resolve canonical TB322FC signing mode from active vbmeta so GitHub patcher NEVER hits a
  // topology conflict or risks Red State (boot=CHAINED, init_boot=NON_CHAINED)!
  gugu_avb::SignMode effective_sign_mode = req.sign_mode;
  if (!src_vbmeta.empty() && access(bak_vbmeta.c_str(), R_OK) == 0) {
    auto vinfo = gugu_avb::inspect_image(bak_vbmeta);
    bool has_chain = false;
    bool has_hash = false;
    for (const auto& d : vinfo.descriptors) {
      if (d.tag == 4 && d.partition_name == res.target_partition) has_chain = true;
      if (d.tag == 2 && d.partition_name == res.target_partition) has_hash = true;
    }
    if (has_chain || res.target_partition == "boot") {
      if (effective_sign_mode != gugu_avb::SignMode::CHAINED) {
        effective_sign_mode = gugu_avb::SignMode::CHAINED;
        log_line(req, "[4/6] 防呆锁定：" + res.target_partition +
                          " 在 Y700 四代 vbmeta 中为链式分区，已自动切换为链式签名");
      }
    } else if (has_hash || res.target_partition == "init_boot") {
      if (effective_sign_mode != gugu_avb::SignMode::NON_CHAINED) {
        effective_sign_mode = gugu_avb::SignMode::NON_CHAINED;
        log_line(req, "[4/6] 防呆锁定：" + res.target_partition +
                          " 在 Y700 四代 vbmeta 中为内联哈希分区，已自动切换为非链签名");
      }
    }
  } else {
    effective_sign_mode = (res.target_partition == "boot") ? gugu_avb::SignMode::CHAINED
                                                           : gugu_avb::SignMode::NON_CHAINED;
  }

  if (req.auto_sign) {
    gugu_avb::SignOptions sopts;
    sopts.mode = effective_sign_mode;
    sopts.partition_name = res.target_partition;
    sopts.key_pem_path = req.key_pem_path;
    sopts.ref_image_path = bak_target;
    sopts.flags_override = 0;
    sopts.allow_unsafe_topology_change = false;

    const bool need_a17_vbs_migrate =
        (res.target_partition == "init_boot" && !src_vbs.empty() &&
         gugu_avb::vbmeta_system_owns_init_boot(src_vbs) && access(bak_vbmeta.c_str(), R_OK) == 0);

    if (!need_a17_vbs_migrate && !src_vbmeta.empty() && access(bak_vbmeta.c_str(), R_OK) == 0) {
      // Only skip rewriting vbmeta if in CHAINED mode AND active vbmeta ALREADY chains
      // this partition with the matching AOSP testkey; otherwise always sync vbmeta!
      bool already_chained_aosp = false;
      if (effective_sign_mode == gugu_avb::SignMode::CHAINED && req.key_pem_path.empty()) {
        auto vinfo = gugu_avb::inspect_image(bak_vbmeta);
        for (const auto& d : vinfo.descriptors) {
          if (d.tag == 4 && d.partition_name == res.target_partition &&
              d.public_key_sha1 == "2597c218aae470a130f61162feaae70afd97f011") {
            already_chained_aosp = true;
            break;
          }
        }
      }
      if (!already_chained_aosp) {
        sopts.vbmeta_in_path = bak_vbmeta;
        sopts.vbmeta_out_path = signed_vbm;
      }
    }
    log_line(req, std::string("[4/6] 执行 AVB ") +
                      (effective_sign_mode == gugu_avb::SignMode::CHAINED ? "链式" : "非链式") +
                      "防爆红签名 (" + res.target_partition + ")...");
    auto sres = gugu_avb::sign_image(patched_raw, signed_img, sopts);
    if (!sres.ok) {
      res.message = "AVB 签名失败: " + sres.message;
      return res;
    }
    res.signed_image_path = signed_img;
    res.vbmeta_updated = sres.vbmeta_updated;
    if (sres.vbmeta_updated) res.signed_vbmeta_path = signed_vbm;
    log_line(req, "[4/6] " + sres.message);

    // Handle ZUX A17 / A16-358 layout where vbmeta_system owns init_boot descriptors!
    if (need_a17_vbs_migrate) {
      copy_file(src_vbs, bak_vbs);
      std::string out_vbs = wdir + "/vbmeta_system_migrated.img";
      std::string out_vbm2 = wdir + "/vbmeta_migrated.img";
      auto mr = gugu_avb::migrate_init_boot_from_vbmeta_system(
          src_vbs, out_vbs, bak_vbmeta, out_vbm2, signed_img, req.key_pem_path);
      if (!mr.ok) {
        res.message = "A17/358 vbmeta_system 迁移失败（已拦截防爆红）: " + mr.message;
        return res;
      }
      std::string vbs_det;
      if (!gugu_avb::verify_parent_child(out_vbm2, out_vbs, "vbmeta_system", &vbs_det)) {
        res.message = "迁移后 vbmeta_system 交叉验签未通过: " + vbs_det;
        return res;
      }
      migrated_vbs = out_vbs;
      res.signed_vbmeta_path = out_vbm2;
      res.vbmeta_updated = true;
      log_line(req, "[4/6] 已自动迁移 A17/358 vbmeta_system 中的 init_boot -> vbmeta 并交叉验签通过");
    }
  } else {
    res.signed_image_path = patched_raw;
  }

  // Mandatory Pre-Flash Anti-Red-State Verification (Child + Parent-Child + Master VBMeta Topology)!
  std::string check_vbm = res.vbmeta_updated ? res.signed_vbmeta_path : bak_vbmeta;
  auto pf = gugu_avb::preflight_check(res.signed_image_path, res.target_partition, check_vbm,
                                      bak_target);
  res.final_verdict = pf.verdict;
  log_line(req, std::string("[4/6] 刷前 AVB 终检: ") + gugu_avb::verdict_name(pf.verdict) +
                    " — " + pf.summary);

  if (req.auto_sign) {
    if (pf.verdict != gugu_avb::PreflightVerdict::SAFE_GREEN) {
      res.message = "已拦截刷入：签名后预检未达 SAFE_GREEN: " + pf.summary;
      return res;
    }
    if (!check_vbm.empty() && access(check_vbm.c_str(), R_OK) == 0) {
      std::string pc_det;
      if (!gugu_avb::verify_parent_child(check_vbm, res.signed_image_path, res.target_partition,
                                         &pc_det)) {
        res.message = "已拦截刷入：父子 vbmeta 交叉验签未通过: " + pc_det;
        return res;
      }
      if (res.vbmeta_updated) {
        auto vpf = gugu_avb::preflight_check(check_vbm, "vbmeta", check_vbm, bak_vbmeta);
        if (vpf.verdict != gugu_avb::PreflightVerdict::SAFE_GREEN) {
          res.message = "已拦截刷入：同步后的 vbmeta 未通过 TB322FC 拓扑校验: " + vpf.summary;
          return res;
        }
      }
    }
  }

  if (!req.dry_run_no_flash && !using_custom_img) {
    // Stage 5: Atomic Verified Flash with Byte-Exact SHA-256 Readback + Auto-Rollback on Error!
    auto rollback_all = [&]() {
      log_line(req, "[回滚保护] 写入/回读异常，正在从自动备份恢复原机分区...");
      copy_file(bak_target, src_target);
      if (res.vbmeta_updated && !src_vbmeta.empty() && access(bak_vbmeta.c_str(), R_OK) == 0) {
        copy_file(bak_vbmeta, src_vbmeta);
      }
      if (!migrated_vbs.empty() && !src_vbs.empty() && access(bak_vbs.c_str(), R_OK) == 0) {
        copy_file(bak_vbs, src_vbs);
      }
    };

    std::string sha_t, ferr;
    log_line(req, "[5/6] 正在写入 " + res.target_partition + " -> " + src_target + " 并执行 SHA-256 回读校验...");
    if (!flash_verified_file(res.signed_image_path, src_target, &sha_t, &ferr)) {
      rollback_all();
      res.message = "写入或回读校验失败 (" + res.target_partition + "，已自动回滚原分区): " + ferr;
      return res;
    }
    log_line(req, "[5/6] " + res.target_partition + " 回读校验一致 (SHA256=" + sha_t.substr(0, 12) + ")");

    if (!migrated_vbs.empty() && !src_vbs.empty()) {
      std::string sha_s;
      log_line(req, "[5/6] 正在写入迁移后的 vbmeta_system -> " + src_vbs + " ...");
      if (!flash_verified_file(migrated_vbs, src_vbs, &sha_s, &ferr)) {
        rollback_all();
        res.message = "写入迁移后的 vbmeta_system 失败（已自动回滚原分区）: " + ferr;
        return res;
      }
      log_line(req, "[5/6] vbmeta_system 回读校验一致 (SHA256=" + sha_s.substr(0, 12) + ")");
    }
    if (res.vbmeta_updated && !src_vbmeta.empty()) {
      std::string sha_v;
      log_line(req, "[5/6] 正在写入同步后的 vbmeta -> " + src_vbmeta + " ...");
      if (!flash_verified_file(res.signed_vbmeta_path, src_vbmeta, &sha_v, &ferr)) {
        rollback_all();
        res.message = "写入同步后的 vbmeta 失败（已自动回滚原分区）: " + ferr;
        return res;
      }
      log_line(req, "[5/6] vbmeta 回读校验一致 (SHA256=" + sha_v.substr(0, 12) + ")");
    }
    res.flash_readback_verified = true;
    res.flashed = true;

    // Stage 6: Live On-Disk AVB Final Re-Verification Directly Against UFS Block Devices!
    if (req.auto_sign && !src_vbmeta.empty()) {
      auto disk_pf = gugu_avb::preflight_check(src_target, res.target_partition, src_vbmeta, src_target);
      auto disk_vpf = gugu_avb::preflight_check(src_vbmeta, "vbmeta", src_vbmeta, src_vbmeta);
      if (disk_pf.verdict != gugu_avb::PreflightVerdict::SAFE_GREEN ||
          disk_vpf.verdict != gugu_avb::PreflightVerdict::SAFE_GREEN) {
        rollback_all();
        res.flashed = false;
        res.message = "实盘终检未通过（已自动回滚原机分区防爆红）：" +
                      (disk_pf.verdict != gugu_avb::PreflightVerdict::SAFE_GREEN ? disk_pf.summary
                                                                                 : disk_vpf.summary);
        return res;
      }
      log_line(req, "[6/6] 实盘 UFS 复核通过：" + res.target_partition + " 与 vbmeta 均为安全绿标 (SAFE_GREEN)！");
    }
  } else if (!req.export_dir.empty()) {
    mkdir_p(req.export_dir);
    std::string exp_img = req.export_dir + "/" + entry.key + "_" + res.target_partition +
                          "_signed_" + ts + ".img";
    std::string sha_e, eerr;
    if (!flash_verified_file(res.signed_image_path, exp_img, &sha_e, &eerr)) {
      res.message = "导出修补镜像校验失败: " + eerr;
      return res;
    }
    res.signed_image_path = exp_img;
    log_line(req, "[5/6] 已导出并回读校验修补镜像 -> " + exp_img + " (SHA256=" + sha_e.substr(0, 12) + ")");
    if (res.vbmeta_updated && !res.signed_vbmeta_path.empty()) {
      std::string exp_vbm = req.export_dir + "/vbmeta_synced_" + ts + ".img";
      std::string sha_v;
      if (flash_verified_file(res.signed_vbmeta_path, exp_vbm, &sha_v, &eerr)) {
        res.signed_vbmeta_path = exp_vbm;
        log_line(req, "[5/6] 已同步导出配套 vbmeta -> " + exp_vbm + " (SHA256=" + sha_v.substr(0, 12) + ")");
      }
    }
    log_line(req, "[6/6] 全部 6 项修补与 AVB 验签复核通过（未覆盖本机分区）！");
  }

  res.ok = true;
  res.message = "[全检通过] " + std::string(entry.display_name) + " " + res.release_tag + " · " +
                verify_detail + " · " + gugu_avb::verdict_name(res.final_verdict) +
                (res.flashed ? "（已安全刷入并回读复核）" : ("（已导出至 " + res.signed_image_path + "）"));
  return res;
}

}  // namespace gugu_patcher
