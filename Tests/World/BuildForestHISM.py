"""Editor tool (NOT PIE): forests on the L_World_V2 Mesh Terrain as chunk actors (folder World/Forest, label Forest_<cx>_<cy>, 500 m cells),
each with one HierarchicalInstancedStaticMeshComponent using FT_Tree's mesh + cull/collision settings. Game code treats any
InstancedStaticMeshComponent with a DT_Tree mesh as cuttable trees (same path as foliage). The Foliage API (InstancedFoliageActor.add_instances)
crashes the editor in this World Partition map (FoliageEdit null deref, 15.12.2026) - do not use it here.
Height/slope from line traces; exclusions from Saved/World/L_World_V2_layout.json (rivers, lake, pads, caves, craters).
    py "<project>/Tests/World/BuildForestHISM.py" [max_trees] [test]      default 14000; test = only the first chunk
Deletes previous World/Forest actors first. Does not save. Writes Saved/BuildForestHISM.json."""
import unreal, json, math, random, sys
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir())
lay = json.loads((saved / 'World' / 'L_World_V2_layout.json').read_text())
ZOFF = -lay['minH']
args = sys.argv[1:]
MAXT = int(args[0]) if args and args[0].isdigit() else 14000
TEST = 'test' in args
CHUNK = 500.0
FOLDER = 'World/Forest'
r = {'err': []}
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
sds = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()

def trace(x, y):   # meters -> (layout height m, slope deg) or None
    hit = unreal.SystemLibrary.line_trace_single(world, unreal.Vector(x * 100, y * 100, 150000), unreal.Vector(x * 100, y * 100, -20000), unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, True, [], unreal.DrawDebugTrace.NONE, True)
    if not hit: return None
    t = hit.to_tuple()
    comp = t[10]
    if comp is None or 'Preview' not in comp.get_class().get_name() and 'DynamicMesh' not in comp.get_class().get_name():
        k = comp.get_class().get_name() if comp else 'None'
        r.setdefault('hit_other', {}); r['hit_other'][k] = r['hit_other'].get(k, 0) + 1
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

def gp(o, n, d=None):
    try: return o.get_editor_property(n)
    except Exception as e: r['err'].append('get %s: %s' % (n, str(e)[:80])); return d
ft = unreal.load_asset('/Game/Meshes/Foliage/FT_Tree')
sc = gp(ft, 'scale_x'); lo, hi = (sc.min, sc.max) if sc else (0.3, 0.6)
mesh = gp(ft, 'mesh'); cull = gp(ft, 'cull_distance'); body = gp(ft, 'body_instance'); shadow = gp(ft, 'cast_shadow', True)
r['scale'] = [lo, hi]; r['mesh'] = mesh.get_path_name() if mesh else None; r['cull'] = [cull.min, cull.max] if cull else None
if mesh is None: raise RuntimeError('FT_Tree has no mesh')

deleted = 0
for a in eas.get_all_level_actors():
    if str(a.get_folder_path()) == FOLDER: a.destroy_actor(); deleted += 1
r['deleted'] = deleted

def add_component(actor, cls):
    handles = sds.k2_gather_subobject_data_for_instance(actor)
    p = unreal.AddNewSubobjectParams(parent_handle=handles[0], new_class=cls, blueprint_context=None)
    h, fail = sds.add_new_subobject(p)
    if not fail.is_empty(): r['err'].append('add_component: ' + str(fail))
    return unreal.SubobjectDataBlueprintFunctionLibrary.get_object(unreal.SubobjectDataBlueprintFunctionLibrary.get_data(h))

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

chunks = {}
for x, y, z in cands:
    s = rng.uniform(lo, hi)
    t = unreal.Transform(location=unreal.Vector(x * 100, y * 100, z * 100 - 5), rotation=unreal.Rotator(roll=0, pitch=0, yaw=rng.uniform(0, 360)), scale=unreal.Vector(s, s, s))
    chunks.setdefault((math.floor(x / CHUNK), math.floor(y / CHUNK)), []).append(t)
keys = sorted(chunks)
if TEST: keys = keys[:1]
placed = 0; comp = None
for k in keys:
    zs = [t.translation.z for t in chunks[k]]
    act = eas.spawn_actor_from_class(unreal.Actor, unreal.Vector((k[0] + .5) * CHUNK * 100, (k[1] + .5) * CHUNK * 100, min(zs)), unreal.Rotator(0, 0, 0))
    act.set_actor_label('Forest_%d_%d' % k); act.set_folder_path(FOLDER)
    comp = add_component(act, unreal.HierarchicalInstancedStaticMeshComponent)
    if comp is None: r['err'].append('no component %s' % str(k)); continue
    comp.set_mobility(unreal.ComponentMobility.STATIC)
    comp.set_static_mesh(mesh)
    if cull: comp.set_cull_distances(cull.min, cull.max)
    if body: comp.set_editor_property('body_instance', body)
    comp.set_editor_property('cast_shadow', shadow)
    comp.add_instances(chunks[k], False, True)
    placed += comp.get_instance_count()
r['chunks'] = len(keys); r['placed'] = placed
if comp:
    r['collision'] = str(comp.get_collision_enabled()); r['profile'] = str(comp.get_collision_profile_name())
r['ok'] = True
(saved / 'BuildForestHISM.json').write_text(json.dumps(r, indent=1))
