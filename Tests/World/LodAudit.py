"""Editor or PIE tool (read-only): render cost audit of the open map. Per static mesh: triangles of every LOD, screen sizes, Nanite, instances, cull distance,
shadow; lights; renderer cvars. Writes Saved/LodAudit.json."""
import unreal, json
from pathlib import Path
ues = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem); world = ues.get_game_world() or ues.get_editor_world(); sme = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
M = {}; L = {}; r = {'pie': ues.get_game_world() is not None}
for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor):
    for c in a.get_components_by_class(unreal.StaticMeshComponent):
        m = c.static_mesh
        if not m or not c.is_visible(): continue
        p = m.get_path_name(); ism = isinstance(c, unreal.InstancedStaticMeshComponent); e = M.get(p)
        if e is None:
            ns = m.get_editor_property('nanite_settings'); mats = [c.get_material(i) for i in range(c.get_num_materials())]
            e = M[p] = {'lods': [m.get_num_triangles(i) for i in range(m.get_num_lods())], 'nanite': ns.enabled, 'inst': 0, 'comps': 0, 'cull': set(), 'shadow': set(), 'mats': len(mats), 'blend': sorted({str(x.get_blend_mode()) for x in mats if x}) if mats else [], 'cls': c.get_class().get_name()}
            try: e['screen'] = [round(v, 3) for v in sme.get_lod_screen_sizes(m)]
            except Exception as x: e['screen'] = str(x)[:60]
        e['comps'] += 1; e['inst'] += c.get_instance_count() if ism else 1; e['shadow'].add(bool(c.get_editor_property('cast_shadow')))
        e['cull'].add('%d-%d' % (c.get_editor_property('instance_start_cull_distance'), c.get_editor_property('instance_end_cull_distance')) if ism else '%d' % c.get_editor_property('ld_max_draw_distance'))
    for c in a.get_components_by_class(unreal.LightComponent):
        k = '%s shadow=%s draw=%d' % (c.get_class().get_name(), c.get_editor_property('cast_shadows'), c.get_editor_property('max_draw_distance') if isinstance(c, unreal.PointLightComponent) else 0); L[k] = L.get(k, 0) + 1
for e in M.values(): e['cull'] = sorted(e['cull']); e['shadow'] = sorted(e['shadow'])
r['meshes'] = M; r['lights'] = L; S = unreal.SystemLibrary
r['cvars'] = {k: S.get_console_variable_string_value(k) for k in ('r.Nanite', 'r.Nanite.ProjectEnabled', 'r.Shadow.Virtual.Enable', 'r.DynamicGlobalIlluminationMethod', 'r.ReflectionMethod', 'r.ScreenPercentage', 'sg.ShadowQuality', 'sg.ViewDistanceQuality', 'sg.GlobalIlluminationQuality', 'r.ForceLOD', 'r.StaticMeshLODDistanceScale', 'foliage.LODDistanceScale', 't.MaxFPS', 'r.VSync', 'r.AntiAliasingMethod')}
Path(unreal.Paths.project_saved_dir(), 'LodAudit.json').write_text(json.dumps(r))
