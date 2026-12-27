#ifndef GUI2_BACKEND_GUGU_ADB_CAST_H
#define GUI2_BACKEND_GUGU_ADB_CAST_H

#include <cstdint>

namespace gui2_backend {

// Lightweight loopback-only (127.0.0.1:27183) ADB screen mirroring & remote touch server.
// Enabled by default on Recovery boot; reachable ONLY over USB via:
//   adb forward tcp:27183 tcp:27183
// Zero CPU overhead when no PC viewer is connected.
void gugu_adb_cast_start(int fb_width, int fb_height);
void gugu_adb_cast_stop();
void gugu_adb_cast_submit_bgra(const uint8_t* bgra, int width, int height);

}  // namespace gui2_backend

#endif
