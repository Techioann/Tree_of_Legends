"""Editor or PIE tool: renders views with a temporary scene capture (no clicks, works behind other windows). Input Saved/World/shots.json:
[[name, x, y, z, pitch, yaw], ...] (cm, degrees). Every view renders for WARM frames so Nanite/shadows stream in. PNG -> Saved/Shots.
Nothing is kept in the level. Writes Saved/ShotScene.json when all views are done."""
import unreal, json, traceback
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir()); out = saved / 'Shots'; out.mkdir(exist_ok=True); WARM = 45
ues = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem); pie = ues.get_game_world(); world = pie or ues.get_editor_world()
L = json.loads((saved / 'World' / 'shots.json').read_text()); st = {'i': 0, 'f': 0, 'shots': [], 'pie': pie is not None}
rt = unreal.RenderingLibrary.create_render_target2d(world, 1280, 720, unreal.TextureRenderTargetFormat.RTF_RGBA8_SRGB)
a = unreal.get_editor_subsystem(unreal.EditorActorSubsystem).spawn_actor_from_class(unreal.SceneCapture2D, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0), True) if not pie else unreal.GameplayStatics.finish_spawning_actor(unreal.GameplayStatics.begin_deferred_actor_spawn_from_class(world, unreal.SceneCapture2D, unreal.Transform()), unreal.Transform())
c = a.capture_component2d
for k, v in (('texture_target', rt), ('capture_source', unreal.SceneCaptureSource.SCS_FINAL_COLOR_LDR), ('capture_every_frame', False), ('capture_on_movement', False), ('always_persist_rendering_state', True), ('fov_angle', 90.0)): c.set_editor_property(k, v)
def done():
    unreal.unregister_slate_post_tick_callback(st['h']); a.destroy_actor(); st.pop('h'); (saved / 'ShotScene.json').write_text(json.dumps(st))
def tick(dt):
    try:
        n, x, y, z, p, w = L[st['i']]
        if st['f'] == 0: a.set_actor_location_and_rotation(unreal.Vector(x, y, z), unreal.Rotator(roll=0, pitch=p, yaw=w), False, True)
        c.capture_scene(); st['f'] += 1
        if st['f'] >= WARM:
            unreal.RenderingLibrary.export_render_target(world, rt, str(out), n + '.png'); st['shots'].append(n); st['i'] += 1; st['f'] = 0
            if st['i'] >= len(L): done()
    except Exception: st['error'] = traceback.format_exc(); done()
st['h'] = unreal.register_slate_post_tick_callback(tick)
