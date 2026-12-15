"""Editor tool (NOT PIE): real cave holes in the L_World_V2 Mesh Terrain. Imports Saved/World/SM_CaveCut.obj (closed tube, +X into rock),
spawns one Mesh Partition ModifierActor + BooleanModifier (Subtract, Intersecting) per cave from Saved/World/L_World_V2_layout.json,
warm lights inside, lava discs + glow in volcano craters. Idempotent (folder 'World/Caves'). Arg1 'one' = only the first cave (test).
Writes Saved/BuildCavesV2.json."""
import unreal, json, math, sys
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir())
lay = json.loads((saved / 'World' / 'L_World_V2_layout.json').read_text())
ZOFF = -lay['minH']   # terrain actor sits at Z=0, heights are shifted by -minH
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
r = {'err': [], 'caves': []}
M = 100.0
FOLDER = 'World/Caves'
def sp(o, p, v):
    try: o.set_editor_property(p, v); return True
    except Exception as e: r['err'].append(p + ': ' + str(e)[:110]); return False
def ground(x, y):
    hit = unreal.SystemLibrary.line_trace_single(world, unreal.Vector(x, y, 200000), unreal.Vector(x, y, -50000), unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, False, [], unreal.DrawDebugTrace.NONE, True)
    return hit.to_tuple()[4].z if hit else None

mp = [a for a in eas.get_all_level_actors() if a.get_class().get_name() == 'MeshPartition']
if not mp:
    r['err'].append('no MeshPartition'); (saved / 'BuildCavesV2.json').write_text(json.dumps(r, indent=1)); raise SystemExit
mp = mp[0]

mesh_path = '/Game/Meshes/Structures/SM_CaveCut'
t = unreal.AssetImportTask(); t.set_editor_property('filename', str(saved / 'World' / 'SM_CaveCut.obj'))
t.set_editor_property('destination_path', '/Game/Meshes/Structures'); t.set_editor_property('destination_name', 'SM_CaveCut')
t.set_editor_property('automated', True); t.set_editor_property('save', True); t.set_editor_property('replace_existing', True)
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([t])
mesh = unreal.load_asset(mesh_path)
b = mesh.get_bounding_box(); r['cut_bounds'] = [b.min.x, b.min.y, b.min.z, b.max.x, b.max.y, b.max.z]
rock = unreal.load_asset('/Game/Materials/M_LWorld_Rock')
lava_mat = unreal.load_asset('/Game/Materials/M_LWorld_Lava')

for a in eas.get_all_level_actors():
    if str(a.get_folder_path()) == FOLDER: eas.destroy_actor(a)

sds = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
def add_component(actor, cls):
    handles = sds.k2_gather_subobject_data_for_instance(actor)
    p = unreal.AddNewSubobjectParams(parent_handle=handles[0], new_class=cls, blueprint_context=None)
    h, fail = sds.add_new_subobject(p)
    if not fail.is_empty(): r['err'].append('add_component: ' + str(fail))
    data = unreal.SubobjectDataBlueprintFunctionLibrary.get_data(h)
    return unreal.SubobjectDataBlueprintFunctionLibrary.get_object(data)

def light(label, loc, color, intensity, radius):
    a = eas.spawn_actor_from_class(unreal.PointLight, loc, unreal.Rotator(0, 0, 0)); a.set_actor_label(label); a.set_folder_path(FOLDER)
    c = a.get_component_by_class(unreal.PointLightComponent)
    sp(c, 'mobility', unreal.ComponentMobility.MOVABLE); sp(c, 'intensity', intensity); sp(c, 'light_color', color); sp(c, 'attenuation_radius', radius); sp(c, 'cast_shadows', True)

caves = lay['caves'][:1] if (len(sys.argv) > 1 and sys.argv[1] == 'one') else lay['caves']
for c in caves:
    x, y = c['x'] * M, c['y'] * M
    z = ground(x, y)
    if z is None: z = (c['z'] + ZOFF) * M
    yaw = c['yaw']
    act = eas.spawn_actor_from_class(unreal.ModifierActor, unreal.Vector(x, y, z - 30), unreal.Rotator(0, 0, yaw))
    act.set_actor_label(c['name']); act.set_folder_path(FOLDER)
    comp = add_component(act, unreal.BooleanModifier)
    if comp is None:
        r['err'].append('no component for ' + c['name']); continue
    sp(comp, 'mesh_source_mode', unreal.ModifierMeshSourceMode.STATIC_MESH)
    try: comp.bp_set_static_mesh(mesh)
    except Exception as e: r['err'].append('set mesh: ' + str(e)[:100]); sp(comp, 'static_mesh', mesh)
    sp(comp, 'boolean_op', unreal.BooleanOperation.SUBTRACT)
    sp(comp, 'tool_mesh_embedding', unreal.BooleanToolMeshEmbedding.INTERSECTING)
    sp(act, 'modifier', comp)
    try: comp.bp_set_affected_mega_mesh(mp)
    except Exception as e: r['err'].append('bind: ' + str(e)[:100])
    try: comp.post_edit_change()
    except Exception: pass
    # lights along the tunnel (local +X) and in the end chamber
    f = unreal.Vector(math.cos(math.radians(yaw)), math.sin(math.radians(yaw)), 0)
    for k, d in enumerate((8, 40, 90)):
        light('%s_Light%d' % (c['name'], k), unreal.Vector(x + f.x * d * M, y + f.y * d * M, z + 450), unreal.Color(255, 150, 70, 255), 3000.0 if d < 80 else 8000.0, 2500.0 if d < 80 else 4000.0)
    r['caves'].append({'name': c['name'], 'loc': [x, y, z], 'yaw': yaw, 'comp': comp.get_name()})

r['bool_props'] = [n for n in dir(unreal.BooleanModifier) if any(k in n for k in ('bool', 'embed', 'source', 'static_mesh', 'operator'))]
cyl = unreal.load_asset('/Engine/BasicShapes/Cylinder')
for v in lay['volcanoes']:
    zc = ground(v['x'] * M, v['y'] * M) or (v['craterH'] + ZOFF) * M
    rad = v['rc'] * 0.4
    a = eas.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(v['x'] * M, v['y'] * M, zc + 60), unreal.Rotator(0, 0, 0))
    a.set_actor_label('Lava_' + v['name']); a.set_folder_path(FOLDER)
    a.static_mesh_component.set_static_mesh(cyl); a.static_mesh_component.set_material(0, lava_mat); a.set_actor_scale3d(unreal.Vector(rad * 2, rad * 2, 0.02))
    a.static_mesh_component.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    light('LavaGlow_' + v['name'], unreal.Vector(v['x'] * M, v['y'] * M, zc + 2500), unreal.Color(255, 90, 20, 255), 200000.0, 12000.0)
r['ok'] = True
(saved / 'BuildCavesV2.json').write_text(json.dumps(r, indent=1))
