"""Editor or PIE tool (read-only): is Nanite really BUILT (cluster data), not only enabled in the settings? Writes Saved/NaniteState.json."""
import unreal, json
from pathlib import Path
r = {}
for p in ('/Game/Meshes/Foliage/SM_LeafBall', '/Game/Meshes/Details/SM_Rock_A', '/Game/Meshes/Trees/SM_Tree_Wood', '/Game/Meshes/Structures/Caves/SM_CaveNet_Volcano_West', '/Game/Meshes/Details/SM_Crystal_A', '/Engine/BasicShapes/Sphere'):
    m = unreal.load_asset(p); e = r[p.split('/')[-1]] = {'enabled': m.get_editor_property('nanite_settings').enabled, 'lod0': m.get_num_triangles(0)}
    for f in ('get_num_nanite_triangles', 'get_num_nanite_vertices', 'has_valid_nanite_data'):
        try: e[f] = getattr(m, f)()
        except Exception as x: e[f] = str(x)[:80]
    d = unreal.EditorAssetLibrary.find_asset_data(p); e['tags'] = {t: str(d.get_tag_value(t)) for t in ('NaniteTriangles', 'NaniteVertices', 'NaniteEnabled', 'NaniteFallbackPercent')}
r['api'] = [n for n in dir(unreal.StaticMeshEditorSubsystem) if 'nanite' in n.lower()]
Path(unreal.Paths.project_saved_dir(), 'NaniteState.json').write_text(json.dumps(r))
