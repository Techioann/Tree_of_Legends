"""Editor tool (NOT PIE): forests as FT_Tree foliage (cuttable) on L_World, from the heightmap Saved/World/L_World.r16 (heights, slope)
and Saved/World/L_World_layout.json (exclusions). Clustered by value noise, jittered grid.
    py "<project>/Tests/World/BuildForest.py" [max_trees]      default 12000
Clears all foliage instances in the open level first (L_World has no other foliage). Does not save. Writes Saved/BuildForest.json."""
import unreal, json, math, random, sys, array
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir())
lay = json.loads((saved / 'World' / 'L_World_layout.json').read_text())
N, XY, ZS = lay['N'], lay['XY'], lay['ZS']
MAXT = int(sys.argv[1]) if len(sys.argv) > 1 else 12000
hm = array.array('H'); hm.frombytes((saved / 'World' / 'L_World.r16').read_bytes())
KV = 100 * 128 / ZS
r = {}

def hraw(i, j):
    i = min(N - 1, max(0, i)); j = min(N - 1, max(0, j))
    return (hm[j * N + i] - 32768) / KV                      # meters
def hgt(x, y):                                               # x,y meters, bilinear
    fx = x * 100 / XY + (N - 1) / 2; fy = y * 100 / XY + (N - 1) / 2
    i, j = int(math.floor(fx)), int(math.floor(fy)); tx, ty = fx - i, fy - j
    a, b, c, d = hraw(i, j), hraw(i + 1, j), hraw(i, j + 1), hraw(i + 1, j + 1)
    return (a * (1 - tx) + b * tx) * (1 - ty) + (c * (1 - tx) + d * tx) * ty
def slope_deg(x, y):
    e = XY / 100.0
    gx = (hgt(x + e, y) - hgt(x - e, y)) / (2 * e); gy = (hgt(x, y + e) - hgt(x, y - e)) / (2 * e)
    return math.degrees(math.atan(math.hypot(gx, gy)))

def hsh(ix, iy, s):
    h = (ix * 374761393 + iy * 668265263 + s * 1442695041) & 0xffffffff
    h = ((h ^ (h >> 13)) * 1274126177) & 0xffffffff
    return ((h ^ (h >> 16)) & 0xffffffff) / 4294967295.0
def vn(x, y, s):
    ix, iy = math.floor(x), math.floor(y); fx, fy = x - ix, y - iy
    fx, fy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
    a, b, c, d = hsh(ix, iy, s), hsh(ix + 1, iy, s), hsh(ix, iy + 1, s), hsh(ix + 1, iy + 1, s)
    return (a + (b - a) * fx) + ((c + (d - c) * fx) - (a + (b - a) * fx)) * fy
def forest_density(x, y):
    return 0.6 * vn(x / 520, y / 520, 7) + 0.3 * vn(x / 170, y / 170, 8) + 0.1 * vn(x / 60, y / 60, 9)

lk = lay['lake']; river = lay['river']; pads = lay['pads']; caves = lay['caves']; vol = lay['volcanoes']
def seg_dist(px, py, ax, ay, bx, by):
    dx, dy = bx - ax, by - ay; t = max(0, min(1, ((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy + 1e-9)))
    return math.hypot(px - ax - t * dx, py - ay - t * dy)
def allowed(x, y, z):
    if max(abs(x), abs(y)) > 2550: return False
    if z > 170 or z < 1.0: return False
    if math.hypot(x - lk['x'], y - lk['y']) < lk['R'] + 40: return False
    for p in pads:
        if math.hypot(x - p['x'], y - p['y']) < p['r'] * 2.0: return False
    for c in caves:
        if math.hypot(x - c['x'], y - c['y']) < 45: return False
    for v in vol:
        if math.hypot(x - v['x'], y - v['y']) < v['rc'] * 3: return False
    for i in range(len(river) - 1):
        if seg_dist(x, y, river[i]['x'], river[i]['y'], river[i + 1]['x'], river[i + 1]['y']) < 38: return False
    return True

world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
ft = unreal.load_asset('/Game/Meshes/Foliage/FT_Tree')
smin = ft.get_editor_property('scale_x'); lo, hi = smin.min, smin.max
r['scale'] = [lo, hi]
# clear existing foliage in the level
cleared = 0
for ifa in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.InstancedFoliageActor):
    for comp in ifa.get_components_by_class(unreal.InstancedStaticMeshComponent):
        cleared += comp.get_instance_count(); comp.clear_instances()
r['cleared'] = cleared

rng = random.Random(20261215)
SP = 19.0
cands = []
half = 2550
gx = -half
while gx < half:
    gy = -half
    while gy < half:
        x, y = gx + rng.uniform(-SP * .45, SP * .45), gy + rng.uniform(-SP * .45, SP * .45)
        d = forest_density(x, y)
        if d > 0.52 and rng.random() < min(1.0, (d - 0.52) * 7 + 0.25):
            z = hgt(x, y)
            if allowed(x, y, z) and slope_deg(x, y) < 27:
                cands.append((x, y, z))
        gy += SP
    gx += SP
r['candidates'] = len(cands)
rng.shuffle(cands)
cands = cands[:MAXT]
tfs = []
for x, y, z in cands:
    s = rng.uniform(lo, hi)
    tfs.append(unreal.Transform(location=unreal.Vector(x * 100, y * 100, z * 100 - 5), rotation=unreal.Rotator(roll=0, pitch=0, yaw=rng.uniform(0, 360)), scale=unreal.Vector(s, s, s)))
for i in range(0, len(tfs), 2000):
    unreal.InstancedFoliageActor.add_instances(world, ft, tfs[i:i + 2000])
r['placed'] = len(tfs)
r['ok'] = True
(saved / 'BuildForest.json').write_text(json.dumps(r, indent=1))
