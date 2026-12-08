"""Reverse Game of Life search: find a torus board that, N generations later, shows an exact
target (text on an empty board). Generation 0 is made to look random by pinning a random
share of its cells to random values. Encoding: per cell, a capped totalizer over the 8
neighbours gives count>=k (k=1..4) exactly; next = (n==3) or (alive and n==2)."""
import sys, time, json, random, argparse, threading
import numpy as np
from pysat.solvers import Solver

FONT = {  # 5x7, '#' = cell
 'K': ["#...#","#..#.","#.#..","##...","#.#..","#..#.","#...#"],
 'e': [".....",".....",".###.","#...#","#####","#....",".###."],
 'v': [".....",".....","#...#","#...#","#...#",".#.#.","..#.."],
 'i': [".","#",".","#","#","#","#"],
 'n': [".....",".....","####.","#...#","#...#","#...#","#...#"],
}

def text_bitmap(text, gap, scale):
    cols = []
    for k, ch in enumerate(text):
        g = FONT[ch]
        w = len(g[0])
        for x in range(w):
            cols.append([g[y][x] == '#' for y in range(7)])
        if k < len(text) - 1:
            cols += [[False] * 7] * gap
    bm = np.array(cols, dtype=bool).T  # 7 x width
    return np.kron(bm, np.ones((scale, scale), dtype=bool))

def life_step(a):
    n = sum(np.roll(np.roll(a, dy, 0), dx, 1) for dy in (-1, 0, 1) for dx in (-1, 0, 1) if dy or dx)
    return (n == 3) | (a & (n == 2))

class Enc:
    def __init__(self):
        self.n = 0
        self.clauses = []
    def var(self):
        self.n += 1
        return self.n
    def merge(self, a, b, K):
        # a, b: lists of literals, a[i] means count>=i+1. Returns r capped at K.
        p, q = len(a), len(b)
        m = min(p + q, K)
        r = [self.var() for _ in range(m)]
        for i in range(p + 1):
            for j in range(q + 1):
                k = min(i + j, K)
                if k >= 1:  # a_i & b_j -> r_k
                    cl = []
                    if i: cl.append(-a[i - 1])
                    if j: cl.append(-b[j - 1])
                    cl.append(r[k - 1])
                    self.clauses.append(cl)
                if i + j + 1 <= m:  # !a_{i+1} & !b_{j+1} -> !r_{i+j+1}
                    cl = []
                    if i < p: cl.append(a[i])
                    if j < q: cl.append(b[j])
                    cl.append(-r[i + j])
                    self.clauses.append(cl)
        return r
    def count4(self, lits):
        layer = [[l] for l in lits]
        while len(layer) > 1:
            layer = [self.merge(layer[k], layer[k + 1], 4) for k in range(0, len(layer), 2)]
        return layer[0]

def build(H, W, N, target, fix_frac, rng):
    e = Enc()
    G = [[[e.var() for x in range(W)] for y in range(H)] for t in range(N + 1)]
    for t in range(N):
        for y in range(H):
            for x in range(W):
                nb = [G[t][(y + dy) % H][(x + dx) % W] for dy in (-1, 0, 1) for dx in (-1, 0, 1) if dy or dx]
                r = e.count4(nb)  # r[k-1] = count>=k
                c, o = G[t][y][x], G[t + 1][y][x]
                r2, r3, r4 = r[1], r[2], r[3]
                e.clauses += [[-o, r2], [-o, -r4], [-o, r3, c], [-r3, r4, o], [-c, -r2, r3, o]]
    for y in range(H):
        for x in range(W):
            e.clauses.append([G[N][y][x] if target[y, x] else -G[N][y][x]])
    fixed = 0
    for y in range(H):
        for x in range(W):
            if rng.random() < fix_frac:
                e.clauses.append([G[0][y][x] if rng.random() < 0.5 else -G[0][y][x]])
                fixed += 1
    return e, G, fixed

def run(H, W, N, gap, scale, fix_frac, seed, limit, out):
    rng = random.Random(seed)
    bm = text_bitmap("Kevin", gap, scale)
    target = np.zeros((H, W), dtype=bool)
    oy, ox = (H - bm.shape[0]) // 2, (W - bm.shape[1]) // 2
    target[oy:oy + bm.shape[0], ox:ox + bm.shape[1]] = bm
    t0 = time.time()
    e, G, fixed = build(H, W, N, target, fix_frac, rng)
    s = Solver(name='cadical195', bootstrap_with=e.clauses)
    timer = threading.Timer(limit, s.interrupt)
    timer.start()
    res = s.solve_limited(expect_interrupt=True)
    timer.cancel()
    dt = time.time() - t0
    info = dict(H=H, W=W, N=N, gap=gap, scale=scale, fix=fix_frac, seed=seed, vars=e.n,
                clauses=len(e.clauses), fixed=fixed, result=res, secs=round(dt, 1))
    if res:
        m = set(l for l in s.get_model() if l > 0)
        g0 = np.array([[G[0][y][x] in m for x in range(W)] for y in range(H)])
        a = g0.copy()
        frames = [a.astype(int).tolist()]
        for _ in range(N + 3):
            a = life_step(a)
            frames.append(a.astype(int).tolist())
        assert (np.array(frames[N]) == target).all(), "forward check failed"
        info['density0'] = round(float(g0.mean()), 3)
        info['forward_ok'] = True
        json.dump(dict(info=info, frames=frames), open(out, 'w'))
    s.delete()
    print(json.dumps(info), flush=True)

if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('--H', type=int, default=37); ap.add_argument('--W', type=int, default=50)
    ap.add_argument('--N', type=int, default=3); ap.add_argument('--gap', type=int, default=1)
    ap.add_argument('--scale', type=int, default=1); ap.add_argument('--fix', type=float, default=0.3)
    ap.add_argument('--seed', type=int, default=1); ap.add_argument('--limit', type=float, default=120)
    ap.add_argument('--out', default='sol.json')
    a = ap.parse_args()
    run(a.H, a.W, a.N, a.gap, a.scale, a.fix, a.seed, a.limit, a.out)
