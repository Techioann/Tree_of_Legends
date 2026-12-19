"""Editor or PIE tool: checks every centreline probe (~10 m apart) of the branching caves (GenCaveNet.js): floor hit on the cave interior close to the
expected height, a rock ceiling above, and no wall/rock across the path to the next probe. Writes Saved/CaveNetTrace.json."""
import unreal, json
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir()); net = json.loads((saved / 'World' / 'CaveNet' / 'CaveNet.json').read_text())
ues = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem); world = ues.get_game_world() or ues.get_editor_world()
def tr(a, b):
    h = unreal.SystemLibrary.line_trace_single(world, a, b, unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, True, [], unreal.DrawDebugTrace.NONE, True)
    if not h: return None
    t = h.to_tuple(); m = getattr(t[10], 'static_mesh', None); return t[4], (m.get_name() if m else t[10].get_class().get_name() if t[10] else '?')
r = {'world': world.get_name(), 'systems': {}, 'passed': True}
for s in net['systems']:
    o = {'probes': 0, 'ok': 0, 'bad': []}; prev = None
    for p in s['probes']:
        v = unreal.Vector(p['x'], p['y'], p['floor'] + 170); o['probes'] += 1; why = []
        dn = tr(v, v - unreal.Vector(0, 0, 1500)); up = tr(v, v + unreal.Vector(0, 0, 6000))
        if not dn or abs(dn[0].z - p['floor']) > 70: why.append('floor %s' % (round(dn[0].z - p['floor']) if dn else None))
        if not up or 'SM_CaveNet' not in up[1] and 'Stalag' not in up[1] and 'Beam' not in up[1]: why.append('ceiling %s' % (up[1] if up else None))
        if prev and prev[0] == p['t']:
            h = tr(prev[1], v)
            if h: why.append('blocked by ' + h[1])
        prev = (p['t'], v)
        if why: o['bad'].append([p['t'], p['s'], why])
        else: o['ok'] += 1
    r['systems'][s['name']] = o; r['passed'] &= not o['bad']
(saved / 'CaveNetTrace.json').write_text(json.dumps(r))
