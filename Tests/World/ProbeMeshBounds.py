"""Editor tool: bounds (cm), material and simple-collision counts of static meshes. Args: asset paths. Writes Saved/ProbeMeshBounds.json."""
import unreal, json, sys
from pathlib import Path
r = {}
for p in ['/' + a.lstrip('/') for a in sys.argv[1:]]:
    m = unreal.load_asset(p)
    if not m: r[p] = None; continue
    b = m.get_bounding_box()
    ag = m.get_editor_property('body_setup').get_editor_property('agg_geom')
    r[p] = {'min': [round(b.min.x), round(b.min.y), round(b.min.z)], 'max': [round(b.max.x), round(b.max.y), round(b.max.z)],
            'mat': m.get_material(0).get_path_name() if m.get_material(0) else None,
            'simple': sum(len(ag.get_editor_property(k)) for k in ('box_elems', 'sphere_elems', 'sphyl_elems', 'convex_elems'))}
Path(unreal.Paths.project_saved_dir(), 'ProbeMeshBounds.json').write_text(json.dumps(r, indent=1))
