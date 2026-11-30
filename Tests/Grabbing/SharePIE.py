"""Shared grabbing (Krok 7B): 50 kg per player, heavier objects need ceil(mass / 50) players, max 4 (200 kg).
PIE as Listen Server with enough instances (PlayNumberOfClients >= players). Run from the editor Cmd box:
    py "<project>/Tests/Grabbing/SharePIE.py" <players> <mass_kg> [release|late|rotate] [log]
      players  - how many players grab (instance 0 = host, then the clients)
      mass_kg  - mass of the test object (set on the server and on every client copy)
      release  - the last player lets go mid-carry (t = 3 s); the rest keep holding
      late     - the last player starts grabbing 1.5 s after the others
      rotate   - after the lift the first player walks the view to the left, the others hold still
      log      - use the nearest cut log (TOLCutFragment) instead of a spawned 3 m test bar
Everything goes through injected IA_Grabbing input and camera rotation, like a real player (editor Python would run
server RPCs locally). Writes Saved/SharePIEResults.json with samples and a PASS/FAIL verdict. Only touches PIE worlds."""
import unreal, sys, json, math
from pathlib import Path

saved = Path(unreal.Paths.project_saved_dir())
out = saved / 'SharePIEResults.json'
args = sys.argv[1:]
players = int(args[0]) if args else 1
mass = float(args[1]) if len(args) > 1 else 45.0
flags = set(args[2:])
GRAB = '/Game/Inputs/Keys/IA_Grabbing'
TAG = 'SHAREPIE'
DURATION = 5.0


def pie_worlds():
    ws = []
    for w in unreal.ObjectIterator(unreal.World):
        try:
            if 'UEDPIE' in w.get_path_name() and unreal.GameplayStatics.get_game_instance(w):
                ws.append(w)
        except Exception:
            pass
    return sorted(ws, key=lambda w: w.get_path_name())


def v(x):
    return [round(x.x, 1), round(x.y, 1), round(x.z, 1)]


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


worlds = pie_worlds()
server = next((w for w in worlds if unreal.SystemLibrary.is_server(w)), None)
clients = [w for w in worlds if w != server]
r = {'players': players, 'mass_kg': mass, 'flags': sorted(flags), 'worlds': len(worlds), 'samples': []}
try:
    assert server, 'no PIE listen server'
    assert len(clients) + 1 >= players, 'need %d PIE instances, have %d' % (players, len(clients) + 1)
    # 'client': only clients grab (a client's solo carry uses local prediction); default: the host first.
    seats = clients[:players] if 'client' in flags else [server] + clients[:players - 1]
    assert len(seats) == players, 'not enough PIE instances for the seats'
    host = unreal.GameplayStatics.get_player_character(server, 0)

    # ---- the object ----------------------------------------------------------------------------------------
    for w in worlds:  # leftovers of a previous run
        for a in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.StaticMeshActor):
            if TAG in [str(t) for t in a.tags]:
                a.destroy_actor()
    if 'log' in flags:
        logs = unreal.GameplayStatics.get_all_actors_of_class(server, unreal.TOLCutFragment)
        assert logs, 'no cut log in the world (chop a tree first)'
        body_actor = min(logs, key=lambda a: (a.get_actor_location() - host.get_actor_location()).length())
        body = body_actor.cut_mesh
    else:
        fwd = host.get_actor_forward_vector()
        spot = host.get_actor_location() + unreal.Vector(fwd.x, fwd.y, 0).normal() * 500
        hit = unreal.SystemLibrary.line_trace_single(server, spot + unreal.Vector(0, 0, 500), spot - unreal.Vector(0, 0, 2000),
                                                     unreal.TraceTypeQuery.ECC_VISIBILITY, False, [host], unreal.DrawDebugTrace.NONE)
        ground = unreal.get_default_object(unreal.GameplayStatics).call_method('BreakHitResult', (hit,))[4] if hit else spot
        tf = unreal.Transform(location=unreal.Vector(spot.x, spot.y, ground.z + 25), rotation=unreal.Rotator(0, 0, 0),
                              scale=unreal.Vector(3, .4, .4))
        gs = unreal.get_default_object(unreal.GameplayStatics)
        body_actor = gs.call_method('BeginDeferredActorSpawnFromClass', (server, unreal.StaticMeshActor, tf,
                                    unreal.SpawnActorCollisionHandlingMethod.ALWAYS_SPAWN, None, unreal.SpawnActorScaleMethod.OVERRIDE_ROOT_SCALE))
        body = body_actor.static_mesh_component
        body.set_mobility(unreal.ComponentMobility.MOVABLE)
        body.set_static_mesh(unreal.load_asset('/Engine/BasicShapes/Cube'))
        body.set_is_replicated(True)
        body_actor.set_replicates(True)
        body_actor.set_editor_property('static_mesh_replicate_movement', True, unreal.PropertyAccessChangeNotifyMode.NEVER)
        body_actor = gs.call_method('FinishSpawningActor', (body_actor, tf, unreal.SpawnActorScaleMethod.OVERRIDE_ROOT_SCALE))
        body_actor.set_replicate_movement(True)
        body_actor.tags = [unreal.Name(TAG)]
        body = body_actor.static_mesh_component
        body.set_simulate_physics(True)
    if mass > 0:
        body.set_mass_override_in_kg('None', mass, True)
    else:
        mass = body.get_mass()  # 0 = keep the real mass (volume x DT_Tree density)
        r['mass_kg'] = round(mass, 1)
    r['body'] = body_actor.get_name()

    def logs_state():
        """Logs per world and the server's total log value: carrying must not duplicate either."""
        st = {('server' if w == server else 'client%d' % clients.index(w)):
              len(unreal.GameplayStatics.get_all_actors_of_class(w, unreal.TOLCutFragment)) for w in worlds}
        st['server_value_minor'] = sum(a.get_component_by_class(unreal.TOLCutMeshData).value_minor
                                       for a in unreal.GameplayStatics.get_all_actors_of_class(server, unreal.TOLCutFragment))
        return st
    r['logs_before'] = logs_state()

    def copies():
        """The object's copy in every PIE world (clients: nearest physics-capable match to the server's position)."""
        out_ = {server: (body_actor, body)}
        ref = body_actor.get_actor_location()
        for w in clients:
            cls = unreal.TOLCutFragment if 'log' in flags else unreal.StaticMeshActor
            best = None
            for a in unreal.GameplayStatics.get_all_actors_of_class(w, cls):
                comp = a.cut_mesh if 'log' in flags else a.static_mesh_component
                if not comp or ('log' not in flags and (not comp.static_mesh or comp.static_mesh.get_name() != 'Cube')):
                    continue
                d = (a.get_actor_location() - ref).length()
                if d < 400 and (best is None or d < best[0]):
                    best = (d, a, comp)
            if best:
                out_[w] = (best[1], best[2])
        return out_

    state = {'t': 0.0, 'phase': 'settle', 'grips': [], 'z0': None, 'yaw0': None, 'handle': None, 'max_rise': 0.0,
             'prepared': False}

    def prepare():
        cs = copies()
        for w in seats:
            if w not in cs:
                return False
        for w, (a, comp) in cs.items():
            if w != server:
                # Client copies: same mass as the server's (the real logs compute it the same way) and physics on.
                if 'log' not in flags:
                    a.tags = [unreal.Name(TAG)]
                    comp.set_simulate_physics(True)
                comp.set_mass_override_in_kg('None', mass, True)
        origin, extent = body_actor.get_actor_bounds(False)
        axis = unreal.Vector(1, 0, 0) if extent.x >= extent.y else unreal.Vector(0, 1, 0)
        side = unreal.Vector(-axis.y, axis.x, 0)
        half = max(extent.x, extent.y)
        fracs = [[0.0], [-.6, .6], [-.7, 0, .7], [-.75, -.25, .25, .75]][players - 1]
        for i, w in enumerate(seats):
            grip_hint = origin + axis * (half * fracs[i])
            pawn = unreal.GameplayStatics.get_player_character(w, 0)
            stand = grip_hint + side * (140 if i % 2 == 0 else -140)
            stand.z = origin.z + 95
            pawn.set_actor_location(stand, False, True)
            state['grips'].append(grip_hint)
        state['z0'] = body.get_world_location().z
        state['yaw0'] = body.get_world_rotation().yaw
        return True

    def aim(i, w, pitch_up, yaw_off):
        pawn = unreal.GameplayStatics.get_player_character(w, 0)
        eye = camera_loc(pawn)
        rot = (state['grips'][i] - eye).rotator()
        pawn.get_controller().set_control_rotation(unreal.Rotator(roll=0, pitch=rot.pitch + pitch_up, yaw=rot.yaw + yaw_off))

    def sample(t):
        rec = {'t': round(t, 2), 'body_z_rise': round(body.get_world_location().z - state['z0'], 1),
               'body_yaw': round(body.get_world_rotation().yaw, 1), 'grabbers': []}
        for i, w in enumerate(seats):
            pawn_local = unreal.GameplayStatics.get_player_character(w, 0)
            g_local = grab_of(pawn_local)
            # the server's copy of this player's pawn (server-side truth)
            spawn = min(unreal.GameplayStatics.get_all_actors_of_class(server, unreal.Character),
                        key=lambda p: (p.get_actor_location() - pawn_local.get_actor_location()).length())
            g_srv = grab_of(spawn)
            rec['grabbers'].append({
                'i': i, 'role': 'host' if w == server else 'client',
                'server': {'held': bool(g_srv.held_component), 'count': g_srv.share_count, 'required': g_srv.share_required,
                           'lifted': g_srv.lifted},
                'local': {'held': bool(g_local.held_component), 'count': g_local.share_count, 'required': g_local.share_required,
                          'lifted': g_local.lifted, 'carry_kg': round(g_local.get_carry_mass_kg(), 1),
                          'walk': round(pawn_local.character_movement.max_walk_speed)}})
        rec['copies'] = {('server' if w == server else 'client%d' % clients.index(w)): len(
            [a for a in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.StaticMeshActor if 'log' not in flags else unreal.TOLCutFragment)
             if ('log' in flags) or TAG in [str(t) for t in a.tags]]) for w in worlds}
        r['samples'].append(rec)
        state['max_rise'] = max(state['max_rise'], rec['body_z_rise'])

    def finish():
        unreal.unregister_slate_post_tick_callback(state['handle'])
        need = max(1, math.ceil(mass / 50.0 - 1e-3))
        should_lift = need <= 4 and players >= need
        lifted_rise = 30.0
        s = r['samples']
        verdict = []
        mid = [x for x in s if 1.8 <= x['t'] <= 2.9]
        lifted_mid = any(x['body_z_rise'] > lifted_rise for x in mid)
        if 'late' in flags:
            early = [x for x in s if x['t'] < 1.4]
            early_lift = any(x['body_z_rise'] > lifted_rise for x in early)
            verdict.append(('late: no lift before the last player joins', (not early_lift) if players - 1 < need else True))
        verdict.append(('lift %s with %d players for %.0f kg' % ('expected' if should_lift else 'not expected', players, mass),
                        lifted_mid == should_lift))
        if need > 4:
            verdict.append(('server refuses (must be cut): nobody holds it',
                            all(not g['server']['held'] for x in mid for g in x['grabbers'])))
        elif mid:
            last = mid[-1]
            verdict.append(('server counts holders and players needed',
                            all(g['server']['count'] == players and g['server']['required'] == need for g in last['grabbers'])))
            verdict.append(('clients see the same share state',
                            all(g['local']['count'] == g['server']['count'] and g['local']['lifted'] == g['server']['lifted'] for g in last['grabbers'])))
        if 'release' in flags and should_lift:
            after = [x for x in s if x['t'] >= 4.0]
            still_enough = players - 1 >= need
            down = after and after[-1]['body_z_rise'] < lifted_rise
            verdict.append(('after one player lets go: %s' % ('still lifted' if still_enough else 'dropped'),
                            (not down) if still_enough else bool(down)))
            if not still_enough and after:
                verdict.append(('the others keep holding and wait (not lifted)',
                                all(g['server']['held'] and not g['server']['lifted'] for g in after[-1]['grabbers'][:-1])))
        if 'rotate' in flags and should_lift:
            yaws = [x['body_yaw'] for x in s if x['t'] >= 2.0]
            turn = max(yaws) - min(yaws) if yaws else 0
            r['rotate_yaw_range'] = round(turn, 1)
            verdict.append(('log turns when one holder walks the view sideways', turn > 10))
        if 'log' in flags:
            r['logs_after'] = logs_state()
            verdict.append(('no duplicated logs or value (count per world, server value)', r['logs_after'] == r['logs_before']))
        else:
            verdict.append(('no duplicated objects', all(n == 1 for n in s[-1]['copies'].values())))
        r['max_rise'] = round(state['max_rise'], 1)
        r['checks'] = [{'check': c, 'pass': bool(ok)} for c, ok in verdict]
        r['pass'] = all(ok for _, ok in verdict)
        if 'log' not in flags:
            for w in worlds:
                for a in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.StaticMeshActor):
                    if TAG in [str(t) for t in a.tags] and w == server:
                        a.destroy_actor()
        out.write_text(json.dumps(r, indent=1, default=str))
        unreal.log('SharePIE %s: %s' % (' '.join(args), 'PASS' if r['pass'] else 'FAIL'))

    def tick(dt):
        try:
            state['t'] += dt
            t = state['t']
            if state['phase'] == 'settle':
                if not state.get('holstered') and t > 0.2:
                    # Grabbing needs an empty hand: scroll the wheel (IA_ToggleAxe) like the player would.
                    state['holstered'] = True
                    for w in seats:
                        if axe_in_hand(unreal.GameplayStatics.get_player_character(w, 0)):
                            inject(w, unreal.Vector(1, 0, 0), '/Game/Inputs/Keys/IA_ToggleAxe')
                if t > 1.0 and not state['prepared']:
                    state['prepared'] = prepare()
                if state['prepared'] and t > 1.6:
                    # The server must see every hand empty, otherwise it refuses the grab ("axe in hand").
                    r['axe_in_hand_on_server'] = [axe_in_hand(p) for p in unreal.GameplayStatics.get_all_actors_of_class(server, unreal.Character)]
                    state['phase'] = 'run'; state['t'] = 0.0; state['last'] = -1
                elif t > 6.0:
                    r['error'] = 'object did not replicate to every player'
                    unreal.unregister_slate_post_tick_callback(state['handle'])
                    out.write_text(json.dumps(r, indent=1, default=str))
                    unreal.log('SharePIE: FAIL (setup)')
                return
            for i, w in enumerate(seats):
                last = i == len(seats) - 1
                if 'late' in flags and last and t < 1.5:
                    aim(i, w, 0, 0)
                    continue
                if 'release' in flags and last and t >= 3.0:
                    continue  # stops injecting = button released
                pitch = 0.0 if t < 1.0 else min(25.0, (t - 1.0) * 20.0)  # look up = lift
                yaw = 0.0
                if 'rotate' in flags and i == 0 and t >= 2.0:
                    yaw = min(40.0, (t - 2.0) * 25.0)
                if t < 0.4 or t >= 1.0:
                    aim(i, w, pitch, yaw)
                inject(w, unreal.Vector(1, 0, 0))
            if int(t * 4) != state['last']:
                state['last'] = int(t * 4)
                sample(t)
            if t >= DURATION:
                finish()
        except Exception:
            import traceback
            r['error'] = traceback.format_exc()
            unreal.unregister_slate_post_tick_callback(state['handle'])
            out.write_text(json.dumps(r, indent=1, default=str))
            unreal.log('SharePIE: FAIL (exception)')

    state['handle'] = unreal.register_slate_post_tick_callback(tick)
except Exception:
    import traceback
    r['error'] = traceback.format_exc()
    out.write_text(json.dumps(r, indent=1, default=str))
    unreal.log('SharePIE: FAIL (setup exception)')
