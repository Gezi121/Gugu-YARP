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
constexpr int kMaxStreamShortSide = 480;

struct CastState {
  std::atomic<bool> running{false};
  std::atomic<bool> has_client{false};
  int listen_fd = -1;
  std::thread server_thread;

  std::mutex fb_mu;
  int fb_w = 0;
  int fb_h = 0;
  int out_w = 0;
  int out_h = 0;
  int scale = 1;
  std::vector<uint8_t> rgb_downscaled;
  uint64_t frame_seq = 0;
};

CastState g_cast;

bool send_all(int fd, const void* buf, size_t len) {
  const auto* p = static_cast<const uint8_t*>(buf);
  while (len > 0) {
    ssize_t n = send(fd, p, len, MSG_NOSIGNAL);
    if (n <= 0) return false;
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

void serve_client(int cfd) {
  int one = 1;
  setsockopt(cfd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
  int flags = fcntl(cfd, F_GETFL, 0);
  if (flags >= 0) fcntl(cfd, F_SETFL, flags | O_NONBLOCK);

  g_cast.has_client.store(true);

  std::string rx_buf;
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
        size_t nl;
        while ((nl = rx_buf.find('\n')) != std::string::npos) {
          std::string line = rx_buf.substr(0, nl);
          rx_buf.erase(0, nl + 1);
          if (!line.empty() && line.back() == '\r') line.pop_back();
          handle_command_line(line);
        }
      } else if (n == 0) {
        goto done;
      } else {
        if (errno == EAGAIN || errno == EWOULDBLOCK) break;
        goto done;
      }
    }

    // 2. Stream frame when updated (or periodic keepalive every 400 ms) at <= 20 FPS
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
          // 24-byte header: "GCST" + fb_w + fb_h + out_w + out_h + zlen (all LE32)
          uint8_t hdr[24];
          std::memcpy(hdr, "GCST", 4);
          write_le32(hdr + 4, static_cast<uint32_t>(fb_w));
          write_le32(hdr + 8, static_cast<uint32_t>(fb_h));
          write_le32(hdr + 12, static_cast<uint32_t>(out_w));
          write_le32(hdr + 16, static_cast<uint32_t>(out_h));
          write_le32(hdr + 20, static_cast<uint32_t>(zlen));

          // Temporarily switch to blocking send with timeout so partial frames never tear
          if (flags >= 0) fcntl(cfd, F_SETFL, flags & ~O_NONBLOCK);
          struct timeval tv { 2, 0 };
          setsockopt(cfd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
          bool ok = send_all(cfd, hdr, sizeof(hdr)) && send_all(cfd, zbuf.data(), zlen);
          if (flags >= 0) fcntl(cfd, F_SETFL, flags | O_NONBLOCK);
          if (!ok) goto done;

          last_sent_seq = seq;
          last_send_tp = now;
        }
      }
    }

    struct pollfd pfd { cfd, POLLIN, 0 };
    poll(&pfd, 1, 16);
  }

done:
  g_cast.has_client.store(false);
  close(cfd);
}

void server_loop() {
  int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return;
  int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(kCastPort);
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // 127.0.0.1 ONLY (USB ADB forward only!)
  if (bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || listen(fd, 2) != 0) {
    close(fd);
    return;
  }
  g_cast.listen_fd = fd;

  while (g_cast.running.load()) {
    struct pollfd pfd { fd, POLLIN, 0 };
    int r = poll(&pfd, 1, 250);
    if (r <= 0) continue;
    int cfd = accept(fd, nullptr, nullptr);
    if (cfd < 0) continue;
    serve_client(cfd);
  }

  close(fd);
  g_cast.listen_fd = -1;
}

}  // namespace

void gugu_adb_cast_start(int fb_width, int fb_height) {
  if (g_cast.running.exchange(true)) return;
  {
    std::lock_guard<std::mutex> lk(g_cast.fb_mu);
    g_cast.fb_w = fb_width;
    g_cast.fb_h = fb_height;
    int short_side = std::min(fb_width, fb_height);
    g_cast.scale = std::max(1, short_side / kMaxStreamShortSide);
    g_cast.out_w = std::max(1, fb_width / g_cast.scale);
    g_cast.out_h = std::max(1, fb_height / g_cast.scale);
    g_cast.rgb_downscaled.assign(static_cast<size_t>(g_cast.out_w) * g_cast.out_h * 3, 0);
    g_cast.frame_seq = 0;
  }
  g_cast.server_thread = std::thread(server_loop);
}

void gugu_adb_cast_stop() {
  if (!g_cast.running.exchange(false)) return;
  if (g_cast.listen_fd >= 0) shutdown(g_cast.listen_fd, SHUT_RDWR);
  if (g_cast.server_thread.joinable()) g_cast.server_thread.join();
}

void gugu_adb_cast_submit_bgra(const uint8_t* bgra, int width, int height) {
  if (bgra == nullptr || width <= 0 || height <= 0) return;
  // Zero overhead when nobody is mirroring over ADB!
  if (!g_cast.has_client.load(std::memory_order_relaxed)) return;

  std::lock_guard<std::mutex> lk(g_cast.fb_mu);
  if (width != g_cast.fb_w || height != g_cast.fb_h) {
    g_cast.fb_w = width;
    g_cast.fb_h = height;
    int short_side = std::min(width, height);
    g_cast.scale = std::max(1, short_side / kMaxStreamShortSide);
    g_cast.out_w = std::max(1, width / g_cast.scale);
    g_cast.out_h = std::max(1, height / g_cast.scale);
    g_cast.rgb_downscaled.resize(static_cast<size_t>(g_cast.out_w) * g_cast.out_h * 3);
  }
  const int s = g_cast.scale;
  const int ow = g_cast.out_w;
  const int oh = g_cast.out_h;
  uint8_t* dst = g_cast.rgb_downscaled.data();
  for (int y = 0; y < oh; ++y) {
    const uint8_t* src_row = bgra + static_cast<size_t>(y * s) * width * 4;
    uint8_t* dst_row = dst + static_cast<size_t>(y) * ow * 3;
    for (int x = 0; x < ow; ++x) {
      const uint8_t* px = src_row + static_cast<size_t>(x * s) * 4;
      // BGRA8888 -> RGB24
      dst_row[x * 3 + 0] = px[2];
      dst_row[x * 3 + 1] = px[1];
      dst_row[x * 3 + 2] = px[0];
    }
  }
  ++g_cast.frame_seq;
}

}  // namespace gui2_backend
