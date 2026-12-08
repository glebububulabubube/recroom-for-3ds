#!/usr/bin/env python3
# Build Rec Center from the REAL model walls/floors. Picks only the
# architectural skeleton that actually appears in Scene.glb: the main floor
# (~40x40 m), the long perimeter walls, the inner divider and the ledges.
import csv

BOXES = r'C:\Users\Пользователь\Documents\MultiTool\HomeChats\Chat-11\reccenter_boxes.csv'
OUT_C = r'C:\Users\Пользователь\Documents\MultiTool\HomeChats\Chat-11\rc_skeleton.c'
OUT_H = r'C:\Users\Пользователь\Documents\MultiTool\HomeChats\Chat-11\rc_skeleton_colliders.h'

DATA = [list(map(float, r)) for r in list(csv.reader(open(BOXES, encoding='utf-8')))[1:]]

# The model's real main-hall floor boundaries (from the floor map):
FX0, FX1 = -26.0, 14.0
FZ0, FZ1 = -26.0, 14.0
Y0 = -2.5
WALL_T = 0.7
MINWA = 6.0   # only walls longer than this are skeleton

# ---- collect real walls ----
walls = []      # (axis, const, c0, c1, cy, h)
floors = []     # (cx, cz, sx, sz, cy, thick)
for (cx, cy, cz, sx, sy, sz) in DATA:
    if abs(cx) > 30 or abs(cz) > 30:
        continue
    if max(sx, sy, sz) > 60:
        continue
    # floors: big flat
    if sy < 1.0 and min(sx, sz) > 5:
        floors.append((cx, cz, sx, sz, cy, sy))
    # walls: tall enough, thin in one axis, length > MINWA
    if 1.5 < sy < 12 and min(sx, sz) < 1.5 and max(sx, sz) > MINWA:
        if sx >= sz:   # runs along x, const z
            walls.append(('x', cz, cx - sx/2, cx + sx/2, cy, sy))
        else:
            walls.append(('z', cx, cz - sz/2, cz + sz/2, cy, sy))

print('raw walls:', len(walls), 'floors:', len(floors))

# ---- normalize to the same Y0, dedupe near-identical walls ----
def key(w, eps=0.7):
    axis, c, a, b, cy, h = w
    return (axis, round(c/eps), round(a/eps), round(b/eps))

seen = set(); walls2 = []
for w in walls:
    k = key(w)
    if k in seen: continue
    seen.add(k); walls2.append(w)
print('walls after dedupe:', len(walls2))

# ---- keep only walls that are part of the main hall envelope ----
def inside(a, b, lo, hi, pad=1.0):
    return a > lo - pad and b < hi + pad

main_walls = []
for w in walls2:
    axis, c, a, b, cy, h = w
    if axis == 'x':
        if c < FZ0 + 1.0 or c > FZ1 - 1.0:  # perimeter N/S walls
            if inside(a, b, FX0, FX1, pad=2.0):
                main_walls.append(w)
        else:  # inner divider walls
            main_walls.append(w)
    else:
        if c < FX0 + 1.0 or c > FX1 - 1.0:  # perimeter E/W walls
            if inside(a, b, FZ0, FZ1, pad=2.0):
                main_walls.append(w)
        else:
            main_walls.append(w)
print('main-hall walls:', len(main_walls))

# sort for readability
main_walls.sort(key=lambda w: (w[0], w[1]))

# ---- emit ----
boxes = [f"    rcBox({(FX0+FX1)/2:6.2f}f, {(FZ0+FZ1)/2:6.2f}f, {FX1-FX0:5.1f}f, 0.35f, {FZ1-FZ0:5.1f}f, 0xC9C4B8FF, 0);  // main floor slab"]
cols = []
for (axis, c, a, b, cy, h) in main_walls:
    h = min(h, 8.0)
    if axis == 'x':
        x = (a+b)/2; w = b-a; d = WALL_T
        boxes.append(f"    rcBox({x:7.2f}f, {c:7.2f}f, {w:6.2f}f, {h:5.1f}f, {d:4.2f}f, 0xA69B8CFF, 1);")
    else:
        x = c; w = WALL_T; d = b-a
        boxes.append(f"    rcBox({x:7.2f}f, {(a+b)/2:7.2f}f, {w:4.2f}f, {h:5.1f}f, {d:6.2f}f, 0xA69B8CFF, 1);")
    # collider (bottom at Y0)
    if axis == 'x':
        mx0, my0, mz0 = a, Y0, c - WALL_T/2
        mx1, my1, mz1 = b, Y0 + h, c + WALL_T/2
    else:
        mx0, my0, mz0 = c - WALL_T/2, Y0, a
        mx1, my1, mz1 = c + WALL_T/2, Y0 + h, b
    cols.append(f"    {{ {mx0:8.2f}f, {my0:6.2f}f, {mz0:8.2f}f, {mx1:8.2f}f, {my1:6.2f}f, {mz1:8.2f}f }},")

with open(OUT_C, 'w', encoding='utf-8') as f:
    f.write("// Rec Center: real walls/floors from Scene.glb (main hall ~40x40 m).\n")
    f.write("// Auto-generated; colliders mirror these boxes in rc_skeleton_colliders.h.\n{\n")
    f.write("\n".join(boxes))
    f.write("\n}\n")
with open(OUT_H, 'w', encoding='utf-8') as f:
    f.write("// Auto-generated solid colliders for the Rec Center (main hall walls).\n")
    f.write("static const ColBox CENTER_COLLIDERS[] = {\n")
    f.write("\n".join(cols))
    f.write(f"\n}};\nstatic const int CENTER_COLLIDER_COUNT = {len(cols)};\n")

print('wrote', OUT_C, len(boxes), 'boxes;', OUT_H, len(cols), 'colliders')