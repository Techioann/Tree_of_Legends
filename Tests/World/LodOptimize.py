"""Editor tool (NOT PIE): continuous LOD (Nanite) for the meshes of L_World_V2 that had none.
    py "<project>/Tests/World/LodOptimize.py"
 - /Game/Meshes/Foliage/SM_LeafBall: copy of the engine sphere (same size) with Nanite, light fallback. Used by TOLCutSettings.LeafMesh (DefaultGame.ini).
 - cave interiors: Nanite with a 100 % fallback mesh, so the complex collision stays exact.
 - small props (crystals, mushrooms, crates, wood): Nanite. Sets the Nanite usage flag on their materials. Saves the assets.
Writes Saved/LodOptimize.json."""
import unreal, json, traceback
from pathlib import Path
E = unreal.EditorAssetLibrary; mel = unreal.MaterialEditingLibrary; sme = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem); r = {'err': [], 'meshes': {}, 'materials': {}}
try:
    assert unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world() is None, 'stop PIE first'
    LEAF = '/Game/Meshes/Foliage/SM_LeafBall'
    if not E.does_asset_exist(LEAF): E.duplicate_asset('/Engine/BasicShapes/Sphere', LEAF)
    jobs = [(LEAF, .2)] + [('/Game/Meshes/Details/' + n, 1.0) for n in ('SM_Crystal_A', 'SM_Mushroom_A', 'SM_Crate_W', 'SM_Beam_W', 'SM_Post_W', 'SM_Plank_W')]
    jobs += [(p.split('.')[0], 1.0) for p in E.list_assets('/Game/Meshes/Structures') if '/SM_CaveNet_' in p or '/SM_CaveIn_' in p]
    for p, keep in jobs:
        m = unreal.load_asset(p)
        if not m: r['err'].append('missing ' + p); continue
        before = [m.get_num_triangles(0), m.get_bounding_box().max.x]
        ns = m.get_editor_property('nanite_settings'); ns.enabled = True; ns.fallback_target = unreal.NaniteFallbackTarget.PERCENT_TRIANGLES; ns.fallback_percent_triangles = keep
        sme.set_nanite_settings(m, ns, True)   # set_editor_property only stores the flag, it does NOT build the Nanite data
        nt = m.get_num_nanite_triangles(); E.save_loaded_asset(m, False)
        if not nt: r['err'].append('no Nanite data: ' + m.get_name())
        r['meshes'][m.get_name()] = {'before': before, 'nanite_tris': nt, 'fallback_tris': m.get_num_triangles(0), 'max_x': m.get_bounding_box().max.x}
        if keep == 1.0 and m.get_num_triangles(0) != before[0]: r['err'].append('fallback of %s changed' % m.get_name())
    mats = ['/Game/Materials/MI_Leaves'] + ['/Game/Materials/M_LWorld_' + n for n in ('Rock', 'Wood', 'Crystal_Blue', 'Crystal_Amber', 'Crystal_Teal', 'Crystal_Violet')]
    for p in mats:
        b = unreal.load_asset(p).get_base_material(); ok = mel.has_material_usage(b, unreal.MaterialUsage.MATUSAGE_NANITE)
        if not ok: mel.set_material_usage(b, unreal.MaterialUsage.MATUSAGE_NANITE); mel.recompile_material(b); E.save_loaded_asset(b, False)
        r['materials'][p] = [b.get_path_name(), 'had flag' if ok else 'flag added', str(b.get_editor_property('two_sided')), str(b.get_blend_mode())]
    r['ok'] = not r['err']
except Exception: r['error'] = traceback.format_exc()
Path(unreal.Paths.project_saved_dir(), 'LodOptimize.json').write_text(json.dumps(r))
