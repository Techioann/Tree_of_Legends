"""Editor tool (NOT PIE): water for L_World_V2 - meandering river ribbons (Saved/World/River_*.obj, world cm) and the lake disc,
with /Game/Materials/M_LWorld_Water (from BuildWater2.py). Terrain heights are shifted by -minH. Idempotent (folder 'World/Water').
Writes Saved/BuildWaterV2.json."""
import unreal, json, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
from FixWaterCollision import strip  # the OBJ import adds one convex hull around the whole river: it blocked the base spawn
saved = Path(unreal.Paths.project_saved_dir())
lay = json.loads((saved / 'World' / 'L_World_V2_layout.json').read_text())
ZOFF = -lay['minH'] * 100.0
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
r = {'err': []}
FOLDER = 'World/Water'
for a in eas.get_all_level_actors():
    if str(a.get_folder_path()) == FOLDER: eas.destroy_actor(a)
water = unreal.load_asset('/Game/Materials/M_LWorld_Water')
if not water: r['err'].append('M_LWorld_Water missing')
def spawn(label, mesh, loc, scale):
    a = eas.spawn_actor_from_class(unreal.StaticMeshActor, loc, unreal.Rotator(0, 0, 0)); a.set_actor_label(label); a.set_folder_path(FOLDER)
    c = a.static_mesh_component; c.set_static_mesh(mesh); c.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    if water:
        for i in range(max(1, c.get_num_materials())): c.set_material(i, water)
    c.set_editor_property('cast_shadow', False)
    a.set_actor_scale3d(scale); return a
for rv in lay['rivers']:
    name = rv['name']
    t = unreal.AssetImportTask(); t.set_editor_property('filename', str(saved / 'World' / (name + '.obj')))
    t.set_editor_property('destination_path', '/Game/Meshes/World'); t.set_editor_property('destination_name', 'SM_' + name)
    t.set_editor_property('automated', True); t.set_editor_property('save', True); t.set_editor_property('replace_existing', True)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([t])
    m = unreal.load_asset('/Game/Meshes/World/SM_' + name)
    if not m: r['err'].append('import failed ' + name); continue
    r[name + '_collision'] = strip(m)
    b = m.get_bounding_box(); r[name + '_bounds_m'] = [round(v / 100, 1) for v in (b.min.x, b.min.y, b.min.z, b.max.x, b.max.y, b.max.z)]
    spawn(name, m, unreal.Vector(0, 0, ZOFF), unreal.Vector(1, 1, 1))
L = lay['lake']
cyl = unreal.load_asset('/Engine/BasicShapes/Cylinder')
spawn('Lake', cyl, unreal.Vector(L['x'] * 100, L['y'] * 100, L['level'] * 100 + ZOFF), unreal.Vector((L['Rmax'] + 10) * 2, (L['Rmax'] + 10) * 2, 0.02))
r['ok'] = True
(saved / 'BuildWaterV2.json').write_text(json.dumps(r, indent=1))
