"""Editor tool: loads every actor of the open World Partition level in the editor (so scripts can see/edit spatially loaded actors).
Writes Saved/LoadAllWP.json."""
import unreal, json
from pathlib import Path
r = {}
lib = unreal.WorldPartitionBlueprintLibrary
descs = lib.get_actor_descs()
r['descs'] = len(descs)
guids = [d.guid for d in descs]
try:
    r['loaded'] = lib.load_actors(guids)
except Exception as e:
    r['err'] = str(e)
r['actors_now'] = len(unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors())
Path(unreal.Paths.project_saved_dir(), 'LoadAllWP.json').write_text(json.dumps(r, default=str))
