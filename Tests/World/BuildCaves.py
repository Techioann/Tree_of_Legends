"""Editor tool (NOT PIE): imports Saved/World/SM_CaveTunnel.obj, places 3 cave mouths at the cliff foot (rear buried in the cliff),
warm lights inside, and lava discs + glow in the volcano craters. Idempotent (folder 'World/Caves'). Does not save the level.
Writes Saved/BuildCaves.json."""
import unreal, json, math, array
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir())
lay = json.loads((saved / 'World' / 'L_World_layout.json').read_text())
N, XY, ZS = lay['N'], lay['XY'], lay['ZS']
hm = array.array('H'); hm.frombytes((saved / 'World' / 'L_World.r16').read_bytes()); KV = 100 * 128 / ZS
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
mel = unreal.MaterialEditingLibrary
r = {'err': []}
M = 100.0
def sp(o, p, v):
    try: o.set_editor_property(p, v)
    except Exception as e: r['err'].append(p + ': ' + str(e)[:90])
def hraw(i, j):
    i = min(N - 1, max(0, i)); j = min(N - 1, max(0, j)); return (hm[j * N + i] - 32768) / KV
def hgt(x, y):
    fx = x * 100 / XY + (N - 1) / 2; fy = y * 100 / XY + (N - 1) / 2; i, j = int(math.floor(fx)), int(math.floor(fy)); tx, ty = fx - i, fy - j
    a, b, c, d = hraw(i, j), hraw(i + 1, j), hraw(i, j + 1), hraw(i + 1, j + 1); return (a * (1 - tx) + b * tx) * (1 - ty) + (c * (1 - tx) + d * tx) * ty

def make_mat(name, build):
    full = '/Game/Materials/' + name
    if unreal.EditorAssetLibrary.does_asset_exist(full):
        m = unreal.load_asset(full); mel.delete_all_material_expressions(m)
    else:
        m = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, '/Game/Materials', unreal.Material, unreal.MaterialFactoryNew())
    build(m); mel.recompile_material(m); unreal.EditorAssetLibrary.save_asset(full); return m
def c3(m, rgb, x, y, mul=1.0):
    e = mel.create_material_expression(m, unreal.MaterialExpressionConstant3Vector, x, y); e.set_editor_property('constant', unreal.LinearColor(rgb[0] * mul, rgb[1] * mul, rgb[2] * mul, 1)); return e
def cst(m, v, x, y):
    e = mel.create_material_expression(m, unreal.MaterialExpressionConstant, x, y); e.set_editor_property('r', v); return e
def rock(m):
    sp(m, 'two_sided', True)
    mel.connect_material_property(c3(m, (0.07, 0.065, 0.06), -300, 0), '', unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(cst(m, 0.95, -300, 100), '', unreal.MaterialProperty.MP_ROUGHNESS)
def lava(m):
    mel.connect_material_property(c3(m, (0.02, 0.005, 0.0), -300, 0), '', unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(c3(m, (1.0, 0.22, 0.02), -300, 150, 12.0), '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
rock_mat = make_mat('M_LWorld_Rock', rock); lava_mat = make_mat('M_LWorld_Lava', lava)

# import mesh
mesh_path = '/Game/Meshes/Structures/SM_CaveTunnel'
if not unreal.EditorAssetLibrary.does_asset_exist(mesh_path):
    t = unreal.AssetImportTask(); t.set_editor_property('filename', str(saved / 'World' / 'SM_CaveTunnel.obj'))
    t.set_editor_property('destination_path', '/Game/Meshes/Structures'); t.set_editor_property('destination_name', 'SM_CaveTunnel')
    t.set_editor_property('automated', True); t.set_editor_property('save', True); t.set_editor_property('replace_existing', True)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([t])
mesh = unreal.load_asset(mesh_path)
if not mesh:
    r['err'].append('cave mesh import failed'); (saved / 'BuildCaves.json').write_text(json.dumps(r, indent=1)); raise SystemExit
b = mesh.get_bounding_box(); r['bounds'] = [b.min.x, b.min.y, b.min.z, b.max.x, b.max.y, b.max.z]
try:
    bs = mesh.get_editor_property('body_setup'); bs.set_editor_property('collision_trace_flag', unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
    mesh.set_material(0, rock_mat)
except Exception as e:
    r['err'].append('mesh setup: ' + str(e)[:100])
unreal.EditorAssetLibrary.save_loaded_asset(mesh)

for a in eas.get_all_level_actors():
    if a.get_folder_path() == 'World/Caves': eas.destroy_actor(a)
def spawn_mesh(label, m, loc, rot, scale, mat):
    a = eas.spawn_actor_from_class(unreal.StaticMeshActor, loc, rot); a.set_actor_label(label); a.set_folder_path('World/Caves')
    c = a.static_mesh_component; c.set_static_mesh(m); c.set_material(0, mat); a.set_actor_scale3d(scale); return a
def light(label, loc, color, intensity, radius):
    a = eas.spawn_actor_from_class(unreal.PointLight, loc, unreal.Rotator(0, 0, 0)); a.set_actor_label(label); a.set_folder_path('World/Caves')
    c = a.get_component_by_class(unreal.PointLightComponent)
    sp(c, 'mobility', unreal.ComponentMobility.MOVABLE); sp(c, 'intensity', intensity); sp(c, 'light_color', color); sp(c, 'attenuation_radius', radius); sp(c, 'cast_shadows', False)

r['caves'] = []
for k, cx in enumerate((-1200, -300, 700)):
    base = hgt(cx, 700); yf = None
    y = 700.0
    while y < 1900:
        if hgt(cx, y) > base + 30: yf = y; break
        y += 5
    if yf is None: r['err'].append('no cliff at x=%d' % cx); continue
    floor = hgt(cx, yf - 25)
    cy = yf + 12.0
    spawn_mesh('CaveMouth_%d' % k, mesh, unreal.Vector(cx * M, cy * M, (floor - 0.2) * M), unreal.Rotator(0, 0, 90), unreal.Vector(1, 1, 1), rock_mat)
    light('CaveLight_%d_a' % k, unreal.Vector(cx * M, (cy - 6) * M, (floor + 3) * M), unreal.Color(255, 150, 70, 255), 1500.0, 1600.0)
    light('CaveLight_%d_b' % k, unreal.Vector(cx * M, (cy + 8) * M, (floor + 3) * M), unreal.Color(255, 120, 50, 255), 1500.0, 1600.0)
    r['caves'].append({'x': cx, 'y_entrance': cy - 20, 'floor': floor})

cyl = unreal.load_asset('/Engine/BasicShapes/Cylinder')
for v in lay['volcanoes']:
    rad = v['rc'] * 0.4
    z = v['craterH']
    a = spawn_mesh('Lava_' + v['name'], cyl, unreal.Vector(v['x'] * M, v['y'] * M, (z + 0.6) * M), unreal.Rotator(0, 0, 0), unreal.Vector(rad * 2, rad * 2, 0.02), lava_mat)
    a.static_mesh_component.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    light('LavaGlow_' + v['name'], unreal.Vector(v['x'] * M, v['y'] * M, (z + 25) * M), unreal.Color(255, 90, 20, 255), 200000.0, 12000.0)
r['ok'] = True
(saved / 'BuildCaves.json').write_text(json.dumps(r, indent=1))
