"""Editor tool (NOT PIE): simple water (no Water plugin): M_LWorld_Water + a lake disc and a river made of tilted planes, from
Saved/World/L_World_layout.json. Idempotent (folder 'World/Water' is cleared first). Does not save the level. Writes Saved/BuildWater2.json."""
import unreal, json, math
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir())
lay = json.loads((saved / 'World' / 'L_World_layout.json').read_text())
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
mel = unreal.MaterialEditingLibrary
r = {'err': []}
M = 100.0
PATH, NAME = '/Game/Materials', 'M_LWorld_Water'
full = PATH + '/' + NAME

def sp(o, p, v):
    try:
        o.set_editor_property(p, v)
    except Exception as e:
        r['err'].append(p + ': ' + str(e)[:80])

if not unreal.EditorAssetLibrary.does_asset_exist(full):
    mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(NAME, PATH, unreal.Material, unreal.MaterialFactoryNew())
    sp(mat, 'blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    sp(mat, 'translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    sp(mat, 'two_sided', True)
    def n(cls, x, y): return mel.create_material_expression(mat, cls, x, y)
    c = n(unreal.MaterialExpressionConstant3Vector, -400, 0); c.set_editor_property('constant', unreal.LinearColor(0.012, 0.09, 0.11, 1))
    mel.connect_material_property(c, '', unreal.MaterialProperty.MP_BASE_COLOR)
    o = n(unreal.MaterialExpressionConstant, -400, 150); o.set_editor_property('r', 0.72); mel.connect_material_property(o, '', unreal.MaterialProperty.MP_OPACITY)
    ro = n(unreal.MaterialExpressionConstant, -400, 250); ro.set_editor_property('r', 0.04); mel.connect_material_property(ro, '', unreal.MaterialProperty.MP_ROUGHNESS)
    sc = n(unreal.MaterialExpressionConstant, -400, 350); sc.set_editor_property('r', 0.9); mel.connect_material_property(sc, '', unreal.MaterialProperty.MP_SPECULAR)
    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_asset(full)
mat = unreal.load_asset(full)

for a in eas.get_all_level_actors():
    if a.get_folder_path() == 'World/Water':
        eas.destroy_actor(a)

plane = unreal.load_asset('/Engine/BasicShapes/Plane')
cyl = unreal.load_asset('/Engine/BasicShapes/Cylinder')

def spawn(mesh, label, loc, rot, scale):
    a = eas.spawn_actor_from_class(unreal.StaticMeshActor, loc, rot)
    a.set_actor_label(label); a.set_folder_path('World/Water')
    comp = a.static_mesh_component
    comp.set_static_mesh(mesh)
    comp.set_material(0, mat)
    comp.set_editor_property('cast_shadow', False)
    comp.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    a.set_actor_scale3d(scale)
    return a

lk = lay['lake']
spawn(cyl, 'Lake', unreal.Vector(lk['x'] * M, lk['y'] * M, lk['level'] * M), unreal.Rotator(0, 0, 0), unreal.Vector((lk['R'] + 8) * 2, (lk['R'] + 8) * 2, 0.02))
pts = lay['river']
W = 34.0
for i in range(len(pts) - 1):
    a, b = pts[i], pts[i + 1]
    za, zb = a['z'] + 1.4, b['z'] + 1.4
    dx, dy, dz = b['x'] - a['x'], b['y'] - a['y'], zb - za
    ln = math.hypot(dx, dy)
    yaw = math.degrees(math.atan2(dy, dx)); pitch = -math.degrees(math.atan2(dz, ln))
    spawn(plane, 'River_%02d' % i, unreal.Vector((a['x'] + b['x']) / 2 * M, (a['y'] + b['y']) / 2 * M, (za + zb) / 2 * M),
          unreal.Rotator(0, pitch, yaw), unreal.Vector(ln * 1.01, W, 1))
r['segments'] = len(pts) - 1
r['ok'] = True
(saved / 'BuildWater2.json').write_text(json.dumps(r, indent=1))
