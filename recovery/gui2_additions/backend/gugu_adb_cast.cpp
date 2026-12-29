#include "backend/gugu_adb_cast.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <zlib.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "gui2_input.h"

namespace gui2_backend {

namespace {

constexpr uint16_t kCastPort = 27183;
constexpr uint16_t kVncPort = 5900;
constexpr int kMaxStreamShortSide = 960;
constexpr int kMaxVncShortSide = 600;
constexpr int kMaxActiveClients = 16;

struct CastState {
  std::atomic<bool> running{false};
  std::atomic<int> stream_clients{0};
  std::atomic<int> active_handlers{0};
  std::atomic<bool> want_full_snap{false};

  int cast_listen_fd = -1;
  int vnc_listen_fd = -1;
  std::thread cast_server_thread;
  std::thread vnc_server_thread;

  std::mutex fb_mu;
  std::condition_variable snap_cv;
  int fb_w = 0;
  int fb_h = 0;
  int out_w = 0;
  int out_h = 0;
  int scale = 1;
  std::vector<uint8_t> rgb_downscaled;
  uint64_t frame_seq = 0;
  uint64_t last_hash = 0;
  std::chrono::steady_clock::time_point last_sample_tp{};

  // Full-resolution BGRA snapshot (populated ONLY on demand when screencap/SUB_RGB requests it)
  std::vector<uint8_t> snap_bgra;
  int snap_w = 0;
  int snap_h = 0;
  uint64_t snap_seq = 0;
};

CastState g_cast;

bool send_all(int fd, const void* buf, size_t len) {
  const auto* p = static_cast<const uint8_t*>(buf);
  while (len > 0) {
    ssize_t n = send(fd, p, len, MSG_NOSIGNAL);
    if (n <= 0) {
      if (n < 0 && errno == EINTR) continue;
      return false;
    }
    p += n;
    len -= static_cast<size_t>(n);
  }
  return true;
}

bool recv_all(int fd, void* buf, size_t len, int timeout_ms = 5000) {
  auto* p = static_cast<uint8_t*>(buf);
  while (len > 0) {
    struct pollfd pfd { fd, POLLIN, 0 };
    int r = poll(&pfd, 1, timeout_ms);
    if (r <= 0) return false;
    ssize_t n = recv(fd, p, len, 0);
    if (n <= 0) {
      if (n < 0 && errno == EINTR) continue;
      return false;
    }
    p += n;
    len -= static_cast<size_t>(n);
  }
  return true;
}

void write_le32(uint8_t* dst, uint32_t v) {
  dst[0] = static_cast<uint8_t>(v & 0xFF);
  dst[1] = static_cast<uint8_t>((v >> 8) & 0xFF);
  dst[2] = static_cast<uint8_t>((v >> 16) & 0xFF);
  dst[3] = static_cast<uint8_t>((v >> 24) & 0xFF);
}

void write_le64(uint8_t* dst, uint64_t v) {
  for (int i = 0; i < 8; ++i) dst[i] = static_cast<uint8_t>((v >> (i * 8)) & 0xFF);
}

void write_be16(uint8_t* dst, uint16_t v) {
  dst[0] = static_cast<uint8_t>((v >> 8) & 0xFF);
  dst[1] = static_cast<uint8_t>(v & 0xFF);
}

void write_be32(uint8_t* dst, uint32_t v) {
  dst[0] = static_cast<uint8_t>((v >> 24) & 0xFF);
  dst[1] = static_cast<uint8_t>((v >> 16) & 0xFF);
  dst[2] = static_cast<uint8_t>((v >> 8) & 0xFF);
  dst[3] = static_cast<uint8_t>(v & 0xFF);
}

uint16_t read_be16(const uint8_t* p) {
  return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}

uint32_t read_be32(const uint8_t* p) {
  return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
         (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

uint64_t fast_frame_hash(const uint8_t* bgra, size_t bytes) {
  uint64_t h = 14695981039346656037ULL;
  // Sample 1 dword every 256 bytes (~90k reads for 23 MB -> <0.08 ms)
  for (size_t i = 0; i + 4 <= bytes; i += 256) {
    uint32_t v = 0;
    std::memcpy(&v, bgra + i, 4);
    h ^= v;
    h *= 1099511628211ULL;
  }
  return h;
}

void handle_command_line(const std::string& line) {
  if (line.empty()) return;
  char cmd = line[0];
  int x = 0, y = 0;
  if ((cmd == 'D' || cmd == 'M' || cmd == 'U') && std::sscanf(line.c_str() + 1, "%d %d", &x, &y) == 2) {
    gui2_input_inject_remote_touch(x, y, cmd != 'U');
  } else if (line == "K BACK") {
    gui2_input_inject_remote_key(gui2_key_action::BACK);
  } else if (line == "K HOME") {
    gui2_input_inject_remote_key(gui2_key_action::HOME);
  } else if (line == "K POWER") {
    gui2_input_inject_remote_key(gui2_key_action::TOGGLE_SCREEN);
  }
}

bool acquire_full_snapshot(std::vector<uint8_t>& out_bgra, int& out_w, int& out_h) {
  uint64_t prev_snap_seq = 0;
  {
    std::lock_guard<std::mutex> lk(g_cast.fb_mu);
    prev_snap_seq = g_cast.snap_seq;
  }
  g_cast.want_full_snap.store(true, std::memory_order_release);

  std::unique_lock<std::mutex> lk(g_cast.fb_mu);
  g_cast.snap_cv.wait_for(lk, std::chrono::milliseconds(350), [&]() {
    return !g_cast.running.load() || g_cast.snap_seq != prev_snap_seq;
  });
  if (g_cast.snap_bgra.empty() || g_cast.snap_w <= 0 || g_cast.snap_h <= 0) {
    return false;
  }
  out_bgra = g_cast.snap_bgra;
  out_w = g_cast.snap_w;
  out_h = g_cast.snap_h;
  return true;
}

void serve_cmd_only(int cfd, std::string rx_buf) {
  while (g_cast.running.load()) {
    size_t nl;
    while ((nl = rx_buf.find('\n')) != std::string::npos) {
      std::string line = rx_buf.substr(0, nl);
      rx_buf.erase(0, nl + 1);
      if (!line.empty() && line.back() == '\r') line.pop_back();
      if (line == "QUIT") return;
      handle_command_line(line);
    }
    struct pollfd pfd { cfd, POLLIN, 0 };
    int r = poll(&pfd, 1, 500);
    if (r == 0) continue;
    if (r < 0) break;
    char tmp[512];
    ssize_t n = recv(cfd, tmp, sizeof(tmp), 0);
    if (n <= 0) break;
    rx_buf.append(tmp, static_cast<size_t>(n));
  }
}

void serve_snap(int cfd, bool raw_bgra) {
  std::vector<uint8_t> bgra;
  int w = 0, h = 0;
  if (!acquire_full_snapshot(bgra, w, h)) return;

  struct timeval tv { 5, 0 };
  setsockopt(cfd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

  if (raw_bgra) {
    uint8_t hdr[12];
    std::memcpy(hdr, "GSNR", 4);
    write_le32(hdr + 4, static_cast<uint32_t>(w));
    write_le32(hdr + 8, static_cast<uint32_t>(h));
    send_all(cfd, hdr, sizeof(hdr));
    send_all(cfd, bgra.data(), bgra.size());
    return;
  }

  // Convert BGRA -> RGBA and zlib-compress for compact SNAP
  std::vector<uint8_t> rgba(bgra.size());
  for (size_t i = 0; i + 4 <= bgra.size(); i += 4) {
    rgba[i + 0] = bgra[i + 2];
    rgba[i + 1] = bgra[i + 1];
    rgba[i + 2] = bgra[i + 0];
    rgba[i + 3] = 255;
  }
  uLongf bound = compressBound(static_cast<uLong>(rgba.size()));
  std::vector<uint8_t> zbuf(bound);
  uLongf zlen = bound;
  if (compress2(zbuf.data(), &zlen, rgba.data(), static_cast<uLong>(rgba.size()), 1) != Z_OK) {
    return;
  }
  uint8_t hdr[16];
  std::memcpy(hdr, "GSNP", 4);
  write_le32(hdr + 4, static_cast<uint32_t>(w));
  write_le32(hdr + 8, static_cast<uint32_t>(h));
  write_le32(hdr + 12, static_cast<uint32_t>(zlen));
  if (send_all(cfd, hdr, sizeof(hdr))) {
    send_all(cfd, zbuf.data(), zlen);
  }
}

void resample_rgb24_hq(const uint8_t* src, int sw, int sh, uint8_t* dst, int dw, int dh) {
  if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) return;
  if (sw == dw && sh == dh) {
    std::memcpy(dst, src, static_cast<size_t>(dw) * dh * 3);
    return;
  }
  // Downscaling by >= 1.5x in either axis: exact area box average over [x0..x1) x [y0..y1)
  // so thin CJK font strokes are NEVER dropped even when PC tool requests small max_size.
  if (sw * 2 >= dw * 3 || sh * 2 >= dh * 3) {
    for (int y = 0; y < dh; ++y) {
      int y0 = static_cast<int>((static_cast<int64_t>(y) * sh) / dh);
      int y1 = static_cast<int>((static_cast<int64_t>(y + 1) * sh + dh - 1) / dh);
      if (y1 <= y0) y1 = y0 + 1;
      if (y1 > sh) y1 = sh;
      uint8_t* drow = dst + static_cast<size_t>(y) * dw * 3;
      for (int x = 0; x < dw; ++x) {
        int x0 = static_cast<int>((static_cast<int64_t>(x) * sw) / dw);
        int x1 = static_cast<int>((static_cast<int64_t>(x + 1) * sw + dw - 1) / dw);
        if (x1 <= x0) x1 = x0 + 1;
        if (x1 > sw) x1 = sw;
        uint32_t sr = 0, sg = 0, sb = 0, cnt = 0;
        for (int sy = y0; sy < y1; ++sy) {
          const uint8_t* srow = src + static_cast<size_t>(sy) * sw * 3;
          for (int sx = x0; sx < x1; ++sx) {
            sr += srow[sx * 3 + 0];
            sg += srow[sx * 3 + 1];
            sb += srow[sx * 3 + 2];
            ++cnt;
          }
        }
        const uint32_t half = cnt >> 1;
        drow[x * 3 + 0] = static_cast<uint8_t>((sr + half) / cnt);
        drow[x * 3 + 1] = static_cast<uint8_t>((sg + half) / cnt);
        drow[x * 3 + 2] = static_cast<uint8_t>((sb + half) / cnt);
      }
    }
    return;
  }

  // Pixel-center-aligned 8-bit fixed-point bilinear interpolation (crisp, zero stroke holes).
  std::vector<int> x0_lut(static_cast<size_t>(dw));
  std::vector<int> x1_lut(static_cast<size_t>(dw));
  std::vector<int> wx_lut(static_cast<size_t>(dw));
  for (int x = 0; x < dw; ++x) {
    int64_t fx256 = ((static_cast<int64_t>(x) * 2 + 1) * sw * 256) / (2 * dw) - 128;
    if (fx256 < 0) fx256 = 0;
    const int64_t max_fx = static_cast<int64_t>(sw - 1) * 256;
    if (fx256 > max_fx) fx256 = max_fx;
    int x0 = static_cast<int>(fx256 >> 8);
    int x1 = std::min(x0 + 1, sw - 1);
    x0_lut[x] = x0 * 3;
    x1_lut[x] = x1 * 3;
    wx_lut[x] = static_cast<int>(fx256 & 255);
  }

  for (int y = 0; y < dh; ++y) {
    int64_t fy256 = ((static_cast<int64_t>(y) * 2 + 1) * sh * 256) / (2 * dh) - 128;
    if (fy256 < 0) fy256 = 0;
    const int64_t max_fy = static_cast<int64_t>(sh - 1) * 256;
    if (fy256 > max_fy) fy256 = max_fy;
    int y0 = static_cast<int>(fy256 >> 8);
    int y1 = std::min(y0 + 1, sh - 1);
    const int wy = static_cast<int>(fy256 & 255);
    const int iwy = 256 - wy;
    const uint8_t* r0 = src + static_cast<size_t>(y0) * sw * 3;
    const uint8_t* r1 = src + static_cast<size_t>(y1) * sw * 3;
    uint8_t* drow = dst + static_cast<size_t>(y) * dw * 3;
    for (int x = 0; x < dw; ++x) {
      const int o0 = x0_lut[x];
      const int o1 = x1_lut[x];
      const int wx = wx_lut[x];
      const int iwx = 256 - wx;
      const int w00 = iwx * iwy;
      const int w10 = wx * iwy;
      const int w01 = iwx * wy;
      const int w11 = wx * wy;
      for (int c = 0; c < 3; ++c) {
        int v = r0[o0 + c] * w00 + r0[o1 + c] * w10 + r1[o0 + c] * w01 + r1[o1 + c] * w11;
        drow[x * 3 + c] = static_cast<uint8_t>((v + 32768) >> 16);
      }
    }
  }
}

void serve_sub_rgb(int cfd, int req_w, int req_h) {
  struct StreamGuard {
    StreamGuard() { g_cast.stream_clients.fetch_add(1, std::memory_order_relaxed); }
    ~StreamGuard() { g_cast.stream_clients.fetch_sub(1, std::memory_order_relaxed); }
  } guard;

  req_w = std::clamp(req_w, 64, 1904);
  req_h = std::clamp(req_h, 64, 3040);

  struct timeval tv { 3, 0 };
  setsockopt(cfd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

  std::vector<uint8_t> scaled_rgb(static_cast<size_t>(req_w) * req_h * 3);
  std::vector<uint8_t> src_rgb;
  uint64_t last_sent_seq = 0;
  int initial_burst = 0;
  auto last_send_tp = std::chrono::steady_clock::now() - std::chrono::seconds(1);

  while (g_cast.running.load()) {
    // Detect peer disconnect promptly
    struct pollfd pfd { cfd, POLLIN, 0 };
    if (poll(&pfd, 1, 20) > 0) {
      char sink[64];
      ssize_t n = recv(cfd, sink, sizeof(sink), MSG_DONTWAIT);
      if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) break;
    }

    auto now = std::chrono::steady_clock::now();
    auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_send_tp).count();
    if (elapsed_ms < 33) continue;

    int sw = 0, sh = 0, fw = 0, fh = 0;
    uint64_t seq = 0;
    {
      std::lock_guard<std::mutex> lk(g_cast.fb_mu);
      seq = g_cast.frame_seq;
      bool want_send = (seq > 0) &&
                       (seq != last_sent_seq || initial_burst < 2 || elapsed_ms >= 500);
      if (want_send && !g_cast.rgb_downscaled.empty()) {
        sw = g_cast.out_w;
        sh = g_cast.out_h;
        fw = g_cast.fb_w;
        fh = g_cast.fb_h;
        src_rgb = g_cast.rgb_downscaled;
      }
    }
    if (sw <= 0 || sh <= 0 || src_rgb.empty()) continue;

    // High-quality anti-aliased resample (box-area / bilinear) from 2x2-averaged rgb_downscaled
    resample_rgb24_hq(src_rgb.data(), sw, sh, scaled_rgb.data(), req_w, req_h);

    uint8_t hdr[28];
    std::memcpy(hdr, "GRGB", 4);
    write_le32(hdr + 4, static_cast<uint32_t>(fw));
    write_le32(hdr + 8, static_cast<uint32_t>(fh));
    write_le32(hdr + 12, static_cast<uint32_t>(req_w));
    write_le32(hdr + 16, static_cast<uint32_t>(req_h));
    write_le64(hdr + 20, seq);
    if (!send_all(cfd, hdr, sizeof(hdr)) || !send_all(cfd, scaled_rgb.data(), scaled_rgb.size())) {
      break;
    }
    last_sent_seq = seq;
    last_send_tp = now;
    if (initial_burst < 2) ++initial_burst;
  }
}

void serve_gugucast_stream(int cfd, std::string initial_rx) {
  struct StreamGuard {
    StreamGuard() { g_cast.stream_clients.fetch_add(1, std::memory_order_relaxed); }
    ~StreamGuard() { g_cast.stream_clients.fetch_sub(1, std::memory_order_relaxed); }
  } guard;

  int flags = fcntl(cfd, F_GETFL, 0);
  if (flags >= 0) fcntl(cfd, F_SETFL, flags | O_NONBLOCK);

  std::string rx_buf = std::move(initial_rx);
  uint64_t last_sent_seq = 0;
  auto last_send_tp = std::chrono::steady_clock::now() - std::chrono::seconds(1);
  std::vector<uint8_t> rgb_copy;
  std::vector<uint8_t> zbuf;

  while (g_cast.running.load()) {
    // 1. Drain any incoming remote touch/key commands (non-blocking)
    char tmp[512];
    while (true) {
      ssize_t n = recv(cfd, tmp, sizeof(tmp), 0);
      if (n > 0) {
        rx_buf.append(tmp, static_cast<size_t>(n));
      } else if (n == 0) {
        return;
      } else {
        if (errno == EAGAIN || errno == EWOULDBLOCK) break;
        return;
      }
    }
    size_t nl;
    while ((nl = rx_buf.find('\n')) != std::string::npos) {
      std::string line = rx_buf.substr(0, nl);
      rx_buf.erase(0, nl + 1);
      if (!line.empty() && line.back() == '\r') line.pop_back();
      handle_command_line(line);
    }

    // 2. Stream frame when updated (or periodic keepalive every 450 ms) at <= 20 FPS
    auto now = std::chrono::steady_clock::now();
    auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_send_tp).count();
    if (elapsed_ms >= 50) {
      int out_w = 0, out_h = 0, fb_w = 0, fb_h = 0;
      uint64_t seq = 0;
      {
        std::lock_guard<std::mutex> lk(g_cast.fb_mu);
        seq = g_cast.frame_seq;
        if (seq > 0 && (seq != last_sent_seq || elapsed_ms >= 450) && !g_cast.rgb_downscaled.empty()) {
          out_w = g_cast.out_w;
          out_h = g_cast.out_h;
          fb_w = g_cast.fb_w;
          fb_h = g_cast.fb_h;
          rgb_copy = g_cast.rgb_downscaled;
        }
      }
      if (out_w > 0 && out_h > 0 && !rgb_copy.empty()) {
        uLongf bound = compressBound(static_cast<uLong>(rgb_copy.size()));
        if (zbuf.size() < bound) zbuf.resize(bound);
        uLongf zlen = bound;
        if (compress2(zbuf.data(), &zlen, rgb_copy.data(), static_cast<uLong>(rgb_copy.size()),
                      1 /*Z_BEST_SPEED*/) == Z_OK) {
          uint8_t hdr[24];
          std::memcpy(hdr, "GCST", 4);
          write_le32(hdr + 4, static_cast<uint32_t>(fb_w));
          write_le32(hdr + 8, static_cast<uint32_t>(fb_h));
          write_le32(hdr + 12, static_cast<uint32_t>(out_w));
          write_le32(hdr + 16, static_cast<uint32_t>(out_h));
          write_le32(hdr + 20, static_cast<uint32_t>(zlen));

          if (flags >= 0) fcntl(cfd, F_SETFL, flags & ~O_NONBLOCK);
          struct timeval tv { 2, 0 };
          setsockopt(cfd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
          bool ok = send_all(cfd, hdr, sizeof(hdr)) && send_all(cfd, zbuf.data(), zlen);
          if (flags >= 0) fcntl(cfd, F_SETFL, flags | O_NONBLOCK);
          if (!ok) return;

          last_sent_seq = seq;
          last_send_tp = now;
        }
      }
    }

    struct pollfd pfd { cfd, POLLIN, 0 };
    poll(&pfd, 1, 16);
  }
}

void serve_cast_client(int cfd) {
  struct HandlerGuard {
    HandlerGuard() { g_cast.active_handlers.fetch_add(1, std::memory_order_relaxed); }
    ~HandlerGuard() { g_cast.active_handlers.fetch_sub(1, std::memory_order_relaxed); }
  } hguard;

  int one = 1;
  setsockopt(cfd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));

  // Briefly check if client immediately sends a protocol preface (SNAP / SNAP_RAW / CMD / SUB_RGB / INFO)
  std::string rx;
  struct pollfd pfd { cfd, POLLIN, 0 };
  if (poll(&pfd, 1, 60) > 0) {
    char buf[256];
    ssize_t n = recv(cfd, buf, sizeof(buf), MSG_DONTWAIT);
    if (n > 0) {
      rx.append(buf, static_cast<size_t>(n));
    } else if (n == 0) {
      close(cfd);
      return;
    }
  }

  size_t nl = rx.find('\n');
  if (nl != std::string::npos) {
    std::string first = rx.substr(0, nl);
    if (!first.empty() && first.back() == '\r') first.pop_back();
    std::string rest = rx.substr(nl + 1);

    if (first == "SNAP") {
      serve_snap(cfd, false);
      close(cfd);
      return;
    }
    if (first == "SNAP_RAW") {
      serve_snap(cfd, true);
      close(cfd);
      return;
    }
    if (first == "CMD") {
      serve_cmd_only(cfd, std::move(rest));
      close(cfd);
      return;
    }
    if (first == "INFO") {
      int fw = 0, fh = 0;
      {
        std::lock_guard<std::mutex> lk(g_cast.fb_mu);
        fw = g_cast.fb_w;
        fh = g_cast.fb_h;
      }
      char info[96];
      int len = std::snprintf(info, sizeof(info), "GUGU %d %d\n", fw, fh);
      if (len > 0) send_all(cfd, info, static_cast<size_t>(len));
      close(cfd);
      return;
    }
    int rw = 0, rh = 0;
    if (std::sscanf(first.c_str(), "SUB_RGB %d %d", &rw, &rh) == 2) {
      serve_sub_rgb(cfd, rw, rh);
      close(cfd);
      return;
    }
  }

  // Default: standard GuguCast interactive streaming client (tools/gugu_cast_pc.py)
  serve_gugucast_stream(cfd, std::move(rx));
  close(cfd);
}

// ---------------------------------------------------------------------------
// Standard RFC 6143 VNC (RFB 3.8) loopback server on 127.0.0.1:5900
// Compatible with RealVNC / TightVNC / TigerVNC / UltraVNC / noVNC via:
//   adb forward tcp:5900 tcp:5900
// ---------------------------------------------------------------------------
struct VncPixelFmt {
  uint8_t bpp = 32;
  uint8_t depth = 24;
  uint8_t big_endian = 0;
  uint8_t true_colour = 1;
  uint16_t red_max = 255;
  uint16_t green_max = 255;
  uint16_t blue_max = 255;
  uint8_t red_shift = 16;
  uint8_t green_shift = 8;
  uint8_t blue_shift = 0;
};

void serve_vnc_client(int cfd) {
  struct VncGuard {
    VncGuard() {
      g_cast.active_handlers.fetch_add(1, std::memory_order_relaxed);
      g_cast.stream_clients.fetch_add(1, std::memory_order_relaxed);
    }
    ~VncGuard() {
      g_cast.stream_clients.fetch_sub(1, std::memory_order_relaxed);
      g_cast.active_handlers.fetch_sub(1, std::memory_order_relaxed);
    }
  } guard;

  int one = 1;
  setsockopt(cfd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
  struct timeval tv { 5, 0 };
  setsockopt(cfd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

  // 1. RFB 3.8 version handshake
  static constexpr char kRfbVer[] = "RFB 003.008\n";
  if (!send_all(cfd, kRfbVer, 12)) {
    close(cfd);
    return;
  }
  char client_ver[12];
  if (!recv_all(cfd, client_ver, 12, 5000) || std::memcmp(client_ver, "RFB ", 4) != 0) {
    close(cfd);
    return;
  }
  bool rfb33 = (std::memcmp(client_ver, "RFB 003.003", 11) == 0);

  // 2. Security negotiation: SecurityType = 1 (None) — loopback 127.0.0.1 ONLY
  if (rfb33) {
    uint8_t sec[4] = {0, 0, 0, 1};
    if (!send_all(cfd, sec, 4)) { close(cfd); return; }
  } else {
    uint8_t sec_types[2] = {1, 1};  // 1 type: None (1)
    if (!send_all(cfd, sec_types, 2)) { close(cfd); return; }
    uint8_t chosen = 0;
    if (!recv_all(cfd, &chosen, 1, 5000) || chosen != 1) { close(cfd); return; }
    uint8_t sec_ok[4] = {0, 0, 0, 0};
    if (!send_all(cfd, sec_ok, 4)) { close(cfd); return; }
  }

  // 3. ClientInit (1 byte shared-flag)
  uint8_t shared_flag = 1;
  if (!recv_all(cfd, &shared_flag, 1, 5000)) { close(cfd); return; }

  // Wait briefly for initial frame dimensions if needed
  int vnc_w = 0, vnc_h = 0, fb_w = 1904, fb_h = 3040;
  {
    std::lock_guard<std::mutex> lk(g_cast.fb_mu);
    fb_w = g_cast.fb_w > 0 ? g_cast.fb_w : 1904;
    fb_h = g_cast.fb_h > 0 ? g_cast.fb_h : 3040;
    vnc_w = g_cast.out_w > 0 ? g_cast.out_w : std::max(1, fb_w / std::max(1, std::min(fb_w, fb_h) / kMaxVncShortSide));
    vnc_h = g_cast.out_h > 0 ? g_cast.out_h : std::max(1, fb_h / std::max(1, std::min(fb_w, fb_h) / kMaxVncShortSide));
  }

  // 4. ServerInit
  const char* name = "Gugu-YARP TB322FC Recovery";
  const uint32_t name_len = static_cast<uint32_t>(std::strlen(name));
  std::vector<uint8_t> init(24 + name_len, 0);
  write_be16(init.data() + 0, static_cast<uint16_t>(vnc_w));
  write_be16(init.data() + 2, static_cast<uint16_t>(vnc_h));
  init[4] = 32;  // bits-per-pixel
  init[5] = 24;  // depth
  init[6] = 0;   // little-endian
  init[7] = 1;   // true-colour
  write_be16(init.data() + 8, 255);   // red-max
  write_be16(init.data() + 10, 255);  // green-max
  write_be16(init.data() + 12, 255);  // blue-max
  init[14] = 16;  // red-shift
  init[15] = 8;   // green-shift
  init[16] = 0;   // blue-shift
  write_be32(init.data() + 20, name_len);
  std::memcpy(init.data() + 24, name, name_len);
  if (!send_all(cfd, init.data(), init.size())) { close(cfd); return; }

  VncPixelFmt pf;
  bool pointer_down = false;
  uint64_t last_sent_seq = 0;
  std::vector<uint8_t> rgb_copy;
  std::vector<uint8_t> pix_buf;

  while (g_cast.running.load()) {
    uint8_t msg_type = 0;
    struct pollfd pfd { cfd, POLLIN, 0 };
    int r = poll(&pfd, 1, 200);
    if (r == 0) continue;
    if (r < 0) break;
    if (!recv_all(cfd, &msg_type, 1, 1000)) break;

    if (msg_type == 0) {
      // SetPixelFormat (3 pad + 16 pixel format)
      uint8_t buf[19];
      if (!recv_all(cfd, buf, sizeof(buf))) break;
      pf.bpp = buf[3];
      pf.depth = buf[4];
      pf.big_endian = buf[5];
      pf.true_colour = buf[6];
      pf.red_max = read_be16(buf + 7);
      pf.green_max = read_be16(buf + 9);
      pf.blue_max = read_be16(buf + 11);
      pf.red_shift = buf[13];
      pf.green_shift = buf[14];
      pf.blue_shift = buf[15];
    } else if (msg_type == 2) {
      // SetEncodings (1 pad + 2 count + 4*count)
      uint8_t hdr[3];
      if (!recv_all(cfd, hdr, 3)) break;
      uint16_t cnt = read_be16(hdr + 1);
      if (cnt > 256) break;
      std::vector<uint8_t> skip(static_cast<size_t>(cnt) * 4);
      if (cnt > 0 && !recv_all(cfd, skip.data(), skip.size())) break;
    } else if (msg_type == 3) {
      // FramebufferUpdateRequest (1 incremental + 2 x + 2 y + 2 w + 2 h)
      uint8_t req[9];
      if (!recv_all(cfd, req, 9)) break;
      bool incremental = (req[0] != 0);

      // If incremental and unchanged, wait briefly (up to 60ms) to avoid busy spin
      int sw = 0, sh = 0;
      uint64_t seq = 0;
      for (int wait_i = 0; wait_i < 4; ++wait_i) {
        {
          std::lock_guard<std::mutex> lk(g_cast.fb_mu);
          seq = g_cast.frame_seq;
          if (!g_cast.rgb_downscaled.empty() && (!incremental || seq != last_sent_seq || wait_i == 3)) {
            sw = g_cast.out_w;
            sh = g_cast.out_h;
            fb_w = g_cast.fb_w;
            fb_h = g_cast.fb_h;
            rgb_copy = g_cast.rgb_downscaled;
            break;
          }
        }
        usleep(16000);
      }
      if (sw <= 0 || sh <= 0 || rgb_copy.empty()) {
        // Send empty 0-rect update to keep client responsive
        uint8_t empty[4] = {0, 0, 0, 0};
        if (!send_all(cfd, empty, 4)) break;
        continue;
      }

      const int bytes_pp = (pf.bpp == 16) ? 2 : 4;
      std::vector<uint8_t> vnc_rgb(static_cast<size_t>(vnc_w) * vnc_h * 3);
      resample_rgb24_hq(rgb_copy.data(), sw, sh, vnc_rgb.data(), vnc_w, vnc_h);
      pix_buf.resize(static_cast<size_t>(vnc_w) * vnc_h * bytes_pp);
      for (int y = 0; y < vnc_h; ++y) {
        const uint8_t* srow = vnc_rgb.data() + static_cast<size_t>(y) * vnc_w * 3;
        uint8_t* drow = pix_buf.data() + static_cast<size_t>(y) * vnc_w * bytes_pp;
        for (int x = 0; x < vnc_w; ++x) {
          uint32_t R = srow[x * 3 + 0];
          uint32_t G = srow[x * 3 + 1];
          uint32_t B = srow[x * 3 + 2];
          uint32_t rv = (pf.red_max == 255) ? R : (R * pf.red_max / 255);
          uint32_t gv = (pf.green_max == 255) ? G : (G * pf.green_max / 255);
          uint32_t bv = (pf.blue_max == 255) ? B : (B * pf.blue_max / 255);
          uint32_t px = (rv << pf.red_shift) | (gv << pf.green_shift) | (bv << pf.blue_shift);
          if (bytes_pp == 4) {
            if (pf.big_endian) {
              write_be32(drow + x * 4, px);
            } else {
              write_le32(drow + x * 4, px);
            }
          } else {
            if (pf.big_endian) {
              write_be16(drow + x * 2, static_cast<uint16_t>(px));
            } else {
              drow[x * 2 + 0] = static_cast<uint8_t>(px & 0xFF);
              drow[x * 2 + 1] = static_cast<uint8_t>((px >> 8) & 0xFF);
            }
          }
        }
      }

      uint8_t hdr[16];
      hdr[0] = 0;  // FramebufferUpdate
      hdr[1] = 0;
      write_be16(hdr + 2, 1);  // 1 rect
      write_be16(hdr + 4, 0);  // x
      write_be16(hdr + 6, 0);  // y
      write_be16(hdr + 8, static_cast<uint16_t>(vnc_w));
      write_be16(hdr + 10, static_cast<uint16_t>(vnc_h));
      write_be32(hdr + 12, 0);  // Raw encoding
      if (!send_all(cfd, hdr, sizeof(hdr)) || !send_all(cfd, pix_buf.data(), pix_buf.size())) {
        break;
      }
      last_sent_seq = seq;
    } else if (msg_type == 4) {
      // KeyEvent (1 down + 2 pad + 4 keysym)
      uint8_t ke[7];
      if (!recv_all(cfd, ke, 7)) break;
      bool down = (ke[0] != 0);
      uint32_t keysym = read_be32(ke + 3);
      if (down) {
        if (keysym == 0xFF1B || keysym == 0xFF08) {  // Esc / Backspace
          gui2_input_inject_remote_key(gui2_key_action::BACK);
        } else if (keysym == 0xFF50) {  // Home
          gui2_input_inject_remote_key(gui2_key_action::HOME);
        } else if (keysym == 0xFFC9 || keysym == 0xFF13) {  // F12 / Pause
          gui2_input_inject_remote_key(gui2_key_action::TOGGLE_SCREEN);
        }
      }
    } else if (msg_type == 5) {
      // PointerEvent (1 button-mask + 2 x + 2 y)
      uint8_t pe[5];
      if (!recv_all(cfd, pe, 5)) break;
      uint8_t mask = pe[0];
      int vx = read_be16(pe + 1);
      int vy = read_be16(pe + 3);
      int fx = std::clamp(vx * fb_w / std::max(1, vnc_w), 0, fb_w - 1);
      int fy = std::clamp(vy * fb_h / std::max(1, vnc_h), 0, fb_h - 1);
      bool left_down = (mask & 1) != 0;
      if (left_down) {
        gui2_input_inject_remote_touch(fx, fy, true);
        pointer_down = true;
      } else if (pointer_down) {
        gui2_input_inject_remote_touch(fx, fy, false);
        pointer_down = false;
      }
      // Right-click triggers BACK cleanly
      if (mask & 4) {
        gui2_input_inject_remote_key(gui2_key_action::BACK);
      }
    } else if (msg_type == 6) {
      // ClientCutText (3 pad + 4 len + len)
      uint8_t hdr[7];
      if (!recv_all(cfd, hdr, 7)) break;
      uint32_t len = read_be32(hdr + 3);
      if (len > 65536) break;
      std::vector<uint8_t> skip(len);
      if (len > 0 && !recv_all(cfd, skip.data(), len)) break;
    } else {
      break;
    }
  }
  close(cfd);
}

int open_loopback_listener(uint16_t port) {
  int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return -1;
  int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // 127.0.0.1 ONLY (USB ADB forward/reverse only!)
  if (bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || listen(fd, 8) != 0) {
    close(fd);
    return -1;
  }
  return fd;
}

void cast_server_loop() {
  int fd = open_loopback_listener(kCastPort);
  if (fd < 0) return;
  g_cast.cast_listen_fd = fd;

  while (g_cast.running.load()) {
    struct pollfd pfd { fd, POLLIN, 0 };
    if (poll(&pfd, 1, 200) <= 0) continue;
    int cfd = accept(fd, nullptr, nullptr);
    if (cfd < 0) continue;
    if (g_cast.active_handlers.load() >= kMaxActiveClients) {
      close(cfd);
      continue;
    }
    std::thread(serve_cast_client, cfd).detach();
  }

  close(fd);
  g_cast.cast_listen_fd = -1;
}

void vnc_server_loop() {
  int fd = open_loopback_listener(kVncPort);
  if (fd < 0) return;
  g_cast.vnc_listen_fd = fd;

  while (g_cast.running.load()) {
    struct pollfd pfd { fd, POLLIN, 0 };
    if (poll(&pfd, 1, 200) <= 0) continue;
    int cfd = accept(fd, nullptr, nullptr);
    if (cfd < 0) continue;
    if (g_cast.active_handlers.load() >= kMaxActiveClients) {
      close(cfd);
      continue;
    }
    std::thread(serve_vnc_client, cfd).detach();
  }

  close(fd);
  g_cast.vnc_listen_fd = -1;
}

}  // namespace

void gugu_adb_cast_start(int fb_width, int fb_height) {
  if (g_cast.running.exchange(true)) return;
  {
    std::lock_guard<std::mutex> lk(g_cast.fb_mu);
    g_cast.fb_w = fb_width;
    g_cast.fb_h = fb_height;
    int short_side = std::min(fb_width, fb_height);
    g_cast.scale = std::max(1, (short_side + kMaxStreamShortSide - 1) / kMaxStreamShortSide);
    g_cast.out_w = std::max(1, fb_width / g_cast.scale);
    g_cast.out_h = std::max(1, fb_height / g_cast.scale);
    g_cast.rgb_downscaled.assign(static_cast<size_t>(g_cast.out_w) * g_cast.out_h * 3, 0);
    g_cast.frame_seq = 0;
    g_cast.last_hash = 0;
    g_cast.snap_seq = 0;
  }
  g_cast.cast_server_thread = std::thread(cast_server_loop);
  g_cast.vnc_server_thread = std::thread(vnc_server_loop);
}

void gugu_adb_cast_stop() {
  if (!g_cast.running.exchange(false)) return;
  g_cast.snap_cv.notify_all();
  if (g_cast.cast_listen_fd >= 0) shutdown(g_cast.cast_listen_fd, SHUT_RDWR);
  if (g_cast.vnc_listen_fd >= 0) shutdown(g_cast.vnc_listen_fd, SHUT_RDWR);
  if (g_cast.cast_server_thread.joinable()) g_cast.cast_server_thread.join();
  if (g_cast.vnc_server_thread.joinable()) g_cast.vnc_server_thread.join();
  // Wait briefly for detached handlers to notice running==false
  for (int i = 0; i < 40 && g_cast.active_handlers.load() > 0; ++i) usleep(10000);
}

void gugu_adb_cast_submit_bgra(const uint8_t* bgra, int width, int height) {
  if (bgra == nullptr || width <= 0 || height <= 0) return;

  const bool need_snap = g_cast.want_full_snap.exchange(false, std::memory_order_acq_rel);
  const bool need_stream = g_cast.stream_clients.load(std::memory_order_relaxed) > 0;
  const size_t full_bytes = static_cast<size_t>(width) * height * 4;

  if (need_snap) {
    {
      std::lock_guard<std::mutex> lk(g_cast.fb_mu);
      g_cast.snap_w = width;
      g_cast.snap_h = height;
      g_cast.snap_bgra.assign(bgra, bgra + full_bytes);
      ++g_cast.snap_seq;
    }
    g_cast.snap_cv.notify_all();
    if (!need_stream) return;
  }

  // Throttle streaming downsample: <= 30 Hz when actively casting, or <= 2 Hz idle cache refresh
  // ONLY when pixels actually changed (so a newly connected scrcpy/VNC client ALWAYS receives an
  // immediate live frame even if the Recovery screen is completely static!).
  auto now = std::chrono::steady_clock::now();
  const int min_ms = need_stream ? 30 : 500;
  {
    std::lock_guard<std::mutex> lk(g_cast.fb_mu);
    if (g_cast.frame_seq > 0 &&
        std::chrono::duration_cast<std::chrono::milliseconds>(now - g_cast.last_sample_tp).count() < min_ms) {
      return;
    }
  }
  uint64_t h = fast_frame_hash(bgra, full_bytes);

  std::lock_guard<std::mutex> lk(g_cast.fb_mu);
  if (g_cast.frame_seq > 0 && h == g_cast.last_hash) {
    g_cast.last_sample_tp = now;
    return;
  }

  if (width != g_cast.fb_w || height != g_cast.fb_h) {
    g_cast.fb_w = width;
    g_cast.fb_h = height;
    int short_side = std::min(width, height);
    g_cast.scale = std::max(1, (short_side + kMaxStreamShortSide - 1) / kMaxStreamShortSide);
    g_cast.out_w = std::max(1, width / g_cast.scale);
    g_cast.out_h = std::max(1, height / g_cast.scale);
    g_cast.rgb_downscaled.resize(static_cast<size_t>(g_cast.out_w) * g_cast.out_h * 3);
  }
  const int s = g_cast.scale;
  const int ow = g_cast.out_w;
  const int oh = g_cast.out_h;
  uint8_t* dst = g_cast.rgb_downscaled.data();
  const size_t src_stride = static_cast<size_t>(width) * 4;
  if (s == 1) {
    for (int y = 0; y < oh; ++y) {
      const uint8_t* src_row = bgra + static_cast<size_t>(y) * src_stride;
      uint8_t* dst_row = dst + static_cast<size_t>(y) * ow * 3;
      for (int x = 0; x < ow; ++x) {
        dst_row[x * 3 + 0] = src_row[x * 4 + 2];
        dst_row[x * 3 + 1] = src_row[x * 4 + 1];
        dst_row[x * 3 + 2] = src_row[x * 4 + 0];
      }
    }
  } else if (s == 2) {
    // Fast exact 2x2 box-filter average (BGRA8888 -> RGB24): preserves every thin CJK stroke!
    for (int y = 0; y < oh; ++y) {
      const uint8_t* r0 = bgra + static_cast<size_t>(y * 2) * src_stride;
      const uint8_t* r1 = r0 + src_stride;
      uint8_t* dst_row = dst + static_cast<size_t>(y) * ow * 3;
      for (int x = 0; x < ow; ++x) {
        const size_t o0 = static_cast<size_t>(x * 2) * 4;
        const size_t o1 = o0 + 4;
        dst_row[x * 3 + 0] =
            static_cast<uint8_t>((r0[o0 + 2] + r0[o1 + 2] + r1[o0 + 2] + r1[o1 + 2] + 2) >> 2);
        dst_row[x * 3 + 1] =
            static_cast<uint8_t>((r0[o0 + 1] + r0[o1 + 1] + r1[o0 + 1] + r1[o1 + 1] + 2) >> 2);
        dst_row[x * 3 + 2] =
            static_cast<uint8_t>((r0[o0 + 0] + r0[o1 + 0] + r1[o0 + 0] + r1[o1 + 0] + 2) >> 2);
      }
    }
  } else {
    // General s x s box-filter average
    const uint32_t area = static_cast<uint32_t>(s * s);
    const uint32_t half = area >> 1;
    for (int y = 0; y < oh; ++y) {
      uint8_t* dst_row = dst + static_cast<size_t>(y) * ow * 3;
      for (int x = 0; x < ow; ++x) {
        uint32_t sr = 0, sg = 0, sb = 0;
        for (int dy = 0; dy < s; ++dy) {
          const uint8_t* srow = bgra + static_cast<size_t>(y * s + dy) * src_stride +
                                static_cast<size_t>(x * s) * 4;
          for (int dx = 0; dx < s; ++dx) {
            sr += srow[dx * 4 + 2];
            sg += srow[dx * 4 + 1];
            sb += srow[dx * 4 + 0];
          }
        }
        dst_row[x * 3 + 0] = static_cast<uint8_t>((sr + half) / area);
        dst_row[x * 3 + 1] = static_cast<uint8_t>((sg + half) / area);
        dst_row[x * 3 + 2] = static_cast<uint8_t>((sb + half) / area);
      }
    }
  }
  g_cast.last_hash = h;
  g_cast.last_sample_tp = now;
  ++g_cast.frame_seq;
}

}  // namespace gui2_backend
