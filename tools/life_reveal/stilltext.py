"""Find a still life that looks like given text (MaxSAT): every cell inside the text's box
(plus a margin) is free, cells outside are dead; one Life step must map the pattern to
itself; soft clauses prefer text pixels alive (weight wt) and other cells dead (weight 1)."""
import sys, json, time, argparse
import numpy as np
from pysat.examples.rc2 import RC2Stratified
from pysat.formula import WCNF
from rev import Enc, life_step

FONT5x7 = {
 'R': ["####.","#...#","#...#","####.","#.#..","#..#.","#...#"],
 'N': ["#...#","##..#","#.#.#","#.#.#","#..##","#...#","#...#"],
 'G': [".###.","#...#","#....","#.###","#...#","#...#",".###."],
 'B': ["####.","#...#","#...#","####.","#...#","#...#","####."],
 'a': [".....",".....",".###.","....#",".####","#...#",".####"],
 'n': [".....",".....","####.","#...#","#...#","#...#","#...#"],
 'd': ["....#","....#",".####","#...#","#...#","#...#",".####"],
 'o': [".....",".....",".###.","#...#","#...#","#...#",".###."],
 'm': [".....",".....","##.#.","#.#.#","#.#.#","#.#.#","#.#.#"],
 'u': [".....",".....","#...#","#...#","#...#","#...#",".####"],
 'b': ["#....","#....","####.","#...#","#...#","#...#","####."],
 'e': [".....",".....",".###.","#...#","#####","#....",".###."],
 'r': [".....",".....","#.##.","##..#","#....","#....","#...."],
 't': [".#...",".#...","####.",".#...",".#...",".#..#","..##."],
 'x': [".....",".....","#...#",".#.#.","..#..",".#.#.","#...#"],
 'K': ["#...#","#..#.","#.#..","##...","#.#..","#..#.","#...#"],
 'v': [".....",".....","#...#","#...#","#...#",".#.#.","..#.."],
 'i': [".","#",".","#","#","#","#"],
 ' ': ["...","...","...","...","...","...","..."],
}

def line_bitmap(text, gap=1):
    cols = []
    for k, ch in enumerate(text):
        g = FONT5x7[ch]
        for x in range(len(g[0])):
            cols.append([g[y][x] == '#' for y in range(7)])
        if k < len(text) - 1:
            cols += [[False] * 7] * gap
    return np.array(cols, dtype=bool).T

def block_bitmap(lines, gap=1, lgap=3, center=True):
    bms = [line_bitmap(l, gap) for l in lines]
    w = max(b.shape[1] for b in bms)
    rows = []
    for k, b in enumerate(bms):
        pad = (w - b.shape[1]) // 2 if center else 0
        r = np.zeros((7, w), dtype=bool)
        r[:, pad:pad + b.shape[1]] = b
        rows.append(r)
        if k < len(bms) - 1:
            rows.append(np.zeros((lgap, w), dtype=bool))
    return np.vstack(rows)

def still_like(target, margin=2, wt=3, limit=600):
    H, W = target.shape[0] + 2 * margin + 2, target.shape[1] + 2 * margin + 2
    T = np.zeros((H, W), dtype=bool)
    T[margin + 1:margin + 1 + target.shape[0], margin + 1:margin + 1 + target.shape[1]] = target
    e = Enc()
    V = [[e.var() for x in range(W)] for y in range(H)]
    hard, soft = [], []
    for y in range(H):
        for x in range(W):
            if y == 0 or x == 0 or y == H - 1 or x == W - 1:
                hard.append([-V[y][x]])  # dead frame
    for y in range(1, H - 1):
        for x in range(1, W - 1):
            nb = [V[y + dy][x + dx] for dy in (-1, 0, 1) for dx in (-1, 0, 1) if dy or dx]
            r = e.count4(nb)
            c = V[y][x]
            r2, r3, r4 = r[1], r[2], r[3]
            o = c  # still life: next state equals this state
            e.clauses += [[-o, r2], [-o, -r4], [-o, r3, c], [-r3, r4, o], [-c, -r2, r3, o]]
    # frame cells must also stay dead: no births right outside (their neighbours inside)
    for y in range(H):
        for x in range(W):
            if not (y == 0 or x == 0 or y == H - 1 or x == W - 1):
                continue
            nb = [V[y + dy][x + dx] for dy in (-1, 0, 1) for dx in (-1, 0, 1)
                  if (dy or dx) and 0 <= y + dy < H and 0 <= x + dx < W]
            while len(nb) < 8:
                nb.append(None)
            nbl = [l for l in nb if l is not None]
            # forbid exactly 3 live neighbours: any 3-subset true with all others false
            from itertools import combinations
            for trio in combinations(nbl, 3):
                rest = [l for l in nbl if l not in trio]
                hard.append([-trio[0], -trio[1], -trio[2]] + rest)
    w = WCNF()
    for c in e.clauses + hard:
        w.append(c)
    for y in range(1, H - 1):
        for x in range(1, W - 1):
            if T[y, x]: w.append([V[y][x]], weight=wt)
            else: w.append([-V[y][x]], weight=1)
    t0 = time.time()
    rc2 = RC2Stratified(w, solver='cadical195')
    m = rc2.compute()
    cost = rc2.cost
    rc2.delete()
    P = np.array([[V[y][x] in set(l for l in m if l > 0) for x in range(W)] for y in range(H)])
    # verify on a larger empty board
    big = np.zeros((H + 6, W + 6), dtype=bool); big[3:3 + H, 3:3 + W] = P
    ok = (life_step(big) == big).all()
    return P, T, cost, ok, time.time() - t0

if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('--lines', default='Kevin')
    ap.add_argument('--wt', type=int, default=3)
    ap.add_argument('--gap', type=int, default=2)
    ap.add_argument('--scale', type=int, default=1)
    ap.add_argument('--out', default='still.json')
    a = ap.parse_args()
    target = block_bitmap(a.lines.split('|'), gap=a.gap)
    target = np.kron(target, np.ones((a.scale, a.scale), dtype=bool))
    P, T, cost, ok, dt = still_like(target, wt=a.wt)
    miss = int((T & ~P).sum()); extra = int((P & ~T).sum())
    print(json.dumps(dict(lines=a.lines, shape=list(P.shape), cost=cost, still_ok=bool(ok), missing=miss, extra=extra, secs=round(dt, 1))))
    json.dump(dict(P=P.astype(int).tolist(), T=T.astype(int).tolist()), open(a.out, 'w'))
