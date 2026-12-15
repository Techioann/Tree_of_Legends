"""Editor tool (NOT PIE): walkable cave interiors for L_World_V2. Imports Saved/World/SM_CaveIn_<cave>.obj (made by GenCaveInterior.js) to
/Game/Meshes/Structures, rock material, complex-as-simple collision, and places one StaticMeshActor '<cave>_Interior' (folder World/Caves)
on each cave ModifierActor transform (from Saved/BuildCavesV2.json). Idempotent. Does not save the level. Writes Saved/BuildCaveInteriors.json."""
import unreal, json
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir())
caves = json.loads((saved / 'BuildCavesV2.json').read_text())['caves']
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
r = {'err': [], 'caves': []}
rock = unreal.load_asset('/Game/Materials/M_LWorld_Rock')
labels = {c['name'] + '_Interior' for c in caves}
for a in eas.get_all_level_actors():
    if a.get_actor_label() in labels: eas.destroy_actor(a)
tasks = []
for c in caves:
    t = unreal.AssetImportTask(); t.set_editor_property('filename', str(saved / 'World' / ('SM_CaveIn_%s.obj' % c['name'])))
    t.set_editor_property('destination_path', '/Game/Meshes/Structures'); t.set_editor_property('destination_name', 'SM_CaveIn_' + c['name'])
    t.set_editor_property('automated', True); t.set_editor_property('save', True); t.set_editor_property('replace_existing', True)
    tasks.append(t)
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
for c in caves:
    path = '/Game/Meshes/Structures/SM_CaveIn_' + c['name']
    mesh = unreal.load_asset(path)
    if mesh is None: r['err'].append('import failed ' + path); continue
    mesh.set_material(0, rock)
    bs = mesh.get_editor_property('body_setup')
    bs.set_editor_property('collision_trace_flag', unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
    unreal.EditorAssetLibrary.save_loaded_asset(mesh, False)
    x, y, z = c['loc']
    a = eas.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(x, y, z), unreal.Rotator(0, 0, c['yaw']))
    a.set_actor_label(c['name'] + '_Interior'); a.set_folder_path('World/Caves')
    smc = a.static_mesh_component
    smc.set_static_mesh(mesh); smc.set_mobility(unreal.ComponentMobility.STATIC)
    smc.set_collision_profile_name('BlockAll')
    b = mesh.get_bounding_box()
    r['caves'].append({'name': c['name'], 'tris': mesh.get_num_triangles(0), 'bounds_cm': [round(b.min.x), round(b.min.y), round(b.min.z), round(b.max.x), round(b.max.y), round(b.max.z)],
                       'trace_flag': str(bs.get_editor_property('collision_trace_flag'))})
r['ok'] = not r['err']
(saved / 'BuildCaveInteriors.json').write_text(json.dumps(r, indent=1))
