#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace gugu_sn {

// Lenovo Legion Y700 Gen 4 (TB322FC) devinfo + persist/.sn.bin binary offsets.
static constexpr size_t kDevinfoSize = 4096;
static constexpr size_t kDevinfoMagicOffset = 0x0000;
static constexpr size_t kDevinfoGsnOffset = 0x0dac;      // 8-byte GSN: "HAXXXXXX"
static constexpr size_t kDevinfoGsnLen = 8;
static constexpr size_t kDevinfoPsnOffset = 0x0db4;      // 23-byte factory PSN: "8SSP..."
static constexpr size_t kDevinfoPsnLen = 23;
static constexpr size_t kDevinfoRegionOffset = 0x0e10;   // "CNXX"
static constexpr size_t kDevinfoSwOffset = 0x0e1a;       // factory SW version string
static constexpr size_t kDevinfoModelOffset = 0x0e7e;    // "TB322FC"
static constexpr size_t kDevinfoSkuOffset = 0x0e9e;      // "TB322FC_SM8750P_16+512"

static constexpr size_t kPersistSnBinSize = 128;
static constexpr size_t kPersistPsnOffset = 0x00;        // 32-byte null-padded PSN
static constexpr size_t kPersistGsnOffset = 0x20;        // 32-byte null-padded GSN

enum class SnEdition {
  NORMAL = 0,   // 普通版 (Standard Edition)
  UNICORN = 1,  // 白金独角兽版 (Platinum Unicorn Limited Edition)
};

enum class SnGenMode {
  RANDOM_HA6 = 0,  // 随机生成 HA 后 6 位
  CUSTOM_HA6 = 1,  // 自定义输入 HA 后 6 位
};

enum class SnHealth {
  INTACT = 0,       // devinfo & persist/.sn.bin valid and matching
  MISMATCH = 1,     // both present but GSN or PSN differ
  WIPED = 2,        // missing, zeroed, or corrupted SN
  UNAVAILABLE = 3,  // partition/files unreadable
};

struct DevinfoSnInfo {
  bool valid_magic = false;
  bool unlocked_flag = false;
  std::string gsn;
  std::string psn;
  std::string region;
  std::string sw_version;
  std::string model;
  std::string sku;
  SnEdition detected_edition = SnEdition::NORMAL;
};

struct PersistSnInfo {
  bool present = false;
  bool partition_healthy = false;
  std::string gsn;
  std::string psn;
  std::string source_path;
};

struct SnAuditReport {
  SnHealth health = SnHealth::UNAVAILABLE;
  DevinfoSnInfo devinfo;
  PersistSnInfo persist;
  std::string prop_serialno;
  std::string summary;
  std::string recommendation;
};

struct BackupEntry {
  std::string dir_name;
  std::string full_path;
  std::string gsn;
  std::string timestamp;
  bool has_devinfo = false;
  bool has_persist_sn = false;
  bool has_persist_full = false;
};

struct OperationResult {
  bool ok = false;
  std::string generated_gsn;
  std::string output_path;
  std::string backup_path;
  std::string message;
};

struct GenerateRequest {
  SnEdition edition = SnEdition::NORMAL;
  SnGenMode gen_mode = SnGenMode::RANDOM_HA6;
  std::string custom_sn;  // 6 chars after "HA" OR full 8 chars "HAXXXXXX"
  bool apply_to_device = false;
  bool include_full_persist_backup = true;
  std::string devinfo_path = "/dev/block/by-name/devinfo";
  std::string persist_mount_dir = "/mnt/vendor/persist";
  std::string persist_block_path = "/dev/block/by-name/persist";
  std::string backup_root = "/sdcard/Gugu-YARP/sn_backup";
  std::string download_backup_root = "/sdcard/Download/Y700_SN_Backup";
  std::string output_root = "/sdcard/Gugu-YARP/sn_output";
  std::string template_devinfo_path;  // optional existing devinfo.img to patch
  std::string template_persist_path;  // optional existing persist.img to patch copy of
};

const char* health_name(SnHealth h);
const char* edition_name(SnEdition e);

// Validate and normalize an 8-char Y700 SN ("HAXXXXXX") or 6-char suffix ("XXXXXX" -> "HAXXXXXX").
bool normalize_and_validate_gsn(const std::string& input, std::string* out_gsn,
                                std::string* error = nullptr);

// Generate a cryptographically random valid Y700 Gen 4 GSN ("HA" + 6 uppercase [0-9A-Z]).
std::string generate_random_gsn();

// Inspect standalone devinfo.img and optional persist.img (or .sn.bin).
SnAuditReport inspect_images(const std::string& devinfo_img_path,
                             const std::string& persist_img_or_snbin_path = "");

// Inspect live device SN across /dev/block/by-name/devinfo, /mnt/vendor/persist/.sn.bin, and props.
SnAuditReport inspect_device(const std::string& devinfo_path = "/dev/block/by-name/devinfo",
                             const std::string& persist_mount_dir = "/mnt/vendor/persist",
                             const std::string& persist_block_path = "/dev/block/by-name/persist");

// Backup live device devinfo + persist/.sn.bin (+ optional full persist.img) with SHA-256 manifest.
OperationResult backup_device_sn(const std::string& backup_root = "/sdcard/Gugu-YARP/sn_backup",
                                 bool include_full_persist = true,
                                 const std::string& devinfo_path = "/dev/block/by-name/devinfo",
                                 const std::string& persist_mount_dir = "/mnt/vendor/persist",
                                 const std::string& persist_block_path = "/dev/block/by-name/persist");

// List available SN backups under backup_root, newest first.
std::vector<BackupEntry> list_backups(const std::string& backup_root = "/sdcard/Gugu-YARP/sn_backup");

// Restore devinfo + persist/.sn.bin (and optionally full persist.img) from a backup directory.
OperationResult restore_device_sn(const std::string& backup_dir,
                                  bool restore_full_persist = false,
                                  const std::string& devinfo_path = "/dev/block/by-name/devinfo",
                                  const std::string& persist_mount_dir = "/mnt/vendor/persist",
                                  const std::string& persist_block_path = "/dev/block/by-name/persist");

// Generate SN (random or custom HA+6, Normal or Unicorn edition) and either:
//   - export patched devinfo.img + .sn.bin (+ optional persist.img) to output_root, OR
//   - auto-backup & safely apply in-place to device devinfo + persist/.sn.bin!
OperationResult generate_and_rescue(const GenerateRequest& req);

}  // namespace gugu_sn
