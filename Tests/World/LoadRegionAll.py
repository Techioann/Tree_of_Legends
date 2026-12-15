"""Editor tool: spawns (once) a LocationVolume 'LV_WholeMap' covering the whole L_World_V2 map and loads it (World Partition
editor loaded region, needed for Mesh Partition preview rebuilds). Writes Saved/LoadRegionAll.json."""
import unreal, json
from pathlib import Path
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
r = {'api': [n for n in dir(unreal.LocationVolume) if n in ('load', 'unload', 'is_loaded')]}
lv = [a for a in eas.get_all_level_actors() if a.get_actor_label() == 'LV_WholeMap']
if lv: lv = lv[0]
else:
    lv = eas.spawn_actor_from_class(unreal.LocationVolume, unreal.Vector(0, 0, 30000), unreal.Rotator(0, 0, 0))
    lv.set_actor_label('LV_WholeMap')
    lv.set_actor_scale3d(unreal.Vector(3100, 3100, 400))   # default brush is 200 uu -> 6.2 km x 6.2 km x 800 m
o, e = lv.get_actor_bounds(False)
r['extent_m'] = [e.x / 100, e.y / 100, e.z / 100]
try:
    lv.load(); r['loaded'] = True
except Exception as ex:
    r['load_err'] = str(ex)
try: r['is_loaded'] = lv.is_loaded()
except Exception: pass
Path(unreal.Paths.project_saved_dir(), 'LoadRegionAll.json').write_text(json.dumps(r))
