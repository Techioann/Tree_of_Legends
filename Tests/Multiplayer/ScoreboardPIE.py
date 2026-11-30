"""Tab player list + money transfers test (Krok 8). PIE with 2 instances (PlayNumberOfClients=2, one process).
Run from the editor Cmd box:
    py "<project>/Tests/Multiplayer/ScoreboardPIE.py" host              -> instance 0 reopens TEST as a listen server
    py "<project>/Tests/Multiplayer/ScoreboardPIE.py" join              -> instance 1 connects to 127.0.0.1
    py "<project>/Tests/Multiplayer/ScoreboardPIE.py" money <n> <coins> -> server sets Money Current of player n (test setup)
    py "<project>/Tests/Multiplayer/ScoreboardPIE.py" send <n> <to> <cents> -> player n asks to send cents to player <to>
    py "<project>/Tests/Multiplayer/ScoreboardPIE.py" self <n> <cents>  -> player n sends to himself (must be rejected)
    py "<project>/Tests/Multiplayer/ScoreboardPIE.py" burst <n> <to> <cents> [k] -> k quick transfers (cooldown)
    py "<project>/Tests/Multiplayer/ScoreboardPIE.py" show <n> | focus <n> | hide <n>
    py "<project>/Tests/Multiplayer/ScoreboardPIE.py" state
Players are identified by PIE instance index (0 = host). Writes Saved/ScoreboardPIEResults.json. Only touches PIE worlds."""
import unreal, sys, json
from pathlib import Path

out = Path(unreal.Paths.project_saved_dir()) / 'ScoreboardPIEResults.json'
args = sys.argv[1:]
mode = args[0] if args else 'state'
NEVER = unreal.PropertyAccessChangeNotifyMode.NEVER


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


def player_states(w):
    gs = unreal.GameplayStatics.get_game_state(w)
    return list(gs.player_array) if gs else []


def ps_name(ps):
    return ps.get_player_name() if ps else None


def board_of(pc):
    return pc.get_component_by_class(unreal.TOLScoreboardComponent) if pc else None


def info_of(ps):
    return ps.get_component_by_class(unreal.TOLPlayerInfoComponent) if ps else None


def stats_of(pawn):
    if not pawn:
        return None
    for c in pawn.get_components_by_class(unreal.ActorComponent):
        try:
            c.get_editor_property('Money Current')
            return c
        except Exception:
            pass
    return None


def money_of(pawn):
    s = stats_of(pawn)
    return s.get_editor_property('Money Current') if s else None


def find_ps(w, name):
    for ps in player_states(w):
        if ps_name(ps) == name:
            return ps
    return None


worlds = pie_worlds()
r = {'mode': mode, 'args': args, 'worlds': len(worlds)}
try:
    names = [ps_name(local_pc(w).player_state) if local_pc(w) and local_pc(w).player_state else None for w in worlds]
    if mode == 'host':
        unreal.SystemLibrary.execute_console_command(worlds[0], 'open /Game/Maps/TEST?listen', local_pc(worlds[0]))
    elif mode == 'join':
        unreal.SystemLibrary.execute_console_command(worlds[1], 'open 127.0.0.1', local_pc(worlds[1]))
    elif mode == 'money':
        # Test setup only: the server owns the money, so write it on the server's copy of player n's pawn.
        n, coins = int(args[1]), float(args[2])
        ps = find_ps(worlds[0], names[n])
        stats = stats_of(ps.get_pawn() if ps else None)
        r['set'] = stats is not None
        if stats:
            # Money Current is not instance-editable: add the difference through BPC_PlayerStats "Money ADD".
            delta = coins - stats.get_editor_property('Money Current')
            stats.call_method('Money ADD', (delta,))
            r['after'] = stats.get_editor_property('Money Current')
    elif mode in ('send', 'self', 'burst'):
        n = int(args[1])
        to = n if mode == 'self' else int(args[2])
        cents = int(args[2] if mode == 'self' else args[3])
        count = int(args[4]) if mode == 'burst' and len(args) > 4 else (5 if mode == 'burst' else 1)
        w = worlds[n]
        board = board_of(local_pc(w))
        target = local_pc(w).player_state if mode == 'self' else find_ps(w, names[to])
        r['has_board'] = board is not None
        r['target'] = ps_name(target)
        if board and target:
            for i in range(count):
                board.request_transfer(target, cents)
    elif mode == 'keys':
        # Which keys Enhanced Input currently maps to IA_Grabbing / the scoreboard focus action for player n.
        n = int(args[1])
        pc = local_pc(worlds[n])
        # The LocalPlayer -> controller link is not exposed to Python: report every local player's subsystem.
        grab = unreal.load_asset('/Game/Inputs/Keys/IA_Grabbing')
        board = board_of(pc)
        fa = None
        for a in unreal.ObjectIterator(unreal.InputAction):
            if a.get_name() == 'TOLScoreboardFocusAction' and a.get_outer() == board:
                fa = a
        r['has_focus_action'] = fa is not None
        r['subsystems'] = []
        for s in unreal.ObjectIterator(unreal.EnhancedInputLocalPlayerSubsystem):
            if not isinstance(s.get_outer(), unreal.LocalPlayer):
                continue
            r['subsystems'].append({'path': s.get_path_name(),
                                    'grab_keys': [k.export_text() for k in s.query_keys_mapped_to_action(grab)],
                                    'focus_keys': [k.export_text() for k in s.query_keys_mapped_to_action(fa)] if fa else None})
    elif mode in ('show', 'focus', 'hide'):
        board = board_of(local_pc(worlds[int(args[1])]))
        r['has_board'] = board is not None
        if board:
            {'show': board.show, 'focus': board.enter_focus, 'hide': board.hide}[mode]()

    r['state'] = []
    for i, w in enumerate(pie_worlds()):
        pc = local_pc(w)
        board = board_of(pc)
        entry = {'index': i, 'world': w.get_path_name(), 'net_mode': str(w.get_net_mode()) if hasattr(w, 'get_net_mode') else '?',
                 'player': ps_name(pc.player_state) if pc else None, 'has_board': board is not None,
                 'local_money': money_of(pc.get_controlled_pawn()) if pc else None}
        if board:
            entry['shown'] = board.is_shown()
            entry['focused'] = board.is_focused()
            entry['cursor'] = pc.get_editor_property('show_mouse_cursor')
        entry['players'] = []
        for ps in player_states(w):
            info = info_of(ps)
            entry['players'].append({'name': ps_name(ps), 'has_info': info is not None,
                                     'wallet_minor': info.get_editor_property('wallet_minor') if info else None,
                                     'host': info.get_editor_property('is_host') if info else None,
                                     'ping': ps.get_ping_in_milliseconds() if hasattr(ps, 'get_ping_in_milliseconds') else None})
        chat = pc.get_component_by_class(unreal.TOLChatComponent) if pc else None
        if chat:
            entry['chat'] = [('* ' if l.system else l.sender + ': ') + l.text for l in chat.get_lines()][-6:]
        r['state'].append(entry)
    r['ok'] = True
except Exception:
    import traceback
    r['error'] = traceback.format_exc()
out.write_text(json.dumps(r, indent=2, default=str))
unreal.log('ScoreboardPIE ' + mode + ' done')
