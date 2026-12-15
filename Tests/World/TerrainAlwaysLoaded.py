"""Editor tool (NOT PIE): lists World Partition 'is_spatially_loaded' of the Mesh Terrain actors (MeshPartition + Section_X*), PlayerStarts and
forest chunks; arg 'apply' sets MeshPartition + Section_X* to NOT spatially loaded (always loaded), so the terrain collision exists before the
player spawns (otherwise the player falls through while WP streams the cells in). Arg 'revert' sets them back to spatially loaded (streamed by distance - the
default; 'apply' did not stop the spawn fall and preceded a MeshConversion crash on 15.12.2026). Does not save. Writes Saved/TerrainAlwaysLoaded.json."""
import unreal, json, sys
from pathlib import Path
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
apply = 'apply' in sys.argv[1:]
revert = 'revert' in sys.argv[1:]
r = {'apply': apply, 'revert': revert, 'actors': {}, 'changed': 0}
for a in eas.get_all_level_actors():
    cls = a.get_class().get_name(); lab = a.get_actor_label()
    terrain = cls == 'MeshPartition' or lab.startswith('Section_X')
    if not (terrain or cls == 'PlayerStart' or lab.startswith('Forest_0') or lab.endswith('_Interior')): continue
    try: v = a.get_editor_property('is_spatially_loaded')
    except Exception as e: v = 'err ' + str(e)[:60]
    if apply and terrain and v is True:
        a.modify(); a.set_editor_property('is_spatially_loaded', False); r['changed'] += 1
        v = a.get_editor_property('is_spatially_loaded')
    if revert and lab.startswith('Section_X') and v is False:
        a.modify(); a.set_editor_property('is_spatially_loaded', True); r['changed'] += 1
        v = a.get_editor_property('is_spatially_loaded')
    r['actors'][lab] = [cls, v]
Path(unreal.Paths.project_saved_dir(), 'TerrainAlwaysLoaded.json').write_text(json.dumps(r, indent=1))
