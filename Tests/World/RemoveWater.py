"""Editor tool: deletes WaterZone / WaterBody* / WaterBrushManager actors from the open level. Writes Saved/RemoveWater.json."""
import unreal, json
from pathlib import Path
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
gone = []
for a in eas.get_all_level_actors():
    c = a.get_class().get_name()
    if c.startswith('WaterBody') or c == 'WaterZone' or 'WaterBrush' in c or 'WaterBrush' in a.get_name() or c == 'Landscape_WaterBrushManager_C':
        gone.append(a.get_name() + ' [' + c + ']'); eas.destroy_actor(a)
Path(unreal.Paths.project_saved_dir(), 'RemoveWater.json').write_text(json.dumps(gone, indent=1))
