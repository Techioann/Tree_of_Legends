"""Editor tool (NOT PIE): forests as FT_Tree foliage (cuttable) on the L_World_V2 Mesh Terrain. Height and slope come from line traces
(so Boolean/Spline modifiers are respected); exclusions from Saved/World/L_World_V2_layout.json (rivers, lake, pads, caves, craters).
    py "<project>/Tests/World/BuildForestV2.py" [max_trees]      default 14000
Clears all foliage instances in the open level first. Does not save. Writes Saved/BuildForestV2.json."""
import unreal, json, math, random, sys
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir())
lay = json.loads((saved / 'World' / 'L_World_V2_layout.json').read_text())
ZOFF = -lay['minH']
MAXT = int(sys.argv[1]) if len(sys.argv) > 1 else 14000
r = {}
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
def trace(x, y):   # meters -> (layout height m, slope deg) or None
    hit = unreal.SystemLibrary.line_trace_single(world, unreal.Vector(x * 100, y * 100, 150000), unreal.Vector(x * 100, y * 100, -20000), unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, True, [], unreal.DrawDebugTrace.NONE, True)
    if not hit: return None
    t = hit.to_tuple()
    if t[9] is not None and t[9].get_class().get_name() not in ('MeshPartition', 'Actor') and 'Section' not in t[9].get_class().get_name():
        r.setdefault('hit_other', {}); k = t[9].get_class().get_name(); r['hit_other'][k] = r['hit_other'].get(k, 0) + 1
        return None
    n = t[7]
    return t[4].z / 100 - ZOFF, math.degrees(math.acos(max(-1, min(1, n.z))))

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

lk = lay['lake']; pads = lay['pads']; caves = lay['caves']; vol = lay['volcanoes']
rpts = [p for rv in lay['rivers'] for p in rv['pts']]   # [x, y, bed, width]
def allowed_xy(x, y):
    if max(abs(x), abs(y)) > 2600: return False
    if math.hypot(x - lk['x'], y - lk['y']) < lk['Rmax'] + 35: return False
    for p in pads:
        if math.hypot(x - p['x'], y - p['y']) < p['r'] * 1.6: return False
    for c in caves:
        if math.hypot(x - c['x'], y - c['y']) < 50: return False
    for v in vol:
        if math.hypot(x - v['x'], y - v['y']) < v['rc'] * 2.6: return False
    for p in rpts:
        if abs(x - p[0]) < 60 and abs(y - p[1]) < 60 and math.hypot(x - p[0], y - p[1]) < p[3] + 22: return False
    return True

ft = unreal.load_asset('/Game/Meshes/Foliage/FT_Tree')
smin = ft.get_editor_property('scale_x'); lo, hi = smin.min, smin.max
r['scale'] = [lo, hi]
cleared = 0
for ifa in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.InstancedFoliageActor):
    for comp in ifa.get_components_by_class(unreal.InstancedStaticMeshComponent):
        cleared += comp.get_instance_count(); comp.clear_instances()
r['cleared'] = cleared
rng = random.Random(20261215)
SP = 18.0
cands = []; rej = {'xy': 0, 'nohit': 0, 'height': 0, 'slope': 0}
half = 2600
gx = -half
while gx < half:
    gy = -half
    while gy < half:
        x, y = gx + rng.uniform(-SP * .45, SP * .45), gy + rng.uniform(-SP * .45, SP * .45)
        d = forest_density(x, y)
        if d > 0.5 and rng.random() < min(1.0, (d - 0.5) * 7 + 0.25):
            if not allowed_xy(x, y): rej['xy'] += 1
            else:
                t = trace(x, y)
                if t is None: rej['nohit'] += 1
                elif t[0] < lk['level'] + 1.5 or t[0] > 210: rej['height'] += 1
                elif t[1] > 28: rej['slope'] += 1
                else: cands.append((x, y, t[0] + ZOFF))
        gy += SP
    gx += SP
r['candidates'] = len(cands); r['rejected'] = rej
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
(saved / 'BuildForestV2.json').write_text(json.dumps(r, indent=1))
