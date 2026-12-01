"""BUG-001: players must not ride a held log into the sky (Co-op).
PIE as Listen Server with 2 instances (host + client), map TEST. Run from the editor Cmd box:
    py "<project>/Tests/Grabbing/Bug001PIE.py" [host|client|c2c] [backstop]
      host / client - who holds the 45 kg test bar (default: host); the other player is the rider
      c2c           - client 1 holds, client 2 rides; the host only watches (needs 3 PIE instances)
      backstop      - simulate a stale machine: the rider's copy of the lifted bar is forced back to blocking pawns,
                      so the rider really stands on it -> the server must drop the bar ("Grab dropped: ... stands on")
Timeline: holder grabs (t=0), looks up to 70 deg (t=1..2.5), rider is put on top of the lifted bar (t=1.5), holder
lets go at t=4.0, the rider steps 3 m away at t=4.4 (a log put down inside a player keeps ignoring
pawns until he is out - BUG-002), checks at t=5.0. Input is injected like a real player (editor Python would run server RPCs locally).
Writes Saved/Bug001PIEResults.json with samples and a PASS/FAIL verdict. Only touches PIE worlds."""
import unreal, sys, json
from pathlib import Path

saved = Path(unreal.Paths.project_saved_dir())
out = saved / 'Bug001PIEResults.json'
args = sys.argv[1:]
flags = set(args)
client_to_client = 'c2c' in flags
holder_is_client = 'client' in flags or client_to_client
backstop = 'backstop' in flags
GRAB = '/Game/Inputs/Keys/IA_Grabbing'
TAG = 'BUG001PIE'
MASS = 45.0
RIDER_AT, RELEASE_AT, END_AT = 1.5, 4.0, 5.0
LEAVE_AT = RELEASE_AT + .4
if backstop:
    # Put the rider on the bar once it has stopped rising (~t 2.4): a capsule placed onto a bar that is still moving up
    # starts inside it and the character movement pushes it off - then nobody stands on it and nothing is tested.
    RIDER_AT = 2.6
MAX_LIFT_ABOVE_VIEW = 50.0  # UTOLGrabComponent::MaxLiftAboveViewCm default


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


worlds = pie_worlds()
server = next((w for w in worlds if unreal.SystemLibrary.is_server(w)), None)
clients = [w for w in worlds if w != server]
r = {'holder': 'client' if holder_is_client else 'host', 'rider': 'client2' if client_to_client else ('host' if holder_is_client else 'client'),
     'backstop': backstop, 'worlds': len(worlds), 'samples': []}
try:
    assert server and clients, 'need a PIE listen server + 1 client'
    if client_to_client:
        assert len(clients) >= 2, 'c2c needs 3 PIE instances (host + 2 clients)'
        hw, rw = clients[0], clients[1]
    else:
        hw, rw = (clients[0], server) if holder_is_client else (server, clients[0])
    holder = unreal.GameplayStatics.get_player_character(hw, 0)
    rider = unreal.GameplayStatics.get_player_character(rw, 0)
    host = unreal.GameplayStatics.get_player_character(server, 0)

    # ---- the bar: 3 x 0.4 x 0.4 m, 45 kg (one player lifts it), spawned on the server, replicated ---------------
    for w in worlds:
        for a in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.StaticMeshActor):
            if TAG in [str(t) for t in a.tags]:
                a.destroy_actor()
    fwd = host.get_actor_forward_vector()
    spot = host.get_actor_location() + unreal.Vector(fwd.x, fwd.y, 0).normal() * 500
    hit = unreal.SystemLibrary.line_trace_single(server, spot + unreal.Vector(0, 0, 500), spot - unreal.Vector(0, 0, 2000),
                                                 unreal.TraceTypeQuery.ECC_VISIBILITY, False, [host], unreal.DrawDebugTrace.NONE)
    # No floor in front of the host (e.g. at the map edge after an earlier run): run ResetPIE.py first.
    assert hit, 'no floor 5 m in front of the host - run Tests/Grabbing/ResetPIE.py first'
    ground = unreal.get_default_object(unreal.GameplayStatics).call_method('BreakHitResult', (hit,))[4]
    tf = unreal.Transform(location=unreal.Vector(spot.x, spot.y, ground.z + 25), rotation=unreal.Rotator(0, 0, 0),
                          scale=unreal.Vector(3, .4, .4))
    gs = unreal.get_default_object(unreal.GameplayStatics)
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
    ground_z = ground.z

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

    state = {'t': 0.0, 'phase': 'settle', 'handle': None, 'prepared': False, 'grip': None, 'rider_z0': None}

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
        state['axis'], state['half'] = axis, half
        state['grip'] = origin + axis * (half * .6)
        stand = state['grip'] + side * 140
        stand.z = origin.z + 95
        holder.set_actor_location(stand, False, True)
        # The rider waits on the ground beside the other end of the bar.
        wait = origin - axis * (half * .5) - side * 160
        wait.z = origin.z + 95
        rider.set_actor_location(wait, False, True)
        state['z0'] = body.get_world_location().z
        return True

    def aim(pitch_up):
        eye = camera_loc(holder)
        rot = (state['grip'] - eye).rotator()
        holder.get_controller().set_control_rotation(unreal.Rotator(roll=0, pitch=min(80.0, rot.pitch + pitch_up), yaw=rot.yaw))

    def put_rider_on_top():
        a, c = copy_in(rw)
        origin, extent = a.get_actor_bounds(False)
        top = origin - state['axis'] * (state['half'] * .5)
        top.z = origin.z + extent.z + rider.capsule_component.get_scaled_capsule_half_height() + 3
        if backstop:
            # A stale machine: the lifted bar still blocks pawns there, so the rider really stands on it.
            c.set_collision_response_to_channel(unreal.CollisionChannel.ECC_PAWN, unreal.CollisionResponseType.ECR_BLOCK)
        rider.set_actor_location(top, False, True)
        state['rider_z0'] = top.z
        r['rider_put_at_z'] = round(top.z, 1)

    def sample(t):
        srv_holder = min(unreal.GameplayStatics.get_all_actors_of_class(server, unreal.Character),
                         key=lambda p: (p.get_actor_location() - holder.get_actor_location()).length())
        g_srv = grab_of(srv_holder)
        rec = {'t': round(t, 2), 'bar_z': round(body.get_world_location().z, 1),
               'bar_rise': round(body.get_world_location().z - state['z0'], 1),
               'holder_cam_z': round(camera_loc(holder).z, 1), 'rider_z': round(rider.get_actor_location().z, 1),
               'server_held': bool(g_srv.held_component), 'server_lifted': g_srv.lifted, 'copies': {}}
        for w in worlds:
            a, c = copy_in(w)
            if c:
                rec['copies']['server' if w == server else 'client%d' % (clients.index(w) + 1)] = {'pawn': pawn_resp(c), 'step_up': step_up(c)}
        r['samples'].append(rec)

    def finish():
        unreal.unregister_slate_post_tick_callback(state['handle'])
        s = r['samples']
        verdict = []
        lifted = [x for x in s if 1.8 <= x['t'] < RELEASE_AT - .1]
        # backstop: the server may drop it right after the rider lands (t ~ 1.6), so look at the whole hold.
        verdict.append(('bar lifted by the holder (rise > 30 cm)', any(x['bar_rise'] > 30 for x in s if x['t'] < RELEASE_AT - .1)))
        if not backstop:
            verdict.append(('lifted: every machine ignores pawns and step-up is off',
                            bool(lifted) and all(c['pawn'] == 'ECR_IGNORE' and c['step_up'] == 'ECB_NO'
                                                 for x in lifted if x['server_lifted'] for c in x['copies'].values())))
            riding = [x for x in s if RIDER_AT + .05 <= x['t'] < RELEASE_AT]
            max_rider = max((x['rider_z'] for x in riding), default=0) - (state['rider_z0'] or 0)
            r['rider_max_rise_cm'] = round(max_rider, 1)
            verdict.append(('rider is not carried up (max rise <= 5 cm over where he was put)', max_rider <= 5))
            verdict.append(('rider falls through to the ground', bool(riding) and riding[-1]['rider_z'] < (state['rider_z0'] or 0) - 20))
            verdict.append(('holder still holds it (no false "stands on" drop)', bool(lifted) and lifted[-1]['server_held']))
        else:
            dropped = [x for x in s if RIDER_AT <= x['t'] < RELEASE_AT and not x['server_held']]
            r['dropped_at'] = dropped[0]['t'] if dropped else None
            verdict.append(('server drops the bar when someone stands on it', bool(dropped)))
            riding = [x for x in s if RIDER_AT + .05 <= x['t'] < RELEASE_AT]
            max_rider = max((x['rider_z'] for x in riding), default=0) - (state['rider_z0'] or 0)
            r['rider_max_rise_cm'] = round(max_rider, 1)
            verdict.append(('rider rises < 60 cm before the drop', max_rider < 60))
        # Hold point never above the holder's eyes + MaxLiftAboveViewCm (bar centre: + its half height + slack).
        over = [x['bar_z'] - x['holder_cam_z'] for x in lifted]
        r['max_bar_over_eyes_cm'] = round(max(over), 1) if over else None
        verdict.append(('bar stays near head height when looking up 70 deg', bool(over) and max(over) <= MAX_LIFT_ABOVE_VIEW + 40))
        after = s[-1]
        verdict.append(('after release (rider stepped out): pawn collision and step-up restored on every machine',
                        all(c['pawn'] == 'ECR_BLOCK' and c['step_up'] == 'ECB_YES' for c in after['copies'].values())
                        if not backstop else all(c['step_up'] == 'ECB_YES' for c in after['copies'].values())))
        r['checks'] = [{'check': c, 'pass': bool(ok)} for c, ok in verdict]
        r['pass'] = all(ok for _, ok in verdict)
        for a in unreal.GameplayStatics.get_all_actors_of_class(server, unreal.StaticMeshActor):
            if TAG in [str(t) for t in a.tags]:
                a.destroy_actor()
        out.write_text(json.dumps(r, indent=1, default=str))
        unreal.log('Bug001PIE %s: %s' % (' '.join(args), 'PASS' if r['pass'] else 'FAIL'))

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
                    unreal.log('Bug001PIE: FAIL (setup)')
                return
            if t < RELEASE_AT:
                pitch = 0.0 if t < 1.0 else min(70.0, (t - 1.0) * 47.0)  # look far up
                if t < 0.4 or t >= 1.0:
                    aim(pitch)
                inject(hw, unreal.Vector(1, 0, 0))
            if t >= RIDER_AT and state['rider_z0'] is None:
                put_rider_on_top()
            if t >= LEAVE_AT and not state.get('left'):
                state['left'] = True
                p = rider.get_actor_location()
                rider.set_actor_location(p - state['axis'] * 300 + unreal.Vector(0, 0, 5), False, True)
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
            unreal.log('Bug001PIE: FAIL (exception)')

    state['handle'] = unreal.register_slate_post_tick_callback(tick)
except Exception:
    import traceback
    r['error'] = traceback.format_exc()
    out.write_text(json.dumps(r, indent=1, default=str))
    unreal.log('Bug001PIE: FAIL (setup exception)')
