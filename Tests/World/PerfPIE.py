"""PIE A/B performance test on L_World_V2 (one session, same views): writes Saved/PerfPIE.json when done.
 A  engine sphere leaves (as before 19.12);  B  leaf spheres swapped to SM_LeafBall (Nanite);  C  B + extra cheap settings (see apply_c);  A2  back to A (drift check).
Per view: teleport, wait until frame times settle, then 240 frames; median / p95 frame time (ms) and CSV profile (GPU, draw calls) in Saved/Profiling/CSV."""
import unreal, json, math, time, statistics, traceback
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir()); world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world(); r = {'runs': {}, 'done': False}
net = json.loads((saved / 'World' / 'CaveNet' / 'CaveNet.json').read_text()); hall = net['systems'][0]['halls'][0]['c']
VIEWS = [('spawn', None, None, 0, 60), ('forest', 2000, 15000, 25, 45), ('overlook', 0, -60000, 120, 200), ('town', 0, 11000, 4, 90), ('volcano_hall', hall[0] - 2400, hall[1], None, 10)]
S = {'m': 0, 'v': 0, 'phase': 'tp'}; N = 240
def cmd(c): unreal.SystemLibrary.execute_console_command(world, c)
def comps(): return [(a, c) for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor) for c in a.get_components_by_class(unreal.StaticMeshComponent)]
sph, ball = unreal.load_asset('/Engine/BasicShapes/Sphere'), unreal.load_asset('/Game/Meshes/Foliage/SM_LeafBall')
def leaves(to):
    n = 0
    for a, c in comps():
        if c.component_has_tag('TOLLeaf') and c.static_mesh in (sph, ball): mat = c.get_material(0); c.set_static_mesh(to); c.set_material(0, mat); n += c.get_instance_count() if isinstance(c, unreal.InstancedStaticMeshComponent) else 1
    return n
def apply_c():
    for a, c in comps():
        if c.static_mesh and ('SM_CaveNet' in c.static_mesh.get_name() or 'SM_CaveIn' in c.static_mesh.get_name()): c.set_cast_shadow(False)
    for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.PointLight): a.point_light_component.set_cast_shadows(False)
MODES = [('A', lambda: leaves(sph)), ('B', lambda: r.update(leaves=leaves(ball))), ('C', apply_c), ('A2', lambda: leaves(sph))]
perf = unreal.get_default_object(unreal.load_object(None, '/Script/UnrealEd.EditorPerformanceSettings')); THR = 'bThrottleCPUWhenNotForeground'; thr = perf.get_editor_property(THR)   # a background editor is capped; switched off only while measuring
def finish():
    perf.set_editor_property(THR, thr)
    unreal.unregister_slate_post_tick_callback(S['h']); r['done'] = 'error' not in r; (saved / 'PerfPIE.json').write_text(json.dumps(r, indent=1))
def tick(dt):
    try:
        now = time.perf_counter(); name, x, y, up, yaw = VIEWS[S['v']]; mode = MODES[S['m']][0]
        if S['phase'] == 'tp':
            if S['v'] == 0: MODES[S['m']][1]()
            if x is None: p = home
            else:
                h = unreal.SystemLibrary.line_trace_single(world, unreal.Vector(x, y, 90000), unreal.Vector(x, y, -3000), unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, True, [pl], unreal.DrawDebugTrace.NONE, True) if up is not None else None
                p = unreal.Vector(x, y, h.to_tuple()[4].z + up * 100 if h else (hall[2] + 300 if up is None else 30000))
            pl.character_movement.disable_movement(); pl.set_actor_location(p, False, True); pc.set_control_rotation(unreal.Rotator(roll=0, pitch=-6, yaw=yaw)); S.update(phase='settle', t0=now, last=now, win=[], prev=None); return
        f = (now - S['last']) * 1000; S['last'] = now; S['win'].append(f)
        if S['phase'] == 'settle':   # two consecutive windows of 60 frames with the same median (3 %), at least 2 s, at most 25 s
            if len(S['win']) < 60: return
            m = statistics.median(S['win']); same = S['prev'] and abs(m - S['prev']) < .03 * m; S.update(prev=m, win=[])
            if (same and now - S['t0'] > 2) or now - S['t0'] > 25: S['settled'] = bool(same); cmd('csvprofile frames=%d' % N); S.update(phase='run', win=[])
        elif len(S['win']) >= N + 10:
            w = sorted(S['win'][5:N]); r['runs'].setdefault(mode, {})[name] = {'ms': round(statistics.median(w), 2), 'p95': round(w[int(len(w) * .95)], 2), 'settled': S['settled'], 'settle_s': round(now - S['t0'], 1), 'z': round(pl.get_actor_location().z)}
            S['phase'] = 'tp'; S['v'] += 1
            if S['v'] == len(VIEWS): S['v'] = 0; S['m'] += 1
            if S['m'] == len(MODES): finish()
    except Exception: r['error'] = traceback.format_exc(); finish()
try:
    assert world is not None, 'PIE is not running'
    r['compiled'] = sum('CompiledSection' in a.get_class().get_name() for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor)); assert r['compiled'], 'no compiled terrain: Build > Build Mesh Partition first'
    perf.set_editor_property(THR, False)
    pl = unreal.GameplayStatics.get_player_character(world, 0); pc = unreal.GameplayStatics.get_player_controller(world, 0); home = pl.get_actor_location(); S['h'] = unreal.register_slate_post_tick_callback(tick)
except Exception: r['error'] = traceback.format_exc(); (saved / 'PerfPIE.json').write_text(json.dumps(r))
