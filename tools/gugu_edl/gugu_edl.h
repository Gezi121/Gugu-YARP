#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "../gugu_avb/gugu_avb.h"

namespace gugu_edl {

enum class PartCategory {
  CORE_ROM = 0,     // super, boot, init_boot, vendor_boot, dtbo, vbmeta*, modem, dsp, bluetooth
  FIRMWARE = 1,     // xbl, abl, tz, hyp, uefi, aop, keymaster, etc. (opt-in)
  RECOVERY = 2,     // recovery (skipped by default to keep Gugu-YARP!)
  PROTECTED = 3,    // GPT, devinfo, persist, EFS, lenovolock, userdata, misc (hard-skipped!)
};

struct EdlPartEntry {
  std::string label;        // raw XML label (e.g. "boot_a", "super")
  std::string base_name;    // canonical name without _a/_b (e.g. "boot", "super")
  std::string filename;     // image filename (e.g. "boot.img", "super_1.img")
  std::string full_path;    // resolved path on disk
  uint32_t lun = 0;
  uint32_t sector_size = 4096;
  uint64_t start_sector = 0;
  uint64_t part_offset_bytes = 0;  // offset inside partition (for multi-chunk sparse super_1..N)
  uint64_t num_sectors = 0;
  uint64_t file_size = 0;
  bool slotted = false;
  bool xml_sparse = false;
  bool is_sparse = false;   // verified by 0xED26FF3A magic header
  bool file_exists = false;
  PartCategory category = PartCategory::CORE_ROM;
};

struct EdlPackageInfo {
  bool valid = false;
  std::string source_path;
  bool is_archive = false;
  std::string display_name;
  std::vector<std::string> xml_files;
  std::vector<EdlPartEntry> entries;
  size_t core_count = 0;
  size_t firmware_count = 0;
  size_t skipped_protected = 0;
  uint64_t total_core_bytes = 0;
  uint64_t total_fw_bytes = 0;
  std::string error;
};

struct ConvertOptions {
  bool include_firmware = false;      // include xbl/abl/tz/uefi/aop firmware
  bool include_recovery = false;      // false = skip package recovery
  bool replace_rec_with_gugu = false; // default OFF: when ON, replace/embed live Gugu-YARP as recovery.img!
  bool flash_both_slots = false;      // false = active slot only, true = both _a & _b
  bool auto_avb_sign = true;          // verify/sign critical partitions for Locked-BL Y700!
  gugu_avb::SignMode sign_mode = gugu_avb::SignMode::NON_CHAINED;
  std::string key_pem_path;           // empty = built-in AOSP testkey_rsa4096
  std::string slot_suffix = "_a";
  std::string block_dir = "/dev/block/by-name";
  std::string output_zip_path;        // destination flashable Recovery ZIP
  std::string work_dir = "/tmp/gugu_edl";
  std::function<void(const std::string&)> log_cb;
};

struct DirectFlashOptions {
  bool include_firmware = false;
  bool include_recovery = false;      // legacy flag (ignored when protect_keep_gugu_rec == true)
  bool protect_keep_gugu_rec = true;  // default ON: never flash 9008's rec, verify recovery slot after flashing!
  bool auto_reflash_gugu_after = false; // optional: re-flash backed-up Gugu-YARP after direct flash as double safety!
  bool flash_both_slots = false;
  bool auto_avb_sign = true;
  gugu_avb::SignMode sign_mode = gugu_avb::SignMode::NON_CHAINED;
  std::string key_pem_path;
  std::string slot_suffix = "_a";
  std::string block_dir = "/dev/block/by-name";
  std::string work_dir = "/tmp/gugu_edl";
  bool dry_run = false;
  std::function<void(const std::string&)> log_cb;
};

struct PackPartsOptions {
  std::vector<std::string> partitions;  // partition names (e.g. "boot", "init_boot", "vbmeta") or "name=/path/img"
  std::string slot_suffix = "_a";
  std::string block_dir = "/dev/block/by-name";
  std::string output_zip_path;
  std::string work_dir = "/tmp/gugu_pack";
  bool flash_both_slots = false;
  bool verify_avb = true;               // always run AVB pre-pack signature check & alert on anomaly!
  bool auto_fix_avb_sign = false;       // optional auto-sign anomalous partitions before packing
  gugu_avb::SignMode sign_mode = gugu_avb::SignMode::NON_CHAINED;
  std::string key_pem_path;
  std::function<void(const std::string&)> log_cb;
};

struct EdlResult {
  bool ok = false;
  size_t processed_parts = 0;
  size_t avb_signed_parts = 0;
  size_t avb_warning_count = 0;
  std::vector<std::string> avb_warnings;
  uint64_t output_bytes = 0;
  std::string output_path;
  std::string message;
};

const char* category_name(PartCategory c);

// Check whether a file extension is a supported 9008 archive (.zip/.7z/.tgz/.tar.gz/.tar/.rar).
bool is_supported_archive_ext(const std::string& path);

// Scan common storage folders (/sdcard, /sdcard/Download, /usbstorage) for 9008 packages
// (both unpacked rawprogram*.xml directories AND unextracted .zip/.7z/.tgz/.tar.gz/.rar archives).
std::vector<EdlPackageInfo> scan_9008_packages(
    const std::vector<std::string>& search_roots = {"/sdcard", "/sdcard/Download", "/usbstorage"});

// Inspect a 9008 folder (containing rawprogram*.xml) or unextracted archive (.zip/.7z/.tar.gz/.rar).
EdlPackageInfo inspect_package(const std::string& source_path);

// Check whether a file begins with Android sparse header magic 0xED26FF3A.
bool is_android_sparse_file(const std::string& path);

// Stream-decode an Android sparse image (or raw copy) directly into dst_path at byte_offset.
bool write_image_or_sparse(const std::string& src_img, const std::string& dst_path,
                           uint64_t dst_offset_bytes, std::string* error);

// Convert a Qualcomm 9008 package into a standard flashable Recovery ZIP (ZIP64 STORE + update-binary).
EdlResult convert_to_flashable_zip(const std::string& source_path, const ConvertOptions& opts);

// Flash a Qualcomm 9008 package directly in Recovery without duplicating super.img on storage.
EdlResult direct_flash_9008(const std::string& source_path, const DirectFlashOptions& opts);

// Pack selected live device partitions (or explicit name=path images) into a shareable Recovery flashable ZIP,
// running AVB signature verification on critical partitions and alerting on any signature anomaly!
EdlResult pack_device_partitions_to_zip(const PackPartsOptions& opts);

}  // namespace gugu_edl
