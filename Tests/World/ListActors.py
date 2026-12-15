"""Editor tool: lists actors of the open level (label, class, folder, components). Writes Saved/ListActors.json."""
import unreal, json
from pathlib import Path
out = []
for a in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors():
    out.append([a.get_actor_label(), a.get_class().get_name(), str(a.get_folder_path()), [c.get_class().get_name() for c in a.get_components_by_class(unreal.ActorComponent)][:4]])
Path(unreal.Paths.project_saved_dir(), 'ListActors.json').write_text(json.dumps(out))
