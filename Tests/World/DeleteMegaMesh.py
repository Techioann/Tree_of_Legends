"""Editor tool: removes the MeshPartition actor and its Section_* base-modifier actors from the open level (to re-import terrain). Writes Saved/DeleteMegaMesh.json."""
import unreal, json
from pathlib import Path
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
gone = []
for a in eas.get_all_level_actors():
    lab, cls = a.get_actor_label(), a.get_class().get_name()
    if cls == 'MeshPartition' or (cls == 'Actor' and lab.startswith('Section_X')):
        gone.append(lab)
        eas.destroy_actor(a)
Path(unreal.Paths.project_saved_dir(), 'DeleteMegaMesh.json').write_text(json.dumps(gone))
