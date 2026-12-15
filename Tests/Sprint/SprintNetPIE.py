"""Co-op sprint: does the OTHER player see a sprinting player move smoothly (no jerks)?
PIE as Listen Server with 2 instances (host + client), map TEST. Optionally add internet lag first:
    py "<project>/Tests/Multiplayer/NetLagPIE.py" 60 25 1
    py "<project>/Tests/Sprint/SprintNetPIE.py" [client|host]
      client / host - who sprints (default: client); the other player watches.
The runner holds sprint and runs along +X for 3 s, then walks back along -X for 1.5 s. Every frame:
  - the runner's own speed and MaxWalkSpeed,
  - the observer's copy of the runner: drawn mesh position and its MaxWalkSpeed (server copy = what the host simulates).
flicker = distance of a frame's mesh point from the straight line between the previous and next frame (cm, as in
Tests/Grabbing/SmoothPIE.py). Before the fix the server copy walked at 600 while the client ran at 900 and was snapped
forward with every move. Writes Saved/SprintNetPIEResults_<mode>.json. Only touches PIE worlds."""
import unreal, sys, json, math
from pathlib import Path

saved = Path(unreal.Paths.project_saved_dir())
args = sys.argv[1:]
mode = 'host' if 'host' in args else 'client'
out = saved / ('SprintNetPIEResults_%s.json' % mode)
SPRINT_AT, WALK_AT, STOP_AT, END_AT = 0.3, 3.3, 4.8, 5.4
FLICKER_P95_MAX, FLICKER_MAX = 0.5, 2.0


def pie_worlds():
    ws = []
    for w in unreal.ObjectIterator(unreal.World):
        try:
            if 'UEDPIE' in w.get_path_name() and unreal.GameplayStatics.get_game_instance(w):
                ws.append(w)
        except Exception:
            pass
    return sorted(ws, key=lambda w: w.get_path_name())


def lst(v):
    return [round(v.x, 3), round(v.y, 3), round(v.z, 3)]


def flicker(frames, key, t0, t1):
    pts = [(f['t'], f[key]) for f in frames if t0 <= f['t'] < t1 and f.get(key)]
    dev = []
    for (ta, a), (tb, b), (tc, c) in zip(pts, pts[1:], pts[2:]):
        k = (tb - ta) / (tc - ta) if tc > ta else .5
        dev.append(math.dist(b, [a[i] + (c[i] - a[i]) * k for i in range(3)]))
    if not dev:
        return None
    s = sorted(dev)
    return {'frames': len(pts), 'p50': round(s[len(s) // 2], 3), 'p95': round(s[int(len(s) * .95)], 3),
            'max': round(s[-1], 2), 'spikes_over_1cm': sum(1 for d in dev if d > 1.0)}


worlds = pie_worlds()
server = next((w for w in worlds if unreal.SystemLibrary.is_server(w)), None)
clients = [w for w in worlds if w != server]
r = {'runner': mode, 'frames': []}
try:
    assert server and len(clients) == 1, 'need a PIE listen server + exactly 1 client'
    rw, ow = (clients[0], server) if mode == 'client' else (server, clients[0])
    runner = unreal.GameplayStatics.get_player_character(rw, 0)
    watcher = unreal.GameplayStatics.get_player_character(ow, 0)
    sprint = runner.get_component_by_class(unreal.TOLSprintComponent)
    assert sprint, 'the runner has no TOLSprintComponent (client: it comes from the server by replication)'
    r['sprint_components'] = {('runner' if w == rw else 'observer'): len([
        c for p in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.Character)
        for c in p.get_components_by_class(unreal.TOLSprintComponent)]) for w in (rw, ow)}
    # The runner as the observer's machine has it: the copy is the character that is not the observer's own.
    twin = next((p for p in unreal.GameplayStatics.get_all_actors_of_class(ow, unreal.Character) if p != watcher), None)
    assert twin, 'the observer does not see the runner'
    twin_mesh = twin.get_component_by_class(unreal.SkeletalMeshComponent)
    state = {'t': 0.0, 'handle': None}

    def tick(dt):
        try:
            state['t'] += dt
            t = state['t']
            if SPRINT_AT <= t < WALK_AT:
                sprint.set_sprint_held(True)
                runner.add_movement_input(unreal.Vector(1, 0, 0), 1.0, False)
            elif WALK_AT <= t < STOP_AT:
                sprint.set_sprint_held(False)
                runner.add_movement_input(unreal.Vector(-1, 0, 0), 1.0, False)
            else:
                sprint.set_sprint_held(False)
            v = runner.get_velocity()
            tv = twin.get_velocity()
            r['frames'].append({
                't': round(t, 4), 'dt': round(dt, 4),
                'runner': lst(runner.get_actor_location()), 'runner_speed': round(math.hypot(v.x, v.y), 1),
                'runner_max': round(runner.character_movement.max_walk_speed, 1), 'sprinting': bool(sprint.get_editor_property('sprinting')),
                'observer_mesh': lst(twin_mesh.get_world_location()), 'observer_actor': lst(twin.get_actor_location()),
                'observer_speed': round(math.hypot(tv.x, tv.y), 1), 'observer_max': round(twin.character_movement.max_walk_speed, 1)})
            if t >= END_AT:
                unreal.unregister_slate_post_tick_callback(state['handle'])
                finish()
        except Exception:
            import traceback
            sprint.set_sprint_held(False)
            r['error'] = traceback.format_exc()
            unreal.unregister_slate_post_tick_callback(state['handle'])
            out.write_text(json.dumps(r, indent=1, default=str))
            unreal.log('SprintNetPIE: FAIL (exception)')

    def finish():
        f = r['frames']
        r['fps'] = round(len(f) / max(.01, f[-1]['t'] - f[0]['t']), 1) if f else 0
        steady = [x for x in f if SPRINT_AT + .8 <= x['t'] < WALK_AT - .1]
        sprint_frames = [x for x in steady if x['sprinting']]
        r['stats'] = {
            'sprint_mesh': flicker(f, 'observer_mesh', SPRINT_AT + .8, WALK_AT - .1),
            'walk_mesh': flicker(f, 'observer_mesh', WALK_AT + .5, STOP_AT - .1),
            'all_mesh': flicker(f, 'observer_mesh', SPRINT_AT, END_AT),
            'runner': flicker(f, 'runner', SPRINT_AT + .8, WALK_AT - .1)}
        run_max = max((x['runner_max'] for x in sprint_frames), default=0)
        obs_max = sorted(x['observer_max'] for x in sprint_frames)[len(sprint_frames) // 2] if sprint_frames else 0
        run_speed = sum(x['runner_speed'] for x in sprint_frames) / max(1, len(sprint_frames))
        r['sprint_speed'] = {'runner_max': run_max, 'observer_copy_max_median': obs_max, 'runner_mean_speed': round(run_speed, 1)}
        gaps = [math.dist(x['runner'][:2], x['observer_actor'][:2]) for x in steady]
        r['gap_cm'] = {'mean': round(sum(gaps) / max(1, len(gaps)), 1), 'max': round(max(gaps or [0]), 1)}
        walk_end = [x for x in f if STOP_AT + .4 <= x['t']]
        checks = [
            ('runner sprints (%d/%d frames, max speed %.0f)' % (len(sprint_frames), len(steady), run_max),
             len(sprint_frames) >= .9 * len(steady) and run_max > 800),
            ('the server copy uses the sprint speed too (observer copy max %.0f vs runner %.0f)' % (obs_max, run_max),
             mode == 'host' or abs(obs_max - run_max) <= 5),
            ('sprint ends on both machines (observer copy max %.0f at the end)' % (walk_end[-1]['observer_max'] if walk_end else -1),
             bool(walk_end) and walk_end[-1]['observer_max'] < run_max - 100)]
        for phase in ('sprint_mesh', 'all_mesh'):
            s = r['stats'][phase]
            p95, mx = (s['p95'], s['max']) if s else (99, 99)
            checks.append(('%s: observer sees the runner flicker p95 %.2f <= %.1f cm and max %.2f <= %.1f cm' % (
                phase, p95, FLICKER_P95_MAX, mx, FLICKER_MAX), p95 <= FLICKER_P95_MAX and mx <= FLICKER_MAX))
        r['checks'] = [{'check': c, 'pass': bool(ok)} for c, ok in checks]
        r['pass'] = all(ok for _, ok in checks)
        out.write_text(json.dumps(r, indent=1, default=str))
        unreal.log('SprintNetPIE %s: %s | %s | speed %s | gap %s | fps %s' % (
            mode, 'PASS' if r['pass'] else 'FAIL', '; '.join(c['check'] for c in r['checks'] if not c['pass']) or 'all checks ok',
            r['sprint_speed'], r['gap_cm'], r['fps']))

    state['handle'] = unreal.register_slate_post_tick_callback(tick)
except Exception:
    import traceback
    r['error'] = traceback.format_exc()
    out.write_text(json.dumps(r, indent=1, default=str))
    unreal.log('SprintNetPIE: FAIL (setup exception)')
