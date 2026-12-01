"""BUG-002: a held log must behave the same whether the host or a client holds it (Co-op).
PIE as Listen Server with 2 instances (host + client), map TEST. Run Tests/Grabbing/ResetPIE.py first, then from the
editor Cmd box:
    py "<project>/Tests/Grabbing/Bug002PIE.py" [host|client]
      host / client - who holds the 45 kg test bar (default: host); the other player is the target
      control       - negative control: every copy of the held bar is forced back to blocking pawns during the swing
                      (the old behaviour) - the test must then FAIL, which shows it detects pushing / jitter
Timeline: holder grabs (t=0) and lifts the bar to waist height (t=0.4..1.0), the target is put beside the holder
(t=1.0), the holder turns 50 deg and swings the bar through the target (t=1.3..2.3) and keeps it there, lets go inside
the target at t=3.0, the target walks out at t=4.0, checks at t=4.8.
Expected (both modes the same): while held the bar ignores pawns on every machine - the target is neither pushed nor
jittered on any machine; put down inside the target it keeps ignoring pawns there (no pop, no flung log) and blocks
pawns again on every machine once the target is out.
Writes Saved/Bug002PIEResults_<mode>.json with samples and a PASS/FAIL verdict. Only touches PIE worlds."""
import unreal, sys, json, math
from pathlib import Path

saved = Path(unreal.Paths.project_saved_dir())
args = sys.argv[1:]
holder_is_client = 'client' in args
control = 'control' in args
mode = 'client' if holder_is_client else 'host'
if control:
    mode += '_control'
out = saved / ('Bug002PIEResults_%s.json' % mode)
GRAB = '/Game/Inputs/Keys/IA_Grabbing'
TAG = 'BUG002PIE'
MASS = 45.0
PLACE_AT, SWEEP_FROM, SWEEP_TO, RELEASE_AT, LEAVE_AT, END_AT = 1.0, 1.3, 2.3, 3.0, 4.0, 4.8
SWEEP_DEG = 50.0
PITCH = -15.0


def pie_worlds():
    ws = []
    for w in unreal.ObjectIterator(unreal.World):
        try:
            if 'UEDPIE' in w.get_path_name() and unreal.GameplayStatics.get_game_instance(w):
                ws.append(w)
        except Exception:
            pass
    return sorted(ws, key=lambda w: w.get_path_name())


def axe_in_hand(pawn):
    axe = next((c for c in pawn.get_components_by_class(unreal.StaticMeshComponent) if c.get_name() == 'Axe'), None)
    return bool(axe and axe.is_visible() and axe.static_mesh)


def inject(w, value, path=GRAB):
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


def grab_of(pawn):
    return pawn.get_component_by_class(unreal.TOLGrabComponent) if pawn else None


def camera_loc(pawn):
    cam = pawn.get_component_by_class(unreal.CameraComponent)
    return cam.get_world_location() if cam else pawn.get_actor_location() + unreal.Vector(0, 0, 60)


def pawn_resp(comp):
    return str(comp.get_collision_response_to_channel(unreal.CollisionChannel.ECC_PAWN)).split('.')[-1].split(':')[0]


def step_up(comp):
    return str(comp.get_editor_property('can_character_step_up_on')).split('.')[-1].split(':')[0]


def flat(v):
    return unreal.Vector(v.x, v.y, 0)


worlds = pie_worlds()
server = next((w for w in worlds if unreal.SystemLibrary.is_server(w)), None)
clients = [w for w in worlds if w != server]
r = {'holder': mode, 'target': 'host' if holder_is_client else 'client', 'worlds': len(worlds), 'samples': [], 'frames': []}
try:
    assert server and len(clients) == 1, 'need a PIE listen server + exactly 1 client'
    hw, tw = (clients[0], server) if holder_is_client else (server, clients[0])
    holder = unreal.GameplayStatics.get_player_character(hw, 0)
    target = unreal.GameplayStatics.get_player_character(tw, 0)
    host = unreal.GameplayStatics.get_player_character(server, 0)

    def target_in(w):
        """The target's pawn as machine w sees it (its own pawn there, the other player's proxy elsewhere)."""
        if w == tw:
            return target
        mine = unreal.GameplayStatics.get_player_character(w, 0)
        others = [p for p in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.Character) if p != mine]
        return others[0] if others else None

    # ---- the bar: 3 x 0.4 x 0.4 m, 45 kg (one player lifts it), spawned on the server, replicated ---------------
    for w in worlds:
        for a in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.StaticMeshActor):
            if TAG in [str(t) for t in a.tags]:
                a.destroy_actor()
    fwd = host.get_actor_forward_vector()
    spot = host.get_actor_location() + unreal.Vector(fwd.x, fwd.y, 0).normal() * 500
    hit = unreal.SystemLibrary.line_trace_single(server, spot + unreal.Vector(0, 0, 500), spot - unreal.Vector(0, 0, 2000),
                                                 unreal.TraceTypeQuery.ECC_VISIBILITY, False, [host], unreal.DrawDebugTrace.NONE)
    assert hit, 'no floor 5 m in front of the host - run Tests/Grabbing/ResetPIE.py first'
    gs = unreal.get_default_object(unreal.GameplayStatics)
    ground = gs.call_method('BreakHitResult', (hit,))[4]
    tf = unreal.Transform(location=unreal.Vector(spot.x, spot.y, ground.z + 25), rotation=unreal.Rotator(0, 0, 0),
                          scale=unreal.Vector(3, .4, .4))
    bar = gs.call_method('BeginDeferredActorSpawnFromClass', (server, unreal.StaticMeshActor, tf,
                         unreal.SpawnActorCollisionHandlingMethod.ALWAYS_SPAWN, None, unreal.SpawnActorScaleMethod.OVERRIDE_ROOT_SCALE))
    body = bar.static_mesh_component
    body.set_mobility(unreal.ComponentMobility.MOVABLE)
    body.set_static_mesh(unreal.load_asset('/Engine/BasicShapes/Cube'))
    body.set_is_replicated(True)
    bar.set_replicates(True)
    bar.set_editor_property('static_mesh_replicate_movement', True, unreal.PropertyAccessChangeNotifyMode.NEVER)
    bar = gs.call_method('FinishSpawningActor', (bar, tf, unreal.SpawnActorScaleMethod.OVERRIDE_ROOT_SCALE))
    bar.set_replicate_movement(True)
    bar.tags = [unreal.Name(TAG)]
    body = bar.static_mesh_component
    body.set_simulate_physics(True)
    body.set_mass_override_in_kg('None', MASS, True)

    def copy_in(w):
        if w == server:
            return bar, body
        ref = bar.get_actor_location()
        best = None
        for a in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.StaticMeshActor):
            c = a.static_mesh_component
            if not c or not c.static_mesh or c.static_mesh.get_name() != 'Cube':
                continue
            d = (a.get_actor_location() - ref).length()
            if d < 400 and (best is None or d < best[0]):
                best = (d, a, c)
        return (best[1], best[2]) if best else (None, None)

    state = {'t': 0.0, 'phase': 'settle', 'handle': None, 'prepared': False, 'placed_at': None, 'left': False}

    def prepare():
        for w in worlds:
            a, c = copy_in(w)
            if not c:
                return False
            if w != server:
                a.tags = [unreal.Name(TAG)]
                c.set_simulate_physics(True)
                c.set_mass_override_in_kg('None', MASS, True)
        origin, extent = bar.get_actor_bounds(False)
        axis = unreal.Vector(1, 0, 0) if extent.x >= extent.y else unreal.Vector(0, 1, 0)
        side = unreal.Vector(-axis.y, axis.x, 0)
        half = max(extent.x, extent.y)
        state['grip'] = origin + axis * (half * .6)
        stand = state['grip'] + side * 140
        stand.z = origin.z + 95
        holder.set_actor_location(stand, False, True)
        # The target waits well away until it is put in the bar's path.
        wait = origin - axis * (half + 250)
        wait.z = origin.z + 95
        target.set_actor_location(wait, False, True)
        eye = camera_loc(holder)
        rot = (state['grip'] - eye).rotator()
        state['yaw0'], state['pitch0'] = rot.yaw, rot.pitch
        return True

    def aim(yaw_add, pitch):
        holder.get_controller().set_control_rotation(unreal.Rotator(roll=0, pitch=pitch, yaw=state['yaw0'] + yaw_add))

    def place_target():
        # Where the hold point will be after the sweep: on the holder's circle, SWEEP_DEG further round.
        h = holder.get_actor_location()
        reach = flat(state['grip'] - h).length()
        yaw = math.radians(state['yaw0'] + SWEEP_DEG)
        p = unreal.Vector(h.x + math.cos(yaw) * reach, h.y + math.sin(yaw) * reach, h.z + 5)
        target.set_actor_location(p, False, True)
        target.character_movement.velocity = unreal.Vector(0, 0, 0)
        state['placed_at'] = p

    def leave():
        # The target walks out of the bar (teleport 3 m away from the holder, on its own machine).
        p = target.get_actor_location()
        away = flat(p - holder.get_actor_location()).normal()
        target.set_actor_location(p + away * 300 + unreal.Vector(0, 0, 5), False, True)
        target.character_movement.velocity = unreal.Vector(0, 0, 0)

    def frame(t):
        rec = {'t': round(t, 3)}
        for w in worlds:
            p = target_in(w)
            if p:
                l = p.get_actor_location()
                rec['server' if w == server else 'client'] = [round(l.x, 1), round(l.y, 1), round(l.z, 1)]
        v = body.get_physics_linear_velocity()
        rec['bar_speed_xy'] = round(flat(v).length(), 1)
        r['frames'].append(rec)

    def sample(t):
        srv_holder = min(unreal.GameplayStatics.get_all_actors_of_class(server, unreal.Character),
                         key=lambda p: (p.get_actor_location() - holder.get_actor_location()).length())
        g_srv = grab_of(srv_holder)
        rec = {'t': round(t, 2), 'bar': [round(x, 1) for x in (body.get_world_location().x, body.get_world_location().y, body.get_world_location().z)],
               'server_held': bool(g_srv.held_component), 'server_lifted': g_srv.lifted, 'copies': {}}
        for w in worlds:
            a, c = copy_in(w)
            if c:
                rec['copies']['server' if w == server else 'client'] = {'pawn': pawn_resp(c), 'step_up': step_up(c)}
        r['samples'].append(rec)

    def moved(frames, key, t0, t1):
        pts = [f[key] for f in frames if t0 <= f['t'] < t1 and key in f]
        if len(pts) < 2:
            return None, None
        drift = max(math.hypot(p[0] - pts[0][0], p[1] - pts[0][1]) for p in pts)
        jump = max(math.hypot(b[0] - a[0], b[1] - a[1]) for a, b in zip(pts, pts[1:]))
        return round(drift, 1), round(jump, 1)

    def finish():
        unreal.unregister_slate_post_tick_callback(state['handle'])
        s, f = r['samples'], r['frames']
        verdict = []
        held = [x for x in s if SWEEP_FROM <= x['t'] < RELEASE_AT - .05]
        verdict.append(('holder keeps the bar lifted through the swing', bool(held) and all(x['server_held'] and x['server_lifted'] for x in held)))
        verdict.append(('while held: every machine ignores pawns and step-up is off (same on host and client)',
                        bool(held) and all(len(x['copies']) == 2 and all(c['pawn'] == 'ECR_IGNORE' and c['step_up'] == 'ECB_NO'
                                                                          for c in x['copies'].values()) for x in held)))
        # The bar really passed through the target: closest bar centre <-> target distance during the swing.
        tp = state['placed_at']
        r['closest_bar_to_target_cm'] = round(min(math.hypot(x['bar'][0] - tp.x, x['bar'][1] - tp.y) for x in held), 1) if held else None
        verdict.append(('the bar swung through the target (bar centre within 120 cm)', bool(held) and r['closest_bar_to_target_cm'] <= 120))
        r['target_motion'] = {}
        ok_push = True
        for key in ('server', 'client'):
            drift, jump = moved(f, key, PLACE_AT + .25, RELEASE_AT)
            r['target_motion'][key + '_held'] = {'drift_cm': drift, 'max_frame_jump_cm': jump}
            ok_push &= drift is not None and drift <= 5 and jump <= 5
        verdict.append(('while held: the target is not pushed and does not jitter on either machine (<= 5 cm)', ok_push))
        ok_drop = True
        for key in ('server', 'client'):
            drift, jump = moved(f, key, RELEASE_AT, LEAVE_AT - .02)
            r['target_motion'][key + '_dropped'] = {'drift_cm': drift, 'max_frame_jump_cm': jump}
            ok_drop &= drift is not None and drift <= 10 and jump <= 10
        verdict.append(('put down inside the target: no pop / jitter on either machine (<= 10 cm)', ok_drop))
        speeds = [x['bar_speed_xy'] for x in f if RELEASE_AT <= x['t'] < LEAVE_AT]
        r['max_bar_speed_xy_after_release'] = max(speeds) if speeds else None
        verdict.append(('put down inside the target: the log is not flung (horizontal speed <= 300 cm/s)', bool(speeds) and max(speeds) <= 300))
        inside = [x for x in s if RELEASE_AT + .2 <= x['t'] < LEAVE_AT]
        r['ignored_while_inside'] = bool(inside) and all(c['pawn'] == 'ECR_IGNORE' for x in inside for c in x['copies'].values())
        after = s[-1]
        verdict.append(('target out: pawn collision and step-up restored on every machine',
                        len(after['copies']) == 2 and all(c['pawn'] == 'ECR_BLOCK' and c['step_up'] == 'ECB_YES' for c in after['copies'].values())))
        r['checks'] = [{'check': c, 'pass': bool(ok)} for c, ok in verdict]
        r['pass'] = all(ok for _, ok in verdict)
        for a in unreal.GameplayStatics.get_all_actors_of_class(server, unreal.StaticMeshActor):
            if TAG in [str(t) for t in a.tags]:
                a.destroy_actor()
        out.write_text(json.dumps(r, indent=1, default=str))
        unreal.log('Bug002PIE %s: %s' % (mode, 'PASS' if r['pass'] else 'FAIL'))

    def tick(dt):
        try:
            state['t'] += dt
            t = state['t']
            if state['phase'] == 'settle':
                if not state.get('holstered') and t > 0.2:
                    state['holstered'] = True
                    if axe_in_hand(holder):
                        inject(hw, unreal.Vector(1, 0, 0), '/Game/Inputs/Keys/IA_ToggleAxe')
                if t > 1.0 and not state['prepared']:
                    state['prepared'] = prepare()
                if state['prepared'] and t > 1.6:
                    state['phase'] = 'run'; state['t'] = 0.0; state['last'] = -1
                elif t > 6.0:
                    r['error'] = 'bar did not replicate to every player'
                    unreal.unregister_slate_post_tick_callback(state['handle'])
                    out.write_text(json.dumps(r, indent=1, default=str))
                    unreal.log('Bug002PIE: FAIL (setup)')
                return
            if t < RELEASE_AT:
                if t < 0.4:
                    aim(0.0, state['pitch0'])
                else:
                    pitch = state['pitch0'] + (PITCH - state['pitch0']) * min(1.0, (t - 0.4) / 0.6)
                    sweep = SWEEP_DEG * min(1.0, max(0.0, (t - SWEEP_FROM) / (SWEEP_TO - SWEEP_FROM)))
                    aim(sweep, pitch)
                inject(hw, unreal.Vector(1, 0, 0))
            if t >= PLACE_AT and state['placed_at'] is None:
                place_target()
            if control and t >= SWEEP_FROM and not state.get('forced'):
                state['forced'] = True
                for w in worlds:
                    a, c = copy_in(w)
                    if c:
                        c.set_collision_response_to_channel(unreal.CollisionChannel.ECC_PAWN, unreal.CollisionResponseType.ECR_BLOCK)
            if t >= LEAVE_AT and not state['left']:
                state['left'] = True
                leave()
            if state['placed_at'] is not None:
                frame(t)
            if int(t * 10) != state['last']:
                state['last'] = int(t * 10)
                sample(t)
            if t >= END_AT:
                finish()
        except Exception:
            import traceback
            r['error'] = traceback.format_exc()
            unreal.unregister_slate_post_tick_callback(state['handle'])
            out.write_text(json.dumps(r, indent=1, default=str))
            unreal.log('Bug002PIE: FAIL (exception)')

    state['handle'] = unreal.register_slate_post_tick_callback(tick)
except Exception:
    import traceback
    r['error'] = traceback.format_exc()
    out.write_text(json.dumps(r, indent=1, default=str))
    unreal.log('Bug002PIE: FAIL (setup exception)')
