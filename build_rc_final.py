#!/usr/bin/env python3
# Final Rec Center skeleton: floor + central reception block (walls clipped to
# a compact island) + low perimeter rails. All from Scene.glb real layout.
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
# central island bounds (walls clipped to this box)
B0, B1 = -9.0, 9.0

panels = []
for (cx, cy, cz, sx, sy, sz) in DATA:
    if abs(cx) > 30 or abs(cz) > 30 or max(sx, sy, sz) > 60:
        continue
    if 1.5 < sy < 10 and min(sx, sz) < 1.5 and max(sx, sz) > 1:
        if sx >= sz:
            panels.append(('x', cz, cx-sx/2, cx+sx/2, sy))
        else:
            panels.append(('z', cx, cz-sz/2, cz+sz/2, sy))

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

# longest per line
walls.sort(key=lambda w: -(w[3]-w[2]))
long = []
seen = set()
for w in walls:
    k = (w[0], round(w[1]))
    if k in seen: continue
    seen.add(k)
    long.append(w)

# clip each wall to the central island
clipped = []
for (ax, c, a, b, h) in long:
    a2, b2 = max(a, B0), min(b, B1)
    if b2 - a2 < 1.5:      # wall ends outside the island
        continue
    clipped.append((ax, c, a2, b2, h))
clipped.sort(key=lambda w: (w[0], w[1], w[2]))
print('clipped walls:', len(clipped))

boxes = [f"    rcBox({(FX0+FX1)/2:6.2f}f, {(FZ0+FZ1)/2:6.2f}f, {FX1-FX0:5.1f}f, 0.35f, {FZ1-FZ0:5.1f}f, 0xC9C4B8FF, 0);  // main floor"]
cols = []

def add_rc(x, z, w, h, d, col, solid=1):
    boxes.append(f"    rcBox({x:7.2f}f, {z:7.2f}f, {w:6.2f}f, {h:5.1f}f, {d:4.2f}f, 0x{col:08X}, {solid});")
    if solid:
        cols.append(f"    {{ {x-w/2:8.2f}f, {Y0:6.2f}f, {z-d/2:8.2f}f, {x+w/2:8.2f}f, {Y0+h:6.2f}f, {z+d/2:8.2f}f }},")

on_x = sorted([w for w in clipped if w[0]=='x'], key=lambda w: w[1])
on_z = sorted([w for w in clipped if w[0]=='z'], key=lambda w: w[1])
print('x-walls:', len(on_x), 'z-walls:', len(on_z))

for w in on_x:
    ax, c, a, b, h = w
    add_rc((a+b)/2, c, b-a, min(h,6.0), WALL_T, 0xA69B8CFF)
for w in on_z:
    ax, c, a, b, h = w
    add_rc(c, (a+b)/2, WALL_T, min(h,6.0), b-a, 0xA69B8CFF)

# low perimeter rails (non-solid decor)
for c in (FZ0+0.4, FZ1-0.4):
    add_rc((FX0+FX1)/2, c, FX1-FX0-6, 1.0, 0.3, 0xB4AE9EFF, 0)
for c in (FX0+0.4, FX1-0.4):
    add_rc(c, (FZ0+FZ1)/2, 0.3, 1.0, FZ1-FZ0-6, 0xB4AE9EFF, 0)

with open(OUT_C, 'w', encoding='utf-8') as f:
    f.write("// Rec Center: open plaza + central island (clipped Scene.glb walls).\n{\n")
    f.write("\n".join(boxes))
    f.write("\n}\n")
with open(OUT_H, 'w', encoding='utf-8') as f:
    f.write("// Auto-generated solid colliders (Rec Center central island).\n")
    f.write("static const ColBox CENTER_COLLIDERS[] = {\n")
    f.write("\n".join(cols))
    f.write(f"\n}};\nstatic const int CENTER_COLLIDER_COUNT = {len(cols)};\n")

print('wrote', OUT_C, len(boxes), 'boxes;', OUT_H, len(cols), 'colliders')