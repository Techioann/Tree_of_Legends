"""Editor or PIE tool (read-only): shape of every new cave entrance. Horizontal rays along the cave axis, from 9 m outside to 12 m inside, on a 1 m grid
(caves themselves ignored). '.' = open, '#' = terrain in the way; rows from the top (7 m) to the floor (1 m), columns -6..6 m sideways.
open = share of rays inside the doorway (|side| <= 2 m, height 1-3 m) that pass.
PASS = everything up to 2 m is open (the pawn is ~1.8 m tall); a small rock overhang at 3 m is allowed (low = share at 1-2 m, must be 1). Writes Saved/ProbeMouth.json."""
import unreal, json, math
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir()); net = json.loads((saved / 'World' / 'CaveNet' / 'CaveNet.json').read_text())
ues = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem); pie = ues.get_game_world(); world = pie or ues.get_editor_world()
acts = unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor)
ign = [a for a in acts if isinstance(a, (unreal.StaticMeshActor, unreal.Pawn)) and 'MeshPartition' not in a.get_class().get_name() or a.get_components_by_class(unreal.InstancedStaticMeshComponent)]
r = {'pie': pie is not None, 'mouths': {}}
for s in net['systems']:
    for m in s['mouths']:
        a = math.radians(m['yaw']); ux, uy = math.cos(a), math.sin(a); x, y, z = m['loc']; rows = []; ok = n = lo = 0
        for h in range(7, 0, -1):
            row = ''
            for w in range(-6, 7):
                P = lambda d: unreal.Vector(x + ux * d - uy * w * 100, y + uy * d + ux * w * 100, z + h * 100)
                hit = unreal.SystemLibrary.line_trace_single(world, P(-900), P(1200), unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, True, ign, unreal.DrawDebugTrace.NONE, True)
                row += '#' if hit else '.'
                if abs(w) <= 2 and h <= 3: n += 1; ok += not hit; lo += (not hit) and h <= 2
            rows.append(row)
        r['mouths'][m['name']] = {'open': round(ok / n, 2), 'low': round(lo / 10, 2), 'rows': rows}
r['passed'] = all(v['low'] == 1 and v['open'] > .85 for v in r['mouths'].values())
(saved / 'ProbeMouth.json').write_text(json.dumps(r))
