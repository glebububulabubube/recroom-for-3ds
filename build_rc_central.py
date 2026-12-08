#!/usr/bin/env python3
# Rec Center: the model shows a big open plaza (floor ~40x40) with a central
# reception/stage block around (x,z) in -4..+4. Build that central structure
# from the real wall panels plus a few simple perimeters for looks.
import csv
from collections import defaultdict

BOXES = r'C:\Users\Пользователь\Documents\MultiTool\HomeChats\Chat-11\reccenter_boxes.csv'
OUT_C = r'C:\Users\Пользователь\Documents\MultiTool\HomeChats\Chat-11\rc_skeleton.c'
OUT_H = r'C:\Users\Пользователь\Documents\MultiTool\HomeChats\Chat-11\rc_skeleton_colliders.h'

DATA = [list(map(float, r)) for r in list(csv.reader(open(BOXES, encoding='utf-8')))[1:]]

FX0, FX1 = -26.0, 14.0
FZ0, FZ1 = -26.0, 14.0
Y0 = -2.5
WALL_T = 0.7

# central block bounds (from wall distribution)
C0, C1 = -5.0, 5.0

# ---- panels in the central block ----
panels = []
for (cx, cy, cz, sx, sy, sz) in DATA:
    if abs(cx) > 30 or abs(cz) > 30 or max(sx, sy, sz) > 60:
        continue
    if 1.5 < sy < 10 and min(sx, sz) < 1.5 and max(sx, sz) > 1:
        # inside central area?
        if C0-1 <= cx <= C1+1 and C0-1 <= cz <= C1+1:
            if sx >= sz:
                panels.append(('x', cz, cx-sx/2, cx+sx/2, sy))
            else:
                panels.append(('z', cx, cz-sz/2, cz+sz/2, sy))

# ---- merge panels on same line ----
def merge(ps):
    ps = sorted(ps, key=lambda p: p[2])
    out = []
    cur = ps[0]
    for p in ps[1:]:
        if p[2] <= cur[3] + 1.0 and abs(p[4]-cur[4]) < 1.5:
            cur = (cur[0], cur[1], cur[2], max(cur[3], p[3]), max(cur[4], p[4]))
        else:
            out.append(cur); cur = p
    out.append(cur)
    return out

groups = defaultdict(list)
for p in panels:
    groups[(p[0], round(p[1]/0.6))].append(p)
walls = []
for (ax, bkt), ps in groups.items():
    const = ps[0][1]
    for m in merge(ps):
        walls.append((m[0], const, m[2], m[3], m[4]))
print('central panels:', len(panels), '-> merged walls:', len(walls))

# ---- keep the longest along each line ----
walls.sort(key=lambda w: -(w[3]-w[2]))
long = []
seen_lines = set()
for w in walls:
    k = (w[0], round(w[1]))
    if k in seen_lines: continue
    seen_lines.add(k)
    long.append(w)
long.sort(key=lambda w: (w[0], w[1]))
print('longest per line:', len(long))

# ---- emit ----
boxes = [f"    rcBox({(FX0+FX1)/2:6.2f}f, {(FZ0+FZ1)/2:6.2f}f, {FX1-FX0:5.1f}f, 0.35f, {FZ1-FZ0:5.1f}f, 0xC9C4B8FF, 0);  // main floor"]
cols = []

def add_rc(x, z, w, h, d, col):
    boxes.append(f"    rcBox({x:7.2f}f, {z:7.2f}f, {w:6.2f}f, {h:5.1f}f, {d:4.2f}f, 0x{col:08X}, 1);")
    cols.append(f"    {{ {x-w/2:8.2f}f, {Y0:6.2f}f, {z-d/2:8.2f}f, {x+w/2:8.2f}f, {Y0+h:6.2f}f, {z+d/2:8.2f}f }},")

for w in long:
    ax, c, a, b, h = w
    h = min(h, 6.0)
    if ax == 'x':
        add_rc((a+b)/2, c, b-a, h, WALL_T, 0xA69B8CFF)
    else:
        add_rc(c, (a+b)/2, WALL_T, h, b-a, 0xA69B8CFF)

# perimeter railings (low, for looks; not solid) - real model has none, add slim
# low borders so the hall reads as a room
for c in (FZ0+0.4, FZ1-0.4):
    add_rc((FX0+FX1)/2, c, FX1-FX0-6, 1.0, 0.3, 0xB4AE9EFF)
for c in (FX0+0.4, FX1-0.4):
    add_rc(c, (FZ0+FZ1)/2, 0.3, 1.0, FZ1-FZ0-6, 0xB4AE9EFF)

with open(OUT_C, 'w', encoding='utf-8') as f:
    f.write("// Rec Center: open plaza + central reception (walls from Scene.glb).\n{\n")
    f.write("\n".join(boxes))
    f.write("\n}\n")
with open(OUT_H, 'w', encoding='utf-8') as f:
    f.write("// Auto-generated solid colliders (Rec Center central block + rails).\n")
    f.write("static const ColBox CENTER_COLLIDERS[] = {\n")
    f.write("\n".join(cols))
    f.write(f"\n}};\nstatic const int CENTER_COLLIDER_COUNT = {len(cols)};\n")

print('wrote', OUT_C, len(boxes), 'boxes;', OUT_H, len(cols), 'colliders')