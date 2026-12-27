#!/usr/bin/env python3
"""
Gugu-YARP PC Companion — Zero-Dependency ADB Screen Mirroring & Remote Touch Viewer
Usage:
    python gugu_cast_pc.py [--port 27183] [--serial <adb_serial>]

Controls:
  - Left-click & drag : Touch / Swipe on Y700 Recovery screen in real time
  - Right-click / Esc : Back button
  - Middle-click / H  : Home button
  - S                 : Save live screenshot (.ppm)
"""

import argparse
import queue
import socket
import struct
import subprocess
import sys
import threading
import time
import tkinter as tk
import zlib


def recv_exact(sock: socket.socket, n: int) -> bytes:
    buf = bytearray()
    while len(buf) < n:
        chunk = sock.recv(n - len(buf))
        if not chunk:
            raise ConnectionError("Gugu-YARP cast stream closed")
        buf.extend(chunk)
    return bytes(buf)


def setup_adb_forward(port: int, serial: str | None) -> None:
    cmd = ["adb"]
    if serial:
        cmd += ["-s", serial]
    cmd += ["forward", f"tcp:{port}", "tcp:27183"]
    print(f"[GuguCast] Running: {' '.join(cmd)}")
    subprocess.run(cmd, check=True)


def main() -> int:
    ap = argparse.ArgumentParser(description="Gugu-YARP Recovery ADB Screen Cast & Remote Control")
    ap.add_argument("--port", type=int, default=27183, help="Local forwarded TCP port")
    ap.add_argument("--serial", default=None, help="Optional ADB device serial")
    ap.add_argument("--no-forward", action="store_true", help="Skip adb forward")
    args = ap.parse_args()

    if not args.no_forward:
        try:
            setup_adb_forward(args.port, args.serial)
        except Exception as e:
            print(f"[ERROR] adb forward failed: {e}", file=sys.stderr)
            return 1

    sock = socket.create_connection(("127.0.0.1", args.port), timeout=5.0)
    sock.settimeout(None)
    print(f"[GuguCast] Connected to Gugu-YARP Recovery on 127.0.0.1:{args.port}")

    frame_q: queue.Queue = queue.Queue(maxsize=2)
    stop_ev = threading.Event()
    state = {"fb_w": 1904, "fb_h": 3040, "out_w": 476, "out_h": 760, "last_ppm": b""}

    def send_cmd(cmd: str) -> None:
        try:
            sock.sendall((cmd + "\n").encode("ascii"))
        except Exception:
            pass

    def reader_thread() -> None:
        try:
            while not stop_ev.is_set():
                hdr = recv_exact(sock, 24)
                if hdr[:4] != b"GCST":
                    raise ValueError("Invalid GuguCast frame header")
                fb_w, fb_h, out_w, out_h, zlen = struct.unpack("<5I", hdr[4:24])
                zdata = recv_exact(sock, zlen)
                rgb = zlib.decompress(zdata)
                ppm = f"P6\n{out_w} {out_h}\n255\n".encode("ascii") + rgb
                state["fb_w"], state["fb_h"] = fb_w, fb_h
                state["out_w"], state["out_h"] = out_w, out_h
                state["last_ppm"] = ppm
                if frame_q.full():
                    try:
                        frame_q.get_nowait()
                    except queue.Empty:
                        pass
                frame_q.put_nowait((out_w, out_h, ppm))
        except Exception as e:
            if not stop_ev.is_set():
                print(f"[GuguCast] Stream ended: {e}")
            stop_ev.set()

    threading.Thread(target=reader_thread, daemon=True).start()

    root = tk.Tk()
    root.title("Gugu-YARP Recovery ADB 投屏与远程操控 (TB322FC)")
    root.configure(bg="#000000")

    label = tk.Label(root, bg="#000000", bd=0, highlightthickness=0)
    label.pack()

    def to_dev_xy(ev) -> tuple[int, int]:
        dx = int(ev.x * state["fb_w"] / max(1, state["out_w"]))
        dy = int(ev.y * state["fb_h"] / max(1, state["out_h"]))
        return max(0, min(state["fb_w"] - 1, dx)), max(0, min(state["fb_h"] - 1, dy))

    label.bind("<ButtonPress-1>", lambda e: send_cmd(f"D {to_dev_xy(e)[0]} {to_dev_xy(e)[1]}"))
    label.bind("<B1-Motion>", lambda e: send_cmd(f"M {to_dev_xy(e)[0]} {to_dev_xy(e)[1]}"))
    label.bind("<ButtonRelease-1>", lambda e: send_cmd(f"U {to_dev_xy(e)[0]} {to_dev_xy(e)[1]}"))
    label.bind("<ButtonPress-3>", lambda e: send_cmd("K BACK"))
    label.bind("<ButtonPress-2>", lambda e: send_cmd("K HOME"))
    root.bind("<Escape>", lambda e: send_cmd("K BACK"))
    root.bind("<Home>", lambda e: send_cmd("K HOME"))
    root.bind("h", lambda e: send_cmd("K HOME"))

    def save_shot(_e=None) -> None:
        if state["last_ppm"]:
            fname = f"GuguCast_{time.strftime('%Y%m%d_%H%M%S')}.ppm"
            with open(fname, "wb") as f:
                f.write(state["last_ppm"])
            print(f"[GuguCast] Saved screenshot -> {fname}")

    root.bind("s", save_shot)
    photo_ref = [None]

    def poll_ui() -> None:
        if stop_ev.is_set():
            root.destroy()
            return
        try:
            _w, _h, ppm = frame_q.get_nowait()
            img = tk.PhotoImage(data=ppm, format="PPM")
            photo_ref[0] = img
            label.configure(image=img)
        except queue.Empty:
            pass
        root.after(15, poll_ui)

    root.protocol("WM_DELETE_WINDOW", lambda: (stop_ev.set(), root.destroy()))
    root.after(15, poll_ui)
    root.mainloop()
    stop_ev.set()
    try:
        sock.close()
    except Exception:
        pass
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
