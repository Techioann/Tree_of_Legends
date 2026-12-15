"""Editor tool: inspects MeshPartition definition + editor component. Writes Saved/ProbeMegaDef.json."""
import unreal, json
from pathlib import Path
r = {}
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
acts = eas.get_all_level_actors()
r['classes'] = sorted(set(a.get_class().get_name() for a in acts))
r['count'] = len(acts)
for a in acts:
    if a.get_class().get_name() != 'MeshPartition':
        continue
    d = a.get_mesh_partition_definition()
    r['def'] = d.get_path_name() if d else None
    if d:
        r['def_class'] = d.get_class().get_name()
        r['def_props'] = [n for n in dir(d) if not n.startswith('_') and n not in dir(unreal.Object)]
        for n in r['def_props']:
            try:
                v = d.get_editor_property(n)
                r['def_' + n] = str(v)[:300]
            except Exception:
                pass
    c = a.get_components_by_class(unreal.ActorComponent)
    for comp in c:
        if comp.get_class().get_name() == 'MeshPartitionEditorComponent':
            r['ed_props'] = [n for n in dir(comp) if not n.startswith('_') and n not in dir(unreal.ActorComponent)]
r['mp_classes'] = sorted(n for n in dir(unreal) if 'MeshPartition' in n or 'MegaMesh' in n)
Path(unreal.Paths.project_saved_dir(), 'ProbeMegaDef.json').write_text(json.dumps(r, indent=1))
