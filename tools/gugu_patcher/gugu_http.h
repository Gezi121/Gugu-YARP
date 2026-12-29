#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace gugu_http {

enum class MirrorMode {
  DIRECT = 0,
  GH_PROXY_ORG = 1,  // https://gh-proxy.org/
  GHFAST_TOP = 2,    // https://ghfast.top/
  CUSTOM = 3,
};

struct HttpOptions {
  int timeout_sec = 25;
  int max_redirects = 8;
  int max_retries = 3;
  bool insecure_skip_verify = false;
  std::string proxy_url;      // optional http://host:port
  std::string ca_file;        // optional custom CA bundle path
  std::string ca_dir;         // optional CA dir (default /system/etc/security/cacerts)
  std::string user_agent = "Gugu-YARP/2.0.2 (TB322FC; Linux aarch64)";
  std::function<void(uint64_t downloaded, uint64_t total)> progress_cb;
};

struct HttpResponse {
  int status_code = 0;
  std::string body;
  std::string final_url;
  std::string error;
  bool ok() const { return status_code >= 200 && status_code < 300 && error.empty(); }
};

// Rewrite github.com / api.github.com / objects.githubusercontent.com URLs through selected mirror.
std::string apply_mirror(const std::string& url, MirrorMode mode,
                         const std::string& custom_prefix = "");

// Resolve IPv4 address using system DNS first, then built-in RFC 1035 UDP DNS (for Recovery without netd!).
bool resolve_ipv4(const std::string& host, std::string* ip_out, std::string* err_out = nullptr);

// Perform HTTPS/HTTP GET returning body in memory.
HttpResponse get_string(const std::string& url, const HttpOptions& opts = {});

// Stream HTTPS/HTTP GET directly to a local file (with atomic rename).
HttpResponse download_file(const std::string& url, const std::string& dst_path,
                           const HttpOptions& opts = {});

}  // namespace gugu_http
