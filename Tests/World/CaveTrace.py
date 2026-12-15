"""Editor/PIE check: horizontal traces into each cave of L_World_V2 (from the mouth along the tunnel axis, 2.5 m above the floor).
A real hole => first hit far inside (> 25 m). Writes Saved/CaveTrace.json."""
import unreal, json, math
from pathlib import Path
w = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
r = {}
for a in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors():
    if a.get_class().get_name() != 'ModifierActor':
        continue
    p = a.get_actor_location(); yaw = a.get_actor_rotation().yaw
    f = unreal.Vector(math.cos(math.radians(yaw)), math.sin(math.radians(yaw)), 0)
    res = []
    for z in (150, 250, 400):
        s = unreal.Vector(p.x - f.x * 2500, p.y - f.y * 2500, p.z + z)
        e = unreal.Vector(p.x + f.x * 12000, p.y + f.y * 12000, p.z + z)
        hit = unreal.SystemLibrary.line_trace_single(w, s, e, unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, True, [], unreal.DrawDebugTrace.NONE, True)
        if hit:
            hp = hit.to_tuple()[4]
            t = hit.to_tuple()
            res.append([round(((hp.x - p.x) * f.x + (hp.y - p.y) * f.y) / 100, 1), t[9].get_actor_label() if t[9] else None, t[10].get_class().get_name() if t[10] else None])
        else:
            res.append(None)
    r[a.get_actor_label()] = {'dist_from_mouth_m_at_z_1.5_2.5_4': res}
Path(unreal.Paths.project_saved_dir(), 'CaveTrace.json').write_text(json.dumps(r, indent=1))
