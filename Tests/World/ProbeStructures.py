"""Editor tool: bounds of structure meshes + components of BP_ShopCounter / BP_SellPlate. Writes Saved/ProbeStructures.json."""
import unreal, json
from pathlib import Path
r = {}
for p in ('ST_Shop', 'Travern', 'SM_Box', 'SM_Plank'):
    m = unreal.load_asset('/Game/Meshes/Structures/' + p)
    b = m.get_bounding_box()
    r[p] = {'min': [b.min.x, b.min.y, b.min.z], 'max': [b.max.x, b.max.y, b.max.z], 'tris': m.get_num_triangles(0) if hasattr(m, 'get_num_triangles') else None}
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
for p in ('BP_ShopCounter', 'BP_SellPlate'):
    c = unreal.load_class(None, '/Game/Blueprints/Actors/%s.%s_C' % (p, p))
    a = eas.spawn_actor_from_class(c, unreal.Vector(0, 0, 100000))
    comps = []
    for comp in a.get_components_by_class(unreal.SceneComponent):
        e = {'name': comp.get_name(), 'class': comp.get_class().get_name()}
        if isinstance(comp, unreal.StaticMeshComponent) and comp.static_mesh:
            e['mesh'] = comp.static_mesh.get_path_name()
        comps.append(e)
    o, ext = a.get_actor_bounds(False)
    r[p] = {'components': comps, 'origin': [o.x, o.y, o.z], 'extent': [ext.x, ext.y, ext.z]}
    eas.destroy_actor(a)
Path(unreal.Paths.project_saved_dir(), 'ProbeStructures.json').write_text(json.dumps(r, indent=1))
