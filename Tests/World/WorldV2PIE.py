"""L_World_V2 acceptance test. Run from the editor Cmd box during single-player PIE on L_World_V2:
    py "<project>/Tests/World/WorldV2PIE.py" check     player on Mesh Terrain, terrain collision, forest HISM trees, cave openings (traces)
    py "<project>/Tests/World/WorldV2PIE.py" tp        teleports the player 30 m inside Cave_Cliff_W (run 'incave' ~5 s later)
    py "<project>/Tests/World/WorldV2PIE.py" incave    player still inside the tunnel, walking, not fallen through
Cave positions come from Saved/BuildCavesV2.json (editor build). Writes Saved/WorldV2PIE_<phase>.json. Only touches the PIE world."""
import unreal, json, math, sys, traceback
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir())
phase = sys.argv[1] if len(sys.argv) > 1 else 'check'
r = {'phase': phase, 'passed': False, 'checks': [], 'fails': []}
def ok(cond, name):
    (r['checks'] if cond else r['fails']).append(name)
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
def trace(a, b, ignore=()):
    h = unreal.SystemLibrary.line_trace_single(world, a, b, unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, True, list(ignore), unreal.DrawDebugTrace.NONE, True)
    if not h: return None
    t = h.to_tuple()
    return {'loc': t[4], 'dist': t[3], 'actor': t[9].get_name() if t[9] else None, 'comp': t[10].get_class().get_name() if t[10] else None}
caves = json.loads((saved / 'BuildCavesV2.json').read_text())['caves']
try:
    assert world is not None, 'PIE is not running'
    r['map'] = world.get_outermost().get_name()
    player = unreal.GameplayStatics.get_player_character(world, 0)
    assert player is not None, 'no player character'
    p = player.get_actor_location(); r['player'] = [round(p.x), round(p.y), round(p.z)]
    move = player.get_component_by_class(unreal.CharacterMovementComponent)
    r['movement_mode'] = str(move.movement_mode); v = player.get_velocity(); r['vel_z'] = round(v.z, 1)
    g = trace(p, unreal.Vector(p.x, p.y, p.z - 100000), [player])
    r['ground_below'] = {k: (round(x.z) if k == 'loc' else x) for k, x in g.items()} if g else None
    half = player.get_component_by_class(unreal.CapsuleComponent).get_scaled_capsule_half_height()
    gap = (p.z - half - g['loc'].z) if g else None
    r['feet_gap_cm'] = round(gap, 1) if gap is not None else None
    if phase == 'check':
        ok('UEDPIE' in r['map'] and 'L_World_V2' in r['map'], 'PIE map is L_World_V2')
        ok(g is not None and abs(gap) < 20, 'player stands on the ground (gap %s cm)' % r['feet_gap_cm'])
        ok('WALKING' in r['movement_mode'] and abs(v.z) < 5, 'player is walking, not falling')
        # spawn: must be AT a PlayerStart (a blocking shape there makes the engine push the pawn ~100 m away)
        starts = unreal.GameplayStatics.get_all_actors_of_class(world, unreal.PlayerStart)
        if starts:
            ps = min((s.get_actor_location() for s in starts), key=lambda q: math.hypot(q.x - p.x, q.y - p.y))
            r['spawn_from_playerstart_cm'] = round(math.hypot(ps.x - p.x, ps.y - p.y))
            ok(r['spawn_from_playerstart_cm'] < 200, 'spawned at the PlayerStart (%d cm off)' % r['spawn_from_playerstart_cm'])
            below = trace(unreal.Vector(ps.x, ps.y, ps.z + 50), unreal.Vector(ps.x, ps.y, ps.z - 5000), [player])
            r['under_playerstart'] = [below['actor'], below['comp'], round(ps.z - below['loc'].z)] if below else None
            ok(below is not None and 'River' not in str(below['actor']) and 'Lake' not in str(below['actor']), 'terrain (not water) under the PlayerStart')
        else: r['fails'].append('no PlayerStart in the PIE world')
        terrain = {}
        for name, x, y in [('town', 0, 15000), ('home', 62000, 52000), ('camp', -95000, 65000), ('plateau', 0, 200000), ('volcano', -175000, -135000)]:
            h = trace(unreal.Vector(x, y, 200000), unreal.Vector(x, y, -50000))
            terrain[name] = [round(h['loc'].z), h['actor'], h['comp']] if h else None
        r['terrain'] = terrain
        ok(terrain['town'] is not None, 'terrain collision at town')
        r['terrain_loaded'] = sum(1 for t in terrain.values() if t)
        wood = unreal.load_asset('/Game/Meshes/Trees/SM_Tree_Wood')
        comps = [c for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor) for c in a.get_components_by_class(unreal.InstancedStaticMeshComponent)
                 if c.static_mesh == wood and not c.component_has_tag('TOLLeaf')]
        r['forest_components'] = len(comps); r['forest_instances'] = sum(c.get_instance_count() for c in comps)
        ok(r['forest_instances'] > 0, 'forest HISM trees present in PIE (%d)' % r['forest_instances'])
        ironm = unreal.load_asset('/Game/Meshes/Trees/SM_Tree_Iron')
        r['iron_instances_loaded'] = sum(c.get_instance_count() for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor) for c in a.get_components_by_class(unreal.InstancedStaticMeshComponent) if c.static_mesh == ironm and not c.component_has_tag('TOLLeaf'))
        cr = {}
        for c in caves:
            lx, ly, lz = c['loc']; yaw = math.radians(c['yaw']); fx, fy = math.cos(yaw), math.sin(yaw)
            res = []
            for dz in (150, 250, 400):
                a = unreal.Vector(lx - fx * 2500, ly - fy * 2500, lz + dz)
                h = trace(a, unreal.Vector(lx + fx * 12000, ly + fy * 12000, lz + dz))
                res.append(round(((h['loc'].x - lx) * fx + (h['loc'].y - ly) * fy) / 100, 1) if h else None)
            cr[c['name']] = res
        r['caves_dist_from_mouth_m'] = cr
        for n, d in cr.items():
            if all(x is None for x in d): r.setdefault('caves_not_streamed', []).append(n)
            else: ok(max(x for x in d if x is not None) > 15, 'cave %s is open (>15 m deep)' % n)
    elif phase == 'town':   # back to PlayerStart_Town (e.g. after falling at spawn), run 'check' ~5 s later
        ps = unreal.GameplayStatics.get_all_actors_of_class(world, unreal.PlayerStart)[0].get_actor_location()
        gnd = trace(unreal.Vector(ps.x, ps.y, ps.z + 20000), unreal.Vector(ps.x, ps.y, ps.z - 20000), [player])
        r['playerstart_z'] = round(ps.z); r['ground_at_playerstart'] = round(gnd['loc'].z) if gnd else None
        z = (gnd['loc'].z if gnd else ps.z) + half + 30
        player.set_actor_location(unreal.Vector(ps.x, ps.y, z), False, True)
        move.stop_movement_immediately()
        r['tp_to'] = [round(ps.x), round(ps.y), round(z)]
        ok(True, 'teleported to PlayerStart')
    elif phase == 'tp':
        # tunnel centerline point 30 m in (the tube winds sideways; probes from GenCaveInterior.js)
        pr = [q for q in json.loads((saved / 'World' / 'CaveInterior_probes.json').read_text())['Cave_Cliff_W'] if q['x_m'] == 30][0]
        dst = unreal.Vector(*pr['world'])
        fl = trace(dst, unreal.Vector(dst.x, dst.y, dst.z - 2000), [player])   # tunnel floor
        r['tunnel_floor_z'] = round(fl['loc'].z) if fl else None
        if fl: dst = unreal.Vector(dst.x, dst.y, fl['loc'].z + half + 30)
        player.set_actor_location(dst, False, True)
        move.stop_movement_immediately()
        r['tp_to'] = [round(dst.x), round(dst.y), round(dst.z)]
        ok(True, 'teleported into Cave_Cliff_W')
    elif phase == 'iron':   # next to the Iron tree nearest to the spawn (Forest_points.json), then run FoliagePIE.py iron anyism
        iron = json.loads((saved / 'World' / 'Forest_points.json').read_text())['iron']
        t = min(iron, key=lambda q: math.hypot(q[0] - 471, q[1] + 8816))
        d = unreal.Vector(t[0] - 471, t[1] + 8816, 0); d = d / d.length()
        dst = unreal.Vector(t[0] - d.x * 300, t[1] - d.y * 300, t[2] + 5 + half + 150)
        player.set_actor_location(dst, False, True); move.stop_movement_immediately()
        ctl = unreal.GameplayStatics.get_player_controller(world, 0)
        ctl.set_control_rotation(unreal.Rotator(roll=0, pitch=0, yaw=math.degrees(math.atan2(d.y, d.x))))
        r['tp_to'] = [round(dst.x), round(dst.y), round(dst.z)]; r['iron_tree'] = t
        ok(True, 'teleported next to an Iron tree')
    elif phase == 'bridge':   # onto the middle of the first plank bridge (GenDetails.js), run 'onbridge' ~4 s later
        b = json.loads((saved / 'World' / 'Details_points.json').read_text())['bridges'][0]
        dst = unreal.Vector(b['at'][0], b['at'][1], max(b['deck_cm']) + 6 + half + 30)
        player.set_actor_location(dst, False, True); move.stop_movement_immediately()
        r['tp_to'] = [round(dst.x), round(dst.y), round(dst.z)]; r['bridge'] = b
        ok(True, 'teleported onto the bridge over ' + b['river'])
    elif phase == 'onbridge':
        b = json.loads((saved / 'World' / 'Details_points.json').read_text())['bridges'][0]
        r['ground_mesh'] = None
        dets = [a for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor) if a.get_name().startswith('Details') or 'Details_' in a.get_actor_label()]
        r['details_actors_loaded'] = len(dets)
        near = [a for a in dets if math.hypot(a.get_actor_location().x - p.x, a.get_actor_location().y - p.y) < 40000]
        r['details_near'] = [(a.get_actor_label(), [str(c.get_collision_enabled()) for c in a.get_components_by_class(unreal.InstancedStaticMeshComponent)][:3]) for a in near]
        # the floor the CharacterMovement stands on (a centre ray can fall through the 6 cm gaps between planks)
        fl = move.get_editor_property('current_floor'); fh = fl.get_editor_property('hit_result').to_tuple()
        fc = fh[10]
        r['floor'] = [fc.get_class().get_name() if fc else None, round(fl.get_editor_property('floor_dist'), 1), bool(fl.get_editor_property('walkable_floor'))]
        if fc and isinstance(fc, unreal.StaticMeshComponent) and fc.static_mesh: r['ground_mesh'] = fc.static_mesh.get_name()
        gap = fl.get_editor_property('floor_dist'); r['feet_gap_cm'] = round(gap, 1)
        ok(r['ground_mesh'] == 'SM_Plank_W', 'player stands on the bridge planks (%s)' % r['ground_mesh'])
        ok(g is not None and abs(gap) < 20, 'feet on the deck (gap %s cm)' % r['feet_gap_cm'])
        ok(p.z > b['water_cm'] + 50, 'player is above the water (z %d, water %d)' % (p.z, b['water_cm']))
    elif phase == 'incave':
        c = [c for c in caves if c['name'] == 'Cave_Cliff_W'][0]
        lx, ly, lz = c['loc']
        up = trace(p, unreal.Vector(p.x, p.y, p.z + 5000), [player])
        r['ceiling_above_cm'] = round(up['dist']) if up else None
        ok(g is not None and abs(gap) < 20, 'player stands on the tunnel floor (gap %s cm)' % r['feet_gap_cm'])
        ok(p.z > lz - 300, 'player did not fall through (z %d, mouth %d)' % (p.z, lz))
        ok(up is not None and up['dist'] < 2500, 'rock ceiling above the player (inside the cave)')
        ok(math.hypot(p.x - lx, p.y - ly) > 1500, 'player is still deep in the tunnel (%.0f m)' % (math.hypot(p.x - lx, p.y - ly) / 100))
    r['passed'] = not r['fails']
except Exception:
    r['error'] = traceback.format_exc()
(saved / ('WorldV2PIE_%s.json' % phase)).write_text(json.dumps(r, indent=1, default=str))
unreal.log('WorldV2PIE %s: %s' % (phase, 'PASSED' if r['passed'] else 'FAILED'))
