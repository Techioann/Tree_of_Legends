"""Editor tool: switches the Boolean modifiers of the branching caves (folder World/Caves/Net) to TRIM (hole only). Does not save. Writes Saved/TrimMouths.json."""
import unreal, json
from pathlib import Path
r = []
for a in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors():
    if str(a.get_folder_path()) != 'World/Caves/Net': continue
    for c in a.get_components_by_class(unreal.BooleanModifier):
        a.modify(); c.modify(); c.set_editor_property('boolean_op', unreal.BooleanOperation.TRIM); r.append([a.get_actor_label(), str(c.get_editor_property('boolean_op'))])
Path(unreal.Paths.project_saved_dir(), 'TrimMouths.json').write_text(json.dumps(r))
