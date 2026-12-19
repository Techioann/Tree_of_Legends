"""PIE tool on L_World_V2: full-clock GPU profile (ProfileGPU to the log) and frame time per view, with the cave interiors visible and hidden.
Log markers: 'GPUPROFILE <label>'. Writes Saved/GpuProfilePIE.json. Restores visibility and the background throttle."""
import unreal, json, time, statistics, traceback
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir()); world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world(); r = {'ms': {}, 'caves': [], 'done': False}
perf = unreal.get_default_object(unreal.load_object(None, '/Script/UnrealEd.EditorPerformanceSettings')); THR = 'bThrottleCPUWhenNotForeground'; thr = perf.get_editor_property(THR)
def cmd(c): unreal.SystemLibrary.execute_console_command(world, c)
caves = []
for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor):
    for c in a.get_components_by_class(unreal.StaticMeshComponent):
        if c.static_mesh and ('SM_CaveNet' in c.static_mesh.get_name() or 'SM_CaveIn' in c.static_mesh.get_name()):
            m = c.get_material(0); e = {'mesh': c.static_mesh.get_name(), 'mat': m.get_path_name(), 'two_sided': m.get_base_material().get_editor_property('two_sided'), 'nanite_usage': unreal.MaterialEditingLibrary.has_material_usage(m.get_base_material(), unreal.MaterialUsage.MATUSAGE_NANITE)}
            for k in ('disallow_nanite', 'force_disable_nanite'):
                try: e[k] = bool(c.get_editor_property(k))
                except Exception: pass
            caves.append(c); r['caves'].append(e)
VIEWS = [('spawn', None, 60), ('overlook', (0, -60000, 15500), 200)]; PLAN = [(v, vis) for v in VIEWS for vis in (True, False, True)]; S = {'i': 0, 'phase': 'go'}
def finish():
    unreal.unregister_slate_post_tick_callback(S['h']); [c.set_visibility(True) for c in caves]; perf.set_editor_property(THR, thr); r['done'] = 'error' not in r; (saved / 'GpuProfilePIE.json').write_text(json.dumps(r))
def tick(dt):
    try:
        now = time.perf_counter(); (vn, loc, yaw), vis = PLAN[S['i']]; label = '%s %s %d' % (vn, 'caves' if vis else 'nocaves', S['i'])
        if S['phase'] == 'go':
            pl.character_movement.disable_movement(); pl.set_actor_location(unreal.Vector(*loc) if loc else home, False, True); pc.set_control_rotation(unreal.Rotator(roll=0, pitch=-6, yaw=yaw))
            [c.set_visibility(vis) for c in caves]; S.update(phase='settle', t0=now, last=now, w=[], prev=None); return
        S['w'].append((now - S['last']) * 1000); S['last'] = now
        if S['phase'] == 'settle':
            if len(S['w']) < 60: return
            m = statistics.median(S['w']); ok = S['prev'] and abs(m - S['prev']) < .03 * m; S.update(prev=m, w=[])
            if (ok and now - S['t0'] > 3) or now - S['t0'] > 15: S['phase'] = 'run'
        elif S['phase'] == 'run' and len(S['w']) >= 150:
            r['ms'][label] = round(statistics.median(S['w']), 2); unreal.log('GPUPROFILE ' + label); cmd('ProfileGPU'); S.update(phase='prof', w=[])
        elif S['phase'] == 'prof' and len(S['w']) >= 60:
            S['phase'] = 'go'; S['i'] += 1
            if S['i'] == len(PLAN): finish()
    except Exception: r['error'] = traceback.format_exc(); finish()
try:
    pl = unreal.GameplayStatics.get_player_character(world, 0); pc = unreal.GameplayStatics.get_player_controller(world, 0); ps = unreal.GameplayStatics.get_all_actors_of_class(world, unreal.PlayerStart); home = ps[0].get_actor_location() if ps else pl.get_actor_location()
    cmd('r.ProfileGPU.ShowUI 0'); perf.set_editor_property(THR, False); S['h'] = unreal.register_slate_post_tick_callback(tick)
except Exception: r['error'] = traceback.format_exc(); (saved / 'GpuProfilePIE.json').write_text(json.dumps(r))
