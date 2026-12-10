#!/usr/bin/env python3
"""Fetch the battery test log (T026) from rng_box over USB serial and plot it.

usage: tools/battery_log.py <port> <out_prefix>
Writes <out_prefix>.csv (the raw log plus hours since the log started and since the
current state started) and <out_prefix>.svg: Vbat and VSYS against time, charging
spans shaded, and below it each discharge and each charge as its own Vbat curve.
Times are RTC seconds, or seconds since boot with the power sink fitted, so the clock can
jump: a step that is negative or over 6 h counts as one sample period (60 s).
Standard library only. The box sends nothing unless asked: this sends "B" once.
"""
import os, sys, time, termios, select, fcntl, struct

port, prefix = sys.argv[1], sys.argv[2]
fd = os.open(port, os.O_RDWR | os.O_NOCTTY)
a = termios.tcgetattr(fd); a[0] = a[1] = a[3] = 0; a[2] |= termios.CLOCAL | termios.CREAD
a[4] = a[5] = termios.B115200; termios.tcsetattr(fd, termios.TCSANOW, a)
fcntl.ioctl(fd, termios.TIOCMBIS, struct.pack('I', termios.TIOCM_DTR))
time.sleep(1.0)
os.write(fd, b'B')
buf, end = b'', time.time() + 120
while time.time() < end and b'\nEND' not in buf:
    r, _, _ = select.select([fd], [], [], 0.2)
    if r: buf += os.read(fd, 65536)
text = buf.decode(errors='replace')
lines = text[text.index('BATLOG'):].splitlines()
hdr, rows = lines[1].split(','), []
for ln in lines[2:]:
    if ln.startswith('END'): break
    if ln.count(',') == len(hdr) - 1: rows.append(dict(zip(hdr, ln.split(','))))
print(len(rows), 'records')

# elapsed time, and runs of one state (a new run at every state change)
total, run_h, last, runs = 0.0, 0.0, None, []
for r in rows:
    t = int(r['unix'])
    if last is not None:
        dt = t - last
        dt = dt if 0 <= dt <= 6 * 3600 else 60
        total += dt / 3600; run_h += dt / 3600
    last = t
    if not runs or runs[-1][0] != r['state']:
        runs.append((r['state'], [])); run_h = 0.0
    r['hours'], r['run_hours'] = f'{total:.4f}', f'{run_h:.4f}'
    runs[-1][1].append(r)
cols = hdr + ['hours', 'run_hours']
with open(prefix + '.csv', 'w') as f:
    f.write(','.join(cols) + '\n')
    for r in rows: f.write(','.join(r[k] for k in cols) + '\n')

W, H, M = 900, 300, 55
out = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H * 3}" font-family="sans-serif" font-size="12">',
       f'<rect width="{W}" height="{H * 3}" fill="white"/>']

def panel(y0, title, series, hmax, vlo, vhi, shade=()):
    sx = lambda h: M + (W - 2 * M) * h / (hmax or 1)
    sy = lambda mv: y0 + H - 30 - (H - 60) * (mv / 1000 - vlo) / (vhi - vlo)
    out.append(f'<text x="{M}" y="{y0 + 18}" font-weight="bold">{title}</text>')
    for h0, h1 in shade:
        out.append(f'<rect x="{sx(h0):.1f}" y="{y0 + 30}" width="{max(sx(h1) - sx(h0), 1):.1f}" height="{H - 60}" fill="#fdf2d0"/>')
    v = vlo
    while v <= vhi + 1e-9:
        out.append(f'<line x1="{M}" x2="{W - M}" y1="{sy(v * 1000):.1f}" y2="{sy(v * 1000):.1f}" stroke="#ddd"/>'
                   f'<text x="{M - 8}" y="{sy(v * 1000) + 4:.1f}" text-anchor="end">{v:.1f} V</text>')
        v += 0.2 if vhi - vlo <= 1.6 else 0.5
    for k in range(6):
        h = (hmax or 1) * k / 5
        out.append(f'<text x="{sx(h):.1f}" y="{y0 + H - 12}" text-anchor="middle">{h:.1f} h</text>')
    for pts, col, name in series:
        if len(pts) < 2: continue
        d = ' '.join(f'{sx(h):.1f},{sy(mv):.1f}' for h, mv in pts)
        out.append(f'<polyline points="{d}" fill="none" stroke="{col}" stroke-width="1.5"/>')
    lx = W - M
    for _, col, name in reversed(series[:6]):
        out.append(f'<text x="{lx}" y="{y0 + 18}" text-anchor="end" fill="{col}">{name}</text>'); lx -= 12 + 7 * len(name)

if rows:
    hmax = float(rows[-1]['hours'])
    shade = [(float(rs[0]['hours']), float(rs[-1]['hours'])) for s, rs in runs if s == 'charging']
    panel(0, 'Whole log (charging shaded)',
          [([(float(r['hours']), int(r['vbat_mv'])) for r in rows], '#2e8b57', 'Vbat'),
           ([(float(r['hours']), int(r['vsys_mv'])) for r in rows], '#1f5fbf', 'VSYS')], hmax, 2.6, 5.0, shade)
    pal = ['#1f5fbf', '#c0392b', '#2e8b57', '#8e44ad', '#d35400', '#16a085']
    for k, st in enumerate(['discharging', 'charging']):
        rs = [r for s, r in runs if s == st and len(r) >= 5]
        hm = max((float(r[-1]['run_hours']) for r in rs), default=1)
        panel(H * (k + 1), f'Vbat, each {st} run from its start ({len(rs)} runs of 5+ samples)',
              [([(float(x['run_hours']), int(x['vbat_mv'])) for x in r], pal[i % 6], f'run {i + 1}') for i, r in enumerate(rs)],
              hm, 2.8, 4.4)
out.append('</svg>')
open(prefix + '.svg', 'w').write('\n'.join(out))
print('wrote', prefix + '.csv', prefix + '.svg')
