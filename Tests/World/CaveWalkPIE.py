"""PIE test on L_World_V2: the player WALKS (movement input, no teleport inside) through every new cave entrance and ~45 m into the tunnel.
    py "<project>/Tests/World/CaveWalkPIE.py"      writes Saved/CaveWalkPIE.json when all entrances are done (about 2 min)
Per entrance: teleport 6 m in front of it, wait until the area is streamed in, follow the centreline. FAIL = stuck, or fell through the floor."""
import unreal, json, math, time, traceback
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir()); net = json.loads((saved / 'World' / 'CaveNet' / 'CaveNet.json').read_text())
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world(); r = {'passed': False, 'mouths': {}}
def finish():
    if 'h' in S: unreal.unregister_slate_post_tick_callback(S.pop('h'))
    r['passed'] = len(r['mouths']) == len(jobs) and all(m['ok'] for m in r['mouths'].values()); (saved / 'CaveWalkPIE.json').write_text(json.dumps(r, indent=1))
jobs = []; S = {'i': 0, 'phase': 'tp'}
for s in net['systems']:
    for t, m in enumerate(s['mouths']):
        a = math.radians(m['yaw']); x, y, z = m['loc']; L = [(x + math.cos(a) * d, y + math.sin(a) * d, z) for d in (-600, 0, 800, 1500)]
        jobs.append((m['name'], a, L + [(p['x'], p['y'], p['floor']) for p in s['probes'] if p['t'] == t and 18 < p['s'] < 50]))
def trace(x, y, z0, z1):
    h = unreal.SystemLibrary.line_trace_single(world, unreal.Vector(x, y, z0), unreal.Vector(x, y, z1), unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, True, [pl], unreal.DrawDebugTrace.NONE, True)
    return h.to_tuple()[4].z if h else None
def end(ok, why):
    p = pl.get_actor_location(); r['mouths'][jobs[S['i']][0]] = {'ok': ok, 'why': why, 'sec': round(time.time() - S['t0'], 1), 'point': '%d/%d' % (S.get('k', 0), len(jobs[S['i']][2])), 'at': [round(p.x), round(p.y), round(p.z)]}
    S['i'] += 1; S['phase'] = 'tp'
    if S['i'] >= len(jobs): finish()
def tick(dt):
    global pl
    try:
        name, a, L = jobs[S['i']]; now = time.time()
        if S['phase'] == 'tp':
            pl.character_movement.disable_movement(); pl.set_actor_location(unreal.Vector(L[0][0], L[0][1], L[0][2] + 600), False, True); S.update(phase='wait', t0=now, k=1)
        elif S['phase'] == 'wait':
            g = trace(L[0][0], L[0][1], L[0][2] + 550, L[0][2] - 1500); f = trace(L[-1][0], L[-1][1], L[-1][2] + 200, L[-1][2] - 500)
            if g is not None and f is not None and now - S['t0'] > 1:
                pl.set_actor_location(unreal.Vector(L[0][0], L[0][1], g + half + 5), False, True); pl.character_movement.set_movement_mode(unreal.MovementMode.MOVE_WALKING); S.update(phase='walk', t0=now, best=1e9, tb=now)
            elif now - S['t0'] > 40: end(False, 'not streamed in (ground %s, tunnel floor %s)' % (g, f))
        else:
            p = pl.get_actor_location(); x, y, z = L[S['k']]; d = math.hypot(x - p.x, y - p.y)
            if d < 120:
                S.update(k=S['k'] + 1, best=1e9, tb=now)
                if S['k'] >= len(L): end(True, 'walked in'); return
            elif d < S['best'] - 20: S.update(best=d, tb=now)
            if p.z < z - 500: end(False, 'fell through'); return
            if now - S['tb'] > 5: end(False, 'stuck %.1f m before point' % (d / 100)); return
            pl.add_movement_input(unreal.Vector((x - p.x) / max(d, 1), (y - p.y) / max(d, 1), 0), 1.0, True)
    except Exception: r['error'] = traceback.format_exc(); finish()
try:
    assert world is not None, 'PIE is not running'
    pl = unreal.GameplayStatics.get_player_character(world, 0); half = pl.capsule_component.get_scaled_capsule_half_height(); S['h'] = unreal.register_slate_post_tick_callback(tick)
except Exception: r['error'] = traceback.format_exc(); (saved / 'CaveWalkPIE.json').write_text(json.dumps(r))
