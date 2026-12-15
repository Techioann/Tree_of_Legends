"""Editor tool: creates /Game/Maps/L_World_V2 as a World Partition level (does nothing if it exists; then loads it). Writes Saved/NewLevelV2.json."""
import unreal, json
from pathlib import Path
P = '/Game/Maps/L_World_V2'
les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
r = {}
if unreal.EditorAssetLibrary.does_asset_exist(P):
    r['loaded'] = les.load_level(P)
else:
    r['created'] = les.new_level(P, True)
w = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
r['world'] = w.get_path_name()
try:
    r['partitioned'] = w.get_world_partition() is not None
except Exception as e:
    r['partitioned'] = 'err ' + str(e)
Path(unreal.Paths.project_saved_dir(), 'NewLevelV2.json').write_text(json.dumps(r))
