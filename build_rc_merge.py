#!/usr/bin/env python3
# Merge the model's fragmented wall panels into long clean walls with door gaps.
# Then emit a tidy skeleton: floor + perimeter walls + inner divider.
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

# ---- collect raw wall panels ----
panels = []   # (axis, const, c0, c1, h)
for (cx, cy, cz, sx, sy, sz) in DATA:
    if abs(cx) > 30 or abs(cz) > 30 or max(sx, sy, sz) > 60:
        continue
    if 1.5 < sy < 12 and min(sx, sz) < 1.5 and max(sx, sz) > 2:
        if sx >= sz:
            panels.append(('x', round(cz, 2), cx - sx/2, cx + sx/2, sy))
        else:
            panels.append(('z', round(cx, 2), cz - sz/2, cz + sz/2, sy))

# ---- merge panels that lie on the same line (const within 0.6m) and overlap ----
def merge_line(ps):
    ps = sorted(ps, key=lambda p: p[2])
    out = []
    cur = ps[0]
    for p in ps[1:]:
        if p[2] <= cur[3] + 1.0 and abs(p[4] - cur[4]) < 1.5:
            cur = (cur[0], cur[1], cur[2], max(cur[3], p[3]), max(cur[4], p[4]))
        else:
            out.append(cur); cur = p
    out.append(cur)
    return out

groups = defaultdict(list)
for p in panels:
    axis, c, a, b, h = p
    groups[(axis, round(c / 0.6))].append(p)

walls = []
for (axis, cbucket), ps in groups.items():
    # determine const from a real panel
    const = ps[0][1]
    merged = merge_line(ps)
    for (ax, c, a, b, h) in merged:
        walls.append((ax, const, a, b, h))

walls.sort(key=lambda w: (w[0], w[1]))
print('merged walls:', len(walls))

# ---- keep walls that lie in / along the main hall envelope ----
def keep(w):
    axis, c, a, b, h = w
    if axis == 'x':
        if FZ0 - 1 < c < FZ1 + 1 and a < FX1 + 2 and b > FX0 - 2:
            return True
    else:
        if FX0 - 1 < c < FX1 + 1 and a < FZ1 + 2 and b > FZ0 - 2:
            return True
    return False

walls = [w for w in walls if keep(w)]
print('inside hall:', len(walls))

# ---- classify ----
perim = []  # near the outer edges
inner = []  # inside
for w in walls:
    axis, c, a, b, h = w
    if axis == 'x':
        (perim if (c <= FZ0 + 1.5 or c >= FZ1 - 1.5) else inner).append(w)
    else:
        (perim if (c <= FX0 + 1.5 or c >= FX1 - 1.5) else inner).append(w)

# long perimeter walls only
perim = [w for w in perim if (w[3] - w[2]) > 8]
perim.sort(key=lambda w: (w[0], w[1]))
# inner: only substantial (length > 8)
inner = [w for w in inner if (w[3] - w[2]) > 8]
inner.sort(key=lambda w: (w[0], w[1]))

print('perimeter:', len(perim), 'inner:', len(inner))

# ---- emit ----
boxes = [f"    rcBox({(FX0+FX1)/2:6.2f}f, {(FZ0+FZ1)/2:6.2f}f, {FX1-FX0:5.1f}f, 0.35f, {FZ1-FZ0:5.1f}f, 0xC9C4B8FF, 0);  // main floor"]
cols = []

def add_rc(x, z, w, h, d, col):
    boxes.append(f"    rcBox({x:7.2f}f, {z:7.2f}f, {w:6.2f}f, {h:5.1f}f, {d:4.2f}f, 0x{col:08X}, 1);")
    cols.append(f"    {{ {x-w/2:8.2f}f, {Y0:6.2f}f, {z-d/2:8.2f}f, {x+w/2:8.2f}f, {Y0+h:6.2f}f, {z+d/2:8.2f}f }},")

for w in perim:
    axis, c, a, b, h = w
    h = min(h, 6.0)
    if axis == 'x':
        add_rc((a+b)/2, c, b-a, h, WALL_T, 0xA69B8CFF)
    else:
        add_rc(c, (a+b)/2, WALL_T, h, b-a, 0xA69B8CFF)
for w in inner:
    axis, c, a, b, h = w
    h = min(h, 6.0)
    if axis == 'x':
        add_rc((a+b)/2, c, b-a, h, WALL_T, 0xA69B8CFF)
    else:
        add_rc(c, (a+b)/2, WALL_T, h, b-a, 0xA69B8CFF)

with open(OUT_C, 'w', encoding='utf-8') as f:
    f.write("// Rec Center: merged real walls from Scene.glb (main hall ~40x40 m).\n{\n")
    f.write("\n".join(boxes))
    f.write("\n}\n")
with open(OUT_H, 'w', encoding='utf-8') as f:
    f.write("// Auto-generated solid colliders (Rec Center walls).\n")
    f.write("static const ColBox CENTER_COLLIDERS[] = {\n")
    f.write("\n".join(cols))
    f.write(f"\n}};\nstatic const int CENTER_COLLIDER_COUNT = {len(cols)};\n")

print('wrote', OUT_C, len(boxes), 'boxes;', OUT_H, len(cols), 'colliders')