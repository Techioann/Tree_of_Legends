"""Puts every PIE player back next to the map's PlayerStart (on the floor), facing its direction, so the next grab test
spawns its object on the ground and not over the void at the map edge. Run from the editor Cmd box before a test:
    py "<project>/Tests/Grabbing/ResetPIE.py"
Each player stands 200 cm to the side of the previous one. Only touches PIE worlds."""
import unreal


def pie_worlds():
    ws = []
    for w in unreal.ObjectIterator(unreal.World):
        try:
            if 'UEDPIE' in w.get_path_name() and unreal.GameplayStatics.get_game_instance(w):
                ws.append(w)
        except Exception:
            pass
    return sorted(ws, key=lambda w: w.get_path_name())


worlds = pie_worlds()
server = next((w for w in worlds if unreal.SystemLibrary.is_server(w)), None)
starts = unreal.GameplayStatics.get_all_actors_of_class(server, unreal.PlayerStart) if server else []
if not starts:
    unreal.log_warning('ResetPIE: no PIE server or no PlayerStart')
else:
    start = starts[0]
    loc, rot = start.get_actor_location(), start.get_actor_rotation()
    fwd = rot.get_forward_vector()
    side = unreal.Vector(-fwd.y, fwd.x, 0)
    # Server first, then clients; every machine moves its own pawn (movement is client authoritative).
    order = [server] + [w for w in worlds if w != server]
    for i, w in enumerate(order):
        pawn = unreal.GameplayStatics.get_player_character(w, 0)
        if not pawn:
            continue
        pawn.set_actor_location(loc + side * (200 * i) + unreal.Vector(0, 0, 10), False, True)
        pawn.get_controller().set_control_rotation(unreal.Rotator(roll=0, pitch=0, yaw=rot.yaw))
        pawn.character_movement.velocity = unreal.Vector(0, 0, 0)
    unreal.log('ResetPIE: %d players at %s' % (len(order), start.get_name()))
