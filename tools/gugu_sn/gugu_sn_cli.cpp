#include "gugu_sn.h"

#include <cstdio>
#include <string>

namespace {

void print_usage() {
  std::fprintf(stderr,
               "Gugu-YARP Y700 Gen 4 (TB322FC) Serial Number Inspector, Backup & Rescue Tool\n"
               "Usage:\n"
               "  gugu_sn inspect-device [--devinfo path] [--persist-dir dir] [--persist-block path]\n"
               "  gugu_sn inspect-image <devinfo.img> [persist.img | .sn.bin]\n"
               "  gugu_sn backup [--out-root dir] [--no-full-persist] [--devinfo path] [--persist-dir dir]\n"
               "  gugu_sn list-backups [--out-root dir]\n"
               "  gugu_sn restore <backup_dir> [--full-persist] [--devinfo path] [--persist-dir dir]\n"
               "  gugu_sn generate [--edition normal|unicorn] [--sn random|HAXXXXXX]\n"
               "                   [--out-root dir] [--template-devinfo img] [--template-persist img]\n"
               "                   [--apply-device]\n");
}

void print_report(const gugu_sn::SnAuditReport& r) {
  std::printf("health=%s\n", gugu_sn::health_name(r.health));
  std::printf("devinfo_valid=%d\n", r.devinfo.valid_magic ? 1 : 0);
  std::printf("devinfo_gsn=%s\n", r.devinfo.gsn.c_str());
  std::printf("devinfo_psn=%s\n", r.devinfo.psn.c_str());
  std::printf("devinfo_model=%s\n", r.devinfo.model.c_str());
  std::printf("devinfo_sku=%s\n", r.devinfo.sku.c_str());
  std::printf("devinfo_edition=%s\n", gugu_sn::edition_name(r.devinfo.detected_edition));
  std::printf("persist_present=%d\n", r.persist.present ? 1 : 0);
  std::printf("persist_gsn=%s\n", r.persist.gsn.c_str());
  std::printf("persist_psn=%s\n", r.persist.psn.c_str());
  std::printf("prop_serialno=%s\n", r.prop_serialno.c_str());
  std::printf("summary=%s\n", r.summary.c_str());
  std::printf("recommendation=%s\n", r.recommendation.c_str());
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    print_usage();
    return 2;
  }
  std::string cmd = argv[1];

  if (cmd == "inspect-image" && argc >= 3) {
    std::string dev = argv[2];
    std::string per = (argc >= 4) ? argv[3] : "";
    auto r = gugu_sn::inspect_images(dev, per);
    print_report(r);
    return (r.health == gugu_sn::SnHealth::INTACT) ? 0 : 1;
  }

  if (cmd == "inspect-device") {
    std::string dev = "/dev/block/by-name/devinfo";
    std::string pdir = "/mnt/vendor/persist";
    std::string pblk = "/dev/block/by-name/persist";
    for (int i = 2; i < argc; ++i) {
      std::string a = argv[i];
      if (a == "--devinfo" && i + 1 < argc) dev = argv[++i];
      else if (a == "--persist-dir" && i + 1 < argc) pdir = argv[++i];
      else if (a == "--persist-block" && i + 1 < argc) pblk = argv[++i];
    }
    auto r = gugu_sn::inspect_device(dev, pdir, pblk);
    print_report(r);
    return (r.health == gugu_sn::SnHealth::INTACT) ? 0 : 1;
  }

  if (cmd == "backup") {
    std::string root = "/sdcard/Gugu-YARP/sn_backup";
    bool full = true;
    std::string dev = "/dev/block/by-name/devinfo";
    std::string pdir = "/mnt/vendor/persist";
    std::string pblk = "/dev/block/by-name/persist";
    for (int i = 2; i < argc; ++i) {
      std::string a = argv[i];
      if (a == "--out-root" && i + 1 < argc) root = argv[++i];
      else if (a == "--no-full-persist") full = false;
      else if (a == "--devinfo" && i + 1 < argc) dev = argv[++i];
      else if (a == "--persist-dir" && i + 1 < argc) pdir = argv[++i];
      else if (a == "--persist-block" && i + 1 < argc) pblk = argv[++i];
    }
    auto res = gugu_sn::backup_device_sn(root, full, dev, pdir, pblk);
    std::printf("ok=%d\ngsn=%s\npath=%s\nmessage=%s\n", res.ok ? 1 : 0, res.generated_gsn.c_str(),
                res.backup_path.c_str(), res.message.c_str());
    return res.ok ? 0 : 1;
  }

  if (cmd == "list-backups") {
    std::string root = "/sdcard/Gugu-YARP/sn_backup";
    for (int i = 2; i < argc; ++i) {
      if (std::string(argv[i]) == "--out-root" && i + 1 < argc) root = argv[++i];
    }
    auto list = gugu_sn::list_backups(root);
    for (const auto& e : list) {
      std::printf("%s | gsn=%s | devinfo=%d | snbin=%d | persist=%d\n", e.dir_name.c_str(),
                  e.gsn.c_str(), e.has_devinfo ? 1 : 0, e.has_persist_sn ? 1 : 0,
                  e.has_persist_full ? 1 : 0);
    }
    return 0;
  }

  if (cmd == "restore" && argc >= 3) {
    std::string bdir = argv[2];
    bool full = false;
    std::string dev = "/dev/block/by-name/devinfo";
    std::string pdir = "/mnt/vendor/persist";
    std::string pblk = "/dev/block/by-name/persist";
    for (int i = 3; i < argc; ++i) {
      std::string a = argv[i];
      if (a == "--full-persist") full = true;
      else if (a == "--devinfo" && i + 1 < argc) dev = argv[++i];
      else if (a == "--persist-dir" && i + 1 < argc) pdir = argv[++i];
      else if (a == "--persist-block" && i + 1 < argc) pblk = argv[++i];
    }
    auto res = gugu_sn::restore_device_sn(bdir, full, dev, pdir, pblk);
    std::printf("ok=%d\nmessage=%s\n", res.ok ? 1 : 0, res.message.c_str());
    return res.ok ? 0 : 1;
  }

  if (cmd == "generate") {
    gugu_sn::GenerateRequest req;
    for (int i = 2; i < argc; ++i) {
      std::string a = argv[i];
      if (a == "--edition" && i + 1 < argc) {
        std::string ed = argv[++i];
        req.edition = (ed == "unicorn") ? gugu_sn::SnEdition::UNICORN : gugu_sn::SnEdition::NORMAL;
      } else if (a == "--sn" && i + 1 < argc) {
        std::string sn = argv[++i];
        if (sn == "random") {
          req.gen_mode = gugu_sn::SnGenMode::RANDOM_HA6;
        } else {
          req.gen_mode = gugu_sn::SnGenMode::CUSTOM_HA6;
          req.custom_sn = sn;
        }
      } else if (a == "--out-root" && i + 1 < argc) {
        req.output_root = argv[++i];
      } else if (a == "--backup-root" && i + 1 < argc) {
        req.backup_root = argv[++i];
      } else if (a == "--template-devinfo" && i + 1 < argc) {
        req.template_devinfo_path = argv[++i];
      } else if (a == "--template-persist" && i + 1 < argc) {
        req.template_persist_path = argv[++i];
      } else if (a == "--devinfo" && i + 1 < argc) {
        req.devinfo_path = argv[++i];
      } else if (a == "--persist-dir" && i + 1 < argc) {
        req.persist_mount_dir = argv[++i];
      } else if (a == "--persist-block" && i + 1 < argc) {
        req.persist_block_path = argv[++i];
      } else if (a == "--apply-device") {
        req.apply_to_device = true;
      }
    }
    auto res = gugu_sn::generate_and_rescue(req);
    std::printf("ok=%d\ngsn=%s\noutput=%s\nbackup=%s\nmessage=%s\n", res.ok ? 1 : 0,
                res.generated_gsn.c_str(), res.output_path.c_str(), res.backup_path.c_str(),
                res.message.c_str());
    return res.ok ? 0 : 1;
  }

  print_usage();
  return 2;
}
