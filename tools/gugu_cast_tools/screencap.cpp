// Gugu-YARP Recovery Native /system/bin/screencap
// Compatible with `adb exec-out screencap -p`, `adb shell screencap -p /tmp/s.png`,
// and raw AOSP v2 screencap (`screencap [file]`) used by Android toolboxes.

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <zlib.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

constexpr uint16_t kGuguCastPort = 27183;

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

bool recv_all(int fd, void* buf, size_t len) {
  auto* p = static_cast<uint8_t*>(buf);
  while (len > 0) {
    struct pollfd pfd { fd, POLLIN, 0 };
    if (poll(&pfd, 1, 5000) <= 0) return false;
    ssize_t n = recv(fd, p, len, 0);
    if (n <= 0) return false;
    p += n;
    len -= static_cast<size_t>(n);
  }
  return true;
}

uint32_t read_le32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

void write_le32(uint8_t* p, uint32_t v) {
  p[0] = static_cast<uint8_t>(v & 0xFF);
  p[1] = static_cast<uint8_t>((v >> 8) & 0xFF);
  p[2] = static_cast<uint8_t>((v >> 16) & 0xFF);
  p[3] = static_cast<uint8_t>((v >> 24) & 0xFF);
}

void write_be32(uint8_t* p, uint32_t v) {
  p[0] = static_cast<uint8_t>((v >> 24) & 0xFF);
  p[1] = static_cast<uint8_t>((v >> 16) & 0xFF);
  p[2] = static_cast<uint8_t>((v >> 8) & 0xFF);
  p[3] = static_cast<uint8_t>(v & 0xFF);
}

bool write_png_chunk(FILE* fp, const char type[4], const uint8_t* data, uint32_t len) {
  uint8_t len_be[4];
  write_be32(len_be, len);
  if (std::fwrite(len_be, 1, 4, fp) != 4) return false;
  if (std::fwrite(type, 1, 4, fp) != 4) return false;
  if (len > 0 && std::fwrite(data, 1, len, fp) != len) return false;
  uLong crc = crc32(0L, Z_NULL, 0);
  crc = crc32(crc, reinterpret_cast<const Bytef*>(type), 4);
  if (len > 0) crc = crc32(crc, data, len);
  uint8_t crc_be[4];
  write_be32(crc_be, static_cast<uint32_t>(crc));
  return std::fwrite(crc_be, 1, 4, fp) == 4;
}

bool write_png_from_bgra(FILE* fp, const uint8_t* bgra, uint32_t w, uint32_t h) {
  static constexpr uint8_t kSig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
  if (std::fwrite(kSig, 1, 8, fp) != 8) return false;

  uint8_t ihdr[13];
  write_be32(ihdr + 0, w);
  write_be32(ihdr + 4, h);
  ihdr[8] = 8;  // bit depth
  ihdr[9] = 2;  // color type: Truecolor RGB
  ihdr[10] = 0;
  ihdr[11] = 0;
  ihdr[12] = 0;
  if (!write_png_chunk(fp, "IHDR", ihdr, sizeof(ihdr))) return false;

  const size_t row_bytes = 1 + static_cast<size_t>(w) * 3;
  std::vector<uint8_t> raw(row_bytes * h);
  for (uint32_t y = 0; y < h; ++y) {
    const uint8_t* src = bgra + static_cast<size_t>(y) * w * 4;
    uint8_t* dst = raw.data() + static_cast<size_t>(y) * row_bytes;
    dst[0] = 0;  // filter None
    for (uint32_t x = 0; x < w; ++x) {
      dst[1 + x * 3 + 0] = src[x * 4 + 2];
      dst[1 + x * 3 + 1] = src[x * 4 + 1];
      dst[1 + x * 3 + 2] = src[x * 4 + 0];
    }
  }

  uLongf bound = compressBound(static_cast<uLong>(raw.size()));
  std::vector<uint8_t> idat(bound);
  uLongf zlen = bound;
  if (compress2(idat.data(), &zlen, raw.data(), static_cast<uLong>(raw.size()), 1) != Z_OK) {
    return false;
  }
  if (!write_png_chunk(fp, "IDAT", idat.data(), static_cast<uint32_t>(zlen))) return false;
  return write_png_chunk(fp, "IEND", nullptr, 0);
}

bool write_raw_aosp_from_bgra(FILE* fp, const uint8_t* bgra, uint32_t w, uint32_t h) {
  uint8_t hdr[16];
  write_le32(hdr + 0, w);
  write_le32(hdr + 4, h);
  write_le32(hdr + 8, 1);  // PIXEL_FORMAT_RGBA_8888
  write_le32(hdr + 12, 0); // colorspace unknown/sRGB
  if (std::fwrite(hdr, 1, sizeof(hdr), fp) != sizeof(hdr)) return false;

  std::vector<uint8_t> row(static_cast<size_t>(w) * 4);
  for (uint32_t y = 0; y < h; ++y) {
    const uint8_t* src = bgra + static_cast<size_t>(y) * w * 4;
    for (uint32_t x = 0; x < w; ++x) {
      row[x * 4 + 0] = src[x * 4 + 2];
      row[x * 4 + 1] = src[x * 4 + 1];
      row[x * 4 + 2] = src[x * 4 + 0];
      row[x * 4 + 3] = 255;
    }
    if (std::fwrite(row.data(), 1, row.size(), fp) != row.size()) return false;
  }
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  bool as_png = false;
  std::string out_path;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    if (a == "-p") {
      as_png = true;
    } else if (a == "-d" && i + 1 < argc) {
      ++i;  // ignore display id
    } else if (a == "-h" || a == "--help") {
      std::fprintf(stderr, "usage: screencap [-p] [-d display-id] [FILENAME]\n");
      return 0;
    } else if (!a.empty() && a[0] != '-') {
      out_path = a;
      if (out_path.size() >= 4 && out_path.substr(out_path.size() - 4) == ".png") as_png = true;
    }
  }

  int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return 1;
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(kGuguCastPort);
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
    std::fprintf(stderr, "screencap: cannot connect to GuguCast (127.0.0.1:%u)\n", kGuguCastPort);
    close(fd);
    return 1;
  }

  const char* req = "SNAP_RAW\n";
  if (!send_all(fd, req, std::strlen(req))) {
    close(fd);
    return 1;
  }

  uint8_t hdr[12];
  if (!recv_all(fd, hdr, sizeof(hdr)) || std::memcmp(hdr, "GSNR", 4) != 0) {
    std::fprintf(stderr, "screencap: failed to capture recovery framebuffer\n");
    close(fd);
    return 1;
  }
  uint32_t w = read_le32(hdr + 4);
  uint32_t h = read_le32(hdr + 8);
  if (w == 0 || h == 0 || w > 8192 || h > 8192) {
    close(fd);
    return 1;
  }
  std::vector<uint8_t> bgra(static_cast<size_t>(w) * h * 4);
  bool ok = recv_all(fd, bgra.data(), bgra.size());
  close(fd);
  if (!ok) return 1;

  FILE* fp = stdout;
  if (!out_path.empty()) {
    fp = std::fopen(out_path.c_str(), "wb");
    if (fp == nullptr) {
      std::fprintf(stderr, "screencap: cannot open %s\n", out_path.c_str());
      return 1;
    }
  }

  bool wrote = as_png ? write_png_from_bgra(fp, bgra.data(), w, h)
                      : write_raw_aosp_from_bgra(fp, bgra.data(), w, h);
  if (!out_path.empty()) {
    std::fclose(fp);
  } else {
    std::fflush(fp);
  }
  return wrote ? 0 : 1;
}
