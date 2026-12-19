"""Editor tool (NOT PIE): forest of L_World_V2 from Saved/World/Forest_points.json (Tests/World/GenForest.js): Wood + Iron trees as
chunk actors (folder World/Forest, label Forest_<cx>_<cy>, 500 m cells), each with a HierarchicalInstancedStaticMeshComponent per tree type
(FT_Tree / FT_TreeIron mesh, cull, body instance, shadow). Game code treats any ISM with a DT_Tree mesh as cuttable trees.
No Foliage API (crashes this World Partition map). Replaces BuildForestHISM.py output (deletes World/Forest first).
    py "<project>/Tests/World/BuildForestV3.py" [test]      test = only the first chunk
Does not save. Writes Saved/BuildForestV3.json."""
import unreal, json, math, sys
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir())
TEST = 'test' in sys.argv[1:]
CHUNK = 50000.0
FOLDER = 'World/Forest'
r = {'err': []}
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
sds = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
pts = json.loads((saved / 'World' / 'Forest_points.json').read_text())
types = {}
for key, ftp in (('wood', '/Game/Meshes/Foliage/FT_Tree'), ('iron', '/Game/Meshes/Foliage/FT_TreeIron')):
    ft = unreal.load_asset(ftp)
    if not ft: r['err'].append('missing ' + ftp); continue
    types[key] = {'mesh': ft.get_editor_property('mesh'), 'cull': ft.get_editor_property('cull_distance'),
                  'body': ft.get_editor_property('body_instance'), 'shadow': ft.get_editor_property('cast_shadow')}
    r[key + '_mesh'] = types[key]['mesh'].get_path_name()

def add_component(actor, cls):
    handles = sds.k2_gather_subobject_data_for_instance(actor)
    p = unreal.AddNewSubobjectParams(parent_handle=handles[0], new_class=cls, blueprint_context=None)
    h, fail = sds.add_new_subobject(p)
    if not fail.is_empty(): r['err'].append('add_component: ' + str(fail))
    return unreal.SubobjectDataBlueprintFunctionLibrary.get_object(unreal.SubobjectDataBlueprintFunctionLibrary.get_data(h))
try:
    r['deleted'] = 0
    for a in eas.get_all_level_actors():
        if str(a.get_folder_path()) == FOLDER: a.destroy_actor(); r['deleted'] += 1
    chunks = {}
    for key in types:
        for x, y, z, yaw, s in pts[key]:
            t = unreal.Transform(location=unreal.Vector(x, y, z), rotation=unreal.Rotator(roll=0, pitch=0, yaw=yaw), scale=unreal.Vector(s, s, s))
            chunks.setdefault((math.floor(x / CHUNK), math.floor(y / CHUNK)), {}).setdefault(key, []).append(t)
    keys = sorted(chunks)
    if TEST: keys = keys[:1]
    placed = {'wood': 0, 'iron': 0}
    for k in keys:
        zs = [t.translation.z for l in chunks[k].values() for t in l]
        act = eas.spawn_actor_from_class(unreal.Actor, unreal.Vector((k[0] + .5) * CHUNK, (k[1] + .5) * CHUNK, min(zs)), unreal.Rotator(0, 0, 0))
        act.set_actor_label('Forest_%d_%d' % k); act.set_folder_path(FOLDER)
        act.root_component.set_mobility(unreal.ComponentMobility.STATIC)   # else Static HISMs lose their attachment on map load
        for key, lst in chunks[k].items():
            T = types[key]
            c = add_component(act, unreal.HierarchicalInstancedStaticMeshComponent)
            if c is None: r['err'].append('no component %s' % str(k)); continue
            c.set_mobility(unreal.ComponentMobility.STATIC)
            c.set_static_mesh(T['mesh'])
            if T['cull']: c.set_cull_distances(T['cull'].min, T['cull'].max)
            if T['body']: c.set_editor_property('body_instance', T['body'])
            c.set_editor_property('cast_shadow', T['shadow'])
            c.add_instances(lst, False, True)
            placed[key] += c.get_instance_count()
            r.setdefault('collision', {})[key] = [str(c.get_collision_enabled()), str(c.get_collision_profile_name())]
    r['chunks'] = len(keys); r['placed'] = placed
    r['ok'] = not r['err']
except Exception:
    import traceback; r['error'] = traceback.format_exc()
(saved / 'BuildForestV3.json').write_text(json.dumps(r, indent=1))
