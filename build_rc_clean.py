#!/usr/bin/env python3
# Clean, intentional Rec Center layout. The Scene.glb model is too noisy to
# rebuild wall-by-wall, but its layout is clear: one big open hall (~40x40 m)
# with nothing structural in the middle. So we build: the floor slab, low
# boundary rails, 4 corner towers, and a central stage block (platform +
# 4 columns) for spawn interest. Clean, no holes, colliders match boxes.
import csv

Y0 = -2.5

boxes = []
cols = []

def add(x, z, w, h, d, col, solid=True):
    boxes.append(f"    rcBox({x:6.2f}f, {z:6.2f}f, {w:5.2f}f, {h:5.1f}f, {d:5.2f}f, 0x{col:08X}, {1 if solid else 0});")
    if solid:
        cols.append(f"    {{ {x-w/2:7.2f}f, {Y0:6.2f}f, {z-d/2:7.2f}f, {x+w/2:7.2f}f, {Y0+h:6.2f}f, {z+d/2:7.2f}f }},")

# ---- 1. Floor slab (40x40, like the model) ----
add(0.0, 0.0, 40.0, 0.35, 40.0, 0xC9C4B8FF, solid=False)

# ---- 2. Low boundary rails (decor, not solid) ----
add(0.0, -19.6, 36.0, 1.0, 0.3, 0xB4AE9EFF, solid=False)
add(0.0,  19.6, 36.0, 1.0, 0.3, 0xB4AE9EFF, solid=False)
add(-19.6, 0.0, 0.3, 1.0, 36.0, 0xB4AE9EFF, solid=False)
add( 19.6, 0.0, 0.3, 1.0, 36.0, 0xB4AE9EFF, solid=False)

# ---- 3. Corner towers (8 m high, visible landmarks) ----
for cx, cz in [(-19.5, -19.5), (-19.5, 19.5), (19.5, -19.5), (19.5, 19.5)]:
    add(cx, cz, 1.5, 8.0, 1.5, 0x5D5348FF)

# ---- 4. Central stage (platform + 4 columns) ----
add(0.0, 0.0, 8.0, 0.5, 8.0, 0x8F8476FF, solid=False)   # stage platform
for dx, dz in [(-3.5, -3.5), (-3.5, 3.5), (3.5, -3.5), (3.5, 3.5)]:
    add(dx, dz, 0.9, 4.0, 0.9, 0x8F8476FF)               # columns on stage

# ---- 5. Two low inner planters/decor (like the model's planters) ----
add(-8.0, -8.0, 1.0, 1.2, 6.0, 0x7A8A6AFF)
add( 8.0,  8.0, 1.0, 1.2, 6.0, 0x7A8A6AFF)

OUT_C = r'C:\Users\Пользователь\Documents\MultiTool\HomeChats\Chat-11\rc_skeleton.c'
OUT_H = r'C:\Users\Пользователь\Documents\MultiTool\HomeChats\Chat-11\rc_skeleton_colliders.h'
with open(OUT_C, 'w', encoding='utf-8') as f:
    f.write("// Rec Center: clean layout after studying Scene.glb (open hall + stage).\n{\n")
    f.write("\n".join(boxes))
    f.write("\n}\n")
with open(OUT_H, 'w', encoding='utf-8') as f:
    f.write("// Auto-generated solid colliders (Rec Center).\n")
    f.write("static const ColBox CENTER_COLLIDERS[] = {\n")
    f.write("\n".join(cols))
    f.write(f"\n}};\nstatic const int CENTER_COLLIDER_COUNT = {len(cols)};\n")
print('wrote', OUT_C, len(boxes), 'boxes;', OUT_H, len(cols), 'colliders')