"""Editor tool (read-only): compares every Details_* HISM instance with Saved/World/Details_points.json; lists actors/components that were
moved or rotated and instances whose z differs from the generated one. Writes Saved/ProbeDetailsXf.json."""
import unreal, json
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir())
pts = json.loads((saved / 'World' / 'Details_points.json').read_text())
want = {}
for it in pts['items']:
    for t in it['tf']: want.setdefault((it['mesh'], round(t[0]), round(t[1])), []).append(t[2])
r = {'actors': 0, 'bad': [], 'instances': 0, 'matched': 0, 'nomatch': {}, 'z_off': {}}
v3 = lambda v: [round(v.x, 2), round(v.y, 2), round(v.z, 2)]
rot3 = lambda v: [round(v.pitch, 2), round(v.yaw, 2), round(v.roll, 2)]
for a in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors():
    if str(a.get_folder_path()) != 'World/Details': continue
    r['actors'] += 1; la = a.get_actor_label()
    for c in a.get_components_by_class(unreal.InstancedStaticMeshComponent):
        m = c.static_mesh.get_name() if c.static_mesh else None
        w = c.get_world_transform(); ro = w.rotation.rotator(); nm = 0; zo = 0; ex = None
        n = c.get_instance_count(); r['instances'] += n
        for i in range(n):
            p = c.get_instance_transform(i, True).translation
            z = want.get((m, round(p.x), round(p.y)))
            if z is None: nm += 1; ex = ex or v3(p); continue
            if min(abs(p.z - q) for q in z) > 3: zo += 1
            else: r['matched'] += 1
        if nm or zo or max(abs(ro.pitch), abs(ro.yaw), abs(ro.roll)) > .01 or (w.scale3d - unreal.Vector(1, 1, 1)).length() > .001:
            r['bad'].append({'actor': la, 'comp': c.get_name(), 'mesh': m, 'n': n, 'nomatch': nm, 'z_off': zo, 'ex': ex, 'loc': v3(w.translation), 'rot': rot3(ro), 'scale': v3(w.scale3d),
                             'actor_loc': v3(a.get_actor_location()), 'actor_rot': rot3(a.get_actor_rotation()), 'package': a.get_outermost().get_name() if not a.get_package() else a.get_package().get_name()})
(saved / 'ProbeDetailsXf.json').write_text(json.dumps(r, indent=1))
