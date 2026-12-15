"""Weak-axe hint test. Run from the editor Cmd box during single-player PIE on World:
    py "<project>/Tests/Cutting/WeakAxeHintPIE.py" iron [axe]   -> player faces an Iron foliage tree and chops (default axe Wa)
    py "<project>/Tests/Cutting/WeakAxeHintPIE.py" wood [axe]   -> same with a Wood (Birch) tree
    add "client" as 3rd arg to act as the co-op client (PIE instance 1, after World?listen + join), e.g. iron Wa client
The real player path is used (UTOLCutTraceComponent.TraceCutFromPlayerView, axe drawn). Expected: Iron + Wa/Sw shows
"Can't cut this tree - needs axe LVL 4" under the crosshair and logs "Cutting: axe too weak"; Wood shows nothing.
Check the log line count and take a screenshot right after. Writes Saved/WeakAxeHintPIEResults_<mode>.json."""
import unreal, sys, json, math
from pathlib import Path

args = sys.argv[1:]
mode = args[0] if args else 'iron'
axe_row = args[1] if len(args) > 1 else 'Wa'
out = Path(unreal.Paths.project_saved_dir()) / ('WeakAxeHintPIEResults_%s.json' % mode)
CLIENT = 'client' in args[2:]
if CLIENT:
    pie = []
    for w in unreal.ObjectIterator(unreal.World):
        try:
            if 'UEDPIE' in w.get_path_name() and unreal.GameplayStatics.get_game_instance(w):
                pie.append(w)
        except Exception:
            pass
    pie.sort(key=lambda w: w.get_path_name())
    world = pie[1]
    mode += '_client'
    out = Path(unreal.Paths.project_saved_dir()) / ('WeakAxeHintPIEResults_%s.json' % mode)
else:
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
player = unreal.GameplayStatics.get_player_character(world, 0)
pc = unreal.GameplayStatics.get_player_controller(world, 0)
cut = player.get_component_by_class(unreal.TOLCutTraceComponent)
axe = next(c for c in player.get_components_by_class(unreal.StaticMeshComponent) if c.get_name() == 'Axe')
mesh = unreal.load_asset('/Game/Meshes/Trees/SM_Tree_Iron' if mode.startswith('iron') else '/Game/Meshes/Trees/SM_Tree_Wood')
r = {'mode': mode, 'axe': axe_row, 'world': world.get_path_name(), 'role': str(player.get_local_role())}
try:
    assert CLIENT or cut.equip_axe(unreal.DataTableRowHandle(data_table=unreal.load_asset('/Game/Data/DT_Axe'), row_name=axe_row), 100)
    axe.set_visibility(True)
    comps = [c for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.InstancedFoliageActor)
             for c in a.get_components_by_class(unreal.InstancedStaticMeshComponent)
             if c.static_mesh == mesh and c.get_instance_count() > 0]
    assert comps, 'no foliage instances of %s' % mesh.get_name()
    # Nearest instances first: a far teleport leaves the streamed (World Partition) area around the player.
    here = player.get_actor_location()
    cands = sorted(((c, i, c.get_instance_transform(i, True)) for c in comps for i in range(c.get_instance_count())),
                   key=lambda e: (e[2].translation - here).length())
    hit_ok = False
    for ism, index, tf in cands[:30]:
        base = tf.translation
        for yaw in range(0, 360, 45):
            d = unreal.Vector(math.cos(math.radians(yaw)), math.sin(math.radians(yaw)), 0)
            stand = base + d * 160.0 + unreal.Vector(0, 0, 100)
            player.set_actor_location(stand, False, True)
            if CLIENT:  # move the server's copy of the client pawn too, or movement correction snaps it back
                host = unreal.GameplayStatics.get_player_character(pie[0], 0)
                for a in unreal.GameplayStatics.get_all_actors_of_class(pie[0], unreal.Character):
                    if a != host:
                        a.set_actor_location(stand, False, True)
            cam = player.get_component_by_class(unreal.CameraComponent).get_world_location()
            aim = base + unreal.Vector(0, 0, 90)
            v = aim - cam
            pc.set_control_rotation(unreal.Rotator(roll=0, pitch=math.degrees(math.atan2(v.z, math.hypot(v.x, v.y))),
                                                   yaw=math.degrees(math.atan2(v.y, v.x))))
            h = unreal.SystemLibrary.line_trace_single(world, cam, cam + v * 3.0, unreal.TraceTypeQuery.ECC_VISIBILITY,
                                                       True, [player], unreal.DrawDebugTrace.NONE)
            if h is None:
                continue
            t = unreal.get_default_object(unreal.GameplayStatics).call_method('BreakHitResult', (h,))
            if t[10] == ism and t[13] == index:
                hit_ok = True
                break
        if hit_ok:
            r['instance'] = index
            break
    assert hit_ok, 'could not stand in clear view of a %s trunk' % mesh.get_name()
except Exception:
    import traceback
    r['error'] = traceback.format_exc()


def finish():
    try:
        if 'error' not in r:
            res = cut.trace_cut_from_player_view()
            r['trace_result'] = str(res[0] if isinstance(res, tuple) else res)
            c = cut.last_chop_result
            r['chop_applied'] = c.applied
            r['progress_gain'] = round(c.progress_gain, 4)
            r['durability_after'] = cut.tool_durability
            r['completed'] = True
    except Exception:
        import traceback
        r['error'] = traceback.format_exc()
    out.write_text(json.dumps(r, indent=1, default=str))
    unreal.log('WeakAxeHintPIE: ' + json.dumps(r, default=str))


# The camera manager's view point updates on the next frames: chop a few ticks after aiming.
frames = [0]


def tick(dt):
    frames[0] += 1
    if frames[0] >= 4:
        unreal.unregister_slate_post_tick_callback(handle)
        finish()


handle = unreal.register_slate_post_tick_callback(tick)
