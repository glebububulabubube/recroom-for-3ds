#!/usr/bin/env python3
# Build a clean, hand-tuned Rec Center skeleton from the REAL model layout.
# Main hall ~40x40 m (x -26..14, z -26..14, ground y -2.5), walls on the
# perimeter with door gaps, inner cross-walls and a second-floor gallery,
# all matching where the Scene.glb actually puts its architecture.
import math

OUT_C = r'C:\Users\Пользователь\Documents\MultiTool\HomeChats\Chat-11\rc_skeleton.c'
OUT_H = r'C:\Users\Пользователь\Documents\MultiTool\HomeChats\Chat-11\rc_skeleton_colliders.h'

# ==== The hall box (from the model's main floor) ====
X0, X1 = -26.0, 14.0
Z0, Z1 = -26.0, 14.0
Y0 = -2.5          # game floor
WALL_H = 6.0       # walls height (model walls ~4-6 m, taller ones near entrances)
WALL_T = 0.7

FLR_COL = 0xC9C4B8FF
WALL_COL = 0xA69B8CFF
COL_COL = 0x8F8476FF

def box(x, z, w, h, d, col, solid=True):
    return ('rcBox', (round(x,2), round(z,2), round(w,2), round(h,2), round(d,2), col, 1 if solid else 0))

def col(mn, mx):
    return tuple(round(v, 2) for v in mn) + tuple(round(v, 2) for v in mx)

boxes = []   # rcBox calls
cols = []    # colliders

def add_rc(x, z, w, h, d, col, solid=True):
    boxes.append(f"    rcBox({x:7.2f}f, {z:7.2f}f, {w:6.2f}f, {h:6.2f}f, {d:6.2f}f, 0x{col:08X}, {1 if solid else 0});")
    if solid:
        cols.append(f"    {{ {x-w/2:8.2f}f, {Y0:7.2f}f, {z-d/2:8.2f}f, {x+w/2:8.2f}f, {Y0+h:7.2f}f, {z+d/2:8.2f}f }},")

# ---- 1. Main floor slab (like the original) ----
add_rc((X0+X1)/2, (Z0+Z1)/2, X1-X0, 0.35, Z1-Z0, FLR_COL, solid=False)
boxes.append(f"    // floor slab above")

# ---- 2. Perimeter walls with door gaps ----
# Doors: on the east (x=14) two 3-m gaps, south (z=-26) a 5-m gap, west (x=-26) one gap,
# north (z=14) two gaps -> mirroring where the model has openings.
def wall_segments_axis(coord0, coord1, fix, axis, gaps, col, h=WALL_H, t=WALL_T, inset=0.0):
    """Place wall along fix = const, from coord0..coord1, cutting gaps (list of (a,b)).
       axis 'x' => wall runs along x; 'z' => along z."""
    pos = fix
    segs = []
    cur = coord0
    for (a, b) in sorted(gaps):
        if a > cur:
            segs.append((cur, a))
        cur = max(cur, b)
    if cur < coord1:
        segs.append((cur, coord1))
    for (a, b) in segs:
        if axis == 'x':
            add_rc((a+b)/2, pos, b-a, h, t, WALL_COL)
        else:
            add_rc(pos, (a+b)/2, t, h, b-a, WALL_COL)

# north wall z=14, from x=-26..14, doors at x -2..1 and 9..12
wall_segments_axis(X0, X1, Z1, 'x', [(-2, 1), (9, 12)], WALL_COL)
# south wall z=-26, door at x -8..-3
wall_segments_axis(X0, X1, Z0, 'x', [(-8, -3)], WALL_COL)
# west wall x=-26, door at z -6..-1
wall_segments_axis(Z0, Z1, X0, 'z', [(-6, -1)], WALL_COL)
# east wall x=14, doors at z -12..-8 and 5..9
wall_segments_axis(Z0, Z1, X1, 'z', [(-12, -8), (5, 9)], WALL_COL)

# ---- 3. Corner pillars (from the model's tall corner towers) ----
for cx, cz in [(X0+1.5, Z0+1.5), (X0+1.5, Z1-1.5), (X1-1.5, Z0+1.5), (X1-1.5, Z1-1.5)]:
    add_rc(cx, cz, 1.6, 8.0, 1.6, COL_COL)

# ---- 4. Inner L-shaped block (model: the reception/stage near x -8..-14, z -10..0)
add_rc(-10.0, -4.0, 5.0, 3.0, 9.0, WALL_COL)
add_rc(-12.0, -9.0, 4.0, 6.0, 2.0, COL_COL)   # tall column at corner

# ---- 5. Cross wall x=-4 from z=-26..14 (model: main divider) ----
wall_segments_axis(Z0, Z1, -4.0, 'z', [(-10, -6), (2, 6)], WALL_COL)

# ---- 6. Second-floor gallery (model: ledges near z=2-6, x -8..8, h ~4-6) ----
GAL_Y = 3.0
GAL_H = 0.4
add_rc((X0+6+X1)/2, 6.0, 20.0, GAL_H, 2.5, FLR_COL, solid=False)
add_rc(-8.0, -2.0, 2.5, GAL_H, 20.0, FLR_COL, solid=False)
# gallery railing
add_rc((X0+6)/2+0.5, 6.0, 18.0, 1.0, 0.3, WALL_COL)

with open(OUT_C, 'w', encoding='utf-8') as f:
    f.write("// Rec Center built from the real Scene.glb model layout (auto-generated skeleton).\n")
    f.write("// Main hall ~40x40 m, perimeter walls with doors, inner divider, second-floor gallery.\n")
    f.write("{\n" + "\n".join(boxes) + "\n}\n")
with open(OUT_H, 'w', encoding='utf-8') as f:
    f.write("// Auto-generated solid colliders mirroring the Rec Center skeleton.\n")
    f.write("static const ColBox CENTER_COLLIDERS[] = {\n" + "\n".join(cols) + "\n};\n")
    f.write(f"static const int CENTER_COLLIDER_COUNT = {len(cols)};\n")

print('wrote', OUT_C, len(boxes), 'boxes;', OUT_H, len(cols), 'colliders')