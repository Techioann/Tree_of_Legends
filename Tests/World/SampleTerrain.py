"""Editor tool (read-only): real Mesh Terrain heights (traces, everything else ignored) on a 2 m grid around every new cave mouth and at 4000 random points.
Writes Saved/SampleTerrain.json (cm; null = hole)."""
import unreal, json, random
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir()); net = json.loads((saved / 'World' / 'CaveNet' / 'CaveNet.json').read_text())
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
ign = [a for a in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors() if str(a.get_folder_path()).split('/')[0] == 'World' and 'MeshPartition' not in a.get_class().get_name()]
def z(x, y):
    h = unreal.SystemLibrary.line_trace_single(world, unreal.Vector(x, y, 90000), unreal.Vector(x, y, -3000), unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, True, ign, unreal.DrawDebugTrace.NONE, True)
    return round(h.to_tuple()[4].z, 1) if h else None
r = {'mouths': {}, 'random': []}; rng = random.Random(5)
for s in net['systems']:
    for m in s['mouths']:
        x0, y0 = m['loc'][0] - 4000, m['loc'][1] - 4000
        r['mouths'][m['name']] = {'x0': x0, 'y0': y0, 'step': 200, 'n': 41, 'z': [z(x0 + i * 200, y0 + j * 200) for j in range(41) for i in range(41)]}
for _ in range(4000):
    x, y = rng.uniform(-290000, 290000), rng.uniform(-290000, 290000); r['random'].append([x, y, z(x, y)])
(saved / 'SampleTerrain.json').write_text(json.dumps(r))
