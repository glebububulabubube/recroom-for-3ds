#!/usr/bin/env python3
# Build the Rec Center skeleton from the real Scene.glb model.
# Scale: model domain (~ +-28m around main hall) -> game floor (+-20m).
import csv, re, math

BOXES = r'C:\Users\Пользователь\Documents\MultiTool\HomeChats\Chat-11\reccenter_boxes.csv'
OUT_C = r'C:\Users\Пользователь\Documents\MultiTool\HomeChats\Chat-11\rc_skeleton.c'
OUT_H = r'C:\Users\Пользователь\Documents\MultiTool\HomeChats\Chat-11\rc_skeleton_colliders.h'

DATA = [list(map(float, r)) for r in list(csv.reader(open(BOXES, encoding='utf-8')))[1:]]

# --- 1. Filter "architecture" in the main-hall zone -------------------------
# Keep boxes whose centre is within +-28 m and that look like floors/walls/columns.
ARCH = []
for (cx, cy, cz, sx, sy, sz) in DATA:
    if abs(cx) > 28 or abs(cz) > 28:
        continue
    if max(sx, sy, sz) > 60:      # corrupted giants
        continue
    # floor slab / big flat piece
    is_floor = sy < 1.2 and sx > 1.5 and sz > 1.5
    # wall / column (thin in one horizontal axis)
    is_wall  = 1.2 < sy < 12 and min(sx, sz) < 1.5 and max(sx, sz) > 1.5
    # big vertical piece (pillar, tower)
    is_tower = sy > 3 and sx < 3 and sz < 3
    if is_floor or is_wall or is_tower:
        ARCH.append((cx, cy, cz, sx, sy, sz))

print('ARCH boxes:', len(ARCH))

# --- 2. Scale: map model x,z (already in meters) onto game floor ------------
# model visible main hall spans roughly x in [-28,28], z in [-28,28]
# game plaza floor spans x,z in [-20,20]
SX = 20.0 / 28.0
SZ = 20.0 / 28.0

def to_game(b):
    cx, cy, cz, sx, sy, sz = b
    return (cx * SX, cy, cz * SZ, sx * SX, sy, sz * SZ)

GAME = [to_game(b) for b in ARCH]

# --- 3. Deduplicate: merge boxes that overlap a lot on the same footprint ----
# We keep this simple: drop boxes fully contained in a bigger box.
GAME2 = []
for i, a in enumerate(GAME):
    ax0, ay0, az0 = a[0]-a[3]/2, a[1]-a[4]/2, a[2]-a[5]/2
    ax1, ay1, az1 = a[0]+a[3]/2, a[1]+a[4]/2, a[2]+a[5]/2
    contained = False
    for j, b in enumerate(GAME):
        if i == j: continue
        bx0, by0, bz0 = b[0]-b[3]/2, b[1]-b[4]/2, b[2]-b[5]/2
        bx1, by1, bz1 = b[0]+b[3]/2, b[1]+b[4]/2, b[2]+b[5]/2
        if (ax0 >= bx0-0.01 and ax1 <= bx1+0.01 and
            az0 >= bz0-0.01 and az1 <= bz1+0.01 and
            ay0 >= by0-0.01 and ay1 <= by1+0.01 and
            b[3]*b[4]*b[5] > a[3]*a[4]*a[5] * 1.5):
            contained = True
            break
    if not contained:
        GAME2.append(a)
print('after dedupe:', len(GAME2))

# --- 4. Clamp Y so the floor sits at -2.5 and nothing goes below -4 ---------
MINY = -2.5
FINAL = []
for (cx, cy, cz, sx, sy, sz) in GAME2:
    # shift so bottom of the box is at MINY (floor) unless it's a floating piece
    bottom = cy - sy/2
    if abs(bottom - (-0.5)) < 2.0:   # main-floor pieces
        cy = MINY + sy/2
    elif bottom < MINY:              # anything poking below floor gets lifted
        cy = MINY + sy/2
    elif bottom < -4:                # basement junk above floor level = skip
        continue
    FINAL.append((cx, cy, cz, sx, sy, sz))

# cap height so camera doesn't clip far walls: y top <= 10
FINAL = [(cx, cy, cz, sx, min(sy, 10), sz) for (cx, cy, cz, sx, sy, sz) in FINAL]
print('final boxes:', len(FINAL))

# --- 5. Emit C code ---------------------------------------------------------
COLOR_WALL = 0xA69B8CFF
COLOR_FLR  = 0xC9C4B8FF
COLOR_COL  = 0x8F8476FF

def color_of(b):
    cx, cy, cz, sx, sy, sz = b
    if sy < 1.2: return COLOR_FLR
    if min(sx, sz) < 1.5: return COLOR_WALL
    return COLOR_COL

lines_c = []
lines_h = []
for b in FINAL:
    cx, cy, cz, sx, sy, sz = b
    col = color_of(b)
    solid = 1 if sy >= 0.4 else 0   # only substantial boxes are solid
    lines_c.append(
        f"    rcBox({cx:8.2f}f, {cz:8.2f}f, {sx:6.2f}f, {sy:6.2f}f, {sz:6.2f}f, 0x{col:08X}, {solid});")
    if solid:
        mx0, my0, mz0 = cx - sx/2, cy - sy/2, cz - sz/2
        mx1, my1, mz1 = cx + sx/2, cy + sy/2, cz + sz/2
        lines_h.append(
            f"    {{ {mx0:8.2f}f, {my0:7.2f}f, {mz0:8.2f}f, {mx1:8.2f}f, {my1:7.2f}f, {mz1:8.2f}f }},")

with open(OUT_C, 'w', encoding='utf-8') as f:
    f.write("// Rec Center built from the real Scene.glb skeleton (auto-generated).\n")
    f.write("// Main hall, corridors, columns, second-level ledges.\n")
    f.write("{\n" + "\n".join(lines_c) + "\n}\n")
with open(OUT_H, 'w', encoding='utf-8') as f:
    f.write("// Auto-generated solid colliders mirroring the Rec Center skeleton.\n")
    f.write("static const ColBox CENTER_COLLIDERS[] = {\n" + "\n".join(lines_h) + "\n};\n")
    f.write(f"static const int CENTER_COLLIDER_COUNT = {len(lines_h)};\n")

print('wrote', OUT_C, len(lines_c), 'rcBox lines')
print('wrote', OUT_H, len(lines_h), 'colliders')