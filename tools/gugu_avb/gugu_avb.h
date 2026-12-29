#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace gugu_avb {

enum class AvbAlgorithm : uint32_t {
  NONE = 0,
  SHA256_RSA2048 = 1,
  SHA256_RSA4096 = 2,
  SHA256_RSA8192 = 3,
  SHA512_RSA2048 = 4,
  SHA512_RSA4096 = 5,
  SHA512_RSA8192 = 6,
};

enum class SignMode {
  NON_CHAINED = 0,  // Hash footer + sync inline Hash descriptor into vbmeta
  CHAINED = 1,      // Signed Hash footer + ChainPartition descriptor in vbmeta
};

enum class PreflightVerdict {
  SAFE_GREEN = 0,             // Ready to flash safely on locked BL
  NEEDS_SIGN_CHAINED = 1,     // Partition is chained in vbmeta; needs chained AVB sign
  NEEDS_SIGN_NONCHAINED = 2,  // Partition is inline-hashed in vbmeta; needs non-chained sign + vbmeta sync
  DANGER_RED = 3,             // Hard error: oversized, rollback downgrade, corrupt, or invalid
};

struct DescriptorInfo {
  uint64_t tag = 0;  // 0=prop, 1=hashtree, 2=hash, 3=cmdline, 4=chain
  std::vector<uint8_t> raw;
  std::string partition_name;
  std::string hash_algorithm;
  uint64_t image_size = 0;
  uint32_t rollback_index_location = 0;
  uint32_t flags = 0;
  std::vector<uint8_t> salt;
  std::vector<uint8_t> digest;
  std::vector<uint8_t> public_key;
  std::string public_key_sha1;
  std::string prop_key;
  std::string prop_value;
};

struct ImageAvbInfo {
  bool valid_file = false;
  bool has_avb = false;
  bool is_footer = false;  // true = AVBf partition image, false = standalone AVB0 vbmeta
  bool is_signed = false;
  bool sig_verified = false;
  bool payload_hash_verified = false;
  bool is_aosp_testkey = false;

  uint64_t file_size = 0;
  uint64_t original_image_size = 0;
  uint64_t vbmeta_offset = 0;
  uint64_t vbmeta_size = 0;
  uint32_t algorithm = 0;
  std::string algorithm_name = "NONE";
  uint32_t key_bits = 0;
  std::string public_key_sha1;
  uint64_t rollback_index = 0;
  uint32_t flags = 0;
  uint32_t rollback_index_location = 0;
  std::string release_string;
  std::string os_version;
  std::string security_patch;
  std::string fingerprint;

  std::vector<DescriptorInfo> descriptors;
  std::string error;
};

struct PreflightReport {
  PreflightVerdict verdict = PreflightVerdict::DANGER_RED;
  std::string target_partition;
  bool vbmeta_has_chain = false;
  bool vbmeta_has_inline_hash = false;
  bool vbmeta_flags_disabled = false;
  bool image_size_ok = true;
  bool rollback_ok = true;
  ImageAvbInfo image_info;
  ImageAvbInfo live_vbmeta_info;
  std::string summary;
  std::string recommendation;
};

struct SignOptions {
  SignMode mode = SignMode::NON_CHAINED;
  std::string partition_name;          // e.g. "boot", "init_boot", "recovery", "dtbo", "vendor_boot"
  uint64_t partition_size = 0;         // 0 = auto-detect from Y700 table or existing image/blockdev
  std::string key_pem_path;            // empty = use built-in AOSP testkey_rsa4096.pem
  std::string ref_image_path;          // optional live partition to preserve props/salt/rollback
  std::string vbmeta_in_path;          // optional input vbmeta for syncing descriptors/chain
  std::string vbmeta_out_path;         // optional output vbmeta path
  int flags_override = -1;             // -1 = keep/0, 0 = enforcing, 2 = disable verification
  int64_t rollback_index_override = -1; // -1 = preserve max(src,ref); >=0 = experimental ARB align
  bool keep_existing_props = true;
  bool allow_unsafe_topology_change = false; // false = enforce TB322FC safe chain/hash topology
};

struct SignResult {
  bool ok = false;
  bool vbmeta_updated = false;
  std::string public_key_sha1;
  uint64_t original_image_size = 0;
  uint64_t signed_image_size = 0;
  uint64_t rollback_index = 0;
  uint32_t chain_rollback_location = 0;
  std::string message;
};

struct PartitionHealth {
  std::string partition_name;
  std::string device_path;
  bool present = false;
  PreflightVerdict verdict = PreflightVerdict::DANGER_RED;
  ImageAvbInfo info;
  std::string status_text;
};

// Known Lenovo Legion Y700 Gen 4 (TB322FC) partition sizes in bytes.
uint64_t default_y700_partition_size(const std::string& partition_name);

// Normalize partition/mount name ("/boot" -> "boot", "init_boot_a" -> "init_boot").
std::string normalize_partition_name(const std::string& raw);

// Returns true if partition is AVB-protected on Y700 Gen 4 (boot/init_boot/vendor_boot/dtbo/recovery/vbmeta*).
bool is_avb_protected_partition(const std::string& partition_name);

// Parse and cryptographically verify an image or standalone vbmeta file.
ImageAvbInfo inspect_image(const std::string& path);

// Pre-flash anti-red-state verification against live vbmeta & live partition.
PreflightReport preflight_check(const std::string& image_path,
                                const std::string& target_partition,
                                const std::string& live_vbmeta_path = "",
                                const std::string& live_partition_path = "");

// Sign an image (copying clean payload to out_path) in Chained or Non-Chained mode,
// optionally rebuilding vbmeta into vbmeta_out_path.
SignResult sign_image(const std::string& src_path, const std::string& dst_path,
                      const SignOptions& opts);

struct AblStatus {
  bool present = false;
  bool is_elf = false;
  bool is_legacy_aosp_compatible = false;
  uint64_t size = 0;
  std::string sha256;
  std::string summary;
};

struct MigrateResult {
  bool ok = false;
  bool vbmeta_system_had_init_boot = false;
  bool vbmeta_system_updated = false;
  bool vbmeta_updated = false;
  std::string message;
};

struct ArbEntry {
  std::string partition;
  bool present = false;
  uint64_t rollback_index = 0;
  uint32_t rollback_location = 0;
  std::string human_date;
};

struct ArbReport {
  std::string slot_suffix;
  AblStatus abl;
  bool a17_358_vbmeta_system_layout = false;
  uint64_t max_avb_rollback = 0;
  std::vector<ArbEntry> entries;
  std::string summary;
};

// Known Lenovo Legion Y700 Gen 4 (TB322FC) legacy AOSP-testkey-compatible abl.img SHA-256.
constexpr const char* kY700LegacyAblSha256 =
    "f663a333ab1636cd53b4671e2fbcf0ad00be2cb3353c57f50c5ca27ca4a8375f";

// Inspect abl partition/image and check legacy AOSP-testkey compatibility vs ZUX A17/358 abl.
AblStatus inspect_abl(const std::string& abl_path);

// Returns true if vbmeta_system owns init_boot descriptors (ZUX A17 / A16-358 layout).
bool vbmeta_system_owns_init_boot(const std::string& vbmeta_system_path);

// ZUX A17 / A16-358 Migration: strip init_boot hash/chain/props from vbmeta_system,
// re-sign vbmeta_system preserving rollback_index/pvmfw, and embed init_boot into vbmeta.
MigrateResult migrate_init_boot_from_vbmeta_system(const std::string& vbmeta_system_in,
                                                   const std::string& vbmeta_system_out,
                                                   const std::string& vbmeta_in,
                                                   const std::string& vbmeta_out,
                                                   const std::string& init_boot_path,
                                                   const std::string& key_pem_path = "");

// Inspect active slot Anti-Rollback (AVB rollback_index + ABL compatibility + A17/358 layout).
ArbReport inspect_arb(const std::string& slot_suffix,
                      const std::string& block_dir = "/dev/block/by-name");

// In-place/copy re-sign of standalone vbmeta (re-keys root + chain descriptors with key_pem).
SignResult resign_vbmeta(const std::string& vbmeta_in, const std::string& vbmeta_out,
                         const std::string& key_pem_path = "", int flags_override = -1,
                         int64_t rollback_index_override = -1);

// Verify parent vbmeta <-> child partition chain or inline hash consistency.
bool verify_parent_child(const std::string& vbmeta_path, const std::string& child_path,
                         const std::string& partition_name, std::string* detail_out);

// Scan active slot key partitions on device (/dev/block/by-name/*<slot>).
std::vector<PartitionHealth> scan_device_avb(const std::string& slot_suffix,
                                             const std::string& block_dir = "/dev/block/by-name");

// Helpers
const char* verdict_name(PreflightVerdict v);
const char* algorithm_name(uint32_t alg);

}  // namespace gugu_avb
