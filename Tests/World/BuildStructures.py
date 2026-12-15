"""Editor tool (NOT PIE): Shop (ST_Shop + BP_ShopCounter), Seller (BP_SellPlate) and Home (Travern mesh) on the flat pads, from
Saved/World/L_World_layout.json. Z comes from a trace to the Landscape. Idempotent (folder 'World/Structures'). Writes Saved/BuildStructures.json."""
import unreal, json, math, sys
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir())
lay = json.loads((saved / 'World' / (sys.argv[1] if len(sys.argv) > 1 else 'L_World_layout.json')).read_text())  # V2: L_World_V2_layout.json
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
r = {'placed': []}
M = 100.0
FOLDER = 'World/Structures'
for a in eas.get_all_level_actors():
    if a.get_folder_path() == FOLDER:
        eas.destroy_actor(a)

def ground(x, y):
    hit = unreal.SystemLibrary.line_trace_single(world, unreal.Vector(x, y, 200000), unreal.Vector(x, y, -50000), unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, False, [], unreal.DrawDebugTrace.NONE, True)
    if hit:
        try:
            return hit.to_tuple()[4].z
        except Exception:
            return None
    return None

pads = {p['name']: p for p in lay['pads']}
def place(label, obj, mx, my, yaw, mesh=None, scale=1.0):
    x, y = mx * M, my * M
    z = ground(x, y)
    if z is None:
        z = pads['Town']['h'] * M if 'Town' in pads else 500
        r.setdefault('no_ground', []).append(label)
    if mesh:
        a = eas.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(x, y, z), unreal.Rotator(0, 0, yaw))
        a.static_mesh_component.set_static_mesh(mesh)
        a.set_actor_scale3d(unreal.Vector(scale, scale, scale))
    else:
        a = eas.spawn_actor_from_class(obj, unreal.Vector(x, y, z), unreal.Rotator(0, 0, yaw))
    a.set_actor_label(label); a.set_folder_path(FOLDER)
    r['placed'].append([label, x, y, z, yaw])
    return a

t = pads['Town']
shop_mesh = unreal.load_asset('/Game/Meshes/Structures/ST_Shop')
home_mesh = unreal.load_asset('/Game/Meshes/Structures/Travern')
counter = unreal.load_class(None, '/Game/Blueprints/Actors/BP_ShopCounter.BP_ShopCounter_C')
plate = unreal.load_class(None, '/Game/Blueprints/Actors/BP_SellPlate.BP_SellPlate_C')
place('Shop_Building', None, t['x'] + 45, t['y'], 180, mesh=shop_mesh)
place('Shop_Counter', counter, t['x'] + 33, t['y'], 0)
place('Seller_Plate', plate, t['x'] - 35, t['y'] + 10, 0)
h = pads['Home']
place('Home', None, h['x'], h['y'], 200, mesh=home_mesh)
r['ok'] = True
(saved / 'BuildStructures.json').write_text(json.dumps(r, indent=1))
