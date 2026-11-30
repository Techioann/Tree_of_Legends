"""Makes one real trunk log for SharePIE.py "log" runs. PIE (listen server = the editor's game world), Cmd box:
    py "<project>/Tests/Grabbing/MakeLogPIE.py" [low] [high]
Spawns a Wood tree (map scale 0.25) 5 m in front of the host, cuts the top off at 'high' (default 0.7 of the trunk)
and then the trunk at 'low' (default 0.2): the piece between both cuts is the log. The top part is removed.
The cuts run on the server, like a chop; the log reaches the clients through the forest snapshots.
Writes Saved/MakeLogPIEResults.json (name, volume, mass, value)."""
import unreal, json, math, sys, traceback
from pathlib import Path
exec((Path(unreal.Paths.project_dir()) / 'Tests/Grabbing/Fixtures.py').read_text(encoding='utf-8-sig'))
out = p / 'MakeLogPIEResults.json'
low = float(sys.argv[1]) if len(sys.argv) > 1 else 0.2
high = float(sys.argv[2]) if len(sys.argv) > 2 else 0.7
r = {'low': low, 'high': high}


def activate(mesh, location, scale):
    dormant = spawn_dormant(mesh, location, scale=unreal.Vector(scale, scale, scale))
    equip(100000)
    tf = source(dormant).get_world_transform()
    for z in (60, 100, 150, 40, 200):
        for angle in (0, math.pi / 2, math.pi, -math.pi / 2):
            c = tf.transform_location(unreal.Vector(0, 0, z / scale))
            d = unreal.Vector(math.cos(angle) * 800, math.sin(angle) * 800, 0)
            h = unreal.SystemLibrary.line_trace_single(world, c + d, c - d, unreal.TraceTypeQuery.ECC_VISIBILITY, True, [player], unreal.DrawDebugTrace.NONE)
            if h is None or unreal.get_default_object(unreal.GameplayStatics).call_method('BreakHitResult', (h,))[9] != dormant:
                continue
            if cut.apply_tree_hit(h) is not None and cut.last_activated_tree:
                return cut.last_activated_tree
    dormant.destroy_actor()
    return None


def cut_at(tree, seg, t):
    center = [seg.start.x + (seg.end.x - seg.start.x) * t, seg.start.y + (seg.end.y - seg.start.y) * t, seg.start.z + (seg.end.z - seg.start.z) * t]
    axis = norm([seg.end.x - seg.start.x, seg.end.y - seg.start.y, seg.end.z - seg.start.z])
    h = trace_at(proc(tree), center, axis)
    plane = cut.compute_cut_plane_from_hit(h)
    res = cut.cut_hit_segment(plane) if plane else None
    return res[-1] if isinstance(res, tuple) else res


try:
    fwd = player.get_actor_forward_vector()
    base = player.get_actor_location() + unreal.Vector(fwd.x, fwd.y, 0).normal() * 500
    base.z = player.get_actor_location().z - 90
    tree = activate(wood, base, 0.25)
    assert tree, 'could not activate a tree'
    seg = data(tree).segments[0]
    top = cut_at(tree, seg, high)
    assert top, 'top cut failed'
    top.destroy_actor()
    piece = cut_at(tree, seg, low)
    assert piece, 'trunk cut failed'
    d = data(piece)
    r.update({'log': piece.get_name(), 'volume_m3': round(d.volume_m3, 4), 'mass_kg': round(piece.cut_mesh.get_mass(), 1),
              'value_minor': d.value_minor, 'simulating': piece.cut_mesh.is_simulating_physics(),
              'players_needed': math.ceil(piece.cut_mesh.get_mass() / 50.0 - 1e-3)})
    r['ok'] = True
except Exception:
    r['error'] = traceback.format_exc()
out.write_text(json.dumps(r, indent=1, default=str))
unreal.log('MakeLogPIE done')
