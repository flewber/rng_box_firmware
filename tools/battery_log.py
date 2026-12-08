#!/usr/bin/env python3
"""Fetch the battery test log (T026) from rng_box over USB serial and plot it.

usage: tools/battery_log.py <port> <out_prefix>
Writes <out_prefix>.csv (the raw log plus hours since the phase started) and
<out_prefix>.svg (VSYS against hours for each step, with GP28 and GP27 for Q8).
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

# hours since the start of each phase
start = {}
for r in rows:
    p = r['phase']
    if p not in start or int(r['flags']) & 4: start[p] = int(r['unix'])
    r['hours'] = f"{(int(r['unix']) - start[p]) / 3600:.4f}"
with open(prefix + '.csv', 'w') as f:
    f.write(','.join(hdr + ['hours']) + '\n')
    for r in rows: f.write(','.join(r[k] for k in hdr + ['hours']) + '\n')

# SVG: one panel per step
W, H, M = 900, 260, 50
names = {'1': 'Step 1: discharge under load', '2': 'Step 2: charge (VSYS is USB while plugged in)', '3': 'Step 3: discharge from full'}
out = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H * 3}" font-family="sans-serif" font-size="12">',
       f'<rect width="{W}" height="{H * 3}" fill="white"/>']
for k, ph in enumerate(['1', '2', '3']):
    pts = [r for r in rows if r['phase'] == ph]
    y0 = k * H
    out.append(f'<text x="{M}" y="{y0 + 18}" font-weight="bold">{names[ph]} ({len(pts)} samples)</text>')
    if len(pts) < 2: continue
    hmax = max(float(r['hours']) for r in pts) or 1
    vlo, vhi = 0.0, 5.0
    sx = lambda h: M + (W - 2 * M) * h / hmax
    sy = lambda mv: y0 + H - 30 - (H - 60) * (mv / 1000 - vlo) / (vhi - vlo)
    for v in range(0, 6):
        out.append(f'<line x1="{M}" x2="{W - M}" y1="{sy(v * 1000):.1f}" y2="{sy(v * 1000):.1f}" stroke="#ddd"/>'
                   f'<text x="{M - 8}" y="{sy(v * 1000) + 4:.1f}" text-anchor="end">{v} V</text>')
    for t in range(0, 6):
        h = hmax * t / 5
        out.append(f'<text x="{sx(h):.1f}" y="{y0 + H - 12}" text-anchor="middle">{h:.1f} h</text>')
    for key, col in [('vsys_mv', '#1f5fbf'), ('gp28_mv', '#c0392b'), ('gp27_mv', '#999')]:
        d = ' '.join(f'{sx(float(r["hours"])):.1f},{sy(int(r[key])):.1f}' for r in pts)
        out.append(f'<polyline points="{d}" fill="none" stroke="{col}" stroke-width="1.5"/>')
    out.append(f'<text x="{W - M}" y="{y0 + 18}" text-anchor="end"><tspan fill="#1f5fbf">VSYS</tspan>  '
               f'<tspan fill="#c0392b">GP28</tspan>  <tspan fill="#999">GP27</tspan></text>')
out.append('</svg>')
open(prefix + '.svg', 'w').write('\n'.join(out))
print('wrote', prefix + '.csv', prefix + '.svg')
