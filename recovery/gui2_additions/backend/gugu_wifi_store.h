#ifndef GUI2_BACKEND_GUGU_WIFI_STORE_H
#define GUI2_BACKEND_GUGU_WIFI_STORE_H

#include <unistd.h>

#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>

#include "wifi_backend.h"

namespace gui2_backend {
namespace gugu_wifi_store {

// Strictly READ-ONLY parser for Android's own saved Wi-Fi configs on decrypted /data.
// Recovery NEVER writes any Wi-Fi password file to disk and NEVER logs passwords.
struct saved_wifi_entry {
  std::string ssid;
  std::string psk;  // Strictly in-memory only; NEVER written to disk, logs, or UI!
  wifi_security security = wifi_security::WPA2;
  bool hidden = false;
  bool keystore_encrypted = false;  // true = System <EncryptedData> (Keystore-encrypted)
  int64_t last_used = 0;
};

struct load_summary {
  std::unordered_map<std::string, saved_wifi_entry> by_ssid;
  size_t sys_plain_count = 0;
  size_t sys_encrypted_count = 0;
};

inline int hex_val(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
  if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
  return -1;
}

inline bool hex_decode(const std::string& hex, std::string* out) {
  if (hex.empty() || (hex.size() & 1u) != 0) return false;
  std::string res;
  res.reserve(hex.size() / 2);
  for (size_t i = 0; i < hex.size(); i += 2) {
    int hi = hex_val(hex[i]);
    int lo = hex_val(hex[i + 1]);
    if (hi < 0 || lo < 0) return false;
    res.push_back(static_cast<char>((hi << 4) | lo));
  }
  *out = std::move(res);
  return true;
}

inline std::string xml_unescape(const std::string& s) {
  std::string out;
  out.reserve(s.size());
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '&') {
      size_t semi = s.find(';', i + 1);
      if (semi != std::string::npos && semi - i <= 10) {
        std::string ent = s.substr(i + 1, semi - i - 1);
        if (ent == "quot") {
          out.push_back('"');
          i = semi;
          continue;
        } else if (ent == "amp") {
          out.push_back('&');
          i = semi;
          continue;
        } else if (ent == "lt") {
          out.push_back('<');
          i = semi;
          continue;
        } else if (ent == "gt") {
          out.push_back('>');
          i = semi;
          continue;
        } else if (ent == "apos") {
          out.push_back('\'');
          i = semi;
          continue;
        } else if (!ent.empty() && ent[0] == '#') {
          unsigned long cp = 0;
          if (ent.size() > 2 && (ent[1] == 'x' || ent[1] == 'X')) {
            cp = std::strtoul(ent.c_str() + 2, nullptr, 16);
          } else if (ent.size() > 1) {
            cp = std::strtoul(ent.c_str() + 1, nullptr, 10);
          }
          if (cp > 0 && cp < 0x80) {
            out.push_back(static_cast<char>(cp));
            i = semi;
            continue;
          }
        }
      }
    }
    out.push_back(s[i]);
  }
  return out;
}

inline bool extract_xml_string(const std::string& block, const std::string& attr_name,
                               std::string* out) {
  const std::string needle = "name=\"" + attr_name + "\"";
  size_t pos = block.find(needle);
  if (pos == std::string::npos) return false;
  size_t tag_start = block.rfind('<', pos);
  if (tag_start == std::string::npos) return false;
  if (block.compare(tag_start, 5, "<null") == 0) return false;
  size_t gt = block.find('>', pos);
  if (gt == std::string::npos) return false;
  if (gt > 0 && block[gt - 1] == '/') return false;
  size_t end = block.find("</string>", gt + 1);
  if (end == std::string::npos) return false;
  *out = xml_unescape(block.substr(gt + 1, end - gt - 1));
  return true;
}

inline bool extract_xml_bool(const std::string& block, const std::string& attr_name, bool def_val) {
  const std::string needle = "name=\"" + attr_name + "\"";
  size_t pos = block.find(needle);
  if (pos == std::string::npos) return def_val;
  size_t gt = block.find('>', pos);
  if (gt == std::string::npos) return def_val;
  std::string tag = block.substr(pos, gt - pos);
  if (tag.find("value=\"true\"") != std::string::npos) return true;
  if (tag.find("value=\"false\"") != std::string::npos) return false;
  return def_val;
}

inline int64_t extract_xml_long(const std::string& block, const std::string& attr_name,
                                int64_t def_val) {
  const std::string needle = "name=\"" + attr_name + "\"";
  size_t pos = block.find(needle);
  if (pos == std::string::npos) return def_val;
  size_t vp = block.find("value=\"", pos);
  size_t gt = block.find('>', pos);
  if (vp == std::string::npos || gt == std::string::npos || vp > gt) return def_val;
  vp += 7;
  size_t ve = block.find('"', vp);
  if (ve == std::string::npos || ve > gt) return def_val;
  return std::strtoll(block.substr(vp, ve - vp).c_str(), nullptr, 10);
}

inline bool extract_xml_byte_array(const std::string& block, const std::string& attr_name,
                                   std::string* hex_out) {
  const std::string needle = "name=\"" + attr_name + "\"";
  size_t pos = block.find(needle);
  if (pos == std::string::npos) return false;
  size_t gt = block.find('>', pos);
  if (gt == std::string::npos) return false;
  size_t end = block.find("</byte-array>", gt + 1);
  if (end == std::string::npos) return false;
  *hex_out = block.substr(gt + 1, end - gt - 1);
  return true;
}

inline std::string decode_android_ssid(const std::string& raw) {
  if (raw.size() >= 2 && raw.front() == '"' && raw.back() == '"') {
    return raw.substr(1, raw.size() - 2);
  }
  std::string decoded;
  if (hex_decode(raw, &decoded) && !decoded.empty()) {
    return decoded;
  }
  return raw;
}

inline std::string unquote_psk(const std::string& raw) {
  if (raw.size() >= 2 && raw.front() == '"' && raw.back() == '"') {
    return raw.substr(1, raw.size() - 2);
  }
  return raw;
}

inline void parse_system_wifi_xml(const std::string& path, load_summary* out) {
  std::ifstream in(path);
  if (!in.is_open()) return;
  std::ostringstream ss;
  ss << in.rdbuf();
  const std::string xml = ss.str();
  if (xml.empty()) return;

  size_t pos = 0;
  while (true) {
    size_t nstart = xml.find("<Network>", pos);
    if (nstart == std::string::npos) break;
    size_t nend = xml.find("</Network>", nstart);
    if (nend == std::string::npos) break;
    pos = nend + 10;

    const std::string blk = xml.substr(nstart, nend - nstart);
    std::string raw_ssid;
    if (!extract_xml_string(blk, "SSID", &raw_ssid) || raw_ssid.empty()) continue;
    const std::string ssid = decode_android_ssid(raw_ssid);
    if (ssid.empty()) continue;

    std::string cfg_key;
    extract_xml_string(blk, "ConfigKey", &cfg_key);
    if (cfg_key.find("WPA_EAP") != std::string::npos ||
        cfg_key.find("SUITE_B") != std::string::npos ||
        blk.find("<EnterpriseConfig>") != std::string::npos) {
      continue;
    }

    const bool has_enc_block = (blk.find("<EncryptedData>") != std::string::npos) ||
                               (blk.find("EncryptedData") != std::string::npos);

    std::string raw_psk;
    const bool has_psk = extract_xml_string(blk, "PreSharedKey", &raw_psk) && !raw_psk.empty();

    wifi_security sec = wifi_security::WPA2;
    if (cfg_key.find("SAE") != std::string::npos) {
      sec = wifi_security::WPA3;
    } else if (cfg_key.find("NONE") != std::string::npos && !has_psk && !has_enc_block) {
      sec = wifi_security::OPEN;
    } else if (cfg_key.find("WPA_PSK") != std::string::npos) {
      sec = wifi_security::WPA2;
    } else {
      std::string km_hex;
      if (extract_xml_byte_array(blk, "AllowedKeyMgmt", &km_hex)) {
        if (!has_psk && !has_enc_block && (km_hex == "01" || km_hex == "0100")) {
          sec = wifi_security::OPEN;
        }
      }
    }

    saved_wifi_entry e;
    e.ssid = ssid;
    e.security = sec;
    e.hidden = extract_xml_bool(blk, "HiddenSSID", false);
    e.last_used = extract_xml_long(blk, "LastConnectedTime", 0);
    if (e.last_used == 0) e.last_used = extract_xml_long(blk, "CreationTime", 0);

    if (sec == wifi_security::OPEN) {
      e.keystore_encrypted = false;
      ++out->sys_plain_count;
    } else if (has_psk) {
      e.psk = unquote_psk(raw_psk);
      if (e.psk.empty()) continue;
      e.keystore_encrypted = false;
      ++out->sys_plain_count;
    } else if (has_enc_block) {
      e.keystore_encrypted = true;
      ++out->sys_encrypted_count;
    } else {
      continue;
    }

    auto it = out->by_ssid.find(ssid);
    if (it == out->by_ssid.end()) {
      out->by_ssid[ssid] = std::move(e);
    } else if ((it->second.keystore_encrypted && !e.keystore_encrypted) ||
               (it->second.keystore_encrypted == e.keystore_encrypted &&
                e.last_used > it->second.last_used)) {
      it->second = std::move(e);
    }
  }
}

inline load_summary load_all() {
  load_summary res;
  static constexpr const char* kSysPaths[3] = {
      "/data/misc_ce/0/apexdata/com.android.wifi/WifiConfigStore.xml",
      "/data/misc/apexdata/com.android.wifi/WifiConfigStore.xml",
      "/data/misc/wifi/WifiConfigStore.xml",
  };
  for (const char* p : kSysPaths) {
    if (access(p, R_OK) == 0) parse_system_wifi_xml(p, &res);
  }
  return res;
}

}  // namespace gugu_wifi_store
}  // namespace gui2_backend

#endif  // GUI2_BACKEND_GUGU_WIFI_STORE_H
