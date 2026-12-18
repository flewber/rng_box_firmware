#!/usr/bin/env python3
"""Straighten the emblem bitmap (Alec, 2026-12-17).

The emblem in rng_box/emblem.h was traced from a JPG, so some 45 degree edges had stray
pixels. Every edge of the design is vertical, horizontal or 45 degrees, so this refits each
shape's left and right boundary, row by row, with straight segments (slope -1, 0 or +1,
chosen by a small dynamic program), and redraws the shapes from those lines. Two edges are
also made the mirror of their other side (the tall shape's top point and the triangle's
upper edge ran 1 px short), and the triangle gets the single pixels that make its top and
bottom points sharp. Usage: tools/emblem_straighten.py  (rewrites rng_box/emblem.h)
"""
import re, os
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
s = open("rng_box/emblem.h").read()
data = [int(x, 16) for x in re.findall(r"0x([0-9A-Fa-f]{2})", s.split("EMBLEM[5000]")[1])]
px = [[(data[y * 25 + x // 8] >> (7 - x % 8)) & 1 for x in range(200)] for y in range(200)]
W=H=200
# connected components (4-neighbour)
lab=[[0]*W for _ in range(H)]; n=0
for y in range(H):
    for x in range(W):
        if px[y][x] and not lab[y][x]:
            n+=1; st=[(x,y)]; lab[y][x]=n
            while st:
                a,b=st.pop()
                for c,d in ((a+1,b),(a-1,b),(a,b+1),(a,b-1)):
                    if 0<=c<W and 0<=d<H and px[d][c] and not lab[d][c]: lab[d][c]=n; st.append((c,d))
def runs(y,k):
    r=[];x=0
    while x<W:
        if lab[y][x]==k:
            s=x
            while x<W and lab[y][x]==k: x+=1
            r.append([s,x-1])
        else: x+=1
    return r
def fit(seq):
    # seq: list of (y,x). piecewise lines x = s*y + c, s in -1,0,1; DP with penalty
    m=len(seq); P=6.0
    best=[0.0]+[1e18]*m; back=[None]*(m+1)
    for j in range(1,m+1):
        for i in range(max(0,j-200),j):
            seg=seq[i:j]
            for s in (-1,0,1):
                vals=sorted(x-s*y for y,x in seg); c=vals[len(vals)//2]
                err=sum(abs(x-(s*y+c)) for y,x in seg)
                cost=best[i]+err+P
                if cost<best[j]: best[j]=cost; back[j]=(i,s,c)
    out={}; j=m; segs=[]
    while j>0:
        i,s,c=back[j]; segs.append((seq[i][0],seq[j-1][0],s,c))
        for y,x in seq[i:j]: out[y]=s*y+c
        j=i
    return out, segs[::-1]
new=[[0]*W for _ in range(H)]
for k in range(1,n+1):
    rows={y:runs(y,k) for y in range(H) if runs(y,k)}
    nr=max(len(r) for r in rows.values())
    # chains: for each run slot (by count), left and right
    # group rows by number of runs; within a group, run i left/right are chains
    chains={}
    for y,r in rows.items():
        for i,(a,b) in enumerate(r):
            chains.setdefault((len(r),i,'L'),[]).append((y,a))
            chains.setdefault((len(r),i,'R'),[]).append((y,b))
    fitted={}
    for key,seq in chains.items():
        seq.sort()
        # split where rows are not consecutive
        parts=[[seq[0]]]
        for p in seq[1:]:
            (parts[-1].append(p) if p[0]==parts[-1][-1][0]+1 else parts.append([p]))
        for part in parts:
            f,segs=fit(part)
            # Symmetry (Alec 2026-12-17): the tall shape's top point and the triangle's upper
            # edge run 1 px short of the mirror of their other side: x = y + 86, not y + 85.
            if k in (1,4) and key==(1,0,'R'):
                segs=[(a,b,s_,86 if (s_==1 and c==85) else c) for a,b,s_,c in segs]
                for a,b,s_,c in segs:
                    for y in range(a,b+1):
                        if y in f: f[y]=min(s_*y+c,109 if k==1 else 199) if s_==1 else f[y]
            for y,x in f.items(): fitted[(key,y)]=x
    for y,r in rows.items():
        for i in range(len(r)):
            a=fitted[((len(r),i,'L'),y)]; b=fitted[((len(r),i,'R'),y)]
            for x in range(max(0,a),min(W-1,b)+1): new[y][x]=1

# The triangle's two points (Alec): its upper edge x = y + 86 and lower edge x = 313 - y
# reach its left side, x = 161, one row past the traced shape, at rows 75 and 152.
new[75][161] = new[152][161] = 1
changed = sum(1 for y in range(H) for x in range(W) if new[y][x] != px[y][x])
out = ["// Alec's emblem, 200 x 200, 1 = black. Traced by tools/bitmap_to_header.py from",
       "// assets/alec-emblem-black-on-white.jpg, then edges straightened by tools/emblem_straighten.py.",
       "#pragma once", "#include <Arduino.h>", "",
       "constexpr int EMBLEM_W = 200, EMBLEM_H = 200;", "const uint8_t EMBLEM[5000] PROGMEM = {"]
b = []
for y in range(H):
    for xb in range(25):
        v = 0
        for k in range(8): v = v << 1 | new[y][xb * 8 + k]
        b.append(v)
for i in range(0, 5000, 16): out.append("  " + " ".join("0x%02X," % v for v in b[i:i + 16]))
out.append("};")
open("rng_box/emblem.h", "w").write("\n".join(out) + "\n")
print("changed pixels:", changed)
