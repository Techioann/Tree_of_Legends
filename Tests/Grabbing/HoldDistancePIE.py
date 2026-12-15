"""Hold distance in the hands (user decision 02.12): held 30-60 cm from the eyes (camera), mouse wheel
10 cm per notch; something grabbed further away glides in without being dropped.
PIE (listen server, 1 player is enough), map TEST. Cmd box:
    py "<project>/Tests/Grabbing/ResetPIE.py"
    py "<project>/Tests/Grabbing/MakeLogPIE.py" 0.5 0.7
    py "<project>/Tests/Grabbing/HoldDistancePIE.py"
The host stands 180 cm from the log, grabs it (IA_Grabbing held), then: t 1.8 wheel far (+100 cm -> clamped 60),
t 3.0 wheel near (-100 -> 30), t 4.2 one notch (+10 -> 40), release at 5.0.
Distance = eye (camera) to the grip point on the log. Writes Saved/HoldDistancePIEResults.json."""
import unreal, json, math
from pathlib import Path

out = Path(unreal.Paths.project_saved_dir()) / 'HoldDistancePIEResults.json'
GRAB = '/Game/Inputs/Keys/IA_Grabbing'
START_CM = 180.0
r = {'frames': []}


def server_world():
    for w in unreal.ObjectIterator(unreal.World):
        try:
            if 'UEDPIE' in w.get_path_name() and unreal.GameplayStatics.get_game_instance(w) and unreal.SystemLibrary.is_server(w):
                return w
        except Exception:
            pass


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


try:
    w = server_world()
    assert w, 'no PIE server world'
    pawn = unreal.GameplayStatics.get_player_character(w, 0)
    cam = pawn.get_component_by_class(unreal.CameraComponent)
    grab = pawn.get_component_by_class(unreal.TOLGrabComponent)
    r['settings'] = {k: grab.get_editor_property(k) for k in ('MinHoldDistance', 'MaxHoldDistance', 'WheelStepCm', 'MaxGrabDistance', 'BreakDistance')}
    logs = unreal.GameplayStatics.get_all_actors_of_class(w, unreal.TOLCutFragment)
    assert logs, 'no log - run MakeLogPIE.py 0.5 0.7 first'
    log = min(logs, key=lambda a: (a.get_actor_location() - pawn.get_actor_location()).length())

    def closest(point):
        c = log.cut_mesh.get_closest_point_on_collision(point)
        return c[-1] if isinstance(c, tuple) else c

    origin, extent = log.get_actor_bounds(False)
    side = unreal.Vector(1, 0, 0) if extent.y >= extent.x else unreal.Vector(0, 1, 0)
    grip = closest(origin + side * 200)
    # Stand so that the eyes are START_CM from the grip point (horizontal offset from the eye height).
    eye_h = cam.get_world_location().z - pawn.get_actor_location().z
    stand = grip + side * 10
    hit = unreal.SystemLibrary.line_trace_single(w, stand + unreal.Vector(0, 0, 300), stand - unreal.Vector(0, 0, 1000),
                                                 unreal.TraceTypeQuery.ECC_VISIBILITY, False, [pawn, log], unreal.DrawDebugTrace.NONE)
    ground_z = unreal.get_default_object(unreal.GameplayStatics).call_method('BreakHitResult', (hit,))[4].z if hit else grip.z
    half = pawn.capsule_component.get_scaled_capsule_half_height()
    eye_z = ground_z + half + 2 + eye_h
    horiz = math.sqrt(max(1.0, START_CM ** 2 - (eye_z - grip.z) ** 2))
    stand = grip + side * horiz
    stand.z = ground_z + half + 2
    pawn.set_actor_location(stand, False, True)
    local_grip = log.get_actor_transform().inverse_transform_location(grip)
    state = {'t': 0.0, 'handle': None, 'holstered': False, 'events': set()}

    def tick(dt):
        try:
            state['t'] += dt
            t = state['t']
            if t < 0.25:
                if not state['holstered'] and axe_in_hand(pawn):
                    state['holstered'] = True
                    inject(w, unreal.Vector(1, 0, 0), '/Game/Inputs/Keys/IA_ToggleAxe')
                return
            t -= 0.25
            eye = cam.get_world_location()
            if t < 0.3:
                pawn.get_controller().set_control_rotation((grip - eye).rotator())
            if t < 5.0:
                inject(w, unreal.Vector(1, 0, 0), GRAB)
            for at, delta, name in ((1.8, 100.0, 'far'), (3.0, -100.0, 'near'), (4.2, 10.0, 'notch')):
                if t >= at and name not in state['events']:
                    state['events'].add(name)
                    grab.adjust_hold_distance(delta)
            p = log.get_actor_transform().transform_location(local_grip)
            r['frames'].append({'t': round(t, 3), 'held': bool(grab.held_component), 'dist': round((p - eye).length(), 2),
                                'hold': round(grab.get_editor_property('HoldDistance'), 2),
                                'desired': round(grab.get_editor_property('DesiredHoldDistance'), 2)})
            if t >= 5.6:
                unreal.unregister_slate_post_tick_callback(state['handle'])
                finish()
        except Exception:
            import traceback
            r['error'] = traceback.format_exc()
            unreal.unregister_slate_post_tick_callback(state['handle'])
            out.write_text(json.dumps(r, indent=1, default=str))
            unreal.log('HoldDistancePIE: FAIL (exception)')

    def at(t0, t1):
        return [x for x in r['frames'] if t0 <= x['t'] < t1]

    def finish():
        f = r['frames']
        s = r['settings']
        first = next((x for x in f if x['held']), None)
        carry = at(0.4, 4.95)
        checks = [
            ('settings 30 / 60 / 10 cm', s['MinHoldDistance'] == 30 and s['MaxHoldDistance'] == 60 and s['WheelStepCm'] == 10),
            ('grabbed from ~%.0f cm' % (first['dist'] if first else -1), bool(first) and first['dist'] > 150),
            ('held the whole time (no drop while gliding in)', carry and all(x['held'] for x in carry)),
        ]
        for name, (a, b), want in (('glided into the hands (max 60)', (1.4, 1.8), 60), ('wheel far -> 60', (2.6, 3.0), 60),
                                   ('wheel near -> 30', (3.8, 4.2), 30), ('one notch -> 40', (4.6, 4.95), 40)):
            win = at(a, b)
            desired = win[-1]['desired'] if win else -1
            dist = sum(x['dist'] for x in win) / max(1, len(win))
            r.setdefault('phases', {})[name] = {'desired': desired, 'mean_dist_cm': round(dist, 1)}
            checks.append(('%s: desired %.0f, grip at %.1f cm from the eyes' % (name, desired, dist),
                           abs(desired - want) < 0.5 and abs(dist - want) <= 15))
        last = f[-1] if f else None
        checks.append(('released at the end', bool(last) and not last['held']))
        r['checks'] = [{'check': c, 'pass': bool(ok)} for c, ok in checks]
        r['pass'] = all(ok for _, ok in checks)
        out.write_text(json.dumps(r, indent=1, default=str))
        unreal.log('HoldDistancePIE: %s | %s' % ('PASS' if r['pass'] else 'FAIL', '; '.join(c['check'] for c in r['checks'] if not c['pass']) or 'all checks ok'))

    state['handle'] = unreal.register_slate_post_tick_callback(tick)
except Exception:
    import traceback
    r['error'] = traceback.format_exc()
    out.write_text(json.dumps(r, indent=1, default=str))
    unreal.log('HoldDistancePIE: FAIL (setup exception)')
