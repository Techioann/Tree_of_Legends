"""PIE test on L_World_V2: what does the GPU spend its time on? Switches one render feature off at a time (same view) and measures the frame time, with the
baseline re-measured after every 3 options. All cvars and the background throttle are restored. Writes Saved/GpuCostPIE.json. Frame must be GPU bound."""
import unreal, json, time, statistics, traceback
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir()); world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world(); SL = unreal.SystemLibrary
r = {'views': {}, 'done': False, 'cvars': {}}
OPT = [('no Lumen GI', {'r.DynamicGlobalIlluminationMethod': 0}), ('no Lumen reflections', {'r.ReflectionMethod': 0}), ('no Lumen at all', {'r.DynamicGlobalIlluminationMethod': 0, 'r.ReflectionMethod': 0}),
       ('no shadows', {'r.ShadowQuality': 0}), ('old shadow maps', {'r.Shadow.Virtual.Enable': 0}), ('no clouds', {'r.VolumetricCloud': 0}), ('no volumetric fog', {'r.VolumetricFog': 0}),
       ('no bloom/flares', {'r.BloomQuality': 0, 'r.LensFlareQuality': 0}), ('75% resolution', {'r.ScreenPercentage': 75}), ('50% resolution', {'r.ScreenPercentage': 50}),
       ('GI quality high', {'sg.GlobalIlluminationQuality': 2, 'sg.ReflectionQuality': 2}), ('shadow quality high', {'sg.ShadowQuality': 2}), ('software Lumen', {'r.Lumen.HardwareRayTracing': 0})]
PLAN = [('base', {})]
for i, o in enumerate(OPT): PLAN += [o] + ([('base', {})] if i % 3 == 2 or i == len(OPT) - 1 else [])
VIEWS = [('spawn', None, 60), ('overlook', (0, -60000, 15500), 200)]; S = {'v': 0, 'i': 0, 'phase': 'go'}
names = sorted({k for _, d in OPT for k in d} | {'r.Lumen.HardwareRayTracing'}); old = {k: SL.get_console_variable_string_value(k) for k in names}; r['cvars'] = old
perf = unreal.get_default_object(unreal.load_object(None, '/Script/UnrealEd.EditorPerformanceSettings')); THR = 'bThrottleCPUWhenNotForeground'; thr = perf.get_editor_property(THR)
def cmd(c): SL.execute_console_command(world, c)
def restore():
    for k in sorted(names, key=lambda k: not k.startswith('sg.')):   # sg.* first: they overwrite single cvars
        if SL.get_console_variable_string_value(k) != old[k]: cmd('%s %s' % (k, old[k]))
def finish():
    unreal.unregister_slate_post_tick_callback(S['h']); restore(); perf.set_editor_property(THR, thr); r['restored'] = {k: SL.get_console_variable_string_value(k) for k in names} == old; r['done'] = 'error' not in r
    (saved / 'GpuCostPIE.json').write_text(json.dumps(r))
def tick(dt):
    try:
        now = time.perf_counter(); vn, loc, yaw = VIEWS[S['v']]
        if S['phase'] == 'go':
            if S['i'] == 0: pl.character_movement.disable_movement(); pl.set_actor_location(unreal.Vector(*loc) if loc else home, False, True); pc.set_control_rotation(unreal.Rotator(roll=0, pitch=-6, yaw=yaw))
            restore(); [cmd('%s %s' % kv) for kv in PLAN[S['i']][1].items()]; S.update(phase='settle', t0=now, last=now, w=[], prev=None); return
        S['w'].append((now - S['last']) * 1000); S['last'] = now
        if S['phase'] == 'settle':
            if len(S['w']) < 60: return
            m = statistics.median(S['w']); ok = S['prev'] and abs(m - S['prev']) < .03 * m; S.update(prev=m, w=[])
            if (ok and now - S['t0'] > 1.5) or now - S['t0'] > 15: S['phase'] = 'run'
        elif len(S['w']) >= 150:
            r['views'].setdefault(vn, []).append([PLAN[S['i']][0], round(statistics.median(S['w']), 2)]); S['phase'] = 'go'; S['i'] += 1
            if S['i'] == len(PLAN): S['i'] = 0; S['v'] += 1
            if S['v'] == len(VIEWS): finish()
    except Exception: r['error'] = traceback.format_exc(); finish()
try:
    pl = unreal.GameplayStatics.get_player_character(world, 0); pc = unreal.GameplayStatics.get_player_controller(world, 0); home = pl.get_actor_location(); r['viewport'] = str(unreal.WidgetLayoutLibrary.get_viewport_size(world))
    perf.set_editor_property(THR, False); S['h'] = unreal.register_slate_post_tick_callback(tick)
except Exception: r['error'] = traceback.format_exc(); (saved / 'GpuCostPIE.json').write_text(json.dumps(r))
