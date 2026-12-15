"""Editor tool: puts every PlayerStart of the open level 120 cm above the ground under it (ignoring the PlayerStart itself).
L_World_V2's PlayerStart_Town was 40 cm UNDER the Mesh Terrain -> the player spawned inside and fell through (15.12.2026). Writes Saved/FixPlayerStart.json."""
import unreal, json
from pathlib import Path
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
r = []
for ps in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.PlayerStart):
    p = ps.get_actor_location()
    h = unreal.SystemLibrary.line_trace_single(world, unreal.Vector(p.x, p.y, p.z + 50000), unreal.Vector(p.x, p.y, p.z - 50000), unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, True, [ps], unreal.DrawDebugTrace.NONE, True)
    if not h: r.append([ps.get_actor_label(), 'no ground']); continue
    g = h.to_tuple()[4].z
    ps.set_actor_location(unreal.Vector(p.x, p.y, g + 120), False, True)
    r.append([ps.get_actor_label(), round(p.z), round(g), round(g + 120)])
Path(unreal.Paths.project_saved_dir(), 'FixPlayerStart.json').write_text(json.dumps(r))
