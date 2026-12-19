"""PIE test on L_World_V2: rocks and bushes must stand on the Mesh Terrain (not float, not be buried).
    py "<project>/Tests/World/DetailsGapPIE.py" [max_per_mesh]
Traces the terrain under sampled Details_* instances. gap = instance base z - terrain z (cm): > 0 floats. Writes Saved/DetailsGapPIE.json."""
import unreal, json, sys, traceback
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir())
LIM = int(sys.argv[1]) if len(sys.argv) > 1 else 1500
r = {'passed': False, 'mesh': {}}
try:
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
    assert world is not None, 'PIE is not running'
    r['map'] = world.get_outermost().get_name()
    ignore = []; comps = []
    for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor):
        cs = a.get_components_by_class(unreal.InstancedStaticMeshComponent)
        if cs:
            ignore.append(a)
            comps += [c for c in cs if c.static_mesh and '/Meshes/Details/' in c.static_mesh.get_path_name() and ('Rock' in c.static_mesh.get_name() or 'Bush' in c.static_mesh.get_name())]
    pts = {}
    for c in comps:
        key = c.static_mesh.get_name() + ('' if 'Bush' in c.static_mesh.get_name() or c.get_collision_enabled() != unreal.CollisionEnabled.NO_COLLISION else '(scree)')
        for i in range(c.get_instance_count()): pts.setdefault(key, []).append(c.get_instance_transform(i, True))
    for key, L in pts.items():
        gaps = []; miss = 0; other = {}
        for t in L[::max(1, len(L) // LIM)]:
            p = t.translation
            h = unreal.SystemLibrary.line_trace_single(world, unreal.Vector(p.x, p.y, p.z + 3000), unreal.Vector(p.x, p.y, p.z - 3000), unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, True, ignore, unreal.DrawDebugTrace.NONE, True)
            if not h: miss += 1; continue
            q = h.to_tuple(); n = q[10].get_class().get_name() if q[10] else 'none'; other[n] = other.get(n, 0) + 1
            gaps.append((round(p.z - q[4].z, 1), round(p.x), round(p.y), round(t.scale3d.z, 2)))
        gaps.sort(); n = len(gaps)
        r['mesh'][key] = {'total': len(L), 'traced': n, 'miss': miss, 'hit': other,
            'gap_p': {q: gaps[min(n - 1, int(n * q / 100))][0] for q in (0, 5, 25, 50, 75, 95, 100)} if n else None,
            'float_gt5': sum(g[0] > 5 for g in gaps), 'worst': gaps[-3:]}
    r['passed'] = bool(r['mesh']) and all(m['float_gt5'] <= 0.02 * max(1, m['traced']) for m in r['mesh'].values())
except Exception: r['error'] = traceback.format_exc()
(saved / 'DetailsGapPIE.json').write_text(json.dumps(r, indent=1))
