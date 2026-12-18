#!/usr/bin/env python3
"""Cut the panel icons (Back, dial CCW, dial CW, dial click) out of Alec's render of the box's
front panel (assets/panel-icons/source-panel-render.png, 2026-12-18).

Usage (from assets/panel-icons): uv run --with pillow python ../../tools/panel_icons_extract.py source-panel-render.png .
Writes icon-<name>.png (colour, transparent round it) and icon-<name>-mono.png (black on white).
Each icon is the largest non-background blob in its box, so bits of the knob are dropped.
"""
import sys
from PIL import Image
src, outdir = sys.argv[1], sys.argv[2]
im=Image.open(src).convert('RGB')
boxes={'back':(95,225,185,295),'ccw':(605,18,718,100),'cw':(716,18,830,100),'click':(782,160,862,290)}
bg=(70,155,148)
for k,b in boxes.items():
    c=im.crop(b); W,H=c.size; px=c.load()
    m=[[sum((px[x,y][i]-bg[i])**2 for i in range(3))>60**2 for x in range(W)] for y in range(H)]
    seen=[[False]*W for _ in range(H)]; comps=[]
    for y in range(H):
        for x in range(W):
            if m[y][x] and not seen[y][x]:
                st=[(x,y)]; seen[y][x]=True; comp=[]
                while st:
                    a,bb=st.pop(); comp.append((a,bb))
                    for dx,dy in((1,0),(-1,0),(0,1),(0,-1)):
                        u,v=a+dx,bb+dy
                        if 0<=u<W and 0<=v<H and m[v][u] and not seen[v][u]:
                            seen[v][u]=True; st.append((u,v))
                comps.append(comp)
    comp=max(comps,key=len)
    xs=[p[0] for p in comp]; ys=[p[1] for p in comp]
    x0,y0,x1,y1=min(xs),min(ys),max(xs)+1,max(ys)+1
    # colour crop with everything outside the icon made transparent
    rgba=Image.new('RGBA',(x1-x0,y1-y0),(0,0,0,0)); mono=Image.new('L',(x1-x0,y1-y0),255)
    for (a,bb) in comp:
        rgba.putpixel((a-x0,bb-y0),px[a,bb]+(255,)); mono.putpixel((a-x0,bb-y0),0)
    rgba.save(f'{outdir}/icon-{k}.png'); mono.save(f'{outdir}/icon-{k}-mono.png')
    print(k,len(comps),rgba.size)
