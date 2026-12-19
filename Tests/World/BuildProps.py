"""Editor tool (NOT PIE): small props at the structures of L_World_V2 (folder World/Details/Props): crate stacks next to the shop,
the seller plate and the home, and a wooden fence (posts + rails, gate towards the town) around the home. Uses the meshes from
BuildDetails.py meshes. Ground height from traces (ignores the structures). Idempotent. Does not save. Writes Saved/BuildProps.json."""
import unreal, json, math, random
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir())
FOLDER = 'World/Details/Props'
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
r = {'err': [], 'placed': {}}
D = '/Game/Meshes/Details/'
crate, post, beam = unreal.load_asset(D + 'SM_Crate_W'), unreal.load_asset(D + 'SM_Post_W'), unreal.load_asset(D + 'SM_Beam_W')
actors = eas.get_all_level_actors()
for a in actors:
    if str(a.get_folder_path()) == FOLDER: a.destroy_actor()
actors = eas.get_all_level_actors()
byl = {a.get_actor_label(): a for a in actors}
structs = [byl[n] for n in ('Shop_Building', 'Shop_Counter', 'Seller_Plate', 'Home') if n in byl]
r['structures'] = [s.get_actor_label() for s in structs]
def ground(x, y):
    h = unreal.SystemLibrary.line_trace_single(world, unreal.Vector(x, y, 60000), unreal.Vector(x, y, -5000), unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, True, structs, unreal.DrawDebugTrace.NONE, True)
    return h.to_tuple()[4].z if h else None
def spawn(mesh, label, x, y, z, yaw, s=(1, 1, 1), pitch=0.0):
    a = eas.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(x, y, z), unreal.Rotator(roll=0, pitch=pitch, yaw=yaw))
    a.set_actor_label(label); a.set_folder_path(FOLDER); a.set_actor_scale3d(unreal.Vector(*s))
    c = a.static_mesh_component; c.set_static_mesh(mesh); c.set_mobility(unreal.ComponentMobility.STATIC); c.set_collision_profile_name('BlockAll')
    r['placed'][label.split('_')[0]] = r['placed'].get(label.split('_')[0], 0) + 1
    return a
rng = random.Random(1512)
def crate_stack(cx, cy, tag):
    g = ground(cx, cy)
    if g is None: r['err'].append('no ground at ' + tag); return
    yaw = rng.uniform(0, 90)
    spots = [(0, 0, 0), (105, 0, 0), (0, 105, 0), (50, 50, 100)][:rng.randint(2, 4)]
    for i, (dx, dy, dz) in enumerate(spots):
        c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
        x, y = cx + dx * c - dy * s, cy + dx * s + dy * c
        gz = g if dz else (ground(x, y) or g)
        spawn(crate, 'Crate_%s_%d' % (tag, i), x, y, gz + dz - 3, yaw + rng.uniform(-8, 8))
for s in structs:
    o, e = s.get_actor_bounds(False, True)
    rad = math.hypot(e.x, e.y)
    r.setdefault('bounds', {})[s.get_actor_label()] = [round(o.x), round(o.y), round(e.x), round(e.y)]
    if s.get_actor_label() == 'Shop_Counter': continue
    for k, ang in enumerate((40, 140, 230)):
        d = rad + rng.uniform(250, 450)
        crate_stack(o.x + math.cos(math.radians(ang)) * d, o.y + math.sin(math.radians(ang)) * d, '%s%d' % (s.get_actor_label(), k))
# fence around the home, gate facing the town (0, 15000)
if 'Home' in byl:
    o, e = byl['Home'].get_actor_bounds(False, True)
    R = math.hypot(e.x, e.y) + 700
    gate = math.atan2(15000 - o.y, 0 - o.x)
    n = int(2 * math.pi * R / 250)
    prev = None
    g0 = None
    for i in range(n + 1):
        a = i / n * 2 * math.pi
        da = abs((a - gate + math.pi) % (2 * math.pi) - math.pi)
        x, y = o.x + math.cos(a) * R, o.y + math.sin(a) * R
        g = g0 if i == n else ground(x, y)   # closing segment: a new trace would hit the top of post 0
        if i == 0: g0 = g
        if da < 300 / R or g is None: prev = None; continue
        if i < n: spawn(post, 'FencePost_%d' % i, x, y, g - 30, 0, (1, 1, 1.05))
        if prev:
            px, py, pg = prev
            mx, my, mz = (x + px) / 2, (y + py) / 2, (g + pg) / 2
            L = math.hypot(x - px, y - py)
            pitch = math.degrees(math.atan2(g - pg, L))
            for hz in (45, 95):
                spawn(beam, 'FenceRail_%d_%d' % (i, hz), mx, my, mz + hz, math.degrees(math.atan2(y - py, x - px)), (L / 100 * 1.04, 0.5, 0.7), pitch)
        prev = (x, y, g)
    r['fence_radius_cm'] = round(R)
r['ok'] = not r['err']
(saved / 'BuildProps.json').write_text(json.dumps(r, indent=1))
