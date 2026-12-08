#!/usr/bin/env python3
"""Fetch the frame on the panel from rng_box over USB serial and save it as a PNG.

Usage: screenshot.py <port> <out.png> [events]
events: optional string of injected inputs sent first, one char each with a pause:
  r = dial right (CW), l = left (CCW), k = click, h = hold, b = Back, g = Generate
"""
import os, sys, time, termios, select, struct, zlib


def write_png(path, w, h, rows):
    """rows: list of h byte strings, 1 bit per pixel, MSB first, 1 = white."""
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    raw = b"".join(b"\x00" + r for r in rows)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 1, 0, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
    open(path, "wb").write(png)


def rot180(row):
    return bytes(int(f"{b:08b}"[::-1], 2) for b in reversed(row))

port, out = sys.argv[1], sys.argv[2]
events = sys.argv[3] if len(sys.argv) > 3 else ""
fd = os.open(port, os.O_RDWR | os.O_NOCTTY)
a = termios.tcgetattr(fd); a[0] = a[1] = a[3] = 0; a[2] |= termios.CLOCAL | termios.CREAD
a[4] = a[5] = termios.B115200; termios.tcsetattr(fd, termios.TCSANOW, a)
time.sleep(0.3)
termios.tcflush(fd, termios.TCIFLUSH)
for ch in events:
    os.write(fd, ch.encode())
    time.sleep(1.2)  # one e-paper update per event
os.write(fd, b"s")
buf, end = b"", time.time() + 10
while time.time() < end and b"END" not in buf:
    r, _, _ = select.select([fd], [], [], 0.5)
    if r:
        buf += os.read(fd, 65536)
text = buf.decode(errors="replace").replace("\r", "")
lines = text.split("SCREEN 400 300\n", 1)[1].split("\n")[:300]
rows = [bytes.fromhex(l) for l in lines]
rows = [rot180(r) for r in reversed(rows)]  # canvas rotation 2: the raw buffer is upside down
write_png(out, 400, 300, rows)
print("saved", out)
