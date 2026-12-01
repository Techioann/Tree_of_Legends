"""Fall damage: >= 3 m = -50 HP, > 6 m = -100 HP and death, respawn at a PlayerStart after 5 s with full health.
PIE as Listen Server with 2 instances (host + client), map TEST. Run Tests/Grabbing/ResetPIE.py first, then from the
editor Cmd box:
    py "<project>/Tests/FallDamage/FallDamagePIE.py" [host|client]
      host / client - who falls (default: host); the faller moves its own pawn (movement is client authoritative)
Timeline: health set to 100; dropped from 2 m (t=0.5, no damage), 4 m (t=2.5, -50 HP), 7 m (t=4.5, death);
checks at t=2.2, 4.2, 6.0 (dead: no input, others see it dead) and t=11.8 (respawned, 100 HP, back near a PlayerStart).
Writes Saved/FallDamagePIEResults_<mode>.json with samples and a PASS/FAIL verdict. Only touches PIE worlds."""
import unreal, sys, json
from pathlib import Path

saved = Path(unreal.Paths.project_saved_dir())
args = sys.argv[1:]
mode = 'client' if 'client' in args else 'host'
out = saved / ('FallDamagePIEResults_%s.json' % mode)
DROPS = [(0.5, 200.0), (2.5, 400.0), (4.5, 700.0)]
CHECK_SAFE, CHECK_HURT, CHECK_DEAD, CHECK_RESPAWN = 2.2, 4.2, 6.0, 11.8


def pie_worlds():
    ws = []
    for w in unreal.ObjectIterator(unreal.World):
        try:
            if 'UEDPIE' in w.get_path_name() and unreal.GameplayStatics.get_game_instance(w):
                ws.append(w)
        except Exception:
            pass
    return sorted(ws, key=lambda w: w.get_path_name())


def stats_of(pawn):
    for c in pawn.get_components_by_class(unreal.ActorComponent):
        try:
            c.get_editor_property('Max Health')
            return c
        except Exception:
            pass
    return None


def health(pawn):
    s = stats_of(pawn) if pawn else None
    return round(float(s.get_editor_property('Health')), 1) if s else None


def set_health(world, value):
    # Health is not editable on instances, and BPC_PlayerStats' "Health Increase" also updates W_HUD, which only the
    # local player's copy has (Accessed None on the others). TOL.SetHealth writes the variable in that world only.
    unreal.SystemLibrary.execute_console_command(world, 'TOL.SetHealth %d' % int(value))


def fall_of(pawn):
    return pawn.get_component_by_class(unreal.TOLFallDamageComponent) if pawn else None


worlds = pie_worlds()
server = next((w for w in worlds if unreal.SystemLibrary.is_server(w)), None)
clients = [w for w in worlds if w != server]
r = {'faller': mode, 'samples': [], 'checks': []}
try:
    assert server and len(clients) == 1, 'need a PIE listen server + exactly 1 client'
    fw, ow = (clients[0], server) if mode == 'client' else (server, clients[0])
    faller = unreal.GameplayStatics.get_player_character(fw, 0)
    observer_self = unreal.GameplayStatics.get_player_character(ow, 0)

    def faller_in(w):
        if w == fw:
            return faller
        mine = unreal.GameplayStatics.get_player_character(w, 0)
        others = [p for p in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.Character) if p != mine]
        return others[0] if others else None

    starts = [s.get_actor_location() for s in unreal.GameplayStatics.get_all_actors_of_class(server, unreal.PlayerStart)]
    state = {'t': 0.0, 'handle': None, 'phase': 'setup', 'done': set()}

    def drop(height):
        loc = faller.get_actor_location()
        hit = unreal.SystemLibrary.line_trace_single(fw, loc + unreal.Vector(0, 0, 50), loc - unreal.Vector(0, 0, 3000),
                                                     unreal.TraceTypeQuery.ECC_VISIBILITY, False, [faller], unreal.DrawDebugTrace.NONE)
        ground = unreal.get_default_object(unreal.GameplayStatics).call_method('BreakHitResult', (hit,))[4] if hit else loc
        half = faller.capsule_component.get_scaled_capsule_half_height()
        faller.set_actor_location(unreal.Vector(loc.x, loc.y, ground.z + half + height), False, True)
        faller.character_movement.velocity = unreal.Vector(0, 0, 0)
        r.setdefault('drops', []).append({'height_cm': height, 'ground_z': round(ground.z, 1)})

    def snapshot(t, label):
        rec = {'t': round(t, 2), 'label': label}
        for w in worlds:
            p = faller_in(w)
            key = 'server' if w == server else 'client'
            fd = fall_of(p)
            rec[key] = {'health': health(p), 'dead': fd.is_dead() if fd else None,
                        'last_fall_cm': round(fd.get_editor_property('last_fall_cm'), 1) if fd else None,
                        'mode': str(p.character_movement.movement_mode).split('.')[-1] if p else None,
                        'loc': [round(v, 1) for v in (p.get_actor_location().x, p.get_actor_location().y, p.get_actor_location().z)] if p else None}
        r['samples'].append(rec)
        return rec

    def check(name, ok):
        r['checks'].append({'check': name, 'pass': bool(ok)})

    def finish():
        unreal.unregister_slate_post_tick_callback(state['handle'])
        r['pass'] = bool(r['checks']) and all(c['pass'] for c in r['checks'])
        out.write_text(json.dumps(r, indent=1, default=str))
        unreal.log('FallDamagePIE %s: %s' % (mode, 'PASS' if r['pass'] else 'FAIL'))

    fkey = 'server' if fw == server else 'client'

    def tick(dt):
        try:
            state['t'] += dt
            t = state['t']
            if state['phase'] == 'setup':
                if t < 1.0:
                    return
                ok = all(fall_of(faller_in(w)) for w in worlds)
                if not ok:
                    if t > 4.0:
                        r['error'] = 'TOLFallDamageComponent missing on a machine'
                        unreal.unregister_slate_post_tick_callback(state['handle'])
                        out.write_text(json.dumps(r, indent=1, default=str))
                        unreal.log('FallDamagePIE: FAIL (setup)')
                    return
                for w in worlds:
                    set_health(w, 100.0)
                state['phase'] = 'run'; state['t'] = 0.0
                return
            for at, h in DROPS:
                if t >= at and at not in state['done']:
                    state['done'].add(at)
                    drop(h)
            if t >= CHECK_SAFE and 'safe' not in state['done']:
                state['done'].add('safe')
                s = snapshot(t, 'after 2 m')
                check('2 m: no damage (100 HP on server and owner)', s['server']['health'] == 100 and s[fkey]['health'] == 100)
            if t >= CHECK_HURT and 'hurt' not in state['done']:
                state['done'].add('hurt')
                s = snapshot(t, 'after 4 m')
                check('4 m: -50 HP (50 HP on server and owner)', s['server']['health'] == 50 and s[fkey]['health'] == 50)
                check('4 m: measured fall 3.9-4.2 m', 390 <= (s['server']['last_fall_cm'] or 0) <= 420)
                check('4 m: alive', s['server']['dead'] is False)
            if t >= CHECK_DEAD and 'dead' not in state['done']:
                state['done'].add('dead')
                s = snapshot(t, 'after 7 m')
                check('7 m: dead on server and on both machines', s['server']['dead'] is True and s['client']['dead'] is True)
                check('7 m: 0 HP on server and owner', s['server']['health'] == 0 and s[fkey]['health'] == 0)
                check('7 m: owner cannot move (movement mode None)', 'NONE' in str(s[fkey]['mode']).upper())
                state['dead_loc'] = s[fkey]['loc']
            if t >= CHECK_RESPAWN and 'respawn' not in state['done']:
                state['done'].add('respawn')
                s = snapshot(t, 'after respawn')
                check('respawn: alive on both machines', s['server']['dead'] is False and s['client']['dead'] is False)
                check('respawn: 100 HP on server and owner', s['server']['health'] == 100 and s[fkey]['health'] == 100)
                check('respawn: owner walks again', 'WALKING' in str(s[fkey]['mode']).upper())
                loc = s[fkey]['loc']
                near = min((((loc[0] - p.x) ** 2 + (loc[1] - p.y) ** 2) ** .5 for p in starts), default=1e9)
                r['respawn_dist_to_start_cm'] = round(near, 1)
                check('respawn: within 3 m of a PlayerStart (owner and server agree within 50 cm)',
                      near <= 300 and abs(s['server']['loc'][0] - s['client']['loc'][0]) + abs(s['server']['loc'][1] - s['client']['loc'][1]) <= 50)
                finish()
        except Exception:
            import traceback
            r['error'] = traceback.format_exc()
            unreal.unregister_slate_post_tick_callback(state['handle'])
            out.write_text(json.dumps(r, indent=1, default=str))
            unreal.log('FallDamagePIE: FAIL (exception)')

    state['handle'] = unreal.register_slate_post_tick_callback(tick)
except Exception:
    import traceback
    r['error'] = traceback.format_exc()
    out.write_text(json.dumps(r, indent=1, default=str))
    unreal.log('FallDamagePIE: FAIL (setup exception)')
