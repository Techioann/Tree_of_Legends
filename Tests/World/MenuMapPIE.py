"""Default game map test (main menu HOST -> L_World_V2). Run from the editor Cmd box during PIE (any map):
    py "<project>/Tests/World/MenuMapPIE.py" host    reads UTOLSessionSubsystem.GameMap and hosts like the menu (HostGameWithLastSettings)
    py "<project>/Tests/World/MenuMapPIE.py" check   ~10 s later: the PIE world is now L_World_V2 and the player has a pawn
Writes Saved/MenuMapPIE_<phase>.json. Only touches the PIE world."""
import unreal, json, sys, traceback
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir())
phase = sys.argv[1] if len(sys.argv) > 1 else 'host'
r = {'phase': phase, 'passed': False, 'checks': [], 'fails': []}
def ok(cond, name):
    (r['checks'] if cond else r['fails']).append(name)
try:
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
    assert world is not None, 'PIE is not running'
    r['map'] = world.get_outermost().get_name()
    gi = unreal.GameplayStatics.get_game_instance(world)
    ses = next((s for s in unreal.ObjectIterator(unreal.TOLSessionSubsystem) if s.get_outer() == gi), None)
    assert ses is not None, 'no TOLSessionSubsystem'
    r['game_map'] = ses.get_editor_property('game_map')
    if phase == 'host':
        ok(r['game_map'] == '/Game/Maps/L_World_V2', 'GameMap is L_World_V2 (%s)' % r['game_map'])
        ok(unreal.TOLSessionSubsystem.host_game_with_last_settings(world, ''), 'HostGameWithLastSettings started')
    else:
        ok('L_World_V2' in r['map'], 'PIE world is L_World_V2 (%s)' % r['map'])
        pawn = unreal.GameplayStatics.get_player_pawn(world, 0)
        r['pawn'] = pawn.get_name() if pawn else None
        ok(pawn is not None, 'player has a pawn')
        r['net_mode'] = str(world.get_net_mode()) if hasattr(world, 'get_net_mode') else None
    r['passed'] = not r['fails']
except Exception as e:
    r['error'] = traceback.format_exc()
(saved / ('MenuMapPIE_%s.json' % phase)).write_text(json.dumps(r, indent=1))
unreal.log('MenuMapPIE %s passed=%s fails=%s' % (phase, r['passed'], r['fails']))
