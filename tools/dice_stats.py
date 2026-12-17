#!/usr/bin/env python3
"""Statistics on dice rolls from rng_box.

Usage:
  dice_stats.py fetch <port> <out.txt>   send "D" (50,000 rolls through the Roll dice
                                         page's own roll function), save the dump
  dice_stats.py <file> [<file> ...]      analyse a dump, or a serial log with
                                         "[rng] dice a b c" lines (rolls made on the box)

Tests (each p-value is the chance of a result at least this far off if the dice are fair;
under fairness p is uniform on 0..1, so about 1 test in 20 lands under 0.05 by luck alone):
  faces       each face equally likely (chi-square, 5 df)
  positions   each die position on its own (die 1, die 2, ...)
  sum         total of the dice against the exact distribution (2 dice: 2..12 triangle)
  doubles     rolls with at least two dice matching, against the exact chance
  all same    rolls with every die the same (doubles for 2 dice, triples for 3)
  repeats     a die showing the same face as in the previous roll (expected 1/6)
  pairs       (previous face, next face) for each die position: 36 cells, 35 df
  runs        longest run of identical rolls, against what is expected
No dependencies beyond the Python standard library.
"""
import math
import os
import re
import select
import sys
import termios
import time
from collections import Counter
from itertools import product


def chi2_sf(x, k):
    """Upper tail of the chi-square distribution with k degrees of freedom."""
    if x <= 0:
        return 1.0
    # regularized upper incomplete gamma Q(k/2, x/2), series or continued fraction
    a, x2 = k / 2.0, x / 2.0
    if x2 < a + 1:
        term = s = 1.0 / a
        n = a
        for _ in range(10000):
            n += 1
            term *= x2 / n
            s += term
            if abs(term) < abs(s) * 1e-15:
                break
        return max(0.0, 1.0 - s * math.exp(-x2 + a * math.log(x2) - math.lgamma(a)))
    b = x2 + 1 - a
    c = 1e300
    d = 1 / b
    h = d
    for i in range(1, 10000):
        an = -i * (i - a)
        b += 2
        d = an * d + b
        d = 1 / d if abs(d) > 1e-300 else 1e300
        c = b + an / c if abs(c) > 1e-300 else b
        dl = d * c
        h *= dl
        if abs(dl - 1) < 1e-15:
            break
    return h * math.exp(-x2 + a * math.log(x2) - math.lgamma(a))


def binom_p(k, n, p):
    """Two-sided p-value for k successes in n, normal approximation with continuity."""
    mu, sd = n * p, math.sqrt(n * p * (1 - p))
    if sd == 0:
        return 1.0
    z = (abs(k - mu) - 0.5) / sd
    return math.erfc(max(z, 0) / math.sqrt(2))


def chi2(obs, exp):
    return sum((o - e) ** 2 / e for o, e in zip(obs, exp) if e > 0)


def fetch(port, out):
    fd = os.open(port, os.O_RDWR | os.O_NOCTTY)
    a = termios.tcgetattr(fd)
    a[0] = a[1] = a[3] = 0
    a[2] |= termios.CLOCAL | termios.CREAD
    a[4] = a[5] = termios.B115200
    termios.tcsetattr(fd, termios.TCSANOW, a)
    time.sleep(0.5)
    termios.tcflush(fd, termios.TCIFLUSH)
    os.write(fd, b"D")
    buf, t0 = b"", time.time()
    while b"\nEND" not in buf and time.time() - t0 < 600:
        r, _, _ = select.select([fd], [], [], 0.5)
        if r:
            buf += os.read(fd, 65536)
    text = buf.decode(errors="replace")
    i = text.index("DICE ")
    j = text.index("\nEND", i)
    open(out, "w").write(text[i:j + 4] + "\n")
    print(f"saved {out} in {time.time() - t0:.0f} s")


def load(paths):
    rolls = []
    for p in paths:
        text = open(p).read()
        m = re.search(r"DICE (\d+) (\d+)\n(.*?)\nEND", text, re.S)
        if m:
            n = int(m.group(1))
            digits = "".join(m.group(3).split())
            rolls += [tuple(int(c) for c in digits[i:i + n]) for i in range(0, len(digits), n)]
        for m in re.finditer(r"\[rng\] dice((?: \d)+)", text):
            rolls.append(tuple(int(x) for x in m.group(1).split()))
    return rolls


def exact_sum_dist(n):
    c = Counter(sum(t) for t in product(range(1, 7), repeat=n))
    tot = 6 ** n
    return {s: c[s] / tot for s in range(n, 6 * n + 1)}


def line(name, detail, p):
    flag = "  <-- low" if p < 0.001 else ""
    print(f"  {name:<11} {detail:<52} p = {p:.3f}{flag}")


def analyse(rolls):
    n_set = Counter(len(r) for r in rolls)
    for n, cnt in sorted(n_set.items()):
        rs = [r for r in rolls if len(r) == n]
        if len(rs) < 30:
            print(f"\n{n} dice: only {len(rs)} rolls, too few to test")
            continue
        N = len(rs)
        print(f"\n{n} dice, {N:,} rolls ({N * n:,} dice)")
        faces = Counter(d for r in rs for d in r)
        obs = [faces[f] for f in range(1, 7)]
        e = N * n / 6
        line("faces", " ".join(f"{f}:{o / (N * n) * 100:.2f}%" for f, o in zip(range(1, 7), obs)),
             chi2_sf(chi2(obs, [e] * 6), 5))
        if n > 1:
            for i in range(n):
                o = [sum(1 for r in rs if r[i] == f) for f in range(1, 7)]
                line(f"die {i + 1}", "faces equally likely", chi2_sf(chi2(o, [N / 6] * 6), 5))
            dist = exact_sum_dist(n)
            sums = Counter(sum(r) for r in rs)
            keys = [s for s in dist if dist[s] * N >= 5]  # pool tiny tails
            o = [sums[s] for s in keys]
            ex = [dist[s] * N for s in keys]
            rest_o = N - sum(o)
            rest_e = N - sum(ex)
            if rest_e > 0:
                o.append(rest_o)
                ex.append(rest_e)
            line("sum", f"{len(keys)} totals vs exact distribution", chi2_sf(chi2(o, ex), len(o) - 1))
            p_alldiff = math.perm(6, n) / 6 ** n if n <= 6 else 0
            k = sum(1 for r in rs if len(set(r)) < n)
            line("doubles", f"any two match: {k / N * 100:.2f}% (expected {(1 - p_alldiff) * 100:.2f}%)",
                 binom_p(k, N, 1 - p_alldiff))
            p_same = 6 / 6 ** n
            k = sum(1 for r in rs if len(set(r)) == 1)
            name = "all same" if n > 2 else "doubles"
            if n > 2 or True:
                line(name if n > 2 else "same pair", f"all {n} match: {k / N * 100:.3f}% (expected {p_same * 100:.3f}%)",
                     binom_p(k, N, p_same))
        # serial tests, per die position
        rep = sum(1 for a, b in zip(rs, rs[1:]) for i in range(n) if a[i] == b[i])
        tot = (N - 1) * n
        line("repeats", f"same face as last roll: {rep / tot * 100:.2f}% (expected 16.67%)", binom_p(rep, tot, 1 / 6))
        k = sum(1 for a, b in zip(rs, rs[1:]) if a == b)
        line("whole roll", f"same roll twice in a row: {k:,} (expected {(N - 1) / 6 ** n:,.1f})",
             binom_p(k, N - 1, 1 / 6 ** n))
        pc = Counter((a[i], b[i]) for a, b in zip(rs, rs[1:]) for i in range(n))
        o = [pc[(x, y)] for x in range(1, 7) for y in range(1, 7)]
        line("pairs", "(this roll, next roll) per die, 36 cells", chi2_sf(chi2(o, [tot / 36] * 36), 35))
        longest, cur = 1, 1
        for a, b in zip(rs, rs[1:]):
            cur = cur + 1 if a == b else 1
            longest = max(longest, cur)
        q = 1 / 6 ** n
        expected = math.log(N * (1 - q)) / math.log(1 / q) + 1 if N > 1 else 1  # approx.
        print(f"  {'runs':<11} longest run of the same roll: {longest} (typical about {expected:.1f})")


if __name__ == "__main__":
    if len(sys.argv) >= 2 and sys.argv[1] == "fetch":
        fetch(sys.argv[2], sys.argv[3])
    else:
        rolls = load(sys.argv[1:])
        print(f"{len(rolls):,} rolls loaded")
        analyse(rolls)
