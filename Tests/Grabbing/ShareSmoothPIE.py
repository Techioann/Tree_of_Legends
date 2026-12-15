"""Shared carry (2 players hold one log) as each player SEES it: does the log stay in everyone's hands, without flicker?
PIE as Listen Server with 2 instances (host + client), map TEST. Make a log first, add lag, then from the Cmd box:
    py "<project>/Tests/Grabbing/ResetPIE.py"
    py "<project>/Tests/Grabbing/MakeLogPIE.py" 0.3 0.7
    py "<project>/Tests/Multiplayer/NetLagPIE.py" 60 25 1        (optional: ~130 ms ping)
    py "<project>/Tests/Grabbing/ShareSmoothPIE.py" [kg=80] [tag=<name>]
Both players stand on the same side of the log (host at one end, client at the other) and grab it together. Mass is set
to kg on every copy (80 kg = needs both). Timeline after the grab: lift (0.3..1), the CLIENT swings his view +-35 deg
(1..2.6, the log turns around the host's hand), both strafe along the log (2.6..4.2), both let go at 4.6 s.
Per frame, on each machine:
  - <me>_cam:   my grip point in my camera space (the log in my hands; drift = how far it slides out of them),
  - <me>_rel:   the OTHER player's grip relative to his drawn body (the log in his hands, as I see it),
  - <me>_world: both grips in world space.
flicker = distance of a frame's point from the line between the previous and the next frame (cm).
Writes Saved/ShareSmoothPIEResults[_tag].json and logs the summary. Only touches PIE worlds."""
import unreal, sys, json, math
from pathlib import Path

saved = Path(unreal.Paths.project_saved_dir())
args = sys.argv[1:]
tag = next((a[4:] for a in args if a.startswith('tag=')), '')
mass = float(next((a[3:] for a in args if a.startswith('kg=')), 80))
out = saved / ('ShareSmoothPIEResults%s.json' % ('_' + tag if tag else ''))
GRAB = '/Game/Inputs/Keys/IA_Grabbing'
LIFT_AT, SWING_AT, WALK_AT, STOP_AT, RELEASE_AT, END_AT = 0.3, 1.0, 2.6, 4.2, 4.6, 6.0
SWING_DEG = 35.0
FLICKER_P95_MAX, FLICKER_MAX = 0.5, 2.0   # cm, same budget as SmoothPIE
REL_P95_MAX, REL_MAX = 1.0, 3.0
CAM_DRIFT_SLACK = 5.0  # cm: the client's own grip may slide in his view only as much as the host's does (physics), not more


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


def drift(frames, key, t0, t1):
    """Largest distance of the point from its mean (cm): a log that stays in the hands barely moves in camera space."""
    pts = [f[key] for f in frames if t0 <= f['t'] < t1 and f.get(key)]
    if not pts:
        return None
    mean = [sum(p[i] for p in pts) / len(pts) for i in range(3)]
    return round(max(math.dist(p, mean) for p in pts), 2)


worlds = pie_worlds()
server = next((w for w in worlds if unreal.SystemLibrary.is_server(w)), None)
clients = [w for w in worlds if w != server]
r = {'mass_kg': mass, 'frames': []}
try:
    assert server and len(clients) == 1, 'need a PIE listen server + exactly 1 client'
    cw = clients[0]
    seats = {'host': server, 'client': cw}
    pawns = {k: unreal.GameplayStatics.get_player_character(w, 0) for k, w in seats.items()}
    cams = {k: p.get_component_by_class(unreal.CameraComponent) for k, p in pawns.items()}
    names = {k: (p.player_state.get_player_name() if p.player_state else '') for k, p in pawns.items()}
    logs = {k: unreal.GameplayStatics.get_all_actors_of_class(w, unreal.TOLCutFragment) for k, w in seats.items()}
    assert logs['host'], 'no log - run MakeLogPIE.py 0.3 0.7 first'
    # The log MakeLogPIE made (its results name it), else the biggest one (cutting leaves small pieces around too).
    try:
        made = json.loads((saved / 'MakeLogPIEResults.json').read_text())['log']
    except Exception:
        made = ''
    named = [a for a in logs['host'] if a.get_name() == made]
    log_h = named[0] if named else max(logs['host'], key=lambda a: a.get_actor_bounds(False)[1].length())
    log_c = min(logs['client'], key=lambda a: (a.get_actor_location() - log_h.get_actor_location()).length(), default=None)
    assert log_c and (log_c.get_actor_location() - log_h.get_actor_location()).length() < 30, 'the log is missing on the client'
    copies = {'host': log_h, 'client': log_c}
    for a in copies.values():
        a.cut_mesh.set_mass_override_in_kg('None', mass, True)
    r['log'] = log_h.get_name()

    def other_drawn(me):
        """The other player's character as machine `me` draws it."""
        w, other = seats[me], ('client' if me == 'host' else 'host')
        chars = [p for p in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.Character) if p != pawns[me]]
        named = [p for p in chars if p.player_state and p.player_state.get_player_name() == names[other]]
        return (named or chars or [None])[0]

    twins = {k: other_drawn(k) for k in seats}
    twin_mesh = {k: (t.get_component_by_class(unreal.SkeletalMeshComponent) if t else None) for k, t in twins.items()}

    origin, extent = log_h.get_actor_bounds(False)
    along = unreal.Vector(1, 0, 0) if extent.x >= extent.y else unreal.Vector(0, 1, 0)
    side = unreal.Vector(-along.y, along.x, 0)
    half = max(extent.x, extent.y)
    r['log_length_cm'] = round(2 * half, 1)
    # Away from the sell plate (TEST map): a log dropped on it is sold. Strafe direction along the log, too.
    plates = [a.get_actor_location() for a in unreal.GameplayStatics.get_all_actors_of_class(server, unreal.Actor) if 'SellPlate' in a.get_class().get_name()]
    near = min(plates, key=lambda p: (p - origin).length(), default=None)
    if near and (near - origin).dot(side) > 0:
        side = side * -1.0
    walk_dir = along * (-1.0 if near and (near - origin).dot(along) > 0 else 1.0)

    def closest(log, point):
        c = log.cut_mesh.get_closest_point_on_collision(point)
        return c[-1] if isinstance(c, tuple) else c

    grips_world = {'host': origin - along * (half * .6), 'client': origin + along * (half * .6)}
    for k, pawn in pawns.items():
        stand = grips_world[k] + side * 110
        hit = unreal.SystemLibrary.line_trace_single(seats[k], stand + unreal.Vector(0, 0, 300), stand - unreal.Vector(0, 0, 1000),
                                                     unreal.TraceTypeQuery.ECC_VISIBILITY, False, [pawn, copies[k]], unreal.DrawDebugTrace.NONE)
        ground = unreal.get_default_object(unreal.GameplayStatics).call_method('BreakHitResult', (hit,))[4] if hit else stand
        stand.z = ground.z + pawn.capsule_component.get_scaled_capsule_half_height() + 2
        pawn.set_actor_location(stand, False, True)
    # Grip points in the log's space (the same on both copies: same geometry and pose at rest).
    local = {k: log_h.get_actor_transform().inverse_transform_location(closest(log_h, g)) for k, g in grips_world.items()}
    state = {'t': 0.0, 'handle': None, 'holstered': False, 'aim': {}}

    def tick(dt):
        try:
            state['t'] += dt
            t = state['t']
            if t < 0.4:
                if not state['holstered'] and t > 0.1:
                    state['holstered'] = True
                    for k, w in seats.items():
                        if axe_in_hand(pawns[k]):
                            inject(w, unreal.Vector(1, 0, 0), '/Game/Inputs/Keys/IA_ToggleAxe')
                return
            t -= 0.4
            for k, w in seats.items():
                pc = pawns[k].get_controller()
                eye = cams[k].get_world_location()
                if t < LIFT_AT:
                    look = (copies[k].get_actor_transform().transform_location(local[k]) - eye).rotator()
                    pc.set_control_rotation(look)
                    state['aim'][k] = (look.yaw, look.pitch)
                elif t < SWING_AT:
                    yaw0, pitch0 = state['aim'][k]
                    u = (t - LIFT_AT) / (SWING_AT - LIFT_AT)
                    pc.set_control_rotation(unreal.Rotator(roll=0, pitch=pitch0 + (5 - pitch0) * u, yaw=yaw0))
                elif t < WALK_AT:
                    yaw0, _ = state['aim'][k]
                    u = (t - SWING_AT) / (WALK_AT - SWING_AT)
                    swing = SWING_DEG * math.sin(2 * math.pi * u) * math.sin(math.pi * u) if k == 'client' else 0.0
                    pc.set_control_rotation(unreal.Rotator(roll=0, pitch=5, yaw=yaw0 + swing))
                elif t < STOP_AT:
                    pawns[k].add_movement_input(walk_dir, 1.0, False)
                if t < RELEASE_AT:
                    inject(w, unreal.Vector(1, 0, 0), GRAB)
            frame = {'t': round(t, 4), 'dt': round(dt, 4)}
            for k in seats:
                g = pawns[k].get_component_by_class(unreal.TOLGrabComponent)
                frame[k + '_lifted'] = bool(g and g.lifted)
                frame[k + '_count'] = g.share_count if g else 0
                tf = copies[k].get_actor_transform()
                other = 'client' if k == 'host' else 'host'
                frame[k + '_cam'] = lst(cams[k].get_world_transform().inverse_transform_location(tf.transform_location(local[k])))
                frame[k + '_world_' + k] = lst(tf.transform_location(local[k]))
                frame[k + '_world_' + other] = lst(tf.transform_location(local[other]))
                m = twin_mesh[k]
                if m:
                    frame[k + '_rel'] = lst(m.get_world_rotation().quaternion().unrotate_vector(tf.transform_location(local[other]) - m.get_world_location()))
            r['frames'].append(frame)
            if t >= END_AT:
                unreal.unregister_slate_post_tick_callback(state['handle'])
                finish()
        except Exception:
            import traceback
            r['error'] = traceback.format_exc()
            unreal.unregister_slate_post_tick_callback(state['handle'])
            out.write_text(json.dumps(r, indent=1, default=str))
            unreal.log('ShareSmoothPIE: FAIL (exception)')

    def finish():
        f = r['frames']
        phases = {'swing': (SWING_AT + .1, WALK_AT), 'walk': (WALK_AT + .2, STOP_AT), 'all': (SWING_AT, RELEASE_AT)}
        keys = ['host_cam', 'client_cam', 'host_rel', 'client_rel']
        stats = {ph: {k: flicker(f, k, a, b) for k in keys} for ph, (a, b) in phases.items()}
        stats['walk_drift_cm'] = {k: drift(f, k, WALK_AT + .2, STOP_AT) for k in ('host_cam', 'client_cam', 'host_rel', 'client_rel')}
        r['stats'] = stats
        held = [x for x in f if SWING_AT <= x['t'] < RELEASE_AT - .1]
        lifted = [x for x in held if x['host_lifted'] and x['client_lifted'] and x['host_count'] == 2 and x['client_count'] == 2]
        # The two copies agree (world): while carried the client's copy may run ahead/behind by the network delay.
        gaps = [max(math.dist(x['host_world_' + n], x['client_world_' + n]) for n in seats) for x in held]
        r['copy_gap_cm'] = {'mean': round(sum(gaps) / max(1, len(gaps)), 2), 'max': round(max(gaps or [0]), 2)}
        last = f[-1]
        r['gap_after_release_cm'] = round(max(math.dist(last['host_world_' + n], last['client_world_' + n]) for n in seats), 2)
        try:
            gs = unreal.GameplayStatics.get_game_state(server)
            r['ping_ms'] = {ps.get_player_name(): round(ps.get_ping_in_milliseconds(), 1) for ps in gs.player_array}
        except Exception as e:
            r['ping_ms'] = str(e)
        checks = [('both lift it together (share 2/2) through the run (%d/%d frames)' % (len(lifted), len(held)), len(lifted) >= .9 * len(held))]
        for k in keys:
            s = stats['all'][k]
            lim = (REL_P95_MAX, REL_MAX) if k.endswith('_rel') else (FLICKER_P95_MAX, FLICKER_MAX)
            ok = bool(s) and s['p95'] <= lim[0] and s['max'] <= lim[1]
            checks.append(('%s flicker p95 %.2f <= %.1f and max %.2f <= %.1f cm' % (k, s['p95'] if s else 99, lim[0], s['max'] if s else 99, lim[1]), ok))
        dh, dc = stats['walk_drift_cm']['host_cam'] or 0, stats['walk_drift_cm']['client_cam']
        checks.append(('client_cam: own grip slides in his view while walking no more than the host (%.1f <= %.1f + %.0f cm)' % (
            dc if dc is not None else 99, dh, CAM_DRIFT_SLACK), dc is not None and dc <= dh + CAM_DRIFT_SLACK))
        checks.append(('after release both copies agree within 5 cm (%.1f)' % r['gap_after_release_cm'], r['gap_after_release_cm'] <= 5))
        hitches = [round(x['dt'], 3) for x in f if x['dt'] > 0.05]
        r['hitches'] = hitches
        checks.append(('no editor hitch (frames over 50 ms: %d) - otherwise repeat the run' % len(hitches), not hitches))
        r['checks'] = [{'check': c, 'pass': bool(ok)} for c, ok in checks]
        r['pass'] = all(ok for _, ok in checks)
        r['fps'] = round(len(f) / max(.01, f[-1]['t'] - f[0]['t']), 1) if f else 0
        out.write_text(json.dumps(r, indent=1, default=str))
        unreal.log('ShareSmoothPIE %s: %s | %s | drift %s | gap %s | fps %s' % (
            tag, 'PASS' if r['pass'] else 'FAIL', '; '.join(c['check'] for c in r['checks'] if not c['pass']) or 'all checks ok',
            stats['walk_drift_cm'], r['copy_gap_cm'], r['fps']))

    state['handle'] = unreal.register_slate_post_tick_callback(tick)
except Exception:
    import traceback
    r['error'] = traceback.format_exc()
    out.write_text(json.dumps(r, indent=1, default=str))
    unreal.log('ShareSmoothPIE: FAIL (setup exception)')
