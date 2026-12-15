"""Editor tool: re-binds every Mesh Partition modifier in the open level to the MeshPartition actor and nudges its actor
(forces a preview rebuild). Writes Saved/RefreshModifiers.json."""
import unreal, json
from pathlib import Path
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
acts = eas.get_all_level_actors()
mp = [a for a in acts if a.get_class().get_name() == 'MeshPartition'][0]
r = []
for a in acts:
    if a.get_class().get_name() != 'ModifierActor': continue
    for c in a.get_components_by_class(unreal.ActorComponent):
        if hasattr(c, 'bp_set_affected_mega_mesh'):
            c.bp_set_affected_mega_mesh(mp)
            try:
                r.append([a.get_actor_label(), c.get_class().get_name(), str(c.get_editor_property('boolean_op')), str(c.get_editor_property('tool_mesh_embedding')), str(c.get_editor_property('mesh_source_mode'))])
            except Exception as e:
                r.append([a.get_actor_label(), str(e)[:120]])
    p = a.get_actor_location()
    a.set_actor_location(unreal.Vector(p.x, p.y, p.z + 1), False, False)
    a.set_actor_location(p, False, False)
Path(unreal.Paths.project_saved_dir(), 'RefreshModifiers.json').write_text(json.dumps(r, indent=1))
