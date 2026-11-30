"""Multiplayer replication test (listen server + client in one PIE process). Run from the editor Cmd box:
    py "<project>/Tests/Multiplayer/ReplicationPIE.py" state        -> pawns, axe, money, trees, logs of every PIE world
    py "<project>/Tests/Multiplayer/ReplicationPIE.py" prep [n]     -> move the CLIENT's pawn to the n-th nearest wood tree and aim
    py "<project>/Tests/Multiplayer/ReplicationPIE.py" chop <count> -> the CLIENT chops <count> times (0.15 s apart)
    py "<project>/Tests/Multiplayer/ReplicationPIE.py" axe          -> the CLIENT scrolls the wheel (IA_ToggleAxe)
    py "<project>/Tests/Multiplayer/ReplicationPIE.py" carry [client|host] -> per-frame smoothness of a carried log
Writes Saved/ReplicationPIE.json. Only touches PIE worlds."""
import unreal, sys, json, math
from pathlib import Path

saved = Path(unreal.Paths.project_saved_dir())
out = saved / 'ReplicationPIE.json'
mode = sys.argv[1] if len(sys.argv) > 1 else 'state'
tree_class = unreal.load_class(None, '/Game/Blueprints/Actors/BP_Tree_Procedural.BP_Tree_Procedural_C')
stats_class = unreal.load_class(None, '/Game/Blueprints/Components/BPC_PlayerStats.BPC_PlayerStats_C')
wood = unreal.load_asset('/Game/Meshes/Trees/SM_Tree_Wood')


def pie_worlds():
    worlds = []
    for w in unreal.ObjectIterator(unreal.World):
        try:
            if 'UEDPIE' in w.get_path_name() and unreal.GameplayStatics.get_game_instance(w):
                worlds.append(w)
        except Exception:
            pass
    worlds.sort(key=lambda w: w.get_path_name())
    return worlds


def v(x):
    return [round(x.x), round(x.y), round(x.z)]


def prop(obj, *names):
    for n in names:
        try:
            return obj.get_editor_property(n)
        except Exception:
            pass
    return None


def axe_comp(pawn):
    return next((c for c in pawn.get_components_by_class(unreal.StaticMeshComponent) if c.get_name() == 'Axe'), None)


def pawn_info(pawn):
    stats = pawn.get_component_by_class(stats_class) if stats_class else None
    grab = pawn.get_component_by_class(unreal.TOLGrabComponent)
    cut = pawn.get_component_by_class(unreal.TOLCutTraceComponent)
    tag = next((c for c in pawn.get_components_by_class(unreal.WidgetComponent)), None)
    widget = tag.get_user_widget_object() if tag else None
    axe = axe_comp(pawn)
    held = grab.held_component if grab else None
    return {
        'name': pawn.get_name(),
        'local': pawn.is_locally_controlled(),
        'role': str(pawn.get_local_role()),
        'remote_role': str(pawn.get_remote_role()),
        'loc': v(pawn.get_actor_location()),
        'axe_visible': axe.is_visible() if axe else None,
        'axe_mesh': axe.static_mesh.get_name() if axe and axe.static_mesh else None,
        'axe_row': str(cut.axe_data.row_name) if cut else None,
        'durability': cut.tool_durability if cut else None,
        'money': prop(stats, 'Money Current', 'money_current') if stats else None,
        'held': held.get_owner().get_name() if held else None,
        'head_tag': str(unreal.TOLNetLibrary.get_head_tag_name(widget)) if widget else None,
    }


def piece_info(actor, mesh):
    data = actor.get_component_by_class(unreal.TOLCutMeshData)
    return {
        'name': actor.get_name(),
        'loc': v(actor.get_actor_location()),
        'hidden': prop(actor, 'hidden', 'bHidden'),
        'sections': mesh.get_num_sections() if mesh else None,
        'extent': v(actor.get_actor_bounds(False)[1]),
        'visible': mesh.is_visible() if mesh else None,
        'simulating': mesh.is_simulating_physics() if mesh else None,
        'value_minor': prop(data, 'value_minor') if data else None,
        'cuts': len(prop(data, 'active_cuts') or []) if data else None,
    }


def world_info(w):
    pawns = unreal.GameplayStatics.get_all_actors_of_class(w, unreal.Character)
    trees = unreal.GameplayStatics.get_all_actors_of_class(w, tree_class) if tree_class else []
    logs = unreal.GameplayStatics.get_all_actors_of_class(w, unreal.TOLCutFragment)
    tree_list = []
    for t in trees:
        mesh = next((c for c in t.get_components_by_class(unreal.ProceduralMeshComponent) if c.get_name() == 'ProceduralTree'), None)
        tree_list.append(piece_info(t, mesh))
    target = saved / 'ReplicationTarget.json'
    near = None
    if target.exists():
        aim = json.loads(target.read_text())['aim']
        near = sum(1 for tf in wood_instances(w) if abs(tf.translation.x - aim[0]) < 5 and abs(tf.translation.y - aim[1]) < 5)
    return {
        'path': w.get_path_name(),
        'server': unreal.SystemLibrary.is_server(w),
        'wood_at_target': near,
        'pawns': [pawn_info(p) for p in pawns],
        'trees': tree_list,
        'logs': [piece_info(f, f.cut_mesh) for f in logs],
    }


def client_world(worlds):
    return next((w for w in worlds if not unreal.SystemLibrary.is_server(w)), None)


def server_world(worlds):
    return next((w for w in worlds if unreal.SystemLibrary.is_server(w)), None)


def wood_instances(w):
    found = []
    for ifa in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.InstancedFoliageActor):
        for ism in ifa.get_components_by_class(unreal.InstancedStaticMeshComponent):
            if ism.static_mesh != wood:
                continue
            for i in range(ism.get_instance_count()):
                tf = ism.get_instance_transform(i, True)
                if isinstance(tf, tuple):
                    tf = tf[-1]
                found.append(tf)
    return found


def inject(w, action_path, value):
    action = unreal.load_asset(action_path)
    for sub in unreal.ObjectIterator(unreal.EnhancedInputLocalPlayerSubsystem):
        if 'Default__' in sub.get_path_name():
            continue
        try:
            if sub.get_outer().get_world() != w:
                continue
        except Exception:
            continue
        sub.inject_input_vector_for_action(action, value, [], [])
        return sub.get_path_name()
    return None


r = {'mode': mode}
worlds = pie_worlds()
cw, sw = client_world(worlds), server_world(worlds)

if mode == 'prep' and cw and sw:
    index = int(sys.argv[2]) if len(sys.argv) > 2 else 0
    pawn = unreal.GameplayStatics.get_player_character(cw, 0)
    origin = pawn.get_actor_location()
    trees = sorted(wood_instances(cw), key=lambda tf: (tf.translation - origin).length())
    base = trees[index].translation
    away = unreal.Vector(origin.x - base.x, origin.y - base.y, 0)
    away = away.normal() if away.length() > 1 else unreal.Vector(1, 0, 0)
    stand = unreal.Vector(base.x + away.x * 110, base.y + away.y * 110, base.z + 100)
    aim = unreal.Vector(base.x, base.y, base.z + 110)
    look = (aim - (stand + unreal.Vector(0, 0, 60))).rotator()
    pawn.set_actor_location(stand, False, True)
    pawn.get_controller().set_control_rotation(look)
    # The server's copy of the same player (client authoritative movement would bring it there a moment later).
    remote = min((p for p in unreal.GameplayStatics.get_all_actors_of_class(sw, unreal.Character) if not p.is_locally_controlled()),
                 key=lambda p: (p.get_actor_location() - origin).length(), default=None)
    if remote:
        remote.set_actor_location(stand, False, True)
    r['tree'] = v(base)
    r['stand'] = v(stand)
    (saved / 'ReplicationTarget.json').write_text(json.dumps({'aim': [aim.x, aim.y, aim.z], 'stand': [stand.x, stand.y, stand.z]}))

elif mode == 'chop' and cw:
    # Real input (IA_Cutting injected into the client's local player), not a Python call: editor Python runs with
    # script execution allowed, which makes Server RPCs execute locally and would cut on the client.
    count = int(sys.argv[2]) if len(sys.argv) > 2 else 10
    target = json.loads((saved / 'ReplicationTarget.json').read_text())
    pawn = unreal.GameplayStatics.get_player_character(cw, 0)
    state = {'left': count, 'next': 0.0, 'handle': None, 'time': 0.0}

    def tick(dt):
        state['time'] += dt
        if state['time'] < state['next']:
            return
        state['next'] = state['time'] + 0.2
        aim = unreal.Vector(*target['aim'])
        eye = pawn.get_actor_location() + unreal.Vector(0, 0, 60)
        pawn.get_controller().set_control_rotation((aim - eye).rotator())
        inject(cw, '/Game/Inputs/Keys/IA_Cutting', unreal.Vector(1, 0, 0))
        state['left'] -= 1
        if state['left'] <= 0:
            unreal.unregister_slate_post_tick_callback(state['handle'])
            (saved / 'ReplicationChop.json').write_text(json.dumps({'chops': count}))
            unreal.log('ReplicationPIE: chop finished (%d injected)' % count)

    state['handle'] = unreal.register_slate_post_tick_callback(tick)
    r['started'] = count

elif mode == 'grab' and cw and sw:
    # CLIENT holds IA_Grabbing on the nearest log for 1.5 s, looks up for 1.5 s, then releases. The test-only mass
    # limit is raised in both worlds (the logs from one chop weigh tonnes). Saved/ReplicationGrab.json.
    for w in (cw, sw):
        for g in unreal.ObjectIterator(unreal.TOLGrabComponent):
            try:
                if g.get_world() == w:
                    # NEVER notify: PostEditChange in PIE reruns the construction script, which recreates the
                    # Blueprint's replicated components on the server and deletes them on the client.
                    g.set_editor_property('max_grab_mass_kg', 100000.0, unreal.PropertyAccessChangeNotifyMode.NEVER)
            except Exception:
                pass
    pawn = unreal.GameplayStatics.get_player_character(cw, 0)
    log = min(unreal.GameplayStatics.get_all_actors_of_class(cw, unreal.TOLCutFragment),
              key=lambda a: (a.get_actor_location() - pawn.get_actor_location()).length())
    server_log = next(a for a in unreal.GameplayStatics.get_all_actors_of_class(sw, unreal.TOLCutFragment) if a.get_name() == log.get_name())
    def closest(point):
        c = log.cut_mesh.get_closest_point_on_collision(point)
        return c[-1] if isinstance(c, tuple) else c

    eye0 = pawn.get_actor_location() + unreal.Vector(0, 0, 60)
    grip = closest(eye0)
    if (grip - eye0).length() > 300:
        # Walk up to the log: 150 cm from its nearest surface, the same spot in both worlds.
        flat = unreal.Vector(eye0.x - grip.x, eye0.y - grip.y, 0).normal()
        stand = unreal.Vector(grip.x + flat.x * 70, grip.y + flat.y * 70, grip.z + 90)
        pawn.set_actor_location(stand, False, True)
        remote = min((p for p in unreal.GameplayStatics.get_all_actors_of_class(sw, unreal.Character) if not p.is_locally_controlled()),
                     key=lambda p: (p.get_actor_location() - eye0).length(), default=None)
        if remote:
            remote.set_actor_location(stand, False, True)
        grip = closest(stand + unreal.Vector(0, 0, 60))
    state = {'time': 0.0, 'handle': None, 'samples': [], 'released': False}

    def held_names():
        out = {}
        for w, tag in ((cw, 'client'), (sw, 'server')):
            for p in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.Character):
                g = p.get_component_by_class(unreal.TOLGrabComponent)
                h = g.held_component if g else None
                out[tag + ('_local' if p.is_locally_controlled() else '_remote')] = h.get_owner().get_name() if h else None
        return out

    def tick(dt):
        state['time'] += dt
        t = state['time']
        cam = pawn.get_component_by_class(unreal.CameraComponent)
        eye = cam.get_world_location() if cam else pawn.get_actor_location() + unreal.Vector(0, 0, 60)
        if t < 3.0:
            look = (grip - eye).rotator() if t < 1.5 else unreal.Rotator(0, 25, pawn.get_control_rotation().yaw)
            if t < 0.3:
                pawn.get_controller().set_control_rotation(look)
            elif t >= 1.5:
                rot = pawn.get_control_rotation()
                pawn.get_controller().set_control_rotation(unreal.Rotator(0, min(rot.pitch + 0.5, 25), rot.yaw))
            inject(cw, '/Game/Inputs/Keys/IA_Grabbing', unreal.Vector(1, 0, 0))
        if int(t * 4) != int((t - dt) * 4):
            state['samples'].append({'t': round(t, 2), 'held': held_names(), 'client_log': v(log.get_actor_location()),
                                     'server_log': v(server_log.get_actor_location())})
        if t >= 4.5:
            unreal.unregister_slate_post_tick_callback(state['handle'])
            (saved / 'ReplicationGrab.json').write_text(json.dumps({'log': log.get_name(), 'grip': v(grip), 'samples': state['samples']}, indent=1))
            unreal.log('ReplicationPIE: grab finished')

    state['handle'] = unreal.register_slate_post_tick_callback(tick)

elif mode == 'carry' and cw and sw:
    # Smoothness of a carried log. 'carry client' (default) or 'carry host' picks the carrier. The carrier grabs the
    # nearest log, swings it left/right for 3 s and drops it. Every frame the same point of the log is sampled in
    # both worlds -> Saved/ReplicationCarry.json (analysed by CarryReport.py).
    who = sys.argv[2] if len(sys.argv) > 2 else 'client'
    cw_, ow = (cw, sw) if who == 'client' else (sw, cw)  # carrier world, observer world
    for g in unreal.ObjectIterator(unreal.TOLGrabComponent):
        try:
            if g.get_world() in (cw, sw):
                g.set_editor_property('max_grab_mass_kg', 100000.0, unreal.PropertyAccessChangeNotifyMode.NEVER)
        except Exception:
            pass
    pawn = unreal.GameplayStatics.get_player_character(cw_, 0)
    logs = {w: {a.get_name(): a for a in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.TOLCutFragment)} for w in (cw, sw)}
    log = min(logs[cw_].values(), key=lambda a: (a.get_actor_location() - pawn.get_actor_location()).length())
    other = logs[ow][log.get_name()]

    def closest(point):
        c = log.cut_mesh.get_closest_point_on_collision(point)
        return c[-1] if isinstance(c, tuple) else c

    eye0 = pawn.get_actor_location() + unreal.Vector(0, 0, 60)
    grip = closest(eye0)
    flat = unreal.Vector(eye0.x - grip.x, eye0.y - grip.y, 0).normal()
    stand = unreal.Vector(grip.x + flat.x * 70, grip.y + flat.y * 70, grip.z + 90)
    pawn.set_actor_location(stand, False, True)
    # The same player's pawn in the other world (client authoritative movement would bring it there anyway).
    twin = min(unreal.GameplayStatics.get_all_actors_of_class(ow, unreal.Character),
               key=lambda p: (p.get_actor_location() - eye0).length())
    twin.set_actor_location(stand, False, True)
    grip = closest(stand + unreal.Vector(0, 0, 60))
    local_grip = log.get_actor_transform().inverse_transform_location(grip)
    state = {'time': 0.0, 'handle': None, 'frames': [], 'yaw0': None}

    def point(actor):
        return v(actor.get_actor_transform().transform_location(local_grip)) if unreal.SystemLibrary.is_valid(actor) else None

    def tick(dt):
        state['time'] += dt
        t = state['time']
        cam = pawn.get_component_by_class(unreal.CameraComponent)
        eye = cam.get_world_location() if cam else pawn.get_actor_location() + unreal.Vector(0, 0, 60)
        pc = pawn.get_controller()
        if t < 0.3:
            look = (grip - eye).rotator()
            pc.set_control_rotation(look)
            state['yaw0'] = look.yaw
            state['pitch0'] = look.pitch
        elif t < 3.5:
            # Lift a little, then swing +-35 degrees at 0.5 Hz.
            pc.set_control_rotation(unreal.Rotator(0, min(state['pitch0'] + 20, 30), state['yaw0'] + 35 * math.sin((t - 0.3) * math.pi)))
        if t < 3.5:
            inject(cw_, '/Game/Inputs/Keys/IA_Grabbing', unreal.Vector(1, 0, 0))
        g = pawn.get_component_by_class(unreal.TOLGrabComponent)
        state['frames'].append({'t': round(t, 4), 'dt': round(dt, 4), 'held': bool(g and g.held_component),
                                'carrier': [round(c, 2) for c in (lambda q: [q.x, q.y, q.z])(log.get_actor_transform().transform_location(local_grip))],
                                'observer': [round(c, 2) for c in (lambda q: [q.x, q.y, q.z])(other.get_actor_transform().transform_location(local_grip))]})
        if t >= 5.0:
            unreal.unregister_slate_post_tick_callback(state['handle'])
            (saved / 'ReplicationCarry.json').write_text(json.dumps({'who': who, 'log': log.get_name(), 'mass': logs[sw][log.get_name()].cut_mesh.get_mass(),
                                                                     'frames': state['frames']}))
            unreal.log('ReplicationPIE: carry finished')

    state['handle'] = unreal.register_slate_post_tick_callback(tick)

elif mode == 'sell' and cw and sw:
    # SERVER puts the nearest log on a sell plate. The money must go to GetCreditedPawn (last holder) and replicate
    # to that player's client. Samples both worlds' money for 6 s -> Saved/ReplicationSell.json.
    plate_class = unreal.load_class(None, '/Game/Blueprints/Actors/BP_SellPlate.BP_SellPlate_C')
    host = unreal.GameplayStatics.get_player_character(sw, 0)
    plates = unreal.GameplayStatics.get_all_actors_of_class(sw, plate_class)
    plate = plates[0] if plates else None
    log = min(unreal.GameplayStatics.get_all_actors_of_class(sw, unreal.TOLCutFragment),
              key=lambda a: (a.get_actor_location() - host.get_actor_location()).length())
    credited = unreal.TOLCutMeshData.get_credited_pawn(log)
    if plate:
        origin, extent = plate.get_actor_bounds(False)
        log.set_actor_location(unreal.Vector(origin.x, origin.y, origin.z + extent.z + 150), False, True)
        log.set_actor_rotation(unreal.Rotator(0, 0, 0), True)
    elif credited:
        # No plate on this map (World has none): credit the log's value the way TrySell does, on the server.
        stats = credited.get_component_by_class(stats_class)
        value = prop(log.get_component_by_class(unreal.TOLCutMeshData), 'value_minor') or 0
        stats.call_method('Money Add', (value / 100.0,))
    state = {'time': 0.0, 'handle': None, 'samples': []}

    def money_of(w):
        return {('local' if p.is_locally_controlled() else 'remote'): prop(p.get_component_by_class(stats_class), 'Money Current', 'money_current')
                for p in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.Character) if p.get_component_by_class(stats_class)}

    def tick(dt):
        state['time'] += dt
        t = state['time']
        if int(t * 2) != int((t - dt) * 2):
            state['samples'].append({'t': round(t, 1), 'server': money_of(sw), 'client': money_of(cw),
                                     'log_alive': unreal.SystemLibrary.is_valid(log)})
        if t >= 6.0:
            unreal.unregister_slate_post_tick_callback(state['handle'])
            (saved / 'ReplicationSell.json').write_text(json.dumps({'plate': plate.get_name() if plate else None, 'log': log.get_name(),
                'credited': credited.get_name() if credited else None,
                'credited_is_host': credited == host, 'samples': state['samples']}, indent=1))
            unreal.log('ReplicationPIE: sell finished')

    state['handle'] = unreal.register_slate_post_tick_callback(tick)

elif mode == 'axe' and cw:
    # Mouse wheel (IA_ToggleAxe), injected into the client like real input.
    target_world = sw if len(sys.argv) > 2 and sys.argv[2] == 'host' else cw
    r['injected'] = inject(target_world, '/Game/Inputs/Keys/IA_ToggleAxe', unreal.Vector(1, 0, 0))

r['worlds'] = [world_info(w) for w in worlds]
out.write_text(json.dumps(r, indent=1))
unreal.log('ReplicationPIE: ' + mode + ' done')
