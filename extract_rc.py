import struct, json
import numpy as np

SRC = r'C:\Users\Пользователь\Desktop\rec center model\Scene.glb'
DIV = 12.5  # units per meter (calibrated: a ~25-unit-tall door = ~2 m)

data = open(SRC, 'rb').read()
jl, jt = struct.unpack('<II', data[12:20])
j = json.loads(data[20:20 + jl].decode('utf-8'))
acc = j['accessors']; bv = j['bufferViews']; meshes = j['meshes']; nodes = j['nodes']
b0 = data[20 + jl:]

def quat_to_mat(x, y, z, w):
    return np.array([
        [1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
        [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
        [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])

boxes = []  # each: (cx, cy, cz, sx, sy, sz) in meters
for ni, n in enumerate(nodes):
    if 'mesh' not in n:
        continue
    for pr in meshes[n['mesh']].get('primitives', []):
        if 'POSITION' not in pr.get('attributes', {}):
            continue
        pa = acc[pr['attributes']['POSITION']]
        v = bv[pa['bufferView']]
        off = v.get('byteOffset', 0) + pa.get('byteOffset', 0)
        pts = np.frombuffer(b0[off:off + 12 * pa['count']], dtype='<f4').reshape(pa['count'], 3)
        s = np.array(n.get('scale', [1, 1, 1]))
        R = quat_to_mat(*n.get('rotation', [0, 0, 0, 1]))
        t = np.array(n.get('translation', [0, 0, 0]))
        world = (pts * s) @ R.T + t
        mn = world.min(axis=0); mx = world.max(axis=0)
        c = (mx + mn) / 2.0; d = mx - mn
        boxes.append((c[0] / DIV, c[1] / DIV, c[2] / DIV, d[0] / DIV, d[1] / DIV, d[2] / DIV))
        break

print('total boxes:', len(boxes))
arr = np.array(boxes)
print('overall AABB (m): min', arr[:, :3].min(axis=0).round(2), 'max', arr[:, :3].max(axis=0).round(2))

# architectural: any dimension > 4 m
arch = arr[(arr[:,3] > 4) | (arr[:,4] > 4) | (arr[:,5] > 4)]
print('large (any dim > 4 m):', len(arch))
# write full box list to CSV for inspection
with open(r'C:\Users\Пользователь\Documents\MultiTool\HomeChats\Chat-11\reccenter_boxes.csv', 'w', encoding='utf-8') as f:
    f.write('cx,cy,cz,sx,sy,sz\n')
    for b in boxes:
        f.write(','.join(f'{x:.3f}' for x in b) + '\n')
print('saved reccenter_boxes.csv')
# summary: floor-like (sy<1, sx&sz>5)
floor = arr[(arr[:,4] < 1) & (arr[:,3] > 5) & (arr[:,5] > 5)]
print('floor-like:', len(floor))
wall = arr[(arr[:,4] > 2) & (arr[:,4] < 8) & ((arr[:,3] < 1.5) | (arr[:,5] < 1.5))]
print('wall-like (tall thin):', len(wall))