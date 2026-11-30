"""Multiplayer menu / session test. Run from the editor Cmd box during PIE:
    py "<project>/Tests/Multiplayer/SessionPIE.py" state           -> net mode, players, input mode facts of every PIE world
    py "<project>/Tests/Multiplayer/SessionPIE.py" players         -> open the PLAYERS screen in the first PIE world
    py "<project>/Tests/Multiplayer/SessionPIE.py" pause           -> open the pause menu (injects IA_Menu)
    py "<project>/Tests/Multiplayer/SessionPIE.py" open <n> <url>  -> console 'open <url>' in PIE world n (client join tests)
Writes Saved/SessionPIEResults.json. Only touches PIE worlds."""
import unreal, sys, json
from pathlib import Path

out = Path(unreal.Paths.project_saved_dir()) / 'SessionPIEResults.json'
mode = sys.argv[1] if len(sys.argv) > 1 else 'state'


def pie_worlds():
    worlds = []
    for w in unreal.ObjectIterator(unreal.World):
        try:
            if w.get_name() and 'UEDPIE' in w.get_path_name() and unreal.GameplayStatics.get_game_instance(w):
                worlds.append(w)
        except Exception:
            pass
    worlds.sort(key=lambda w: w.get_path_name())
    return worlds


NET = {0: 'standalone', 1: 'dedicated', 2: 'listen', 3: 'client'}
r = {'mode': mode}
worlds = pie_worlds()
r['worlds'] = []
for w in worlds:
    pc = unreal.GameplayStatics.get_player_controller(w, 0)
    gs = unreal.GameplayStatics.get_game_state(w)
    names = [p.get_player_name() for p in gs.player_array] if gs else []
    r['worlds'].append({
        'path': w.get_path_name(),
        'map': unreal.GameplayStatics.get_current_level_name(w),
        'pawn': pc.get_controlled_pawn().get_name() if pc and pc.get_controlled_pawn() else None,
        'cursor': pc.show_mouse_cursor if pc else None,
        'players': names,
    })

if mode == 'players' and worlds:
    unreal.TOLMultiplayerMenuWidget.open_multiplayer_menu(worlds[0], unreal.TOLMultiplayerTab.PLAYERS, None, 100)
elif mode == 'pause' and worlds:
    ia = unreal.load_asset('/Game/Inputs/Keys/IA_Menu')
    if ia is None:
        ia = next((a for a in unreal.ObjectIterator(unreal.InputAction) if a.get_name() == 'IA_Menu'), None)
    index = int(sys.argv[2]) if len(sys.argv) > 2 else 0
    target = worlds[index]
    for s in unreal.ObjectIterator(unreal.EnhancedInputLocalPlayerSubsystem):
        if 'Default__' not in s.get_path_name() and s.get_outer().get_world() == target:
            try:
                s.inject_input_vector_for_action(ia, unreal.Vector(1, 0, 0), [], [])
                r['injected'] = s.get_path_name()
                break
            except Exception as e:
                r['inject_error'] = str(e)
elif mode == 'close':
    r['closed'] = 0
    for m in unreal.ObjectIterator(unreal.TOLMultiplayerMenuWidget):
        if 'Default__' not in m.get_path_name() and m.is_in_viewport():
            m.request_close()
            r['closed'] += 1
elif mode == 'open' and len(sys.argv) > 3:
    index, url = int(sys.argv[2]), sys.argv[3]
    w = worlds[index]
    unreal.SystemLibrary.execute_console_command(w, 'open ' + url, unreal.GameplayStatics.get_player_controller(w, 0))
    r['opened'] = [w.get_path_name(), url]

out.write_text(json.dumps(r, indent=1))
unreal.log('SessionPIE: ' + json.dumps(r))
