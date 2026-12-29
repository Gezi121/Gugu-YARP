#include "gugu_http.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <sstream>

#include <openssl/err.h>
#include <openssl/ssl.h>

namespace gugu_http {

namespace {

struct ParsedUrl {
  std::string scheme;
  std::string host;
  uint16_t port = 443;
  std::string path = "/";
  bool valid = false;
};

ParsedUrl parse_url(const std::string& url) {
  ParsedUrl u;
  auto pos = url.find("://");
  if (pos == std::string::npos) return u;
  u.scheme = url.substr(0, pos);
  std::transform(u.scheme.begin(), u.scheme.end(), u.scheme.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (u.scheme != "http" && u.scheme != "https") return u;
  u.port = (u.scheme == "https") ? 443 : 80;

  size_t host_start = pos + 3;
  size_t path_start = url.find('/', host_start);
  std::string authority = (path_start == std::string::npos)
                              ? url.substr(host_start)
                              : url.substr(host_start, path_start - host_start);
  u.path = (path_start == std::string::npos) ? "/" : url.substr(path_start);

  auto colon = authority.rfind(':');
  if (colon != std::string::npos && authority.find(']') == std::string::npos) {
    u.host = authority.substr(0, colon);
    u.port = static_cast<uint16_t>(std::atoi(authority.substr(colon + 1).c_str()));
  } else {
    u.host = authority;
  }
  u.valid = !u.host.empty() && u.port > 0;
  return u;
}

std::vector<std::string> collect_nameservers() {
  std::vector<std::string> ns;
  auto load_resolv = [&](const char* path) {
    std::ifstream f(path);
    std::string line;
    while (std::getline(f, line)) {
      std::istringstream iss(line);
      std::string k, v;
      if (iss >> k >> v && k == "nameserver") {
        struct in_addr a{};
        if (inet_pton(AF_INET, v.c_str(), &a) == 1) ns.push_back(v);
      }
    }
  };
  load_resolv("/tmp/recovery/dns.conf");
  load_resolv("/etc/resolv.conf");
  // Reliable public DNS fallbacks (China mainland + global)
  for (const char* fb : {"223.5.5.5", "119.29.29.29", "1.1.1.1", "8.8.8.8"}) {
    if (std::find(ns.begin(), ns.end(), fb) == ns.end()) ns.push_back(fb);
  }
  return ns;
}

// Minimal RFC 1035 UDP DNS A-record query (works in Android Recovery where bionic netd is absent!).
bool udp_dns_query_a(const std::string& host, const std::string& server_ip, std::string* ip_out) {
  static std::atomic<uint16_t> s_txid_seq{1};
  const uint16_t txid = static_cast<uint16_t>((getpid() ^ 0x5A3C) + s_txid_seq.fetch_add(1));
  std::vector<uint8_t> req;
  req.push_back(static_cast<uint8_t>(txid >> 8));
  req.push_back(static_cast<uint8_t>(txid & 0xFF));
  // Flags: RD=1 (0x0100), QDCOUNT=1
  const uint8_t hdr_rest[10] = {0x01, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
  req.insert(req.end(), hdr_rest, hdr_rest + 10);

  size_t pos = 0;
  while (pos < host.size()) {
    size_t dot = host.find('.', pos);
    if (dot == std::string::npos) dot = host.size();
    size_t len = dot - pos;
    if (len == 0 || len > 63) return false;
    req.push_back(static_cast<uint8_t>(len));
    for (size_t i = pos; i < dot; ++i) req.push_back(static_cast<uint8_t>(host[i]));
    pos = (dot == host.size()) ? dot : dot + 1;
  }
  req.push_back(0x00);
  // QTYPE=A(1), QCLASS=IN(1)
  req.push_back(0x00);
  req.push_back(0x01);
  req.push_back(0x00);
  req.push_back(0x01);

  int sock = socket(AF_INET, SOCK_DGRAM, 0);
  if (sock < 0) return false;
  struct timeval tv{};
  tv.tv_sec = 2;
  tv.tv_usec = 500000;
  setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
  setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

  struct sockaddr_in dst{};
  dst.sin_family = AF_INET;
  dst.sin_port = htons(53);
  if (inet_pton(AF_INET, server_ip.c_str(), &dst.sin_addr) != 1) {
    close(sock);
    return false;
  }

  ssize_t sent =
      sendto(sock, req.data(), req.size(), 0, reinterpret_cast<struct sockaddr*>(&dst), sizeof(dst));
  if (sent != static_cast<ssize_t>(req.size())) {
    close(sock);
    return false;
  }

  uint8_t resp[1024];
  ssize_t n = recvfrom(sock, resp, sizeof(resp), 0, nullptr, nullptr);
  close(sock);
  if (n < 12) return false;
  if (resp[0] != static_cast<uint8_t>(txid >> 8) || resp[1] != static_cast<uint8_t>(txid & 0xFF))
    return false;
  // Require QR=1 (response) and RCODE=0 (NOERROR)
  if ((resp[2] & 0x80) == 0 || (resp[3] & 0x0F) != 0) return false;
  uint16_t ancount = static_cast<uint16_t>((resp[6] << 8) | resp[7]);
  if (ancount == 0) return false;

  // Skip question section.
  auto skip_name = [&](size_t off) -> size_t {
    while (off < static_cast<size_t>(n)) {
      uint8_t l = resp[off];
      if (l == 0) return off + 1;
      if ((l & 0xC0) == 0xC0) return off + 2;
      off += 1 + l;
    }
    return static_cast<size_t>(n);
  };

  size_t off = skip_name(12);
  if (off + 4 > static_cast<size_t>(n)) return false;
  off += 4;  // qtype + qclass

  for (uint16_t i = 0; i < ancount && off < static_cast<size_t>(n); ++i) {
    off = skip_name(off);
    if (off + 10 > static_cast<size_t>(n)) break;
    uint16_t rtype = static_cast<uint16_t>((resp[off] << 8) | resp[off + 1]);
    uint16_t rdlen = static_cast<uint16_t>((resp[off + 8] << 8) | resp[off + 9]);
    off += 10;
    if (off + rdlen > static_cast<size_t>(n)) break;
    if (rtype == 1 && rdlen == 4) {
      char ipbuf[INET_ADDRSTRLEN];
      if (inet_ntop(AF_INET, resp + off, ipbuf, sizeof(ipbuf)) != nullptr) {
        *ip_out = ipbuf;
        return true;
      }
    }
    off += rdlen;
  }
  return false;
}

int connect_tcp(const std::string& host, uint16_t port, int timeout_sec, std::string* err) {
  std::string ip;
  if (!resolve_ipv4(host, &ip, err)) return -1;

  int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) {
    if (err) *err = "socket() failed";
    return -1;
  }
  struct timeval tv{};
  tv.tv_sec = timeout_sec;
  tv.tv_usec = 0;
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
  setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

  struct sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  inet_pton(AF_INET, ip.c_str(), &addr.sin_addr);

  if (connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
    if (err) *err = "connect(" + ip + ":" + std::to_string(port) + ") failed: " + strerror(errno);
    close(fd);
    return -1;
  }
  return fd;
}

std::string get_env_proxy(const HttpOptions& opts) {
  if (!opts.proxy_url.empty()) return opts.proxy_url;
  const char* p = std::getenv("HTTPS_PROXY");
  if (!p || !*p) p = std::getenv("https_proxy");
  if (!p || !*p) p = std::getenv("HTTP_PROXY");
  if (!p || !*p) p = std::getenv("http_proxy");
  return p ? std::string(p) : std::string();
}

struct Transport {
  int fd = -1;
  SSL_CTX* ctx = nullptr;
  SSL* ssl = nullptr;

  ~Transport() {
    if (ssl) {
      SSL_shutdown(ssl);
      SSL_free(ssl);
    }
    if (ctx) SSL_CTX_free(ctx);
    if (fd >= 0) close(fd);
  }

  bool write_all(const void* buf, size_t len) {
    const uint8_t* p = static_cast<const uint8_t*>(buf);
    size_t done = 0;
    while (done < len) {
      ssize_t n = ssl ? SSL_write(ssl, p + done, static_cast<int>(len - done))
                      : send(fd, p + done, len - done, 0);
      if (n <= 0) return false;
      done += static_cast<size_t>(n);
    }
    return true;
  }

  ssize_t read_some(void* buf, size_t len) {
    for (int retry = 0; retry < 4; ++retry) {
      if (ssl) {
        int n = SSL_read(ssl, buf, static_cast<int>(len));
        if (n > 0) return n;
        int err = SSL_get_error(ssl, n);
        if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE) continue;
        if (err == SSL_ERROR_SYSCALL && errno == EINTR) continue;
        return n;
      } else {
        ssize_t n = recv(fd, buf, len, 0);
        if (n < 0 && errno == EINTR) continue;
        return n;
      }
    }
    return -1;
  }
};

HttpResponse execute_single(const std::string& url, const HttpOptions& opts,
                            const std::function<bool(const uint8_t*, size_t)>& sink,
                            std::string* redirect_loc) {
  HttpResponse resp;
  resp.final_url = url;
  ParsedUrl u = parse_url(url);
  if (!u.valid) {
    resp.error = "Invalid URL: " + url;
    return resp;
  }

  Transport tr;
  std::string proxy = get_env_proxy(opts);
  ParsedUrl pu = proxy.empty() ? ParsedUrl{} : parse_url(proxy);

  if (pu.valid) {
    tr.fd = connect_tcp(pu.host, pu.port, opts.timeout_sec, &resp.error);
    if (tr.fd < 0) return resp;
    if (u.scheme == "https") {
      std::string connect_req = "CONNECT " + u.host + ":" + std::to_string(u.port) +
                                " HTTP/1.1\r\nHost: " + u.host + ":" + std::to_string(u.port) +
                                "\r\n\r\n";
      if (!tr.write_all(connect_req.data(), connect_req.size())) {
        resp.error = "Proxy CONNECT write failed";
        return resp;
      }
      std::string pbuf;
      char c;
      while (pbuf.find("\r\n\r\n") == std::string::npos && pbuf.size() < 8192) {
        ssize_t r = recv(tr.fd, &c, 1, 0);
        if (r <= 0) break;
        pbuf.push_back(c);
      }
      if (pbuf.find(" 200 ") == std::string::npos) {
        resp.error = "Proxy CONNECT rejected: " + pbuf.substr(0, 80);
        return resp;
      }
    }
  } else {
    tr.fd = connect_tcp(u.host, u.port, opts.timeout_sec, &resp.error);
    if (tr.fd < 0) return resp;
  }

  if (u.scheme == "https") {
    tr.ctx = SSL_CTX_new(TLS_client_method());
    if (!tr.ctx) {
      resp.error = "SSL_CTX_new failed";
      return resp;
    }
    bool ca_loaded = false;
    if (!opts.ca_file.empty() && access(opts.ca_file.c_str(), R_OK) == 0) {
      ca_loaded = SSL_CTX_load_verify_locations(tr.ctx, opts.ca_file.c_str(), nullptr) == 1;
    }
    if (!ca_loaded) {
      const char* ca_files[] = {"/system/etc/security/cacert.pem",
                                "/etc/ssl/certs/ca-certificates.crt", "/etc/security/cacert.pem"};
      for (const char* cf : ca_files) {
        if (access(cf, R_OK) == 0 && SSL_CTX_load_verify_locations(tr.ctx, cf, nullptr) == 1) {
          ca_loaded = true;
          break;
        }
      }
    }
    if (!ca_loaded) {
      const char* ca_dirs[] = {opts.ca_dir.empty() ? "/system/etc/security/cacerts"
                                                   : opts.ca_dir.c_str(),
                               "/etc/ssl/certs"};
      for (const char* cd : ca_dirs) {
        struct stat st{};
        if (stat(cd, &st) == 0 && S_ISDIR(st.st_mode) &&
            SSL_CTX_load_verify_locations(tr.ctx, nullptr, cd) == 1) {
          ca_loaded = true;
          break;
        }
      }
    }
    if (!ca_loaded) ca_loaded = (SSL_CTX_set_default_verify_paths(tr.ctx) == 1);

    if (!opts.insecure_skip_verify && ca_loaded) {
      SSL_CTX_set_verify(tr.ctx, SSL_VERIFY_PEER, nullptr);
    } else {
      SSL_CTX_set_verify(tr.ctx, SSL_VERIFY_NONE, nullptr);
    }

    tr.ssl = SSL_new(tr.ctx);
    SSL_set_fd(tr.ssl, tr.fd);
    SSL_set_tlsext_host_name(tr.ssl, u.host.c_str());
    if (SSL_connect(tr.ssl) != 1) {
      unsigned long e = ERR_get_error();
      char ebuf[256];
      ERR_error_string_n(e, ebuf, sizeof(ebuf));
      resp.error = std::string("TLS handshake failed: ") + ebuf;
      return resp;
    }
  }

  std::string req_target = (pu.valid && u.scheme == "http") ? url : u.path;
  std::ostringstream req;
  req << "GET " << req_target << " HTTP/1.1\r\n"
      << "Host: " << u.host << "\r\n"
      << "User-Agent: " << opts.user_agent << "\r\n"
      << "Accept: application/vnd.github+json, */*\r\n"
      << "Accept-Encoding: identity\r\n"
      << "Connection: close\r\n\r\n";
  std::string req_str = req.str();
  if (!tr.write_all(req_str.data(), req_str.size())) {
    resp.error = "HTTP request write failed";
    return resp;
  }

  // Read headers.
  std::string raw_hdr;
  std::string leftover;
  uint8_t buf[16384];
  while (true) {
    ssize_t n = tr.read_some(buf, sizeof(buf));
    if (n <= 0) break;
    raw_hdr.append(reinterpret_cast<const char*>(buf), static_cast<size_t>(n));
    auto hend = raw_hdr.find("\r\n\r\n");
    if (hend != std::string::npos) {
      leftover = raw_hdr.substr(hend + 4);
      raw_hdr.resize(hend);
      break;
    }
    if (raw_hdr.size() > 65536) {
      resp.error = "HTTP header too large";
      return resp;
    }
  }
  if (raw_hdr.empty()) {
    resp.error = "Empty HTTP response";
    return resp;
  }

  std::istringstream hss(raw_hdr);
  std::string status_line;
  std::getline(hss, status_line);
  {
    std::istringstream sl(status_line);
    std::string http_ver;
    sl >> http_ver >> resp.status_code;
  }

  bool chunked = false;
  uint64_t content_length = 0;
  bool has_content_length = false;
  std::string line;
  while (std::getline(hss, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    auto colon = line.find(':');
    if (colon == std::string::npos) continue;
    std::string k = line.substr(0, colon);
    std::string v = line.substr(colon + 1);
    while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.erase(v.begin());
    std::transform(k.begin(), k.end(), k.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (k == "location" && redirect_loc) *redirect_loc = v;
    if (k == "content-length") {
      content_length = std::strtoull(v.c_str(), nullptr, 10);
      has_content_length = true;
    }
    if (k == "transfer-encoding") {
      std::string vl = v;
      std::transform(vl.begin(), vl.end(), vl.begin(),
                     [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      if (vl.find("chunked") != std::string::npos) chunked = true;
    }
  }

  if (resp.status_code >= 300 && resp.status_code < 400 && redirect_loc && !redirect_loc->empty()) {
    return resp;
  }

  uint64_t total_written = 0;
  auto emit = [&](const uint8_t* data, size_t len) -> bool {
    if (len == 0) return true;
    if (!sink(data, len)) return false;
    total_written += len;
    if (opts.progress_cb) opts.progress_cb(total_written, has_content_length ? content_length : 0);
    return true;
  };

  if (!chunked) {
    if (!leftover.empty()) {
      if (!emit(reinterpret_cast<const uint8_t*>(leftover.data()), leftover.size())) {
        resp.error = "Write sink error";
        return resp;
      }
    }
    while (!has_content_length || total_written < content_length) {
      ssize_t n = tr.read_some(buf, sizeof(buf));
      if (n <= 0) break;
      if (!emit(buf, static_cast<size_t>(n))) {
        resp.error = "Write sink error";
        return resp;
      }
    }
    if (has_content_length && total_written < content_length) {
      resp.error = "Truncated download (" + std::to_string(total_written) + "/" +
                   std::to_string(content_length) + " bytes)";
      return resp;
    }
  } else {
    std::string cbuf = leftover;
    bool got_zero_chunk = false;
    auto fill = [&]() -> bool {
      ssize_t n = tr.read_some(buf, sizeof(buf));
      if (n <= 0) return false;
      cbuf.append(reinterpret_cast<const char*>(buf), static_cast<size_t>(n));
      return true;
    };
    while (true) {
      while (cbuf.find("\r\n") == std::string::npos) {
        if (!fill()) break;
      }
      auto crlf = cbuf.find("\r\n");
      if (crlf == std::string::npos) break;
      std::string sz_str = cbuf.substr(0, crlf);
      auto semi = sz_str.find(';');
      if (semi != std::string::npos) sz_str.resize(semi);
      size_t chunk_sz = static_cast<size_t>(std::strtoull(sz_str.c_str(), nullptr, 16));
      cbuf.erase(0, crlf + 2);
      if (chunk_sz == 0) {
        got_zero_chunk = true;
        break;
      }
      while (cbuf.size() < chunk_sz + 2) {
        if (!fill()) break;
      }
      if (cbuf.size() < chunk_sz) {
        resp.error = "Truncated chunked HTTP response";
        return resp;
      }
      size_t take = std::min(chunk_sz, cbuf.size());
      if (!emit(reinterpret_cast<const uint8_t*>(cbuf.data()), take)) {
        resp.error = "Write sink error";
        return resp;
      }
      cbuf.erase(0, std::min(cbuf.size(), chunk_sz + 2));
    }
    if (!got_zero_chunk) {
      resp.error = "Incomplete chunked HTTP stream (missing EOF chunk)";
      return resp;
    }
  }
  return resp;
}

HttpResponse execute_with_redirects(const std::string& url, const HttpOptions& opts,
                                    const std::function<bool(const uint8_t*, size_t)>& sink) {
  // Detect if initial URL uses a GitHub proxy mirror prefix (e.g. https://gh-proxy.org/https://github.com/...)
  std::string mirror_prefix;
  for (const char* gh_anchor :
       {"https://github.com/", "https://objects.githubusercontent.com/",
        "https://raw.githubusercontent.com/"}) {
    auto p = url.find(gh_anchor);
    if (p != std::string::npos && p > 0) {
      mirror_prefix = url.substr(0, p);
      break;
    }
  }

  std::string cur = url;
  for (int hop = 0; hop <= opts.max_redirects; ++hop) {
    std::string loc;
    HttpResponse r = execute_single(cur, opts, sink, &loc);
    if (r.status_code >= 300 && r.status_code < 400 && !loc.empty()) {
      if (loc.rfind("http://", 0) == 0 || loc.rfind("https://", 0) == 0) {
        // Keep mirror wrapper if mirror redirected back to raw github.com / objects.githubusercontent.com
        if (!mirror_prefix.empty() && loc.rfind(mirror_prefix, 0) != 0 &&
            (loc.rfind("https://github.com/", 0) == 0 ||
             loc.rfind("https://objects.githubusercontent.com/", 0) == 0)) {
          cur = mirror_prefix + loc;
        } else {
          cur = loc;
        }
      } else {
        // If mirrored request returned a relative GitHub path (e.g. /owner/repo/releases/tag/vX),
        // resolve it against https://github.com instead of the bare mirror host!
        if (!mirror_prefix.empty() && loc.rfind("/https://", 0) != 0 &&
            loc.rfind("/http://", 0) != 0) {
          cur = mirror_prefix + "https://github.com" + (loc.front() == '/' ? loc : ("/" + loc));
        } else {
          ParsedUrl base = parse_url(cur);
          cur = base.scheme + "://" + base.host + (loc.front() == '/' ? loc : ("/" + loc));
        }
      }
      continue;
    }
    return r;
  }
  HttpResponse err;
  err.error = "Too many redirects";
  return err;
}

}  // namespace

std::string apply_mirror(const std::string& url, MirrorMode mode,
                         const std::string& custom_prefix) {
  if (mode == MirrorMode::DIRECT) return url;
  // Only mirror github.com / objects.githubusercontent.com downloads (keep api.github.com direct if
  // mirror doesn't proxy API, or wrap github.com cleanly).
  bool is_gh_dl = (url.rfind("https://github.com/", 0) == 0 ||
                   url.rfind("https://raw.githubusercontent.com/", 0) == 0 ||
                   url.rfind("https://objects.githubusercontent.com/", 0) == 0);
  if (!is_gh_dl) return url;
  std::string prefix;
  switch (mode) {
    case MirrorMode::GH_PROXY_ORG: prefix = "https://gh-proxy.org/"; break;
    case MirrorMode::GHFAST_TOP: prefix = "https://ghfast.top/"; break;
    case MirrorMode::CUSTOM: prefix = custom_prefix; break;
    default: return url;
  }
  if (prefix.empty()) return url;
  if (prefix.back() != '/') prefix.push_back('/');
  return prefix + url;
}

bool resolve_ipv4(const std::string& host, std::string* ip_out, std::string* err_out) {
  // Literal IPv4 fast path.
  struct in_addr lit{};
  if (inet_pton(AF_INET, host.c_str(), &lit) == 1) {
    *ip_out = host;
    return true;
  }
  // 1. Standard libc getaddrinfo().
  struct addrinfo hints{};
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;
  struct addrinfo* res = nullptr;
  if (getaddrinfo(host.c_str(), nullptr, &hints, &res) == 0 && res != nullptr) {
    char buf[INET_ADDRSTRLEN];
    auto* sin = reinterpret_cast<struct sockaddr_in*>(res->ai_addr);
    if (inet_ntop(AF_INET, &sin->sin_addr, buf, sizeof(buf)) != nullptr) {
      *ip_out = buf;
      freeaddrinfo(res);
      return true;
    }
    freeaddrinfo(res);
  }
  // 2. Recovery fallback (no netd): direct RFC 1035 UDP DNS query!
  for (const auto& ns : collect_nameservers()) {
    if (udp_dns_query_a(host, ns, ip_out)) return true;
  }
  if (err_out) *err_out = "DNS resolution failed for " + host;
  return false;
}

HttpResponse get_string(const std::string& url, const HttpOptions& opts) {
  HttpResponse last;
  const int max_try = std::max(1, opts.max_retries);
  for (int attempt = 0; attempt < max_try; ++attempt) {
    std::string acc;
    last = execute_with_redirects(url, opts, [&](const uint8_t* data, size_t len) {
      acc.append(reinterpret_cast<const char*>(data), len);
      return true;
    });
    last.body = std::move(acc);
    if (last.ok()) return last;
    if (last.status_code == 403 || last.status_code == 404) break;
    if (attempt + 1 < max_try) usleep(500000);
  }
  return last;
}

HttpResponse download_file(const std::string& url, const std::string& dst_path,
                           const HttpOptions& opts) {
  HttpResponse r;
  const int max_try = std::max(1, opts.max_retries);
  for (int attempt = 0; attempt < max_try; ++attempt) {
    std::string tmp = dst_path + ".part";
    int fd = open(tmp.c_str(), O_CREAT | O_TRUNC | O_WRONLY, 0644);
    if (fd < 0) {
      r.error = "Cannot open output file: " + tmp;
      return r;
    }
    uint64_t written = 0;
    r = execute_with_redirects(url, opts, [&](const uint8_t* data, size_t len) {
      size_t done = 0;
      while (done < len) {
        ssize_t n = write(fd, data + done, len - done);
        if (n <= 0) return false;
        done += static_cast<size_t>(n);
      }
      written += len;
      return true;
    });
    fsync(fd);
    close(fd);
    if (r.ok() && written > 0) {
      if (rename(tmp.c_str(), dst_path.c_str()) != 0) {
        unlink(tmp.c_str());
        r.error = "Failed renaming downloaded file";
        return r;
      }
      return r;
    }
    unlink(tmp.c_str());
    if (r.ok() && written == 0) r.error = "Downloaded 0 bytes";
    if (r.status_code == 404) break;
    if (attempt + 1 < max_try) usleep(700000);
  }
  return r;
}

}  // namespace gugu_http
