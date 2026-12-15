"""Editor tool: inspects the MeshPartition actor in the current level. Writes Saved/ProbeMegaMesh.json."""
import unreal, json
from pathlib import Path
r = {}
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
for a in eas.get_all_level_actors():
    if a.get_class().get_name() != 'MeshPartition':
        continue
    r['label'] = a.get_actor_label()
    r['loc'] = str(a.get_actor_location())
    o, e = a.get_actor_bounds(False)
    r['bounds'] = [str(o), str(e)]
    r['comps'] = [(c.get_name(), c.get_class().get_name()) for c in a.get_components_by_class(unreal.ActorComponent)][:40]
    props = []
    for n in dir(a):
        if n.startswith('_') or n in dir(unreal.Actor):
            continue
        props.append(n)
    r['props'] = props
    for n in ('material', 'mesh_material', 'default_material', 'landscape_material'):
        try:
            r['prop_' + n] = str(a.get_editor_property(n))
        except Exception as ex:
            r['prop_' + n] = 'x'
w = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
for x, y in ((0, 15000), (-175000, -135000), (130000, 25000)):
    hit = unreal.SystemLibrary.line_trace_single(w, unreal.Vector(x, y, 200000), unreal.Vector(x, y, -200000), unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, True, [], unreal.DrawDebugTrace.NONE, True)
    r['trace_%d_%d' % (x, y)] = str(hit.to_tuple()[4]) if hit else None
Path(unreal.Paths.project_saved_dir(), 'ProbeMegaMesh.json').write_text(json.dumps(r, indent=1))
