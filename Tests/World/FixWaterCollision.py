"""Editor tool (NOT PIE): river meshes must never block anything. The OBJ import gave SM_River_A/B one auto convex hull each
(a solid block around the whole 2 km ribbon, it covered the base PlayerStart). Removes all simple collision, sets
CTF_USE_SIMPLE_AS_COMPLEX (no triangle collision either), disables Nanite when the material is translucent, saves the meshes.
Keeps the water actors on NoCollision. Also used by BuildWaterV2.py. Writes Saved/FixWaterCollision.json."""
import unreal, json
from pathlib import Path

def strip(mesh):
    out = {'mesh': mesh.get_path_name()}
    sme = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    sme.remove_collisions(mesh)
    bs = mesh.get_editor_property('body_setup')
    if bs:
        bs.set_editor_property('collision_trace_flag', unreal.CollisionTraceFlag.CTF_USE_SIMPLE_AS_COMPLEX)
        ag = bs.get_editor_property('agg_geom')
        out['simple_left'] = sum(len(ag.get_editor_property(k)) for k in ('box_elems', 'sphere_elems', 'sphyl_elems', 'convex_elems'))
    mat = mesh.get_material(0)
    base = mat.get_base_material() if mat else None
    out['blend'] = str(base.get_editor_property('blend_mode')) if base else None
    ns = mesh.get_editor_property('nanite_settings')
    if ns.enabled and out['blend'] and 'TRANSLUCENT' in out['blend']:
        ns.enabled = False; mesh.set_editor_property('nanite_settings', ns); out['nanite_disabled'] = True
    out['nanite'] = mesh.get_editor_property('nanite_settings').enabled
    unreal.EditorAssetLibrary.save_loaded_asset(mesh, False)
    return out

if __name__ == '__main__':
    saved = Path(unreal.Paths.project_saved_dir())
    r = {'meshes': [], 'actors': []}
    for n in ('River_A', 'River_B'):
        m = unreal.load_asset('/Game/Meshes/World/SM_' + n)
        if m: r['meshes'].append(strip(m))
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    for a in eas.get_all_level_actors():
        if str(a.get_folder_path()) == 'World/Water' and isinstance(a, unreal.StaticMeshActor):
            c = a.static_mesh_component
            if c.get_collision_enabled() != unreal.CollisionEnabled.NO_COLLISION:
                c.set_collision_profile_name('NoCollision'); c.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
            r['actors'].append([a.get_actor_label(), str(c.get_collision_profile_name())])
    r['ok'] = all(x.get('simple_left', 1) == 0 for x in r['meshes']) and len(r['meshes']) == 2
    (saved / 'FixWaterCollision.json').write_text(json.dumps(r, indent=1))
