"""Editor or PIE tool (read-only): counts the Mesh Partition sections of the open map (Compiled = used by Play, Preview = editor only). Writes Saved/TerrainState.json."""
import unreal, json
from pathlib import Path
ues = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem); pie = ues.get_game_world(); world = pie or ues.get_editor_world(); r = {'pie': pie is not None, 'n': {}, 'verts': {}}
for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor):
    n = a.get_class().get_name()
    if 'Section' in n or 'Partition' in n:
        r['n'][n] = r['n'].get(n, 0) + 1
        for c in a.get_components_by_class(unreal.StaticMeshComponent):
            if c.static_mesh: r['verts'][n] = r['verts'].get(n, 0) + c.static_mesh.get_num_triangles(0)
try: r['throttle'] = unreal.get_default_object(unreal.EditorPerformanceSettings).get_editor_property('throttle_cpu_when_not_foreground')
except Exception as e: r['throttle'] = str(e)[:150]
try: r['leaf'] = str(unreal.get_default_object(unreal.TOLCutSettings).get_editor_property('leaf_mesh').get_path_name())
except Exception as e: r['leaf'] = str(e)[:150]
Path(unreal.Paths.project_saved_dir(), 'TerrainState.json').write_text(json.dumps(r))
