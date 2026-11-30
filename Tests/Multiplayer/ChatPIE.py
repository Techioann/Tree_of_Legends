"""Multiplayer chat test (Krok 7A). PIE with 2 instances (PlayNumberOfClients=2, PIE_Standalone, one process).
Run from the editor Cmd box:
    py "<project>/Tests/Multiplayer/ChatPIE.py" host            -> instance 0 reopens TEST as a listen server
    py "<project>/Tests/Multiplayer/ChatPIE.py" join            -> instance 1 connects to 127.0.0.1
    py "<project>/Tests/Multiplayer/ChatPIE.py" say <n> <text>  -> player in instance n sends <text>
    py "<project>/Tests/Multiplayer/ChatPIE.py" spam <n> [k]    -> instance n sends k (default 6) messages at once
    py "<project>/Tests/Multiplayer/ChatPIE.py" long <n>        -> instance n sends 200 characters (limit 120)
    py "<project>/Tests/Multiplayer/ChatPIE.py" open <n> | close <n>
    py "<project>/Tests/Multiplayer/ChatPIE.py" state           -> net mode, chat lines, open state, input facts
Writes Saved/ChatPIEResults.json. Only touches PIE worlds."""
import unreal, sys, json
from pathlib import Path

out = Path(unreal.Paths.project_saved_dir()) / 'ChatPIEResults.json'
args = sys.argv[1:]
mode = args[0] if args else 'state'
NET = {0: 'standalone', 1: 'dedicated', 2: 'listen', 3: 'client'}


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


def chat_of(pc):
    return pc.get_component_by_class(unreal.TOLChatComponent) if pc else None


def net_mode(w):
    try:
        return NET.get(int(unreal.SystemLibrary.get_net_mode(w)) if hasattr(unreal.SystemLibrary, 'get_net_mode') else -1, '?')
    except Exception:
        return '?'


worlds = pie_worlds()
r = {'mode': mode, 'args': args, 'worlds': len(worlds)}
try:
    if mode == 'host':
        unreal.SystemLibrary.execute_console_command(worlds[0], 'open /Game/Maps/TEST?listen', local_pc(worlds[0]))
    elif mode == 'join':
        unreal.SystemLibrary.execute_console_command(worlds[1], 'open 127.0.0.1', local_pc(worlds[1]))
    elif mode in ('say', 'spam', 'long', 'open', 'close'):
        n = int(args[1])
        chat = chat_of(local_pc(worlds[n]))
        r['has_chat'] = chat is not None
        if chat:
            if mode == 'say':
                chat.say(' '.join(args[2:]))
            elif mode == 'spam':
                for i in range(int(args[2]) if len(args) > 2 else 6):
                    chat.say('spam %d' % i)
            elif mode == 'long':
                chat.say('x' * 200)
            elif mode == 'open':
                chat.open_chat()
            else:
                chat.close_chat()
    r['state'] = []
    for i, w in enumerate(pie_worlds()):
        pc = local_pc(w)
        chat = chat_of(pc)
        pawn = pc.get_controlled_pawn() if pc else None
        entry = {'index': i, 'world': w.get_path_name(), 'has_pc': pc is not None, 'has_chat': chat is not None,
                 'player': pc.player_state.get_player_name() if pc and pc.player_state else None,
                 'pawn': pawn.get_name() if pawn else None,
                 'controllers': len(unreal.GameplayStatics.get_all_actors_of_class(w, unreal.PlayerController))}
        if chat:
            entry['open'] = chat.is_chat_open()
            entry['lines'] = [('* ' if l.system else l.sender + ': ') + l.text for l in chat.get_lines()]
            entry['look_ignored'] = pc.is_look_input_ignored()
            entry['move_ignored'] = pc.is_move_input_ignored()
            entry['cursor'] = pc.get_editor_property('show_mouse_cursor')
        r['state'].append(entry)
    r['ok'] = True
except Exception:
    import traceback
    r['error'] = traceback.format_exc()
out.write_text(json.dumps(r, indent=2))
unreal.log('ChatPIE ' + mode + ' done')
