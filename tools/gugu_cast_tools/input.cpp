// Gugu-YARP Recovery Native /system/bin/input
// Supports standard Android `input tap`, `input swipe`, `input motionevent`,
// and `input keyevent` commands, routing directly into GuguCast (127.0.0.1:27183).

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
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

int open_cmd_socket() {
  int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return -1;
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(kGuguCastPort);
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
    close(fd);
    return -1;
  }
  const char* init = "CMD\n";
  if (!send_all(fd, init, std::strlen(init))) {
    close(fd);
    return -1;
  }
  return fd;
}

void send_line(int fd, const std::string& line) {
  send_all(fd, line.data(), line.size());
}

}  // namespace

int main(int argc, char** argv) {
  std::vector<std::string> args;
  for (int i = 1; i < argc; ++i) args.emplace_back(argv[i]);

  size_t idx = 0;
  // Skip optional source or display flags (e.g. `touchscreen`, `-d 0`)
  while (idx < args.size()) {
    const std::string& a = args[idx];
    if (a == "-d" && idx + 1 < args.size()) {
      idx += 2;
    } else if (a == "touchscreen" || a == "keyboard" || a == "dpad" || a == "mouse" ||
               a == "stylus" || a == "trackball" || a == "touchnavigation") {
      ++idx;
    } else {
      break;
    }
  }

  if (idx >= args.size()) {
    std::fprintf(stderr,
                 "usage: input [source] <tap x y | swipe x1 y1 x2 y2 [ms] | "
                 "motionevent DOWN|MOVE|UP x y | keyevent CODE>\n");
    return 1;
  }

  const std::string& cmd = args[idx++];
  int fd = open_cmd_socket();
  if (fd < 0) {
    std::fprintf(stderr, "input: cannot connect to GuguCast (127.0.0.1:%u)\n", kGuguCastPort);
    return 1;
  }

  int rc = 0;
  char line[96];
  if (cmd == "tap" && idx + 1 < args.size()) {
    int x = static_cast<int>(std::atof(args[idx].c_str()));
    int y = static_cast<int>(std::atof(args[idx + 1].c_str()));
    std::snprintf(line, sizeof(line), "D %d %d\n", x, y);
    send_line(fd, line);
    usleep(35000);
    std::snprintf(line, sizeof(line), "U %d %d\n", x, y);
    send_line(fd, line);
  } else if (cmd == "swipe" && idx + 3 < args.size()) {
    int x1 = static_cast<int>(std::atof(args[idx].c_str()));
    int y1 = static_cast<int>(std::atof(args[idx + 1].c_str()));
    int x2 = static_cast<int>(std::atof(args[idx + 2].c_str()));
    int y2 = static_cast<int>(std::atof(args[idx + 3].c_str()));
    int dur_ms = (idx + 4 < args.size()) ? std::clamp(std::atoi(args[idx + 4].c_str()), 30, 5000) : 250;
    int steps = std::clamp(dur_ms / 16, 4, 24);
    int step_us = (dur_ms * 1000) / steps;
    std::snprintf(line, sizeof(line), "D %d %d\n", x1, y1);
    send_line(fd, line);
    for (int s = 1; s <= steps; ++s) {
      usleep(static_cast<useconds_t>(step_us));
      int cx = x1 + (x2 - x1) * s / steps;
      int cy = y1 + (y2 - y1) * s / steps;
      std::snprintf(line, sizeof(line), "M %d %d\n", cx, cy);
      send_line(fd, line);
    }
    usleep(12000);
    std::snprintf(line, sizeof(line), "U %d %d\n", x2, y2);
    send_line(fd, line);
  } else if (cmd == "motionevent" && idx + 2 < args.size()) {
    const std::string& act = args[idx];
    int x = static_cast<int>(std::atof(args[idx + 1].c_str()));
    int y = static_cast<int>(std::atof(args[idx + 2].c_str()));
    char ch = 0;
    if (act == "DOWN") ch = 'D';
    else if (act == "MOVE") ch = 'M';
    else if (act == "UP" || act == "CANCEL") ch = 'U';
    if (ch != 0) {
      std::snprintf(line, sizeof(line), "%c %d %d\n", ch, x, y);
      send_line(fd, line);
    } else {
      rc = 1;
    }
  } else if (cmd == "keyevent" && idx < args.size()) {
    if (args[idx] == "--longpress" && idx + 1 < args.size()) ++idx;
    const std::string& k = args[idx];
    if (k == "4" || k == "KEYCODE_BACK" || k == "BACK") {
      send_line(fd, "K BACK\n");
    } else if (k == "3" || k == "KEYCODE_HOME" || k == "HOME") {
      send_line(fd, "K HOME\n");
    } else if (k == "26" || k == "KEYCODE_POWER" || k == "POWER" || k == "224" || k == "KEYCODE_WAKEUP") {
      send_line(fd, "K POWER\n");
    }
  } else {
    std::fprintf(stderr, "input: unsupported command '%s'\n", cmd.c_str());
    rc = 1;
  }

  send_line(fd, "QUIT\n");
  close(fd);
  return rc;
}
