"""Editor tool: clears the actor selection (Mesh Partition pauses its build pipeline while a modifier is selected). Writes Saved/SelectNone.json."""
import unreal, json
from pathlib import Path
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
before = [a.get_actor_label() for a in eas.get_selected_level_actors()]
eas.select_nothing()
Path(unreal.Paths.project_saved_dir(), 'SelectNone.json').write_text(json.dumps({'was_selected': before}))
