"""Editor tool: toggles boolean_op of every BooleanModifier (UNION -> SUBTRACT) so PostEditChange forces a Mesh Partition preview rebuild.
Writes Saved/ToggleBooleans.json."""
import unreal, json
from pathlib import Path
r = []
for a in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors():
    if a.get_class().get_name() != 'ModifierActor': continue
    for c in a.get_components_by_class(unreal.BooleanModifier):
        c.set_editor_property('boolean_op', unreal.BooleanOperation.UNION)
        c.set_editor_property('boolean_op', unreal.BooleanOperation.SUBTRACT)
        r.append(a.get_actor_label())
Path(unreal.Paths.project_saved_dir(), 'ToggleBooleans.json').write_text(json.dumps(r))
