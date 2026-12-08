"""Forward search: a still-life text with four gliders aimed at it from the corners.
Random sample of glider distances and sideways offsets; simulate on the 100x75
torus (the 4 px screen) and record when the board settles (exact repeat) and what is left."""
import sys, json, random, argparse
import numpy as np
from multiprocessing import Pool
from rev import life_step

GL = np.array([[0, 1, 0], [0, 0, 1], [1, 1, 1]], dtype=bool)  # moves down-right (SE)

def glider(direction):
    g = GL.copy()
    # orient: SE as is; SW flip x; NE flip y; NW flip both
    if direction in ('SW', 'NW'): g = g[:, ::-1]
    if direction in ('NE', 'NW'): g = g[::-1, :]
    return g

def place(board, pat, y, x):
    H, W = board.shape
    for dy in range(pat.shape[0]):
        for dx in range(pat.shape[1]):
            if pat[dy, dx]: board[(y + dy) % H, (x + dx) % W] = True

def setup(text, cfg, H=75, W=100):
    b = np.zeros((H, W), dtype=bool)
    ys, xs = np.nonzero(text); text = text[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
    oy, ox = (H - text.shape[0]) // 2, (W - text.shape[1]) // 2
    b[oy:oy + text.shape[0], ox:ox + text.shape[1]] = text
    top, left, bot, right = oy, ox, oy + text.shape[0] - 1, ox + text.shape[1] - 1
    for (dname, (d, s)) in zip(('SE', 'SW', 'NE', 'NW'), cfg['gl']):
        g = glider(dname)
        # start diagonally outside the matching corner of the text box, shifted sideways by s
        if dname == 'SE': y, x = top - d - 3 + s, left - d - 3 - s
        if dname == 'SW': y, x = top - d - 3 + s, right + d + 1 + s
        if dname == 'NE': y, x = bot + d + 1 - s, left - d - 3 - s
        if dname == 'NW': y, x = bot + d + 1 - s, right + d + 1 + s
        place(b, g, y, x)
    return b

def run(args):
    text, cfg, maxgen = args
    b = setup(text, cfg)
    seen = {}
    pop0 = int(b.sum()); peak = pop0
    a = b
    for g in range(maxgen + 1):
        k = a.tobytes()
        if k in seen:
            mu = seen[k]
            return dict(cfg=cfg, mu=mu, period=g - mu, final=int(a.sum()), peak=peak)
        seen[k] = g
        a = life_step(a)
        peak = max(peak, int(a.sum()))
    return dict(cfg=cfg, mu=None, period=None, final=int(a.sum()), peak=peak)

if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('--text', required=True); ap.add_argument('--n', type=int, default=4000)
    ap.add_argument('--maxgen', type=int, default=400); ap.add_argument('--seed', type=int, default=1)
    ap.add_argument('--procs', type=int, default=6); ap.add_argument('--out', required=True)
    a = ap.parse_args()
    text = np.array(json.load(open(a.text))['P'], dtype=bool)
    rng = random.Random(a.seed)
    cfgs = [dict(gl=[(rng.randint(0, 6), rng.randint(-4, 4)) for _ in range(4)]) for _ in range(a.n)]
    with Pool(a.procs) as p:
        res = p.map(run, [(text, c, a.maxgen) for c in cfgs], chunksize=20)
    done = [r for r in res if r['mu'] is not None]
    clean = sorted([r for r in done if r['final'] == 0], key=lambda r: r['mu'])
    quick = sorted(done, key=lambda r: (r['mu'], r['final']))
    print(json.dumps(dict(n=len(res), settled=len(done), cleared=len(clean),
                          best_clear=clean[:5], quickest=quick[:5])))
    json.dump(dict(text=a.text, results=res), open(a.out, 'w'))
