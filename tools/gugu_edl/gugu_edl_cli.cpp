#include "gugu_edl.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

void print_usage() {
  std::fprintf(stderr,
               "Gugu-YARP Qualcomm 9008 (EDL) -> Recovery Flashable ZIP Converter & Direct Flasher\n"
               "Usage:\n"
               "  gugu_edl inspect <9008_dir>\n"
               "  gugu_edl convert <9008_dir> <out_flashable.zip> [--include-fw] [--include-rec]\n"
               "                   [--both-slots] [--mode chained|nonchained] [--no-avb]\n"
               "  gugu_edl flash   <9008_dir> [--slot _a|_b] [--both-slots] [--include-fw]\n"
               "                   [--block-dir dir] [--dry-run]\n"
               "  gugu_edl pack-parts <out_flashable.zip> --parts boot,init_boot,... [--slot _a]\n"
               "                      [--block-dir dir] [--both-slots] [--auto-sign] [--mode chained|nonchained]\n"
               "  gugu_edl write-img <src.img> <dst_block_or_file> [offset_bytes]\n");
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    print_usage();
    return 2;
  }
  std::string cmd = argv[1];

  if (cmd == "inspect" && argc >= 3) {
    auto pkg = gugu_edl::inspect_package(argv[2]);
    std::printf("valid=%d\nsource=%s\nxml_files=%zu\ncore=%zu (%llu MiB)\nfirmware=%zu (%llu MiB)\nprotected_skipped=%zu\n",
                pkg.valid ? 1 : 0, pkg.source_path.c_str(), pkg.xml_files.size(), pkg.core_count,
                static_cast<unsigned long long>(pkg.total_core_bytes / (1024 * 1024)),
                pkg.firmware_count,
                static_cast<unsigned long long>(pkg.total_fw_bytes / (1024 * 1024)),
                pkg.skipped_protected);
    for (const auto& e : pkg.entries) {
      if (!e.file_exists) continue;
      std::printf("  %-16s %-22s cat=%-9s slot=%d sparse=%d off=%llu size=%llu B\n",
                  e.base_name.c_str(), e.filename.c_str(), gugu_edl::category_name(e.category),
                  e.slotted ? 1 : 0, e.is_sparse ? 1 : 0,
                  static_cast<unsigned long long>(e.part_offset_bytes),
                  static_cast<unsigned long long>(e.file_size));
    }
    if (!pkg.valid) std::fprintf(stderr, "ERROR: %s\n", pkg.error.c_str());
    return pkg.valid ? 0 : 1;
  }

  if (cmd == "convert" && argc >= 4) {
    gugu_edl::ConvertOptions opts;
    opts.output_zip_path = argv[3];
    for (int i = 4; i < argc; ++i) {
      std::string a = argv[i];
      if (a == "--include-fw") opts.include_firmware = true;
      else if (a == "--include-rec") opts.include_recovery = true;
      else if (a == "--replace-rec-gugu") opts.replace_rec_with_gugu = true;
      else if (a == "--slot" && i + 1 < argc) opts.slot_suffix = argv[++i];
      else if (a == "--block-dir" && i + 1 < argc) opts.block_dir = argv[++i];
      else if (a == "--both-slots") opts.flash_both_slots = true;
      else if (a == "--no-avb") opts.auto_avb_sign = false;
      else if (a == "--mode" && i + 1 < argc) {
        opts.sign_mode = (std::string(argv[++i]) == "chained") ? gugu_avb::SignMode::CHAINED
                                                               : gugu_avb::SignMode::NON_CHAINED;
      }
    }
    auto res = gugu_edl::convert_to_flashable_zip(argv[2], opts);
    std::printf("ok=%d\nparts=%zu\navb_signed=%zu\nbytes=%llu\noutput=%s\nmessage=%s\n",
                res.ok ? 1 : 0, res.processed_parts, res.avb_signed_parts,
                static_cast<unsigned long long>(res.output_bytes), res.output_path.c_str(),
                res.message.c_str());
    return res.ok ? 0 : 1;
  }

  if (cmd == "flash" && argc >= 3) {
    gugu_edl::DirectFlashOptions opts;
    for (int i = 3; i < argc; ++i) {
      std::string a = argv[i];
      if (a == "--include-fw") opts.include_firmware = true;
      else if (a == "--include-rec" || a == "--allow-overwrite-rec") {
        opts.include_recovery = true;
        opts.protect_keep_gugu_rec = false;
      } else if (a == "--protect-rec") opts.protect_keep_gugu_rec = true;
      else if (a == "--auto-reflash-gugu") opts.auto_reflash_gugu_after = true;
      else if (a == "--both-slots") opts.flash_both_slots = true;
      else if (a == "--no-avb") opts.auto_avb_sign = false;
      else if (a == "--dry-run") opts.dry_run = true;
      else if (a == "--slot" && i + 1 < argc) opts.slot_suffix = argv[++i];
      else if (a == "--block-dir" && i + 1 < argc) opts.block_dir = argv[++i];
    }
    auto res = gugu_edl::direct_flash_9008(argv[2], opts);
    std::printf("ok=%d\nparts=%zu\navb_signed=%zu\nbytes=%llu\nmessage=%s\n", res.ok ? 1 : 0,
                res.processed_parts, res.avb_signed_parts,
                static_cast<unsigned long long>(res.output_bytes), res.message.c_str());
    return res.ok ? 0 : 1;
  }

  if (cmd == "pack-parts" && argc >= 3) {
    gugu_edl::PackPartsOptions opts;
    opts.output_zip_path = argv[2];
    for (int i = 3; i < argc; ++i) {
      std::string a = argv[i];
      if (a == "--parts" && i + 1 < argc) {
        std::string list = argv[++i];
        size_t pos = 0;
        while (pos < list.size()) {
          size_t comma = list.find(',', pos);
          std::string tok = (comma == std::string::npos) ? list.substr(pos) : list.substr(pos, comma - pos);
          if (!tok.empty()) opts.partitions.push_back(tok);
          if (comma == std::string::npos) break;
          pos = comma + 1;
        }
      } else if (a == "--slot" && i + 1 < argc) opts.slot_suffix = argv[++i];
      else if (a == "--block-dir" && i + 1 < argc) opts.block_dir = argv[++i];
      else if (a == "--both-slots") opts.flash_both_slots = true;
      else if (a == "--auto-sign") opts.auto_fix_avb_sign = true;
      else if (a == "--mode" && i + 1 < argc) {
        opts.sign_mode = (std::string(argv[++i]) == "chained") ? gugu_avb::SignMode::CHAINED
                                                               : gugu_avb::SignMode::NON_CHAINED;
      }
    }
    opts.log_cb = [](const std::string& l) { std::printf("%s\n", l.c_str()); };
    auto res = gugu_edl::pack_device_partitions_to_zip(opts);
    std::printf("ok=%d\nparts=%zu\navb_signed=%zu\navb_warnings=%zu\nbytes=%llu\noutput=%s\nmessage=%s\n",
                res.ok ? 1 : 0, res.processed_parts, res.avb_signed_parts, res.avb_warning_count,
                static_cast<unsigned long long>(res.output_bytes), res.output_path.c_str(),
                res.message.c_str());
    return res.ok ? 0 : 1;
  }

  if (cmd == "write-img" && argc >= 4) {
    uint64_t off = (argc >= 5) ? std::strtoull(argv[4], nullptr, 10) : 0;
    std::string err;
    bool ok = gugu_edl::write_image_or_sparse(argv[2], argv[3], off, &err);
    if (!ok) std::fprintf(stderr, "ERROR: %s\n", err.c_str());
    return ok ? 0 : 1;
  }

  print_usage();
  return 2;
}
