"""Host leaving / kick / lost connection test (Krok 9). PIE with 2 instances (PlayNumberOfClients=2, one process).
Run from the editor Cmd box:
    py "<project>/Tests/Multiplayer/DisconnectPIE.py" host           -> instance 0 reopens TEST as a listen server
    py "<project>/Tests/Multiplayer/DisconnectPIE.py" join [addr]    -> instance 1 connects to addr (default 127.0.0.1; PIE start = 127.0.0.1:17777)
    py "<project>/Tests/Multiplayer/DisconnectPIE.py" leave <n>      -> instance n goes back to the main menu (Menu map)
    py "<project>/Tests/Multiplayer/DisconnectPIE.py" loss <n> <pct> -> instance n drops pct% of its outgoing packets
                                                                        (100 on the host = host "vanishes"; 0 = reset,
                                                                        always reset before joining again)
    py "<project>/Tests/Multiplayer/DisconnectPIE.py" state
The kick itself is clicked in the UI (Tab list or pause -> Players): editor Python would run it locally.
Writes Saved/DisconnectPIEResults.json. Only touches PIE worlds."""
import unreal, sys, json, time
from pathlib import Path

out = Path(unreal.Paths.project_saved_dir()) / 'DisconnectPIEResults.json'
args = sys.argv[1:]
mode = args[0] if args else 'state'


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


def local_pc(w):
    return unreal.GameplayStatics.get_player_controller(w, 0)


def net_role(w):
    if unreal.SystemLibrary.is_standalone(w):
        return 'standalone'
    if unreal.SystemLibrary.is_server(w):
        return 'listen_server'
    return 'client'


worlds = pie_worlds()
r = {'mode': mode, 'args': args, 'time': time.strftime('%H:%M:%S'), 'worlds': len(worlds)}
try:
    if mode == 'host':
        unreal.SystemLibrary.execute_console_command(worlds[0], 'open /Game/Maps/TEST?listen', local_pc(worlds[0]))
    elif mode == 'join':
        address = args[1] if len(args) > 1 else '127.0.0.1'  # PIE's own listen server uses 127.0.0.1:17777
        unreal.SystemLibrary.execute_console_command(worlds[1], 'open ' + address, local_pc(worlds[1]))
    elif mode == 'leave':
        n = int(args[1])
        unreal.SystemLibrary.execute_console_command(worlds[n], 'open /Game/Maps/Menu', local_pc(worlds[n]))
    elif mode == 'loss':
        n, pct = int(args[1]), int(args[2])
        unreal.SystemLibrary.execute_console_command(worlds[n], 'NetEmulation.PktLoss %d' % pct, local_pc(worlds[n]))

    r['state'] = []
    for i, w in enumerate(pie_worlds()):
        pc = local_pc(w)
        entry = {'index': i, 'world': w.get_path_name(), 'role': net_role(w),
                 'map': unreal.GameplayStatics.get_current_level_name(w),
                 'player': pc.player_state.get_player_name() if pc and pc.player_state else None,
                 'pawn': pc.get_controlled_pawn().get_name() if pc and pc.get_controlled_pawn() else None,
                 'cursor': pc.get_editor_property('show_mouse_cursor') if pc else None}
        gs = unreal.GameplayStatics.get_game_state(w)
        entry['players'] = [ps.get_player_name() for ps in gs.player_array] if gs else []
        chat = pc.get_component_by_class(unreal.TOLChatComponent) if pc else None
        if chat:
            entry['chat'] = [('* ' if l.system else l.sender + ': ') + l.text for l in chat.get_lines()][-6:]
        r['state'].append(entry)
    r['ok'] = True
except Exception:
    import traceback
    r['error'] = traceback.format_exc()
out.write_text(json.dumps(r, indent=2, default=str))
unreal.log('DisconnectPIE ' + mode + ' done')
