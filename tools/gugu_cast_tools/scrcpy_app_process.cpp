// Gugu-YARP Recovery Native scrcpy Server Shim (/system/bin/app_process)
//
// Makes standard PC scrcpy clients (scrcpy v1.x / v2.x / v3.x, LenovoPadTools,
// VioletToolBox / 紫罗兰工具箱, QtScrcpy, 搞机助手, Escrcpy) work natively inside
// Android Recovery with ZERO Java/ART/SurfaceFlinger/MediaCodec dependencies!
//
// How it works:
//  1. PC runs `adb push scrcpy-server /data/local/tmp/scrcpy-server.jar`
//  2. PC sets up `adb reverse localabstract:scrcpy_XXXXXXXX tcp:27183` (or forward)
//  3. PC executes:
//       CLASSPATH=/data/local/tmp/scrcpy-server.jar app_process / \
//         com.genymobile.scrcpy.Server <ver> [key=value ...]
//  4. This native ARM64 binary implements the exact scrcpy wire protocol, encodes
//     live LVGL frames from GuguCast (127.0.0.1:27183) into standards-compliant
//     H.264 Baseline Profile I_PCM Annex-B bitstreams (BT.601 studio range,
//     lossless YUV 4:2:0, zero external codec libraries), cleanly disables audio
//     for v2+/v3+ (`0x00000000`), and bridges mouse/touch/scroll/key control
//     events directly into Gugu-YARP's native LVGL input queue.

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr uint16_t kGuguCastPort = 27183;
constexpr uint32_t kCodecIdH264 = 0x68323634U;
constexpr uint64_t kPacketFlagConfig = 1ULL << 63;
constexpr uint64_t kPacketFlagKeyFrame = 1ULL << 62;

std::atomic<bool> g_stop{false};

void on_signal(int) { g_stop.store(true); }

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

uint16_t read_be16(const uint8_t* p) {
  return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}

uint32_t read_be32(const uint8_t* p) {
  return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
         (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

uint64_t read_be64(const uint8_t* p) {
  uint64_t v = 0;
  for (int i = 0; i < 8; ++i) v = (v << 8) | p[i];
  return v;
}

uint32_t read_le32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

void write_be16(uint8_t* p, uint16_t v) {
  p[0] = static_cast<uint8_t>((v >> 8) & 0xFF);
  p[1] = static_cast<uint8_t>(v & 0xFF);
}

void write_be32(uint8_t* p, uint32_t v) {
  p[0] = static_cast<uint8_t>((v >> 24) & 0xFF);
  p[1] = static_cast<uint8_t>((v >> 16) & 0xFF);
  p[2] = static_cast<uint8_t>((v >> 8) & 0xFF);
  p[3] = static_cast<uint8_t>(v & 0xFF);
}

void write_be64(uint8_t* p, uint64_t v) {
  for (int i = 7; i >= 0; --i) p[7 - i] = static_cast<uint8_t>((v >> (i * 8)) & 0xFF);
}

// ---------------------------------------------------------------------------
// Pure C++17 H.264 Baseline Profile (I_PCM) Annex-B Encoder
//  - Zero external codec libraries; 100% ITU-T H.264 spec compliant
//  - Decoded natively by FFmpeg (scrcpy / LenovoPadTools / 紫罗兰 / QtScrcpy)
//  - BT.601 studio range Y[16..235] Cb/Cr[16..240]: crisp UI text & true blacks
// ---------------------------------------------------------------------------
class BitWriter {
 public:
  void put_bit(uint32_t b) {
    cur_ = static_cast<uint8_t>((cur_ << 1) | (b & 1));
    ++bits_;
    if (bits_ == 8) {
      data_.push_back(cur_);
      cur_ = 0;
      bits_ = 0;
    }
  }

  void put_bits(uint32_t val, int n) {
    for (int i = n - 1; i >= 0; --i) put_bit((val >> i) & 1);
  }

  void put_ue(uint32_t code_num) {
    uint32_t v = code_num + 1;
    int leading = 0;
    for (uint32_t t = v >> 1; t > 0; t >>= 1) ++leading;
    for (int i = 0; i < leading; ++i) put_bit(0);
    put_bits(v, leading + 1);
  }

  void put_se(int32_t val) {
    uint32_t code_num = (val <= 0) ? static_cast<uint32_t>(-2 * val)
                                   : static_cast<uint32_t>(2 * val - 1);
    put_ue(code_num);
  }

  void align_zero() {
    while (bits_ != 0) put_bit(0);
  }

  void put_byte_aligned(uint8_t b) {
    data_.push_back(b);
  }

  void put_bytes_aligned(const uint8_t* src, size_t n) {
    data_.insert(data_.end(), src, src + n);
  }

  void put_rbsp_trailing() {
    put_bit(1);
    align_zero();
  }

  void reserve(size_t n) { data_.reserve(n); }
  const std::vector<uint8_t>& rbsp() const { return data_; }

 private:
  std::vector<uint8_t> data_;
  uint8_t cur_ = 0;
  int bits_ = 0;
};

void append_annexb_nal(std::vector<uint8_t>& out, uint8_t nal_header,
                       const std::vector<uint8_t>& rbsp) {
  out.push_back(0x00);
  out.push_back(0x00);
  out.push_back(0x00);
  out.push_back(0x01);
  out.push_back(nal_header);
  int zeros = 0;
  for (uint8_t b : rbsp) {
    if (zeros == 2 && b <= 0x03) {
      out.push_back(0x03);
      zeros = 0;
    }
    out.push_back(b);
    zeros = (b == 0x00) ? (zeros + 1) : 0;
  }
}

std::vector<uint8_t> make_h264_sps_pps(int width, int height) {
  const int mb_w = width / 16;
  const int mb_h = height / 16;
  std::vector<uint8_t> out;

  // SPS (NAL type 7, nal_ref_idc = 3 -> 0x67)
  BitWriter sps;
  sps.put_bits(66, 8);        // profile_idc = Baseline (66)
  sps.put_bits(0xC0, 8);      // constraint_set0=1, constraint_set1=1
  sps.put_bits(42, 8);        // level_idc = 4.2 (supports up to 960x1536 / 1080p60)
  sps.put_ue(0);              // seq_parameter_set_id
  sps.put_ue(0);              // log2_max_frame_num_minus4 (frame_num = 4 bits)
  sps.put_ue(2);              // pic_order_cnt_type = 2 (no POC in slice header)
  sps.put_ue(0);              // max_num_ref_frames = 0 (intra-only)
  sps.put_bit(0);             // gaps_in_frame_num_value_allowed_flag
  sps.put_ue(static_cast<uint32_t>(mb_w - 1));
  sps.put_ue(static_cast<uint32_t>(mb_h - 1));
  sps.put_bit(1);             // frame_mbs_only_flag
  sps.put_bit(0);             // direct_8x8_inference_flag
  sps.put_bit(0);             // frame_cropping_flag = 0 (width & height % 16 == 0)
  sps.put_bit(0);             // vui_parameters_present_flag = 0
  sps.put_rbsp_trailing();
  append_annexb_nal(out, 0x67, sps.rbsp());

  // PPS (NAL type 8, nal_ref_idc = 3 -> 0x68)
  BitWriter pps;
  pps.put_ue(0);              // pic_parameter_set_id
  pps.put_ue(0);              // seq_parameter_set_id
  pps.put_bit(0);             // entropy_coding_mode_flag = CAVLC
  pps.put_bit(0);             // bottom_field_pic_order_in_frame_present_flag
  pps.put_ue(0);              // num_slice_groups_minus1
  pps.put_ue(0);              // num_ref_idx_l0_default_active_minus1
  pps.put_ue(0);              // num_ref_idx_l1_default_active_minus1
  pps.put_bit(0);             // weighted_pred_flag
  pps.put_bits(0, 2);         // weighted_bipred_idc
  pps.put_se(0);              // pic_init_qp_minus26
  pps.put_se(0);              // pic_init_qs_minus26
  pps.put_se(0);              // chroma_qp_index_offset
  pps.put_bit(0);             // deblocking_filter_control_present_flag
  pps.put_bit(0);             // constrained_intra_pred_flag
  pps.put_bit(0);             // redundant_pic_cnt_present_flag
  pps.put_rbsp_trailing();
  append_annexb_nal(out, 0x68, pps.rbsp());
  return out;
}

void encode_rgb24_to_h264_ipcm(const uint8_t* rgb, int width, int height, uint32_t idr_id,
                               std::vector<uint8_t>& out_nal) {
  const int mb_w = width / 16;
  const int mb_h = height / 16;

  BitWriter bw;
  bw.reserve(static_cast<size_t>(mb_w) * mb_h * 386 + 32);

  // IDR Slice header (NAL type 5 -> 0x65)
  bw.put_ue(0);              // first_mb_in_slice = 0
  bw.put_ue(7);              // slice_type = 7 (I slice)
  bw.put_ue(0);              // pic_parameter_set_id = 0
  bw.put_bits(0, 4);         // frame_num = 0 (IDR)
  bw.put_ue(idr_id & 1U);    // idr_pic_id alternates 0/1
  bw.put_bit(0);             // no_output_of_prior_pics_flag
  bw.put_bit(0);             // long_term_reference_flag
  bw.put_se(0);              // slice_qp_delta = 0

  uint8_t y_blk[256];
  uint8_t u_blk[64];
  uint8_t v_blk[64];

  for (int mby = 0; mby < mb_h; ++mby) {
    for (int mbx = 0; mbx < mb_w; ++mbx) {
      // mb_type = 25 (I_PCM in I-slice)
      bw.put_ue(25);
      bw.align_zero();  // pcm_alignment_zero_bit

      const int x0 = mbx * 16;
      const int y0 = mby * 16;

      // 16x16 Luma (BT.601 studio range [16..235])
      for (int dy = 0; dy < 16; ++dy) {
        const uint8_t* row = rgb + static_cast<size_t>(y0 + dy) * width * 3 + x0 * 3;
        uint8_t* yd = y_blk + dy * 16;
        for (int dx = 0; dx < 16; ++dx) {
          int r = row[dx * 3 + 0];
          int g = row[dx * 3 + 1];
          int b = row[dx * 3 + 2];
          int yv = ((66 * r + 129 * g + 25 * b + 128) >> 8) + 16;
          yd[dx] = static_cast<uint8_t>(std::clamp(yv, 16, 235));
        }
      }

      // 8x8 Chroma Cb/Cr (2x2 box average, BT.601 studio range [16..240])
      for (int cy = 0; cy < 8; ++cy) {
        const uint8_t* row0 = rgb + static_cast<size_t>(y0 + cy * 2) * width * 3 + x0 * 3;
        const uint8_t* row1 = rgb + static_cast<size_t>(y0 + cy * 2 + 1) * width * 3 + x0 * 3;
        for (int cx = 0; cx < 8; ++cx) {
          int o0 = (cx * 2) * 3;
          int o1 = (cx * 2 + 1) * 3;
          int r = (row0[o0] + row0[o1] + row1[o0] + row1[o1] + 2) >> 2;
          int g = (row0[o0 + 1] + row0[o1 + 1] + row1[o0 + 1] + row1[o1 + 1] + 2) >> 2;
          int b = (row0[o0 + 2] + row0[o1 + 2] + row1[o0 + 2] + row1[o1 + 2] + 2) >> 2;
          int u = ((-38 * r - 74 * g + 112 * b + 128) >> 8) + 128;
          int v = ((112 * r - 94 * g - 18 * b + 128) >> 8) + 128;
          u_blk[cy * 8 + cx] = static_cast<uint8_t>(std::clamp(u, 16, 240));
          v_blk[cy * 8 + cx] = static_cast<uint8_t>(std::clamp(v, 16, 240));
        }
      }

      bw.put_bytes_aligned(y_blk, 256);
      bw.put_bytes_aligned(u_blk, 64);
      bw.put_bytes_aligned(v_blk, 64);
    }
  }

  bw.put_rbsp_trailing();
  out_nal.clear();
  out_nal.reserve(bw.rbsp().size() + 32);
  append_annexb_nal(out_nal, 0x65, bw.rbsp());
}

// ---------------------------------------------------------------------------
// scrcpy Options & Abstract Unix Socket Transport
// ---------------------------------------------------------------------------
struct ScrcpyOptions {
  std::string version = "2.4";
  int major_ver = 2;
  int scid = -1;
  bool video = true;
  bool audio = true;
  bool control = true;
  bool tunnel_forward = false;
  bool send_device_meta = true;
  bool send_codec_meta = true;
  bool send_frame_meta = true;
  bool send_dummy_byte = true;
  bool cleanup = true;
  bool list_displays = false;
  bool list_encoders = false;
  int max_size = 0;
  int max_fps = 24;
};

bool parse_bool(const std::string& v) { return v == "true" || v == "1"; }

ScrcpyOptions parse_options(int argc, char** argv, int ver_idx) {
  ScrcpyOptions o;
  if (ver_idx < argc) {
    o.version = argv[ver_idx];
    o.major_ver = std::atoi(o.version.c_str());
    if (o.major_ver <= 0) o.major_ver = 2;
  }
  if (o.major_ver == 1) {
    o.audio = false;
    o.send_codec_meta = false;
  }
  for (int i = ver_idx + 1; i < argc; ++i) {
    std::string arg = argv[i];
    size_t eq = arg.find('=');
    if (eq == std::string::npos) continue;
    std::string k = arg.substr(0, eq);
    std::string v = arg.substr(eq + 1);
    if (k == "scid") {
      o.scid = static_cast<int>(std::strtol(v.c_str(), nullptr, 16));
    } else if (k == "video") {
      o.video = parse_bool(v);
    } else if (k == "audio") {
      o.audio = parse_bool(v);
    } else if (k == "control") {
      o.control = parse_bool(v);
    } else if (k == "tunnel_forward") {
      o.tunnel_forward = parse_bool(v);
    } else if (k == "send_device_meta") {
      o.send_device_meta = parse_bool(v);
    } else if (k == "send_codec_meta") {
      o.send_codec_meta = parse_bool(v);
    } else if (k == "send_frame_meta") {
      o.send_frame_meta = parse_bool(v);
    } else if (k == "send_dummy_byte") {
      o.send_dummy_byte = parse_bool(v);
    } else if (k == "raw_stream") {
      if (parse_bool(v)) {
        o.send_device_meta = false;
        o.send_codec_meta = false;
        o.send_frame_meta = false;
        o.send_dummy_byte = false;
      }
    } else if (k == "cleanup") {
      o.cleanup = parse_bool(v);
    } else if (k == "max_size") {
      o.max_size = std::atoi(v.c_str());
    } else if (k == "max_fps") {
      int fps = static_cast<int>(std::atof(v.c_str()));
      if (fps > 0) o.max_fps = std::clamp(fps, 1, 30);
    } else if (k == "list_displays") {
      o.list_displays = parse_bool(v);
    } else if (k == "list_encoders") {
      o.list_encoders = parse_bool(v);
    }
  }
  return o;
}

int connect_abstract_socket(const std::string& name) {
  int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return -1;
  sockaddr_un addr{};
  addr.sun_family = AF_UNIX;
  addr.sun_path[0] = '\0';
  size_t nlen = std::min(name.size(), sizeof(addr.sun_path) - 2);
  std::memcpy(addr.sun_path + 1, name.data(), nlen);
  socklen_t alen = static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + 1 + nlen);
  // Retry briefly in case adb reverse finishes setting up a few ms later
  for (int attempt = 0; attempt < 25; ++attempt) {
    if (connect(fd, reinterpret_cast<sockaddr*>(&addr), alen) == 0) return fd;
    usleep(50000);
  }
  close(fd);
  return -1;
}

int listen_abstract_socket(const std::string& name) {
  int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return -1;
  sockaddr_un addr{};
  addr.sun_family = AF_UNIX;
  addr.sun_path[0] = '\0';
  size_t nlen = std::min(name.size(), sizeof(addr.sun_path) - 2);
  std::memcpy(addr.sun_path + 1, name.data(), nlen);
  socklen_t alen = static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + 1 + nlen);
  if (bind(fd, reinterpret_cast<sockaddr*>(&addr), alen) != 0 || listen(fd, 4) != 0) {
    close(fd);
    return -1;
  }
  return fd;
}

int connect_gugu_cast(uint16_t port, int max_wait_ms = 0) {
  const int attempts = std::max(1, (max_wait_ms / 100) + 1);
  for (int i = 0; i < attempts && !g_stop.load(); ++i) {
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0) {
      return fd;
    }
    close(fd);
    if (i + 1 < attempts) usleep(100000);
  }
  return -1;
}

bool query_gugu_fb_size(int& fw, int& fh, int wait_ms = 3000) {
  fw = 1904;
  fh = 3040;
  int fd = connect_gugu_cast(kGuguCastPort, wait_ms);
  if (fd < 0) return false;
  const char* req = "INFO\n";
  bool ok = false;
  if (send_all(fd, req, std::strlen(req))) {
    char buf[96]{};
    struct pollfd pfd { fd, POLLIN, 0 };
    if (poll(&pfd, 1, 1000) > 0) {
      ssize_t n = recv(fd, buf, sizeof(buf) - 1, 0);
      int w = 0, h = 0;
      if (n > 0 && std::sscanf(buf, "GUGU %d %d", &w, &h) == 2 && w > 0 && h > 0) {
        fw = w;
        fh = h;
        ok = true;
      }
    }
  }
  close(fd);
  return ok;
}

void compute_stream_size(int fb_w, int fb_h, int max_size, int& out_w, int& out_h) {
  // Default 1280 long-side (800x1280 on TB322FC: 2.78x sharper CJK UI text than 480x768,
  // <0.2% aspect error vs 1904x3040), allowing up to 1536 (960x1536) when requested.
  int limit = (max_size > 0) ? std::clamp(max_size, 256, 1536) : 1280;
  double scale = static_cast<double>(limit) / static_cast<double>(std::max(fb_w, fb_h));
  if (scale > 1.0) scale = 1.0;
  out_w = std::max(16, (static_cast<int>(fb_w * scale) + 8) & ~15);
  out_h = std::max(16, (static_cast<int>(fb_h * scale) + 8) & ~15);
}

bool send_scrcpy_packet(int vfd, const std::vector<uint8_t>& payload, uint64_t pts_us,
                        bool config, bool key_frame, bool send_frame_meta) {
  if (send_frame_meta) {
    uint8_t hdr[12];
    uint64_t pts_flags = config ? kPacketFlagConfig
                                : (pts_us | (key_frame ? kPacketFlagKeyFrame : 0ULL));
    write_be64(hdr, pts_flags);
    write_be32(hdr + 8, static_cast<uint32_t>(payload.size()));
    if (!send_all(vfd, hdr, sizeof(hdr))) return false;
  }
  return send_all(vfd, payload.data(), payload.size());
}

void send_cmd_line(int cmd_fd, const std::string& line) {
  if (cmd_fd >= 0) send_all(cmd_fd, line.data(), line.size());
}

void run_control_loop(int cfd, int major_ver, int fb_w, int fb_h) {
  int cmd_fd = connect_gugu_cast(kGuguCastPort, 5000);
  if (cmd_fd >= 0) {
    send_cmd_line(cmd_fd, "CMD\n");
  }
  auto send_cmd = [&](const std::string& line) {
    if (cmd_fd < 0) {
      cmd_fd = connect_gugu_cast(kGuguCastPort, 500);
      if (cmd_fd >= 0) send_cmd_line(cmd_fd, "CMD\n");
    }
    if (cmd_fd >= 0 && !send_all(cmd_fd, line.data(), line.size())) {
      close(cmd_fd);
      cmd_fd = -1;
    }
  };

  auto skip_bytes = [&](size_t n) -> bool {
    uint8_t tmp[256];
    while (n > 0) {
      size_t chunk = std::min(n, sizeof(tmp));
      if (!recv_all(cfd, tmp, chunk, 2000)) return false;
      n -= chunk;
    }
    return true;
  };

  while (!g_stop.load()) {
    struct pollfd pfd { cfd, POLLIN, 0 };
    int r = poll(&pfd, 1, 200);
    if (r == 0) continue;
    if (r < 0) break;

    uint8_t type = 0;
    if (!recv_all(cfd, &type, 1, 1000)) break;

    if (type == 0) {
      // INJECT_KEYCODE (13B)
      uint8_t b[13];
      if (!recv_all(cfd, b, sizeof(b))) break;
      uint8_t action = b[0];
      uint32_t keycode = read_be32(b + 1);
      if (action == 1 /*ACTION_UP*/) {
        if (keycode == 4) send_cmd("K BACK\n");
        else if (keycode == 3) send_cmd("K HOME\n");
        else if (keycode == 26) send_cmd("K POWER\n");
      }
    } else if (type == 1) {
      // INJECT_TEXT (4B len + bytes)
      uint8_t lb[4];
      if (!recv_all(cfd, lb, 4)) break;
      if (!skip_bytes(read_be32(lb))) break;
    } else if (type == 2) {
      // INJECT_TOUCH_EVENT (v2/v3: 31B, v1: 27B)
      const size_t plen = (major_ver >= 2) ? 31 : 27;
      uint8_t b[32];
      if (!recv_all(cfd, b, plen)) break;
      uint8_t action = b[0];
      int32_t x = static_cast<int32_t>(read_be32(b + 9));
      int32_t y = static_cast<int32_t>(read_be32(b + 13));
      uint16_t sw = read_be16(b + 17);
      uint16_t sh = read_be16(b + 19);
      int fx = (sw > 0) ? std::clamp(static_cast<int>(static_cast<int64_t>(x) * fb_w / sw), 0, fb_w - 1)
                        : std::clamp(x, 0, fb_w - 1);
      int fy = (sh > 0) ? std::clamp(static_cast<int>(static_cast<int64_t>(y) * fb_h / sh), 0, fb_h - 1)
                        : std::clamp(y, 0, fb_h - 1);
      // Android MotionEvent: 0=DOWN, 1=UP, 2=MOVE, 3=CANCEL, 5=POINTER_DOWN, 6=POINTER_UP
      char ch = 0;
      if (action == 0 || action == 5) ch = 'D';
      else if (action == 2) ch = 'M';
      else if (action == 1 || action == 3 || action == 6) ch = 'U';
      if (ch != 0) {
        char line[48];
        int n = std::snprintf(line, sizeof(line), "%c %d %d\n", ch, fx, fy);
        if (n > 0) send_cmd(std::string(line, static_cast<size_t>(n)));
      }
    } else if (type == 3) {
      // INJECT_SCROLL_EVENT (20B): pos(12) + hscroll(2) + vscroll(2) + buttons(4)
      uint8_t b[20];
      if (!recv_all(cfd, b, sizeof(b))) break;
      int32_t x = static_cast<int32_t>(read_be32(b + 0));
      int32_t y = static_cast<int32_t>(read_be32(b + 4));
      uint16_t sw = read_be16(b + 8);
      uint16_t sh = read_be16(b + 10);
      int16_t vscroll = static_cast<int16_t>(read_be16(b + 14));
      if (vscroll != 0) {
        int fx = (sw > 0) ? std::clamp(static_cast<int>(static_cast<int64_t>(x) * fb_w / sw), 0, fb_w - 1)
                          : fb_w / 2;
        int fy = (sh > 0) ? std::clamp(static_cast<int>(static_cast<int64_t>(y) * fb_h / sh), 0, fb_h - 1)
                          : fb_h / 2;
        int dy = (vscroll > 0) ? 260 : -260;
        int fy2 = std::clamp(fy + dy, 40, fb_h - 40);
        char line[64];
        std::snprintf(line, sizeof(line), "D %d %d\n", fx, fy);
        send_cmd(line);
        for (int s = 1; s <= 5; ++s) {
          usleep(12000);
          int cy = fy + (fy2 - fy) * s / 5;
          std::snprintf(line, sizeof(line), "M %d %d\n", fx, cy);
          send_cmd(line);
        }
        usleep(12000);
        std::snprintf(line, sizeof(line), "U %d %d\n", fx, fy2);
        send_cmd(line);
      }
    } else if (type == 4) {
      // BACK_OR_SCREEN_ON (1B action)
      uint8_t act = 0;
      if (!recv_all(cfd, &act, 1)) break;
      if (act == 1) send_cmd("K BACK\n");
    } else if (type == 5 || type == 6 || type == 7 || type == 11 || type == 14 || type == 17) {
      // Empty 0-byte payload messages (expand/collapse/rotate/open_kb/reset_video)
    } else if (type == 8 || type == 10) {
      // GET_CLIPBOARD (1B) / SET_DISPLAY_POWER (1B)
      uint8_t b = 0;
      if (!recv_all(cfd, &b, 1)) break;
    } else if (type == 9) {
      // SET_CLIPBOARD: 8B seq + 1B paste + 4B len + bytes
      uint8_t hdr[13];
      if (!recv_all(cfd, hdr, sizeof(hdr))) break;
      uint64_t seq = read_be64(hdr);
      uint32_t len = read_be32(hdr + 9);
      if (!skip_bytes(len)) break;
      if (seq != 0 && major_ver >= 2) {
        // Send TYPE_ACK_CLIPBOARD (1) + 8B seq so client does not stall
        uint8_t ack[9];
        ack[0] = 1;
        write_be64(ack + 1, seq);
        send_all(cfd, ack, sizeof(ack));
      }
    } else if (type == 12) {
      // UHID_CREATE: v2 (2B id + 2B len + data), v3 (2B id + 2B vid + 2B pid + 1B nameLen + name + 2B len + data)
      if (major_ver >= 3) {
        uint8_t hdr[7];
        if (!recv_all(cfd, hdr, 7)) break;
        if (!skip_bytes(hdr[6])) break;
        uint8_t lb[2];
        if (!recv_all(cfd, lb, 2)) break;
        if (!skip_bytes(read_be16(lb))) break;
      } else {
        uint8_t hdr[4];
        if (!recv_all(cfd, hdr, 4)) break;
        if (!skip_bytes(read_be16(hdr + 2))) break;
      }
    } else if (type == 13) {
      // UHID_INPUT: 2B id + 2B len + data
      uint8_t hdr[4];
      if (!recv_all(cfd, hdr, 4)) break;
      if (!skip_bytes(read_be16(hdr + 2))) break;
    } else if (type == 15) {
      // UHID_DESTROY (v3): 2B id
      if (!skip_bytes(2)) break;
    } else if (type == 16) {
      // START_APP (v3): 1B len + name
      uint8_t l = 0;
      if (!recv_all(cfd, &l, 1)) break;
      if (!skip_bytes(l)) break;
    } else {
      break;
    }
  }

  if (cmd_fd >= 0) close(cmd_fd);
  g_stop.store(true);
}

int run_scrcpy_server(const ScrcpyOptions& opt) {
  std::fprintf(stderr,
               "[server] INFO: Device: [Lenovo] Legion Y700 Gen 4 TB322FC (Gugu-YARP Recovery)\n");

  // Match upstream scrcpy cleanup: unlink pushed jar in /data/local/tmp
  if (opt.cleanup) {
    const char* cp = std::getenv("CLASSPATH");
    if (cp != nullptr && std::strncmp(cp, "/data/local/tmp/", 16) == 0) {
      unlink(cp);
    }
  }

  if (opt.list_displays || opt.list_encoders) {
    int fw = 1904, fh = 3040;
    query_gugu_fb_size(fw, fh);
    if (opt.list_displays) {
      std::fprintf(stderr, "[server] INFO: List of displays:\n    --display-id=0    (%dx%d)\n",
                   fw, fh);
    }
    if (opt.list_encoders) {
      std::fprintf(stderr,
                   "[server] INFO: List of video encoders:\n"
                   "    --video-codec=h264 --video-encoder='gugu.h264.ipcm' (sw)\n");
    }
    return 0;
  }

  int fb_w = 1904, fb_h = 3040;
  query_gugu_fb_size(fb_w, fb_h);
  int enc_w = 0, enc_h = 0;
  compute_stream_size(fb_w, fb_h, opt.max_size, enc_w, enc_h);

  char sock_name[48];
  if (opt.scid == -1) {
    std::snprintf(sock_name, sizeof(sock_name), "scrcpy");
  } else {
    std::snprintf(sock_name, sizeof(sock_name), "scrcpy_%08x", static_cast<unsigned>(opt.scid));
  }

  const bool want_audio = (opt.major_ver >= 2) && opt.audio;
  int video_fd = -1;
  int audio_fd = -1;
  int control_fd = -1;

  if (opt.tunnel_forward) {
    int lfd = listen_abstract_socket(sock_name);
    if (lfd < 0) {
      std::fprintf(stderr, "[server] ERROR: Failed to listen on @%s\n", sock_name);
      return 1;
    }
    bool dummy = opt.send_dummy_byte;
    auto accept_one = [&]() -> int {
      struct pollfd pfd { lfd, POLLIN, 0 };
      if (poll(&pfd, 1, 10000) <= 0) return -1;
      int fd = accept(lfd, nullptr, nullptr);
      if (fd >= 0 && dummy) {
        uint8_t zero = 0;
        send_all(fd, &zero, 1);
        dummy = false;
      }
      return fd;
    };
    if (opt.video) video_fd = accept_one();
    if (want_audio) audio_fd = accept_one();
    if (opt.control) control_fd = accept_one();
    close(lfd);
  } else {
    if (opt.video) video_fd = connect_abstract_socket(sock_name);
    if (want_audio) audio_fd = connect_abstract_socket(sock_name);
    if (opt.control) control_fd = connect_abstract_socket(sock_name);
  }

  int first_fd = (video_fd >= 0) ? video_fd : ((audio_fd >= 0) ? audio_fd : control_fd);
  if (first_fd < 0 || (opt.video && video_fd < 0)) {
    std::fprintf(stderr, "[server] ERROR: Failed to open scrcpy socket @%s\n", sock_name);
    if (video_fd >= 0) close(video_fd);
    if (audio_fd >= 0) close(audio_fd);
    if (control_fd >= 0) close(control_fd);
    return 1;
  }

  // Send device metadata on first socket
  if (opt.send_device_meta) {
    if (opt.major_ver == 1) {
      uint8_t meta[68]{};
      std::snprintf(reinterpret_cast<char*>(meta), 64, "TB322FC (Gugu-YARP)");
      write_be16(meta + 64, static_cast<uint16_t>(enc_w));
      write_be16(meta + 66, static_cast<uint16_t>(enc_h));
      send_all(first_fd, meta, sizeof(meta));
    } else {
      uint8_t meta[64]{};
      std::snprintf(reinterpret_cast<char*>(meta), 64, "TB322FC (Gugu-YARP)");
      send_all(first_fd, meta, sizeof(meta));
    }
  }

  // Explicitly disable audio stream on v2/v3 (0x00000000 => SC_CODEC_ID_DISABLED_BY_DEVICE).
  // CRITICAL: Do NOT close(audio_fd) immediately! Over USB ADB reverse/forward mux, an
  // immediate close() sends CLSE racing the 4 zero bytes, causing PC scrcpy 2.4+
  // (LenovoPadTools / 紫罗兰工具箱 / official scrcpy) to see EOF ("connection error") and
  // exit with code 1 instead of continuing video + touch control! Keep audio_fd open until exit.
  if (audio_fd >= 0 && opt.send_codec_meta) {
    uint8_t disabled[4] = {0, 0, 0, 0};
    send_all(audio_fd, disabled, sizeof(disabled));
  }

  std::thread ctrl_thread;
  if (control_fd >= 0) {
    ctrl_thread = std::thread(run_control_loop, control_fd, opt.major_ver, fb_w, fb_h);
  }

  if (video_fd >= 0) {
    if (opt.major_ver >= 2 && opt.send_codec_meta) {
      uint8_t vmeta[12];
      write_be32(vmeta + 0, kCodecIdH264);
      write_be32(vmeta + 4, static_cast<uint32_t>(enc_w));
      write_be32(vmeta + 8, static_cast<uint32_t>(enc_h));
      if (!send_all(video_fd, vmeta, sizeof(vmeta))) {
        g_stop.store(true);
      }
    }

    auto sps_pps = make_h264_sps_pps(enc_w, enc_h);
    if (!g_stop.load() &&
        !send_scrcpy_packet(video_fd, sps_pps, 0, true, false, opt.send_frame_meta)) {
      g_stop.store(true);
    }

    // Retry connecting to GuguCast up to 12s so launching scrcpy right as Recovery boots
    // waits smoothly for gui2 display init instead of failing immediately.
    int cast_fd = connect_gugu_cast(kGuguCastPort, 12000);
    if (cast_fd >= 0) {
      char sub[64];
      std::snprintf(sub, sizeof(sub), "SUB_RGB %d %d\n", enc_w, enc_h);
      if (!send_all(cast_fd, sub, std::strlen(sub))) {
        close(cast_fd);
        cast_fd = -1;
      }
    }

    if (cast_fd >= 0) {
      std::vector<uint8_t> rgb(static_cast<size_t>(enc_w) * enc_h * 3);
      std::vector<uint8_t> nal;
      auto t0 = std::chrono::steady_clock::now();
      auto last_enc_tp = t0 - std::chrono::seconds(1);
      const int base_interval = (enc_w >= 720) ? 45 : 33;
      const int min_interval_ms = std::max(base_interval, 1000 / std::max(1, opt.max_fps));
      uint32_t frame_idx = 0;

      while (!g_stop.load()) {
        uint8_t hdr[28];
        if (!recv_all(cast_fd, hdr, sizeof(hdr), 1500)) {
          if (g_stop.load()) break;
          continue;
        }
        if (std::memcmp(hdr, "GRGB", 4) != 0) break;
        uint32_t rw = read_le32(hdr + 12);
        uint32_t rh = read_le32(hdr + 16);
        size_t need = static_cast<size_t>(rw) * rh * 3;
        if (rw != static_cast<uint32_t>(enc_w) || rh != static_cast<uint32_t>(enc_h)) break;
        if (!recv_all(cast_fd, rgb.data(), need, 3000)) break;

        auto now = std::chrono::steady_clock::now();
        if (frame_idx >= 2 &&
            std::chrono::duration_cast<std::chrono::milliseconds>(now - last_enc_tp).count() <
                min_interval_ms) {
          continue;
        }

        encode_rgb24_to_h264_ipcm(rgb.data(), enc_w, enc_h, frame_idx, nal);
        uint64_t pts_us = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(now - t0).count());
        if (!send_scrcpy_packet(video_fd, nal, pts_us, false, true, opt.send_frame_meta)) {
          break;
        }
        ++frame_idx;
        last_enc_tp = now;
      }
      close(cast_fd);
    } else {
      std::fprintf(stderr, "[server] ERROR: GuguCast service (127.0.0.1:%u) not reachable\n",
                   kGuguCastPort);
    }
  } else if (control_fd >= 0) {
    while (!g_stop.load()) usleep(100000);
  }

  g_stop.store(true);
  if (video_fd >= 0) { shutdown(video_fd, SHUT_RDWR); close(video_fd); }
  if (audio_fd >= 0) { shutdown(audio_fd, SHUT_RDWR); close(audio_fd); }
  if (control_fd >= 0) { shutdown(control_fd, SHUT_RDWR); close(control_fd); }
  if (ctrl_thread.joinable()) ctrl_thread.join();
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  signal(SIGPIPE, SIG_IGN);
  signal(SIGINT, on_signal);
  signal(SIGTERM, on_signal);

  // Locate com.genymobile.scrcpy.Server in argv (standard invocation:
  //   app_process [vm-opts] / com.genymobile.scrcpy.Server <ver> [key=value ...])
  int class_idx = -1;
  for (int i = 1; i < argc; ++i) {
    if (std::strstr(argv[i], "com.genymobile.scrcpy.Server") != nullptr) {
      class_idx = i;
      break;
    }
  }
  if (class_idx < 0) {
    std::fprintf(stderr,
                 "Gugu-YARP Recovery app_process shim: supports com.genymobile.scrcpy.Server\n");
    return 1;
  }

  ScrcpyOptions opt = parse_options(argc, argv, class_idx + 1);
  return run_scrcpy_server(opt);
}
