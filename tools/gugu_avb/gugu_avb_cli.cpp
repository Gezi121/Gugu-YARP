#include "gugu_avb.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>

namespace {

void print_usage() {
  std::fprintf(stderr,
               "Gugu-YARP AVB 2.0 Guard & Signer (Y700 Gen 4 TB322FC Locked-BL Edition)\n"
               "Usage:\n"
               "  gugu_avb inspect <image>\n"
               "  gugu_avb preflight <image> <partition> [live_vbmeta] [live_part]\n"
               "  gugu_avb sign-chained <src> <dst> <partition> [--part-size N] [--key pem] [--ref img] [--vbmeta-in in --vbmeta-out out] [--rollback-index N]\n"
               "  gugu_avb sign-nonchained <src> <dst> <partition> [--part-size N] [--key pem] [--ref img] [--vbmeta-in in --vbmeta-out out] [--flags N] [--rollback-index N]\n"
               "  gugu_avb resign-vbmeta <in> <out> [--key pem] [--flags N] [--rollback-index N]\n"
               "  gugu_avb inspect-abl <abl_img_or_dev>\n"
               "  gugu_avb migrate-a17 <vbmeta_sys_in> <vbmeta_sys_out> <vbmeta_in> <vbmeta_out> <init_boot_img> [--key pem]\n"
               "  gugu_avb arb-inspect [slot_suffix] [block_dir]\n"
               "  gugu_avb verify-pair <vbmeta> <child> <partition>\n"
               "  gugu_avb scan [slot_suffix] [block_dir]\n");
}

void print_info(const gugu_avb::ImageAvbInfo& info) {
  std::printf("file_size=%llu\n", static_cast<unsigned long long>(info.file_size));
  std::printf("has_avb=%d\n", info.has_avb ? 1 : 0);
  if (!info.has_avb) {
    if (!info.error.empty()) std::printf("error=%s\n", info.error.c_str());
    return;
  }
  std::printf("type=%s\n", info.is_footer ? "AVBf_footer" : "AVB0_vbmeta");
  std::printf("algorithm=%s\n", info.algorithm_name.c_str());
  std::printf("key_bits=%u\n", info.key_bits);
  std::printf("public_key_sha1=%s\n", info.public_key_sha1.c_str());
  std::printf("is_y700_aosp_testkey=%d\n", info.is_aosp_testkey ? 1 : 0);
  std::printf("sig_verified=%d\n", info.sig_verified ? 1 : 0);
  std::printf("payload_hash_verified=%d\n", info.payload_hash_verified ? 1 : 0);
  std::printf("original_image_size=%llu\n",
              static_cast<unsigned long long>(info.original_image_size));
  std::printf("rollback_index=%llu\n", static_cast<unsigned long long>(info.rollback_index));
  std::printf("flags=%u\n", info.flags);
  if (!info.os_version.empty()) std::printf("os_version=%s\n", info.os_version.c_str());
  if (!info.security_patch.empty()) std::printf("security_patch=%s\n", info.security_patch.c_str());
  if (!info.fingerprint.empty()) std::printf("fingerprint=%s\n", info.fingerprint.c_str());
  std::printf("descriptors=%zu\n", info.descriptors.size());
  for (const auto& d : info.descriptors) {
    if (d.tag == 4) {
      std::printf("  CHAIN part=%s loc=%u key=%s flags=%u\n", d.partition_name.c_str(),
                  d.rollback_index_location, d.public_key_sha1.substr(0, 16).c_str(), d.flags);
    } else if (d.tag == 2) {
      std::printf("  HASH part=%s alg=%s size=%llu\n", d.partition_name.c_str(),
                  d.hash_algorithm.c_str(), static_cast<unsigned long long>(d.image_size));
    } else if (d.tag == 0) {
      std::printf("  PROP %s=%s\n", d.prop_key.c_str(), d.prop_value.c_str());
    }
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    print_usage();
    return 2;
  }
  std::string cmd = argv[1];

  if (cmd == "inspect" && argc >= 3) {
    auto info = gugu_avb::inspect_image(argv[2]);
    print_info(info);
    return (info.valid_file && (!info.has_avb || (info.sig_verified && info.payload_hash_verified)))
               ? 0
               : 1;
  }

  if (cmd == "preflight" && argc >= 4) {
    std::string live_vbm = argc >= 5 ? argv[4] : "";
    std::string live_part = argc >= 6 ? argv[5] : "";
    auto rep = gugu_avb::preflight_check(argv[2], argv[3], live_vbm, live_part);
    std::printf("verdict=%s\n", gugu_avb::verdict_name(rep.verdict));
    std::printf("partition=%s\n", rep.target_partition.c_str());
    std::printf("vbmeta_chain=%d\n", rep.vbmeta_has_chain ? 1 : 0);
    std::printf("vbmeta_inline_hash=%d\n", rep.vbmeta_has_inline_hash ? 1 : 0);
    std::printf("summary=%s\n", rep.summary.c_str());
    std::printf("recommendation=%s\n", rep.recommendation.c_str());
    return rep.verdict == gugu_avb::PreflightVerdict::SAFE_GREEN ? 0 : 1;
  }

  if ((cmd == "sign-chained" || cmd == "sign-nonchained") && argc >= 5) {
    gugu_avb::SignOptions opts;
    opts.mode = (cmd == "sign-chained") ? gugu_avb::SignMode::CHAINED
                                        : gugu_avb::SignMode::NON_CHAINED;
    opts.partition_name = argv[4];
    for (int i = 5; i < argc; ++i) {
      std::string a = argv[i];
      if (a == "--part-size" && i + 1 < argc) {
        opts.partition_size = std::strtoull(argv[++i], nullptr, 0);
      } else if (a == "--key" && i + 1 < argc) {
        opts.key_pem_path = argv[++i];
      } else if (a == "--ref" && i + 1 < argc) {
        opts.ref_image_path = argv[++i];
      } else if (a == "--vbmeta-in" && i + 1 < argc) {
        opts.vbmeta_in_path = argv[++i];
      } else if (a == "--vbmeta-out" && i + 1 < argc) {
        opts.vbmeta_out_path = argv[++i];
      } else if (a == "--flags" && i + 1 < argc) {
        opts.flags_override = std::atoi(argv[++i]);
      } else if (a == "--rollback-index" && i + 1 < argc) {
        opts.rollback_index_override = std::strtoll(argv[++i], nullptr, 0);
      }
    }
    auto res = gugu_avb::sign_image(argv[2], argv[3], opts);
    std::printf("ok=%d\nvbmeta_updated=%d\nkey_sha1=%s\nmessage=%s\n", res.ok ? 1 : 0,
                res.vbmeta_updated ? 1 : 0, res.public_key_sha1.c_str(), res.message.c_str());
    return res.ok ? 0 : 1;
  }

  if (cmd == "resign-vbmeta" && argc >= 4) {
    std::string key;
    int flags = -1;
    int64_t rb = -1;
    for (int i = 4; i < argc; ++i) {
      std::string a = argv[i];
      if (a == "--key" && i + 1 < argc) key = argv[++i];
      else if (a == "--flags" && i + 1 < argc) flags = std::atoi(argv[++i]);
      else if (a == "--rollback-index" && i + 1 < argc) rb = std::strtoll(argv[++i], nullptr, 0);
    }
    auto res = gugu_avb::resign_vbmeta(argv[2], argv[3], key, flags, rb);
    std::printf("ok=%d\nkey_sha1=%s\nmessage=%s\n", res.ok ? 1 : 0, res.public_key_sha1.c_str(),
                res.message.c_str());
    return res.ok ? 0 : 1;
  }

  if (cmd == "inspect-abl" && argc >= 3) {
    auto st = gugu_avb::inspect_abl(argv[2]);
    std::printf("present=%d\nis_elf=%d\ncompatible_legacy_abl=%d\nsize=%llu\nsha256=%s\nsummary=%s\n",
                st.present ? 1 : 0, st.is_elf ? 1 : 0, st.is_legacy_aosp_compatible ? 1 : 0,
                static_cast<unsigned long long>(st.size), st.sha256.c_str(), st.summary.c_str());
    return st.is_legacy_aosp_compatible ? 0 : 1;
  }

  if (cmd == "migrate-a17" && argc >= 7) {
    std::string key;
    for (int i = 7; i < argc; ++i) {
      if (std::string(argv[i]) == "--key" && i + 1 < argc) key = argv[++i];
    }
    auto mr = gugu_avb::migrate_init_boot_from_vbmeta_system(argv[2], argv[3], argv[4], argv[5],
                                                              argv[6], key);
    std::printf("ok=%d\nhad_init_boot_in_vbmeta_system=%d\nmessage=%s\n", mr.ok ? 1 : 0,
                mr.vbmeta_system_had_init_boot ? 1 : 0, mr.message.c_str());
    return mr.ok ? 0 : 1;
  }

  if (cmd == "arb-inspect") {
    std::string slot = argc >= 3 ? argv[2] : "_a";
    std::string dir = argc >= 4 ? argv[3] : "/dev/block/by-name";
    auto rep = gugu_avb::inspect_arb(slot, dir);
    std::printf("slot=%s\nabl_compatible=%d\nabl_sha256=%s\na17_358_layout=%d\nmax_avb_rollback=%llu\nsummary=%s\n",
                rep.slot_suffix.c_str(), rep.abl.is_legacy_aosp_compatible ? 1 : 0,
                rep.abl.sha256.c_str(), rep.a17_358_vbmeta_system_layout ? 1 : 0,
                static_cast<unsigned long long>(rep.max_avb_rollback), rep.summary.c_str());
    for (const auto& e : rep.entries) {
      if (e.present) {
        std::printf("  %-14s loc=%u rollback=%-12llu (%s)\n", e.partition.c_str(),
                    e.rollback_location, static_cast<unsigned long long>(e.rollback_index),
                    e.human_date.c_str());
      }
    }
    return 0;
  }

  if (cmd == "verify-pair" && argc >= 5) {
    std::string detail;
    bool ok = gugu_avb::verify_parent_child(argv[2], argv[3], argv[4], &detail);
    std::printf("ok=%d\ndetail=%s\n", ok ? 1 : 0, detail.c_str());
    return ok ? 0 : 1;
  }

  if (cmd == "scan") {
    std::string slot = argc >= 3 ? argv[2] : "_a";
    std::string dir = argc >= 4 ? argv[3] : "/dev/block/by-name";
    auto items = gugu_avb::scan_device_avb(slot, dir);
    int fails = 0;
    for (const auto& h : items) {
      std::printf("%-14s %-22s %s\n", h.partition_name.c_str(),
                  gugu_avb::verdict_name(h.verdict), h.status_text.c_str());
      if (h.present && h.verdict != gugu_avb::PreflightVerdict::SAFE_GREEN) ++fails;
    }
    return fails == 0 ? 0 : 1;
  }

  print_usage();
  return 2;
}
