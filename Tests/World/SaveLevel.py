"""Editor tool: saves the current level (L_World) and dirty map-related assets. Writes Saved/SaveLevel.json."""
import unreal, json
from pathlib import Path
les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
ok = les.save_current_level()
Path(unreal.Paths.project_saved_dir(), 'SaveLevel.json').write_text(json.dumps({'saved_level': bool(ok)}))
