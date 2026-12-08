#!/usr/bin/env python3
# FINAL Rec Center layout from Scene.glb: open 40x40 hall, stage facade along
# z=14.35 as three segments with two 3-m gaps (like the model), columns in
# front of it, low rails, two planters. Exactly 12 solid boxes.
Y0 = -2.5
OUT_C = r'C:\Users\Пользователь\Documents\MultiTool\HomeChats\Chat-11\rc_skeleton.c'
OUT_H = r'C:\Users\Пользователь\Documents\MultiTool\HomeChats\Chat-11\rc_skeleton_colliders.h'

boxes = []
cols = []
def add(x, z, w, h, d, col, solid=True):
    boxes.append(f"    rcBox({x:7.2f}f, {z:7.2f}f, {w:6.2f}f, {h:5.1f}f, {d:5.2f}f, 0x{col:08X}, {1 if solid else 0});")
    if solid:
        cols.append(f"    {{ {x-w/2:7.2f}f, {Y0:6.2f}f, {z-d/2:7.2f}f, {x+w/2:7.2f}f, {Y0+h:6.2f}f, {z+d/2:7.2f}f }},")

# main floor
add(0.0, 0.0, 40.0, 0.35, 40.0, 0xC9C4B8FF, solid=False)

# stage facade (z=14.35) in three segments with two door gaps at x -3..0 and 8..11
add(-15.5, 14.35, 12.0, 2.4, 0.6, 0xA69B8CFF)
add( 5.5,  14.35,  5.0, 2.4, 0.6, 0xA69B8CFF)
add(13.75, 14.35,  6.5, 2.4, 0.6, 0xA69B8CFF)

# stage columns in front of the facade (real model cluster x -12..-6, z -1.4)
for cx in [-12.0, -10.5, -9.0, -7.5, -6.0]:
    add(cx, -1.4, 0.7, 5.0, 0.7, 0x8F8476FF)

# low boundary rails (decor)
add(0.0, -19.4, 35.0, 0.6, 0.3, 0xB4AE9EFF, solid=False)
add(0.0,  19.4, 35.0, 0.6, 0.3, 0xB4AE9EFF, solid=False)
add(-19.4, 0.0, 0.3, 0.6, 35.0, 0xB4AE9EFF, solid=False)
add( 19.4, 0.0, 0.3, 0.6, 35.0, 0xB4AE9EFF, solid=False)

# planters
add(-8.0, -8.0, 1.0, 1.2, 6.0, 0x7A8A6AFF)
add( 8.0,  8.0, 1.0, 1.2, 6.0, 0x7A8A6AFF)

with open(OUT_C, 'w', encoding='utf-8') as f:
    f.write("// FINAL Rec Center from Scene.glb: open hall + stage facade (3 segs)\n{\n")
    f.write("\n".join(boxes))
    f.write("\n}\n")
with open(OUT_H, 'w', encoding='utf-8') as f:
    f.write("// Auto-generated solid colliders (Rec Center).\n")
    f.write("static const ColBox CENTER_COLLIDERS[] = {\n")
    f.write("\n".join(cols))
    f.write(f"\n}};\nstatic const int CENTER_COLLIDER_COUNT = {len(cols)};\n")
print('wrote', OUT_C, len(boxes), 'boxes;', OUT_H, len(cols), 'colliders')