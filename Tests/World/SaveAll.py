"""Editor tool: saves the current level and every dirty map/content package (World Partition external actors included).
Writes Saved/SaveAll.json."""
import unreal, json
from pathlib import Path
r = {'level': unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).save_current_level(),
     'dirty': unreal.EditorLoadingAndSavingUtils.save_dirty_packages(True, True)}
Path(unreal.Paths.project_saved_dir(), 'SaveAll.json').write_text(json.dumps(r))
