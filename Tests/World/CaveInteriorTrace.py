"""Editor or PIE tool: vertical traces at the tunnel centerline probes (Saved/World/CaveInterior_probes.json, made by GenCaveInterior.js)
of every L_World_V2 cave. PASS per probe = floor hit within 60 cm of the expected floor. Uses the PIE world when PIE runs.
Writes Saved/CaveInteriorTrace.json."""
import unreal, json
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir())
probes = json.loads((saved / 'World' / 'CaveInterior_probes.json').read_text())
ues = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
world = ues.get_game_world() or ues.get_editor_world()
def tr(a, b):
    h = unreal.SystemLibrary.line_trace_single(world, a, b, unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, True, [], unreal.DrawDebugTrace.NONE, True)
    if not h: return None
    t = h.to_tuple(); return [round(t[4].z), t[9].get_actor_label() if t[9] and hasattr(t[9], 'get_actor_label') else (t[9].get_name() if t[9] else None)]
r = {'world': world.get_name(), 'caves': {}, 'passed': True}
for name, ps in probes.items():
    res = []
    for p in ps:
        x, y, z = p['world']
        dn = tr(unreal.Vector(x, y, z), unreal.Vector(x, y, z - 3000))
        up = tr(unreal.Vector(x, y, z), unreal.Vector(x, y, z + 3000))
        ok = dn is not None and abs(dn[0] - p['floor_cm']) < 60
        r['passed'] &= ok
        res.append({'x_m': p['x_m'], 'floor': dn, 'floor_expected': round(p['floor_cm']), 'ceiling': up, 'ok': ok})
    r['caves'][name] = res
(saved / 'CaveInteriorTrace.json').write_text(json.dumps(r, indent=1))
