"""Editor tool (read-only): Boolean modifier options and where the terrain preview mesh sits inside the new cave mouths. Writes Saved/ProbeBoolean.json."""
import unreal, json, math
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir()); net = json.loads((saved / 'World' / 'CaveNet' / 'CaveNet.json').read_text())
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
r = {'embed': [n for n in dir(unreal.BooleanToolMeshEmbedding) if n.isupper()], 'ops': [n for n in dir(unreal.BooleanOperation) if n.isupper()], 'doc': str(unreal.BooleanModifier.__doc__)[:6000], 'hits': {}}
acts = [a for a in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors()]
ign = [a for a in acts if str(a.get_folder_path()).startswith('World/Caves')]
for s in net['systems']:
    P = {}
    for p in s['probes']: P.setdefault(p['t'], []).append(p)
    for t, m in zip(sorted(P), s['mouths']):
        L = [m['loc']] + [[p['x'], p['y'], p['floor']] for p in P[t]][:4]; out = []
        for a, b in zip(L, L[1:]):
            h = unreal.SystemLibrary.line_trace_multi(world, unreal.Vector(a[0], a[1], a[2] + 200), unreal.Vector(b[0], b[1], b[2] + 200), unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, True, ign, unreal.DrawDebugTrace.NONE, True)
            for x in h or []: t4 = x.to_tuple(); out.append([round(math.hypot(t4[4].x - m['loc'][0], t4[4].y - m['loc'][1]) / 100, 1), t4[10].get_class().get_name() if t4[10] else None])
        r['hits'][m['name']] = out
(saved / 'ProbeBoolean.json').write_text(json.dumps(r))
