"""Collect the explored sequences into one HTML page with an e-paper-style player."""
import json, glob, os, sys
import numpy as np
from rev import life_step
from gliders import setup

OUT = sys.argv[1]
seqs = []

def hexframe(a):
    a = np.asarray(a, dtype=bool)
    return ''.join(np.packbits(a, axis=1).tobytes().hex() for _ in [0])

def add(id, title, group, px, frames, mark, note, stats):
    f0 = np.asarray(frames[0], dtype=bool)
    seqs.append(dict(id=id, title=title, group=group, px=px, w=f0.shape[1], h=f0.shape[0],
                     frames=[hexframe(f) for f in frames], mark=mark, note=note, stats=stats))

def run_until_settled(a, extra=3, cap=600):
    fr = [a]; seen = {a.tobytes(): 0}
    for g in range(1, cap):
        a = life_step(a); fr.append(a)
        k = a.tobytes()
        if k in seen:
            for _ in range(extra): a = life_step(a); fr.append(a)
            return fr, seen[k], g - seen[k]
        seen[k] = g
    return fr, None, None

# 1. Kevin from noise, 8 px cells (50 x 37), exact text at generation N, then frozen
best = {}
for f in sorted(glob.glob('k8_N*_f*_s*.json')):
    d = json.load(open(f)); i = d['info']
    if i['N'] not in best or abs(i['density0'] - 0.5) < abs(best[i['N']][0]['density0'] - 0.5):
        best[i['N']] = (i, d['frames'])
for N, (i, fr) in sorted(best.items()):
    add(f'k8n{N}', f'Kevin from noise, {N} steps', 'Name reveal', 8, fr[:N + 1], N,
        f"Generation 0 is {round(i['density0']*100)}% alive, {round(i['fix']*100)}% of its cells pinned to random values. "
        f"After {N} Life steps the board is exactly the word and nothing else; the player then holds that frame (the firmware would stop there). "
        f"Solve time {round(i['secs'])} s.", dict(steps=N, start_density=f"{round(i['density0']*100)}%", board='50 x 37'))
    # what happens if Life keeps going
    a = np.array(fr[N], dtype=bool); cont, mu, per = run_until_settled(a, extra=2, cap=300)
    if N == max(best):
        add(f'k8n{N}c', f'Same, Life keeps running', 'Name reveal', 8, fr[:N] + [f.astype(int).tolist() for f in cont], N,
            f"Without the freeze, the plain-font word breaks up at once and settles after {mu} more generations.",
            dict(steps=N, settles_after=mu, board='50 x 37'))

# 2. Noise into a still-life Kevin (stays by itself), 4 px cells (100 x 75)
for f in sorted(glob.glob('ks_N*_s*.json')):
    d = json.load(open(f)); i = d['info']
    if not i['result']: continue
    fr = d['frames']; N = i['N']
    add(f"ks{N}s{i['seed']}", f'Noise into a stable Kevin, {N} steps', 'Name reveal', 4, fr[:N + 4], N,
        f"The target is a still life shaped like the word (found by MaxSAT), so once it appears Life itself keeps it: no freeze needed, and the Life mode's end detection would see a still life. "
        f"Start {round(i['density0']*100)}% alive.", dict(steps=N, start_density=f"{round(i['density0']*100)}%", board='100 x 75', stays='yes'))

# 3. Still-life lettering on its own
for f, label in [('sk2_w4.json', 'Kevin'), ('still_rngb.json', 'Random Number Generator Box')]:
    if not os.path.exists(f): continue
    P = np.array(json.load(open(f))['P'], dtype=bool)
    b = np.zeros((75, 100), dtype=bool); oy, ox = (75 - P.shape[0]) // 2, (100 - P.shape[1]) // 2
    if oy < 0 or ox < 0: continue
    b[oy:oy + P.shape[0], ox:ox + P.shape[1]] = P
    add('still_' + label.split()[0].lower(), f'Still-life lettering: {label}', 'Lettering', 4, [b.astype(int).tolist()] * 2, 0,
        "Closest still life to the bitmap text: some letter cells dropped, a few added, so every cell has a stable neighbourhood. It never changes under Life.",
        dict(cells=int(P.sum()), board='100 x 75'))

# 4. Gliders from the corners into still-life text
for f, label in [('gl_kevin.json', 'Kevin'), ('gl_rngb.json', 'Random Number Generator Box')]:
    if not os.path.exists(f): continue
    d = json.load(open(f)); text = np.array(json.load(open(d['text']))['P'], dtype=bool)
    done = [r for r in d['results'] if r['mu'] is not None]
    picks = sorted([r for r in done if r['final'] == 0], key=lambda r: r['mu'])[:2] + sorted(done, key=lambda r: (r['mu'], r['final']))[:2]
    seen_cfg = set()
    for k, r in enumerate(picks):
        key = json.dumps(r['cfg'])
        if key in seen_cfg: continue
        seen_cfg.add(key)
        fr, mu, per = run_until_settled(setup(text, r['cfg']))
        end = 'clears the board' if r['final'] == 0 else f"leaves {r['final']} cells" + (' (still life)' if per == 1 else f' (period {per})')
        add(f"gl_{label.split()[0].lower()}{k}", f'Glider crash: {label}', 'Startup', 4, [x.astype(int).tolist() for x in fr], 0,
            f"Four gliders fly in from the corners and hit the still-life text. Settles at generation {mu} ({round(mu*0.5)} s at the panel's 0.5 s per generation) and {end}. Best of {len(d['results'])} random glider placements.",
            dict(settles_at=mu, seconds=round(mu * 0.5), ends=end, board='100 x 75'))

json.dump(seqs, open('seqs.json', 'w'))
tpl = open('page.tpl.html').read()
open(OUT, 'w').write(tpl.replace('/*DATA*/[]', json.dumps(seqs, separators=(',', ':'))))
print(len(seqs), 'sequences', os.path.getsize(OUT), 'bytes')
