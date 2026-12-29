#include "gugu_patcher.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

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

bool verify_downloaded_magic(const std::string& path, AssetMagic magic, std::string* why) {
  struct stat st{};
  if (stat(path.c_str(), &st) != 0 || st.st_size < 4096) {
    if (why) *why = "file too small (" + std::to_string(st.st_size) + " B)";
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
                            std::string* err_out) {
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
  dl_opts.proxy_url = req.proxy_url;

  std::string last_err;
  for (size_t i = 0; i < order.size(); ++i) {
    const std::string try_url = gugu_http::apply_mirror(base_url, order[i], req.custom_mirror);
    if (i > 0) {
      log_line(req, "主线路下载失败，自动切换备用线路重试 -> " + try_url.substr(0, 72));
    }
    auto dl = gugu_http::download_file(try_url, dst_path, dl_opts);
    if (!dl.ok()) {
      last_err = dl.error.empty() ? ("HTTP " + std::to_string(dl.status_code)) : dl.error;
      unlink(dst_path.c_str());
      continue;
    }
    std::string why;
    if (!verify_downloaded_magic(dst_path, magic, &why)) {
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
  auto r = gugu_http::get_string(api_url, opts);
  if (!r.ok()) {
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

std::string detect_kmi_from_boot(const std::string& boot_img_path) {
  auto scan_file = [](const std::string& path) -> std::string {
    std::ifstream f(path, std::ios::binary);
    if (!f) return "";
    std::vector<char> buf(4 * 1024 * 1024);
    std::regex re(R"(Linux version ([0-9]+\.[0-9]+)\.[0-9]+-(android[0-9]+)-)");
    while (f) {
      f.read(buf.data(), static_cast<std::streamsize>(buf.size()));
      std::streamsize n = f.gcount();
      if (n <= 0) break;
      std::string chunk(buf.data(), static_cast<size_t>(n));
      std::smatch m;
      if (std::regex_search(chunk, m, re)) {
        return m[2].str() + "-" + m[1].str();  // e.g. "android15-6.6" or "android17-6.18"
      }
      if (n == static_cast<std::streamsize>(buf.size())) f.seekg(-128, std::ios::cur);
    }
    return "";
  };

  if (!boot_img_path.empty()) {
    std::string kmi = scan_file(boot_img_path);
    if (!kmi.empty()) return kmi;
  }
  std::string proc_kmi = scan_file("/proc/version");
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

  log_line(req, using_custom_img ? ("使用自选本地镜像作为修补源: " + src_target)
                                 : ("从本机当前槽位提取 " + res.target_partition + " 并备份 -> " + bdir));
  std::string bak_target = bdir + "/" + res.target_partition + ".img";
  std::string bak_vbmeta = bdir + "/vbmeta.img";
  if (!copy_file(src_target, bak_target)) {
    res.message = "Backup/copy failed for " + src_target;
    return res;
  }
  if (!src_vbmeta.empty()) copy_file(src_vbmeta, bak_vbmeta);
  res.backup_path = bdir;

  res.kmi_detected = req.kmi_override.empty() ? detect_kmi_from_boot(src_boot) : req.kmi_override;
  log_line(req, "Detected Kernel KMI: " + res.kmi_detected);

  std::string patched_raw = wdir + "/" + res.target_partition + "_patched_raw.img";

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
      log_line(req, "Downloading " + chosen->name + " ...");
      std::string dl_err;
      if (!download_with_failover(req, chosen->download_url, pkg_file, AssetMagic::ZIP, &dl_err)) {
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
        log_line(req, "Using standalone assets: " + ksud_asset->name + " + " + ko_asset->name);
        ksud_bin = wdir + "/ksud";
        lkm_ko = wdir + "/" + ko_asset->name;
        std::string dl_err;
        if (!download_with_failover(req, ksud_asset->download_url, ksud_bin, AssetMagic::ELF,
                                    &dl_err)) {
          res.message = "Download ksud failed: " + dl_err;
          return res;
        }
        chmod(ksud_bin.c_str(), 0755);
        if (!download_with_failover(req, ko_asset->download_url, lkm_ko, AssetMagic::ELF,
                                    &dl_err)) {
          res.message = "Download KMI .ko failed: " + dl_err;
          return res;
        }
        if (ksuinit_asset) {
          ksuinit_bin = wdir + "/ksuinit";
          if (download_with_failover(req, ksuinit_asset->download_url, ksuinit_bin, AssetMagic::ELF,
                                     &dl_err)) {
            chmod(ksuinit_bin.c_str(), 0755);
          } else {
            ksuinit_bin.clear();
          }
        }
      } else if (apk_asset) {
        pkg_file = wdir + "/" + apk_asset->name;
        log_line(req, "Downloading " + apk_asset->name + " ...");
        std::string dl_err;
        if (!download_with_failover(req, apk_asset->download_url, pkg_file, AssetMagic::ZIP,
                                    &dl_err)) {
          res.message = "Download failed: " + dl_err;
          return res;
        }
        // If release also ships a standalone matching .ko (e.g. KernelSU-Next), grab it as fallback!
        if (ko_asset) {
          lkm_ko = wdir + "/" + ko_asset->name;
          if (!download_with_failover(req, ko_asset->download_url, lkm_ko, AssetMagic::ELF,
                                      &dl_err)) {
            lkm_ko.clear();
          }
        }
      } else {
        res.message = "No compatible APK or (ksud + " + res.kmi_detected +
                      " .ko) asset found in " + std::string(entry.github_slug) + " " +
                      rel.tag_name;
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
        res.message = "Missing patch tools (ksud=" + ksud_bin + ", lkm=" + lkm_ko + ")";
        return res;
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

  // Step 3: One-Click AVB Signing (Chained or Non-Chained) & Mandatory Red-State Gate!
  std::string signed_img = wdir + "/" + res.target_partition + "_signed.img";
  std::string signed_vbm = wdir + "/vbmeta_signed.img";
  std::string migrated_vbs;
  std::string src_vbs = resolve_part("vbmeta_system");
  if (req.auto_sign) {
    gugu_avb::SignOptions sopts;
    sopts.mode = req.sign_mode;
    sopts.partition_name = res.target_partition;
    sopts.key_pem_path = req.key_pem_path;
    sopts.ref_image_path = bak_target;
    if (!src_vbmeta.empty() && access(bak_vbmeta.c_str(), R_OK) == 0) {
      // Only skip rewriting vbmeta if in CHAINED mode AND active vbmeta ALREADY chains
      // this partition with the matching AOSP testkey; otherwise always sync vbmeta so
      // stock OEM-keyed boot or inline-hashed init_boot NEVER fails preflight!
      bool already_chained_aosp = false;
      if (req.sign_mode == gugu_avb::SignMode::CHAINED && req.key_pem_path.empty()) {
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
    log_line(req, std::string("Running AVB ") +
                      (req.sign_mode == gugu_avb::SignMode::CHAINED ? "CHAINED" : "NON-CHAINED") +
                      " sign on " + res.target_partition + "...");
    auto sres = gugu_avb::sign_image(patched_raw, signed_img, sopts);
    if (!sres.ok) {
      res.message = "AVB signing failed: " + sres.message;
      return res;
    }
    res.signed_image_path = signed_img;
    res.vbmeta_updated = sres.vbmeta_updated;
    if (sres.vbmeta_updated) res.signed_vbmeta_path = signed_vbm;
    log_line(req, sres.message);

    // Handle ZUX A17 / A16-358 layout where vbmeta_system owns init_boot descriptors!
    if (res.target_partition == "init_boot" && !src_vbs.empty() &&
        gugu_avb::vbmeta_system_owns_init_boot(src_vbs) && access(bak_vbmeta.c_str(), R_OK) == 0) {
      std::string out_vbs = wdir + "/vbmeta_system_migrated.img";
      std::string out_vbm2 = wdir + "/vbmeta_migrated.img";
      auto mr = gugu_avb::migrate_init_boot_from_vbmeta_system(
          src_vbs, out_vbs, bak_vbmeta, out_vbm2, signed_img, req.key_pem_path);
      if (mr.ok) {
        migrated_vbs = out_vbs;
        res.signed_vbmeta_path = out_vbm2;
        res.vbmeta_updated = true;
        log_line(req, "已自动迁移 A17/358 vbmeta_system 中的 init_boot 描述符 -> vbmeta");
      }
    }
  } else {
    res.signed_image_path = patched_raw;
  }

  // Mandatory Pre-Flash Anti-Red-State Verification!
  std::string check_vbm = res.vbmeta_updated ? res.signed_vbmeta_path : bak_vbmeta;
  auto pf = gugu_avb::preflight_check(res.signed_image_path, res.target_partition, check_vbm,
                                      bak_target);
  res.final_verdict = pf.verdict;
  log_line(req, std::string("Final AVB Preflight: ") + gugu_avb::verdict_name(pf.verdict) +
                    " — " + pf.summary);

  if (req.auto_sign && pf.verdict != gugu_avb::PreflightVerdict::SAFE_GREEN) {
    res.message = "BLOCKED FLASH: Post-sign AVB check did not reach SAFE_GREEN: " + pf.summary;
    return res;
  }

  if (!req.dry_run_no_flash && !using_custom_img) {
    log_line(req, "Flashing signed " + res.target_partition + " -> " + src_target);
    if (!copy_file(res.signed_image_path, src_target)) {
      res.message = "Failed writing signed image to " + src_target;
      return res;
    }
    if (res.vbmeta_updated && !src_vbmeta.empty()) {
      log_line(req, "Flashing synced vbmeta -> " + src_vbmeta);
      if (!copy_file(res.signed_vbmeta_path, src_vbmeta)) {
        res.message = "Failed writing synced vbmeta to " + src_vbmeta;
        return res;
      }
    }
    if (!migrated_vbs.empty() && !src_vbs.empty()) {
      log_line(req, "Flashing migrated vbmeta_system -> " + src_vbs);
      copy_file(migrated_vbs, src_vbs);
    }
    res.flashed = true;
  } else if (!req.export_dir.empty()) {
    mkdir_p(req.export_dir);
    std::string exp_img = req.export_dir + "/" + entry.key + "_" + res.target_partition +
                          "_signed_" + ts + ".img";
    if (copy_file(res.signed_image_path, exp_img)) {
      res.signed_image_path = exp_img;
      log_line(req, "已导出修补并签名后的镜像 -> " + exp_img);
    }
    if (res.vbmeta_updated && !res.signed_vbmeta_path.empty()) {
      std::string exp_vbm = req.export_dir + "/vbmeta_synced_" + ts + ".img";
      if (copy_file(res.signed_vbmeta_path, exp_vbm)) {
        res.signed_vbmeta_path = exp_vbm;
        log_line(req, "已同步导出配套 vbmeta -> " + exp_vbm);
      }
    }
  }

  res.ok = true;
  res.message = "完成 (" + std::string(entry.display_name) + " " + res.release_tag + ", " +
                gugu_avb::verdict_name(res.final_verdict) +
                (res.flashed ? ", 已刷入本机)" : (", 已导出至 " + res.signed_image_path + ")"));
  return res;
}

}  // namespace gugu_patcher
