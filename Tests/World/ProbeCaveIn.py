"""Editor tool: Nanite state + triangle counts of SM_CaveIn_* and SM_CaveCut; optional arg 'nonanite' disables Nanite on SM_CaveIn_* (exact collision). Writes Saved/ProbeCaveIn.json."""
import unreal, json, sys
from pathlib import Path
r = {}
for n in ['SM_CaveCut', 'SM_CaveIn_Cave_Cliff_W', 'SM_CaveIn_Cave_Cliff_E', 'SM_CaveIn_Cave_Volcano', 'SM_CaveIn_Cave_Ring']:
    m = unreal.load_asset('/Game/Meshes/Structures/' + n)
    ns = m.get_editor_property('nanite_settings')
    if 'nonanite' in sys.argv[1:] and n.startswith('SM_CaveIn') and ns.enabled:
        ns.enabled = False; m.set_editor_property('nanite_settings', ns); unreal.EditorAssetLibrary.save_loaded_asset(m, False)
        ns = m.get_editor_property('nanite_settings')
    r[n] = {'nanite': ns.enabled, 'tris': m.get_num_triangles(0), 'verts': m.get_num_vertices(0)}
Path(unreal.Paths.project_saved_dir(), 'ProbeCaveIn.json').write_text(json.dumps(r))
