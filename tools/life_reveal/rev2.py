"""Reverse search to an arbitrary target pattern (from a stilltext JSON) on a torus."""
import sys, json, time, random, argparse, threading
import numpy as np
from pysat.solvers import Solver
from rev import build, life_step

ap = argparse.ArgumentParser()
ap.add_argument('--target', required=True); ap.add_argument('--H', type=int, default=75); ap.add_argument('--W', type=int, default=100)
ap.add_argument('--N', type=int, default=2); ap.add_argument('--fix', type=float, default=0.3)
ap.add_argument('--seed', type=int, default=1); ap.add_argument('--limit', type=float, default=300)
ap.add_argument('--out', required=True)
a = ap.parse_args()
P = np.array(json.load(open(a.target))['P'], dtype=bool)
# trim empty border
ys, xs = np.nonzero(P); P = P[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
target = np.zeros((a.H, a.W), dtype=bool)
oy, ox = (a.H - P.shape[0]) // 2, (a.W - P.shape[1]) // 2
target[oy:oy + P.shape[0], ox:ox + P.shape[1]] = P
rng = random.Random(a.seed)
t0 = time.time()
e, G, fixed = build(a.H, a.W, a.N, target, a.fix, rng)
s = Solver(name='cadical195', bootstrap_with=e.clauses)
tm = threading.Timer(a.limit, s.interrupt); tm.start()
res = s.solve_limited(expect_interrupt=True); tm.cancel()
info = dict(target=a.target, H=a.H, W=a.W, N=a.N, fix=a.fix, seed=a.seed, result=res, secs=round(time.time() - t0, 1))
if res:
    m = set(l for l in s.get_model() if l > 0)
    g0 = np.array([[G[0][y][x] in m for x in range(a.W)] for y in range(a.H)])
    fr = [g0]
    for _ in range(a.N + 4): fr.append(life_step(fr[-1]))
    assert (fr[a.N] == target).all()
    info['still_after'] = bool((fr[a.N + 1] == fr[a.N]).all())
    info['density0'] = round(float(g0.mean()), 3)
    json.dump(dict(info=info, frames=[f.astype(int).tolist() for f in fr]), open(a.out, 'w'))
print(json.dumps(info), flush=True)
