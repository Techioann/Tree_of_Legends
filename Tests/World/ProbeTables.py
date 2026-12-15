"""Editor tool: dumps DT_Axe / DT_Tree as JSON strings and the FT_Tree / FT_TreeIron settings. Writes Saved/ProbeTables.json."""
import unreal, json
from pathlib import Path
r = {}
for p in ('/Game/Data/DT_Axe', '/Game/Data/DT_Tree'):
    dt = unreal.load_asset(p)
    r[p] = dt.export_to_json_string() if hasattr(dt, 'export_to_json_string') else unreal.DataTableFunctionLibrary.export_data_table_to_json_string(dt)
for p in ('/Game/Meshes/Foliage/FT_Tree', '/Game/Meshes/Foliage/FT_TreeIron'):
    ft = unreal.load_asset(p)
    if not ft: r[p] = None; continue
    s = ft.get_editor_property('scale_x'); m = ft.get_editor_property('mesh')
    r[p] = {'mesh': m.get_path_name() if m else None, 'scale': [s.min, s.max]}
Path(unreal.Paths.project_saved_dir(), 'ProbeTables.json').write_text(json.dumps(r, indent=1))
