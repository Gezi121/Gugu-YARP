#include "gugu_patcher.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

void print_usage() {
  std::fprintf(stderr,
               "Gugu-YARP Online GitHub Root/Kernel Patcher + One-Click AVB Signer\n"
               "Usage:\n"
               "  gugu_patcher catalog\n"
               "  gugu_patcher latest <ksu|sukisu|bakasu|ksun|anykernel3|apatch> [--mirror direct|ghproxy|ghfast|custom:URL]\n"
               "  gugu_patcher detect-kmi <boot.img>\n"
               "  gugu_patcher patch <ksu|sukisu|bakasu|ksun|anykernel3|apatch> [--mode chained|nonchained]\n"
               "                     [--mirror direct|ghproxy|ghfast] [--local file] [--slot _a|_b]\n"
               "                     [--block-dir dir] [--work-dir dir] [--backup-dir dir] [--dry-run]\n");
}

gugu_http::MirrorMode parse_mirror(const std::string& s, std::string* custom) {
  if (s == "ghproxy" || s == "gh-proxy") return gugu_http::MirrorMode::GH_PROXY_ORG;
  if (s == "ghfast") return gugu_http::MirrorMode::GHFAST_TOP;
  if (s.rfind("custom:", 0) == 0) {
    if (custom) *custom = s.substr(7);
    return gugu_http::MirrorMode::CUSTOM;
  }
  return gugu_http::MirrorMode::DIRECT;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    print_usage();
    return 2;
  }
  std::string cmd = argv[1];

  if (cmd == "catalog") {
    for (const auto& e : gugu_patcher::repo_catalog()) {
      std::printf("%-11s | %-24s | %-28s | %-9s | %s\n", e.key, e.display_name, e.github_slug,
                  e.target_partition, e.description);
    }
    return 0;
  }

  if (cmd == "detect-kmi" && argc >= 3) {
    std::printf("%s\n", gugu_patcher::detect_kmi_from_boot(argv[2]).c_str());
    return 0;
  }

  if (cmd == "latest" && argc >= 3) {
    gugu_patcher::RepoId repo;
    if (!gugu_patcher::parse_repo_id(argv[2], &repo)) {
      std::fprintf(stderr, "Unknown repo: %s\n", argv[2]);
      return 2;
    }
    gugu_http::MirrorMode mirror = gugu_http::MirrorMode::DIRECT;
    std::string custom;
    for (int i = 3; i < argc; ++i) {
      if (std::string(argv[i]) == "--mirror" && i + 1 < argc) {
        mirror = parse_mirror(argv[++i], &custom);
      }
    }
    auto rel = gugu_patcher::fetch_latest_release(repo, mirror, custom);
    if (!rel.ok) {
      std::fprintf(stderr, "ERROR: %s\n", rel.error.c_str());
      return 1;
    }
    std::printf("repo=%s\ntag=%s\nname=%s\npublished=%s\nassets=%zu\n", rel.repo_slug.c_str(),
                rel.tag_name.c_str(), rel.release_name.c_str(), rel.published_at.c_str(),
                rel.assets.size());
    for (size_t i = 0; i < rel.assets.size() && i < 12; ++i) {
      std::printf("  [%zu] %s (%llu B) -> %s\n", i, rel.assets[i].name.c_str(),
                  static_cast<unsigned long long>(rel.assets[i].size),
                  rel.assets[i].download_url.c_str());
    }
    return 0;
  }

  if (cmd == "patch" && argc >= 3) {
    gugu_patcher::PatchRequest req;
    if (!gugu_patcher::parse_repo_id(argv[2], &req.repo)) {
      std::fprintf(stderr, "Unknown repo: %s\n", argv[2]);
      return 2;
    }
    for (int i = 3; i < argc; ++i) {
      std::string a = argv[i];
      if (a == "--mode" && i + 1 < argc) {
        std::string m = argv[++i];
        req.sign_mode = (m == "chained") ? gugu_avb::SignMode::CHAINED
                                         : gugu_avb::SignMode::NON_CHAINED;
      } else if (a == "--mirror" && i + 1 < argc) {
        req.mirror = parse_mirror(argv[++i], &req.custom_mirror);
      } else if (a == "--local" && i + 1 < argc) {
        req.local_asset_path = argv[++i];
      } else if (a == "--src-img" && i + 1 < argc) {
        req.custom_source_image = argv[++i];
        req.dry_run_no_flash = true;
      } else if (a == "--slot" && i + 1 < argc) {
        req.slot_suffix = argv[++i];
      } else if (a == "--block-dir" && i + 1 < argc) {
        req.block_dir = argv[++i];
      } else if (a == "--work-dir" && i + 1 < argc) {
        req.work_dir = argv[++i];
      } else if (a == "--backup-dir" && i + 1 < argc) {
        req.backup_dir = argv[++i];
      } else if (a == "--key" && i + 1 < argc) {
        req.key_pem_path = argv[++i];
      } else if (a == "--dry-run") {
        req.dry_run_no_flash = true;
      } else if (a == "--no-sign") {
        req.auto_sign = false;
      }
    }
    auto res = gugu_patcher::run_patch_and_sign(req);
    std::printf("ok=%d\npartition=%s\nkmi=%s\ntag=%s\nverdict=%s\nsigned_img=%s\nsigned_vbmeta=%s\nmessage=%s\n",
                res.ok ? 1 : 0, res.target_partition.c_str(), res.kmi_detected.c_str(),
                res.release_tag.c_str(), gugu_avb::verdict_name(res.final_verdict),
                res.signed_image_path.c_str(), res.signed_vbmeta_path.c_str(),
                res.message.c_str());
    return res.ok ? 0 : 1;
  }

  print_usage();
  return 2;
}
