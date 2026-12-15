"""Editor tool (NOT PIE): reports water actors (folder World/Water) - collision settings, mesh simple collision, bounds,
and which PlayerStarts lie inside their bounds. Writes Saved/ProbeWater.json."""
import unreal, json
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir())
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
r = {'water': [], 'starts': []}
actors = eas.get_all_level_actors()
for a in actors:
    if isinstance(a, unreal.PlayerStart):
        p = a.get_actor_location(); r['starts'].append([a.get_actor_label(), round(p.x), round(p.y), round(p.z)])
for a in actors:
    if str(a.get_folder_path()) != 'World/Water' and 'River' not in a.get_actor_label() and 'Lake' not in a.get_actor_label(): continue
    e = {'label': a.get_actor_label(), 'class': a.get_class().get_name(), 'folder': str(a.get_folder_path())}
    for c in a.get_components_by_class(unreal.PrimitiveComponent):
        ce = {'comp': c.get_name(), 'collision': str(c.get_collision_enabled()), 'profile': str(c.get_collision_profile_name())}
        if isinstance(c, unreal.StaticMeshComponent) and c.static_mesh:
            m = c.static_mesh; ce['mesh'] = m.get_path_name()
            bs = m.get_editor_property('body_setup')
            if bs:
                ag = bs.get_editor_property('agg_geom')
                ce['simple'] = {k: len(ag.get_editor_property(k)) for k in ('box_elems', 'sphere_elems', 'sphyl_elems', 'convex_elems')}
                ce['trace_flag'] = str(bs.get_editor_property('collision_trace_flag'))
            ce['nanite'] = m.get_editor_property('nanite_settings').enabled
        e.setdefault('comps', []).append(ce)
    o, ext = a.get_actor_bounds(False)
    e['bounds_cm'] = [round(o.x - ext.x), round(o.y - ext.y), round(o.z - ext.z), round(o.x + ext.x), round(o.y + ext.y), round(o.z + ext.z)]
    e['starts_inside_bounds'] = [s[0] for s in r['starts'] if abs(s[1] - o.x) <= ext.x and abs(s[2] - o.y) <= ext.y]
    r['water'].append(e)
(saved / 'ProbeWater.json').write_text(json.dumps(r, indent=1))
