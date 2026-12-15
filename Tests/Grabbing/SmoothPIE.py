"""Smoothness of a carried real log (ATOLCutFragment) as each player SEES it - per-frame flicker in cm.
PIE as Listen Server with 2 instances (host + client), map TEST. First make a light log, then run from the Cmd box:
    py "<project>/Tests/Grabbing/ResetPIE.py"
    py "<project>/Tests/Grabbing/MakeLogPIE.py" 0.5 0.7
    py "<project>/Tests/Grabbing/SmoothPIE.py" [host|client|c2c]
      host / client - who carries (default: client); the other player watches from where he stands
      c2c - client to client: 3 instances (Tests/Multiplayer/SetPIEPlayers.py 3); client 1 carries, client 2 is the
            observer and the host is a second observer (keys host_world / host_rel). Add lag with NetLagPIE.py.
      fast - swing the view +-90 deg instead of +-35 (fast mouse)
The carrier grabs the nearest log, lifts it (t 0.3..1), swings the view +-35 deg (t 1..2.6), walks forward with it
(t 2.6..4.2) and lets go at 4.6 s. Every frame:
  - carrier: the grip point in the carrier's CAMERA space (what moves on his screen),
  - observer: the grip point in world space (the observer stands still),
  - both worlds: the log's world position (carrier copy vs observer copy).
flicker = distance of a frame's point from the straight line between the previous and the next frame, time-weighted
(cm). A smooth carry - even a fast one - stays near 0; snapping back and forth makes spikes.
Writes Saved/SmoothPIEResults_<mode>.json (frames + stats) and logs the summary. Only touches PIE worlds."""
import unreal, sys, json, math
from pathlib import Path

saved = Path(unreal.Paths.project_saved_dir())
args = sys.argv[1:]
mode = 'host' if 'host' in args else ('c2c' if 'c2c' in args else 'client')
tag = next((a[4:] for a in args if a.startswith('tag=')), '')  # e.g. tag=ping50 -> separate result file per run
out = saved / ('SmoothPIEResults_%s%s%s.json' % (mode, '_fast' if 'fast' in args else '', '_' + tag if tag else ''))
GRAB = '/Game/Inputs/Keys/IA_Grabbing'
MOVE = '/Game/Inputs/Keys/IA_Movement'
LIFT_AT, SWING_AT, WALK_AT, STOP_AT, RELEASE_AT, END_AT = 0.3, 1.0, 2.6, 4.2, 4.6, 6.0
# Budget for "no visible flicker" (cm of deviation from a smooth path in one frame).
FLICKER_P95_MAX, FLICKER_MAX = 0.5, 2.0
# Log against the carrier's drawn body on the other machine (two separately smoothed things; before the fix: p95 3-13 cm).
REL_P95_MAX, REL_MAX = 1.0, 3.0
SWING_DEG = 90.0 if 'fast' in args else 35.0  # fast: ~300 deg/s mouse flicks (the heavy-log swing limit kicks in)


def pie_worlds():
    ws = []
    for w in unreal.ObjectIterator(unreal.World):
        try:
            if 'UEDPIE' in w.get_path_name() and unreal.GameplayStatics.get_game_instance(w):
                ws.append(w)
        except Exception:
            pass
    return sorted(ws, key=lambda w: w.get_path_name())


def inject(w, value, path):
    action = unreal.load_asset(path)
    for sub in unreal.ObjectIterator(unreal.EnhancedInputLocalPlayerSubsystem):
        if 'Default__' in sub.get_path_name():
            continue
        try:
            if sub.get_outer().get_world() != w:
                continue
        except Exception:
            continue
        sub.inject_input_vector_for_action(action, value, [], [])
        return True
    return False


def axe_in_hand(pawn):
    axe = next((c for c in pawn.get_components_by_class(unreal.StaticMeshComponent) if c.get_name() == 'Axe'), None)
    return bool(axe and axe.is_visible() and axe.static_mesh)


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
r = {'carrier': mode, 'frames': []}
try:
    extra = {}  # more observers: name -> world
    if mode == 'c2c':
        assert server and len(clients) >= 2, 'need a PIE listen server + 2 clients (SetPIEPlayers.py 3)'
        cw, ow = clients[0], clients[1]
        extra['host'] = server
    else:
        assert server and len(clients) == 1, 'need a PIE listen server + exactly 1 client'
        cw, ow = (clients[0], server) if mode == 'client' else (server, clients[0])
    pawn = unreal.GameplayStatics.get_player_character(cw, 0)
    cam = pawn.get_component_by_class(unreal.CameraComponent)
    logs = {w: {a.get_name(): a for a in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.TOLCutFragment)}
            for w in [cw, ow] + list(extra.values())}
    assert logs[cw], 'no log - run MakeLogPIE.py 0.5 0.7 first'
    log = min(logs[cw].values(), key=lambda a: (a.get_actor_location() - pawn.get_actor_location()).length())
    # Actor names can differ between machines: the other copy is the one at the same place.
    other = min(logs[ow].values(), key=lambda a: (a.get_actor_location() - log.get_actor_location()).length(), default=None)
    assert other and (other.get_actor_location() - log.get_actor_location()).length() < 30, 'the log is missing on the other machine'
    extra_logs = {}
    for name, ew in extra.items():
        e = min(logs[ew].values(), key=lambda a: (a.get_actor_location() - log.get_actor_location()).length(), default=None)
        assert e and (e.get_actor_location() - log.get_actor_location()).length() < 30, 'the log is missing on ' + name
        extra_logs[name] = e
    r['log'] = log.get_name()
    carrier_name = pawn.player_state.get_player_name() if pawn.player_state else ''

    def twin_of(w):
        # The carrier's character as machine w draws it (by player name: with 3 players "not my pawn" is ambiguous).
        own = unreal.GameplayStatics.get_player_character(w, 0)
        chars = [p for p in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.Character) if p != own]
        named = [p for p in chars if p.player_state and p.player_state.get_player_name() == carrier_name]
        return (named or chars or [None])[0]

    twins = {w: twin_of(w) for w in [ow] + list(extra.values())}

    def closest(point):
        c = log.cut_mesh.get_closest_point_on_collision(point)
        return c[-1] if isinstance(c, tuple) else c

    origin, extent = log.get_actor_bounds(False)
    side = unreal.Vector(1, 0, 0) if extent.y >= extent.x else unreal.Vector(0, 1, 0)  # across the log
    stand = origin + side * 150
    # On the ground (a pawn left in the air drops when it starts walking and shakes the view).
    hit = unreal.SystemLibrary.line_trace_single(cw, stand + unreal.Vector(0, 0, 300), stand - unreal.Vector(0, 0, 1000),
                                                 unreal.TraceTypeQuery.ECC_VISIBILITY, False, [pawn, log], unreal.DrawDebugTrace.NONE)
    ground = unreal.get_default_object(unreal.GameplayStatics).call_method('BreakHitResult', (hit,))[4] if hit else stand
    stand.z = ground.z + pawn.capsule_component.get_scaled_capsule_half_height() + 2
    pawn.set_actor_location(stand, False, True)
    grip = closest(origin)
    local_grip = log.get_actor_transform().inverse_transform_location(grip)
    # Grip point and both ends of the log: rotation jitter shows most at the ends.
    along = unreal.Vector(0, 1, 0) if side.x else unreal.Vector(1, 0, 0)
    reach = max(extent.x, extent.y) * .95
    points = {'': local_grip}
    for name, sign in (('_end1', 1), ('_end2', -1)):
        points[name] = log.get_actor_transform().inverse_transform_location(closest(origin + along * (sign * reach)))
    r['ends_cm_apart'] = round((log.get_actor_transform().transform_location(points['_end1']) - log.get_actor_transform().transform_location(points['_end2'])).length(), 1)
    # Strafe away from the sell plate (TEST map): a log dropped on it is sold and vanishes.
    plates = [a.get_actor_location() for a in unreal.GameplayStatics.get_all_actors_of_class(cw, unreal.Actor) if 'SellPlate' in a.get_class().get_name()]
    state = {'t': 0.0, 'handle': None, 'holstered': False, 'strafe': 0.0}

    def tick(dt):
        try:
            state['t'] += dt
            t = state['t']
            if t < 0.25:
                if not state['holstered'] and axe_in_hand(pawn):
                    state['holstered'] = True
                    inject(cw, unreal.Vector(1, 0, 0), '/Game/Inputs/Keys/IA_ToggleAxe')
                return
            t -= 0.25
            eye = cam.get_world_location()
            pc = pawn.get_controller()
            if t < LIFT_AT:
                look = (grip - eye).rotator()
                pc.set_control_rotation(look)
                state['yaw0'], state['pitch0'] = look.yaw, look.pitch
            elif t < SWING_AT:
                k = (t - LIFT_AT) / (SWING_AT - LIFT_AT)
                pc.set_control_rotation(unreal.Rotator(roll=0, pitch=state['pitch0'] + (5 - state['pitch0']) * k, yaw=state['yaw0']))
            elif t < WALK_AT:
                u = (t - SWING_AT) / (WALK_AT - SWING_AT)  # one left-right swing that starts and ends at rest
                pc.set_control_rotation(unreal.Rotator(roll=0, pitch=5, yaw=state['yaw0'] + SWING_DEG * math.sin(2 * math.pi * u) * math.sin(math.pi * u)))
            elif t < STOP_AT:
                # Strafe right with the log (movement input -> the same client prediction as a player's keys).
                if not state['strafe']:
                    right = pawn.get_actor_right_vector()
                    near = min(plates, key=lambda p: (p - pawn.get_actor_location()).length(), default=None)
                    state['strafe'] = -1.0 if near and (near - pawn.get_actor_location()).dot(right) > 0 else 1.0
                pawn.add_movement_input(pawn.get_actor_right_vector() * state['strafe'], 1.0, False)
            if t < RELEASE_AT:
                inject(cw, unreal.Vector(1, 0, 0), GRAB)
            g = pawn.get_component_by_class(unreal.TOLGrabComponent)
            frame = {'t': round(t, 4), 'dt': round(dt, 4), 'held': bool(g and g.held_component), 'pawn': lst(pawn.get_actor_location())}
            cam_tf, log_tf, other_tf = cam.get_world_transform(), log.get_actor_transform(), other.get_actor_transform()
            # The carrier as the observer sees him (the drawn mesh, with network smoothing): the log should sit still
            # in his hands, not wobble against them.
            twin = twins[ow]
            twin_mesh = twin.get_component_by_class(unreal.SkeletalMeshComponent) if twin else None
            for ename, ew in extra.items():
                etf = extra_logs[ename].get_actor_transform()
                etwin = twins[ew]
                emesh = etwin.get_component_by_class(unreal.SkeletalMeshComponent) if etwin else None
                for name, local in points.items():
                    frame[ename + '_world' + name] = lst(etf.transform_location(local))
                    if emesh:
                        frame[ename + '_rel' + name] = lst(emesh.get_world_rotation().quaternion().unrotate_vector(etf.transform_location(local) - emesh.get_world_location()))
            for name, local in points.items():
                p_c = log_tf.transform_location(local)
                frame['carrier_cam' + name] = lst(cam_tf.inverse_transform_location(p_c))
                frame['carrier_world' + name] = lst(p_c)
                frame['observer_world' + name] = lst(other_tf.transform_location(local))
                if twin_mesh:
                    frame['observer_rel' + name] = lst(twin_mesh.get_world_rotation().quaternion().unrotate_vector(other_tf.transform_location(local) - twin_mesh.get_world_location()))  # cm, without the mesh scale
            if twin_mesh:
                frame['observer_carrier_mesh'] = lst(twin_mesh.get_world_location())
                frame['observer_carrier_yaw'] = round(twin_mesh.get_world_rotation().yaw, 3)
                frame['observer_carrier_actor_yaw'] = round(twin.get_actor_rotation().yaw, 3)
            frame['carrier_yaw'] = round(pawn.get_actor_rotation().yaw, 3)
            r['frames'].append(frame)
            if t >= END_AT:
                unreal.unregister_slate_post_tick_callback(state['handle'])
                finish()
        except Exception:
            import traceback
            r['error'] = traceback.format_exc()
            unreal.unregister_slate_post_tick_callback(state['handle'])
            out.write_text(json.dumps(r, indent=1, default=str))
            unreal.log('SmoothPIE: FAIL (exception)')

    def finish():
        f = r['frames']
        held = [x for x in f if x['held']]
        r['held_frames'] = len(held)
        r['fps'] = round(len(f) / max(.01, f[-1]['t'] - f[0]['t']), 1) if f else 0
        stats = {}
        phases = {'swing': (SWING_AT + .1, WALK_AT), 'walk': (WALK_AT + .2, STOP_AT), 'all': (SWING_AT, RELEASE_AT),
                  'release': (RELEASE_AT - .1, END_AT)}
        observers = ['observer'] + list(extra)
        keys = ['carrier_cam', 'carrier_world'] + [o + s for o in observers for s in ('_world', '_rel')]
        for phase, (a, b) in phases.items():
            stats[phase] = {key + name: flicker(f, key + name, a, b) for key in keys for name in points}
        r['stats'] = stats
        last = f[-1]
        r['gap_cm'], r['gap_after_release_cm'] = {}, {}
        for o in observers:
            # How far behind the observer's copy is while carrying (network delay x speed), and that both agree at rest.
            gaps = [math.dist(x['carrier_world'], x[o + '_world']) for x in held if x.get(o + '_world')]
            r['gap_cm'][o] = {'mean': round(sum(gaps) / max(1, len(gaps)), 2), 'max': round(max(gaps or [0]), 2)}
            r['gap_after_release_cm'][o] = round(max(math.dist(last['carrier_world' + n], last[o + '_world' + n]) for n in points), 2)
        # Ping each player really had (server view), for the report.
        try:
            gs = unreal.GameplayStatics.get_game_state(server)
            r['ping_ms'] = {ps.get_player_name(): round(ps.get_ping_in_milliseconds(), 1) for ps in gs.player_array}
        except Exception as e:
            r['ping_ms'] = str(e)
        checks = [('log carried through the whole run', len(held) >= .8 * len([x for x in f if SWING_AT <= x['t'] < RELEASE_AT - .1]))]
        for phase in ('all', 'release'):
            for key in ['carrier_cam'] + [o + s for o in observers for s in ('_world', '_rel')]:
                if mode == 'c2c' and phase == 'release' and key.endswith('_rel'):
                    continue  # let go: the log is no longer in his hands, its bounce on the ground is not a carry wobble
                worst = [stats[phase][key + n] for n in points if stats[phase][key + n]]
                p95 = max((s['p95'] for s in worst), default=99)
                mx = max((s['max'] for s in worst), default=99)
                lim_p95, lim_max = (REL_P95_MAX, REL_MAX) if key.endswith('_rel') else (FLICKER_P95_MAX, FLICKER_MAX)
                if mode == 'c2c' and not key.endswith('_rel'):
                    # 3 PIE instances run at ~75 fps: the log's own path (curve between frames) already measures ~0.8 cm
                    # on the carrier's machine. Budget = the carrier's own world motion + what the network may add.
                    own = [stats[phase]['carrier_world' + n] for n in points if stats[phase]['carrier_world' + n]]
                    lim_p95 = max((s['p95'] for s in own), default=0) + FLICKER_P95_MAX
                    lim_max = max((s['max'] for s in own), default=0) + FLICKER_MAX
                checks.append(('%s %s (grip + both ends): flicker p95 %.2f <= %.1f cm and max %.2f <= %.1f cm' % (
                    phase, key, p95, lim_p95, mx, lim_max), p95 <= lim_p95 and mx <= lim_max))
        for o in observers:
            g = r['gap_after_release_cm'][o]
            checks.append(('after release %s agrees with the carrier within 5 cm (%.1f)' % (o, g), g <= 5))
        # A frame over 50 ms means the editor was throttled (window lost focus -> 8 fps = 0.125 s frames): every remote
        # body then moves a whole 1/8 s at once and the flicker numbers mean nothing. Keep the editor in front, repeat.
        hitches = [round(x['dt'], 3) for x in f if x['dt'] > 0.05]
        r['hitches'] = hitches
        checks.append(('no editor hitch (frames over 50 ms: %d) - otherwise repeat the run' % len(hitches), not hitches))
        r['checks'] = [{'check': c, 'pass': bool(ok)} for c, ok in checks]
        r['pass'] = all(ok for _, ok in checks)
        out.write_text(json.dumps(r, indent=1, default=str))
        unreal.log('SmoothPIE %s: %s | %s | gap %s | fps %s' % (
            mode, 'PASS' if r['pass'] else 'FAIL', '; '.join(c['check'] for c in r['checks'] if not c['pass']) or 'all checks ok',
            r['gap_cm'], r['fps']))

    state['handle'] = unreal.register_slate_post_tick_callback(tick)
except Exception:
    import traceback
    r['error'] = traceback.format_exc()
    out.write_text(json.dumps(r, indent=1, default=str))
    unreal.log('SmoothPIE: FAIL (setup exception)')
