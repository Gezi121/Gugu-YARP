#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "../gugu_avb/gugu_avb.h"
#include "gugu_http.h"

namespace gugu_patcher {

enum class RepoId {
  KERNELSU = 0,
  SUKISU_NOVA = 1,
  BAKASU = 2,
  KERNELSU_NEXT = 3,
  ANYKERNEL3 = 4,
  APATCH = 5,
  COUNT = 6,
};

struct RepoCatalogEntry {
  RepoId id;
  const char* key;
  const char* display_name;
  const char* github_slug;       // owner/repo
  const char* target_partition;  // "init_boot" or "boot"
  const char* description;
};

struct ReleaseAsset {
  std::string name;
  std::string download_url;
  uint64_t size = 0;
};

struct ReleaseInfo {
  bool ok = false;
  std::string repo_slug;
  std::string tag_name;
  std::string release_name;
  std::string published_at;
  std::vector<ReleaseAsset> assets;
  std::string error;
};

struct PatchRequest {
  RepoId repo = RepoId::KERNELSU;
  gugu_http::MirrorMode mirror = gugu_http::MirrorMode::DIRECT;
  std::string custom_mirror;
  gugu_avb::SignMode sign_mode = gugu_avb::SignMode::NON_CHAINED;
  std::string key_pem_path;         // empty = built-in Y700 AOSP testkey_rsa4096
  std::string local_asset_path;     // optional offline APK/ZIP/KO/IMG override
  std::string custom_source_image;  // empty = extract active device partition; non-empty = patch this local .img!
  std::string export_dir = "/sdcard/Gugu-YARP/patched";
  std::string work_dir = "/tmp/gugu_patcher";
  std::string backup_dir = "/sdcard/Gugu-YARP/backups";
  std::string block_dir = "/dev/block/by-name";
  std::string slot_suffix = "_a";   // active slot "_a" or "_b"
  std::string kmi_override;         // e.g. "android15-6.6", auto-detected if empty
  std::string proxy_url;            // optional HTTP proxy (host tests)
  std::string superkey;             // optional APatch superkey (default random/gugu)
  bool auto_sign = true;
  bool dry_run_no_flash = false;    // when true, saves signed images without writing block devices!
  std::function<void(const std::string&)> log_cb;
};

struct PatchResult {
  bool ok = false;
  std::string target_partition;
  std::string kmi_detected;
  std::string release_tag;
  std::string backup_path;
  std::string signed_image_path;
  std::string signed_vbmeta_path;
  bool vbmeta_updated = false;
  bool flashed = false;
  bool patch_payload_verified = false;
  bool flash_readback_verified = false;
  std::string verify_summary;
  gugu_avb::PreflightVerdict final_verdict = gugu_avb::PreflightVerdict::DANGER_RED;
  std::string message;
};

const std::vector<RepoCatalogEntry>& repo_catalog();
const RepoCatalogEntry& get_repo_entry(RepoId id);
bool parse_repo_id(const std::string& key, RepoId* out);

// Query latest release metadata from GitHub Releases API.
ReleaseInfo fetch_latest_release(RepoId repo, gugu_http::MirrorMode mirror = gugu_http::MirrorMode::DIRECT,
                                 const std::string& custom_mirror = "",
                                 const std::string& proxy_url = "");

// Detect KMI string ("android15-6.6", "android16-6.12", "android17-6.18") from a boot.img or /proc/version.
std::string detect_kmi_from_boot(const std::string& boot_img_path);

// Run full Backup -> Download/Extract -> Patch -> AVB Sign (Chained/Non-Chained) -> Verify -> Optional Flash.
PatchResult run_patch_and_sign(const PatchRequest& req);

}  // namespace gugu_patcher
