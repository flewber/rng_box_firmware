"""Capture TRNG output from trng_bench and run a quick bias and runs check (T020).

Python standard library only. Run with python3 -I.

  python3 -I tools/trng_check.py capture <port> <blocks> <out.bin>
      Sends "b <blocks>" to trng_bench and saves the raw bytes (24 per block,
      EHR_DATA0..5 little-endian). 43691 blocks is about 1 MB.
  python3 -I tools/trng_check.py check <file.bin>
      Prints the tests below with a z score or p-value and an overall verdict.

This is a smoke test for gross faults (a stuck bit, a bias, a broken source),
not a certification. A full suite (NIST SP 800-22, dieharder) needs far more
data. Thresholds are loose on purpose: with about 200 statistics computed, a
few with |z| > 3 are expected by chance; |z| > 5 is a real problem.
"""
import math
import os
import re
import select
import sys
import termios
import time
from collections import Counter

BLOCK = 24  # bytes per TRNG block (192 bits)


def capture(port, blocks, out_path):
    fd = os.open(port, os.O_RDWR | os.O_NOCTTY)
    a = termios.tcgetattr(fd)
    a[0] = a[1] = a[3] = 0
    a[2] |= termios.CLOCAL | termios.CREAD
    a[4] = a[5] = termios.B115200
    termios.tcsetattr(fd, termios.TCSANOW, a)
    time.sleep(1.0)
    termios.tcflush(fd, termios.TCIFLUSH)
    os.write(fd, b"b %d\n" % blocks)
    buf = b""
    deadline = time.time() + 30 + blocks * 0.05  # generous: about 2 ms per block expected
    header = None
    while time.time() < deadline:
        r, _, _ = select.select([fd], [], [], 0.5)
        if r:
            buf += os.read(fd, 65536)
        if header is None:
            m = re.search(rb"BIN (\d+)\n", buf)
            if m:
                header = int(m.group(1))
                buf = buf[m.end():]
        if header is not None and len(buf) >= header and b"\nEND" in buf[header:] and buf.endswith(b"\n"):
            break
    os.close(fd)
    if header is None or len(buf) < header:
        sys.exit("capture failed: got %d bytes, header %r" % (len(buf), header))
    data, trailer = buf[:header], buf[header:].decode(errors="replace").strip()
    with open(out_path, "wb") as f:
        f.write(data)
    print("saved %d bytes to %s" % (len(data), out_path))
    print(trailer)


def p_from_z(z):
    return math.erfc(abs(z) / math.sqrt(2))


def chi2_z(chi2, df):
    # Wilson-Hilferty: chi-square with df degrees of freedom to a standard normal z.
    return ((chi2 / df) ** (1 / 3) - (1 - 2 / (9 * df))) / math.sqrt(2 / (9 * df))


def check(path):
    data = open(path, "rb").read()
    n_bytes = len(data) - len(data) % BLOCK
    data = data[:n_bytes]
    n = n_bytes * 8
    if n_bytes < BLOCK * 100:
        sys.exit("need at least 100 blocks")
    print("%s: %d bytes, %d blocks, %d bits" % (path, n_bytes, n_bytes // BLOCK, n))
    worst = []

    def report(name, z, extra=""):
        worst.append((abs(z), name))
        print("  %-38s z %+7.2f  p %.4f  %s" % (name, z, p_from_z(z), extra))

    # 1. Monobit: fraction of ones.
    big = int.from_bytes(data, "big")
    ones = big.bit_count()
    report("monobit (ones fraction %.6f)" % (ones / n), (ones - n / 2) / math.sqrt(n / 4))

    # 2. Runs (NIST SP 800-22 section 2.3): number of runs given the ones fraction.
    #    Bit order: bytes in file order, most significant bit first.
    pi = ones / n
    transitions = ((big ^ (big >> 1)) & ((1 << (n - 1)) - 1)).bit_count()
    runs = transitions + 1
    expect = 2 * n * pi * (1 - pi)
    report("runs (%d)" % runs, (runs - expect) / (2 * math.sqrt(2 * n) * pi * (1 - pi)))

    # 3. Longest run of identical bits, against the expected about log2(n).
    s = bin(big)[2:].zfill(n)
    longest = max(len(m) for m in re.findall(r"0+|1+", s))
    print("  %-38s %d (expected about %.1f; over %.0f is suspicious)" % (
        "longest run", longest, math.log2(n), math.log2(n) + 8))
    if longest > math.log2(n) + 8:
        worst.append((99, "longest run"))

    # 4. Byte frequencies: chi-square over 256 values.
    hist = Counter(data)
    e = n_bytes / 256
    chi2 = sum((hist.get(v, 0) - e) ** 2 / e for v in range(256))
    report("byte chi-square (%.1f, df 255)" % chi2, chi2_z(chi2, 255))

    # 5. Lag-1 byte correlation (Pearson), catches slow drifts between samples.
    m = sum(data) / n_bytes
    var = sum((b - m) ** 2 for b in data) / n_bytes
    cov = sum((data[i] - m) * (data[i + 1] - m) for i in range(n_bytes - 1)) / (n_bytes - 1)
    r = cov / var
    report("byte lag-1 correlation (%+.5f)" % r, r * math.sqrt(n_bytes))

    # 6. Each of the 192 bit positions in a block (EHR_DATA0 bit 0 .. EHR_DATA5 bit 31):
    #    a stuck or biased register bit shows up here.
    blocks = n_bytes // BLOCK
    pos_z = []
    for off in range(BLOCK):
        h = Counter(data[off::BLOCK])
        for bit in range(8):
            c = sum(cnt for v, cnt in h.items() if v >> bit & 1)
            pos_z.append(((c - blocks / 2) / math.sqrt(blocks / 4), off // 4, (off % 4) * 8 + bit))
    zmax, word, bit = max(pos_z, key=lambda t: abs(t[0]))
    report("worst of 192 bit positions (w%d b%d)" % (word, bit), zmax, "(Bonferroni: |z| < 3.9 ok)")

    # Verdict.
    big_z = max(worst)
    print()
    if big_z[0] >= 99:
        print("FAIL: %s" % big_z[1])
        return 1
    if big_z[0] > 5:
        print("FAIL: %s |z| = %.2f" % (big_z[1], big_z[0]))
        return 1
    if big_z[0] > 4:
        print("SUSPECT: %s |z| = %.2f; capture again and rerun" % (big_z[1], big_z[0]))
        return 2
    print("PASS: largest |z| = %.2f (%s)" % big_z)
    return 0


if __name__ == "__main__":
    if len(sys.argv) == 5 and sys.argv[1] == "capture":
        capture(sys.argv[2], int(sys.argv[3]), sys.argv[4])
    elif len(sys.argv) == 3 and sys.argv[1] == "check":
        sys.exit(check(sys.argv[2]))
    else:
        sys.exit(__doc__)
