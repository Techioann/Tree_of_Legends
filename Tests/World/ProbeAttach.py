"""Editor tool (read-only): finds HISM components of World/Forest and World/Details chunk actors that lost their attachment (world location != actor).
Also lists dirty packages. Writes Saved/ProbeAttach.json."""
import unreal, json
from pathlib import Path
r = {}
ex = {}
for a in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors():
    f = str(a.get_folder_path())
    if f not in ('World/Details', 'World/Forest'): continue
    d = r.setdefault(f, {'actors': 0, 'comps': 0, 'lost': 0, 'lost_instances': 0, 'lost_mesh': {}, 'lost_is_last': 0, 'lost_parent_none': 0})
    d['actors'] += 1; root = a.root_component; cs = a.get_components_by_class(unreal.InstancedStaticMeshComponent)
    for i, c in enumerate(cs):
        d['comps'] += 1
        if (c.get_world_location() - a.get_actor_location()).length() > 1:
            m = c.static_mesh.get_name(); d['lost'] += 1; d['lost_instances'] += c.get_instance_count(); d['lost_mesh'][m] = d['lost_mesh'].get(m, 0) + 1
            d['lost_is_last'] += i == len(cs) - 1; d['lost_parent_none'] += c.get_attach_parent() is None
    if f not in ex and cs:
        ex[f] = {'root': root.get_name() + ':' + root.get_class().get_name() if root else None, 'comps': [[c.get_name(), c.static_mesh.get_name(), c.get_attach_parent().get_name() if c.get_attach_parent() else None, str(c.get_editor_property('relative_location'))] for c in cs]}
r['example'] = ex
dm = [p.get_name() for p in unreal.EditorLoadingAndSavingUtils.get_dirty_map_packages()]; dc = [p.get_name() for p in unreal.EditorLoadingAndSavingUtils.get_dirty_content_packages()]
r['dirty'] = {'map': len(dm), 'map_ex': dm[:6], 'content': len(dc), 'content_ex': dc[:6]}
r['wp_api'] = [n for n in dir(unreal.WorldPartitionBlueprintLibrary) if 'load' in n or 'desc' in n]
Path(unreal.Paths.project_saved_dir(), 'ProbeAttach.json').write_text(json.dumps(r, indent=1))
