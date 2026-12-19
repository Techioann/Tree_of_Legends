"""Editor tool (NOT PIE): map details for L_World_V2 from Tests/World/GenDetails.js output.
    py "<project>/Tests/World/BuildDetails.py" meshes        materials M_LWorld_Wood / M_LWorld_Bush, imports Saved/World/Details/*.obj
                                                           to /Game/Meshes/Details with collision (rocks K-DOP26, wood boxes, bushes none); saves assets
    py "<project>/Tests/World/BuildDetails.py" place [test]   HISM chunk actors (folder World/Details, label Details_<cx>_<cy>, 500 m cells);
                                                           skips rocks/bushes that would stand in a forest tree; test = first chunk only. Does not save.
No Foliage API (crashed this World Partition map) and no terrain modifiers (no Build Mesh Partition needed). Writes Saved/BuildDetails_<phase>.json."""
import unreal, json, math, sys
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir())
phase = sys.argv[1] if len(sys.argv) > 1 else 'meshes'
TEST = 'test' in sys.argv[2:]
r = {'phase': phase, 'err': []}
DST = '/Game/Meshes/Details'
FOLDER = 'World/Details'
CHUNK = 50000.0
MAT = {'Rock': '/Game/Materials/M_LWorld_Rock', 'Bush': '/Game/Materials/M_LWorld_Bush'}

def make_material(name, c1, c2, rough, noise_scale):
    full = '/Game/Materials/' + name
    mel = unreal.MaterialEditingLibrary
    if unreal.EditorAssetLibrary.does_asset_exist(full):   # recolour the existing one (meshes keep their reference)
        mat = unreal.load_asset(full)
        lp = mel.get_material_property_input_node(mat, unreal.MaterialProperty.MP_BASE_COLOR)
        ins = mel.get_inputs_for_material_expression(mat, lp) if lp else []
        for e, c in zip(ins[:2], (c1, c2)):
            if isinstance(e, unreal.MaterialExpressionConstant3Vector): e.set_editor_property('constant', unreal.LinearColor(c[0], c[1], c[2], 1))
        mel.recompile_material(mat); unreal.EditorAssetLibrary.save_asset(full)
        return mat
    mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, '/Game/Materials', unreal.Material, unreal.MaterialFactoryNew())
    def col(rgb, x, y):
        e = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, x, y); e.set_editor_property('constant', unreal.LinearColor(rgb[0], rgb[1], rgb[2], 1)); return e
    noi = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, -600, 200)
    noi.set_editor_property('scale', noise_scale); noi.set_editor_property('levels', 3); noi.set_editor_property('output_min', 0.0)
    mel.connect_material_expressions(mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -800, 200), '', noi, 'Position')
    sat = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -400, 200); mel.connect_material_expressions(noi, '', sat, '')
    lp = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -200, 0)
    mel.connect_material_expressions(col(c1, -400, -100), '', lp, 'A'); mel.connect_material_expressions(col(c2, -400, 50), '', lp, 'B'); mel.connect_material_expressions(sat, '', lp, 'Alpha')
    mel.connect_material_property(lp, '', unreal.MaterialProperty.MP_BASE_COLOR)
    rc = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -200, 300); rc.set_editor_property('r', rough)
    mel.connect_material_property(rc, '', unreal.MaterialProperty.MP_ROUGHNESS)
    mel.recompile_material(mat); unreal.EditorAssetLibrary.save_asset(full)
    return mat

pts = json.loads((saved / 'World' / 'Details_points.json').read_text())
try:
    if phase == 'meshes':
        wood = make_material('M_LWorld_Wood', (0.055, 0.028, 0.012), (0.095, 0.05, 0.022), 0.85, 0.02)
        bushm = make_material('M_LWorld_Bush', (0.025, 0.07, 0.012), (0.06, 0.11, 0.02), 0.9, 0.0015)
        rockm = unreal.load_asset(MAT['Rock'])
        sme = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
        tasks = []
        for name in pts['meshes']:
            t = unreal.AssetImportTask(); t.set_editor_property('filename', str(saved / 'World' / 'Details' / (name + '.obj')))
            t.set_editor_property('destination_path', DST); t.set_editor_property('destination_name', name)
            t.set_editor_property('automated', True); t.set_editor_property('save', False); t.set_editor_property('replace_existing', True)
            tasks.append(t)
        unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
        r['meshes'] = {}
        for name in pts['meshes']:
            m = unreal.load_asset(DST + '/' + name)
            if not m: r['err'].append('import failed ' + name); continue
            mat = rockm if 'Rock' in name else bushm if 'Bush' in name else wood
            for i in range(max(1, m.get_num_sections(0))): m.set_material(i, mat)
            sme.remove_collisions(m)
            if 'Rock' in name: sme.add_simple_collisions(m, unreal.ScriptCollisionShapeType.NDOP26)
            elif 'Bush' not in name: sme.add_simple_collisions(m, unreal.ScriptCollisionShapeType.BOX)
            bs = m.get_editor_property('body_setup')
            if bs: bs.set_editor_property('collision_trace_flag', unreal.CollisionTraceFlag.CTF_USE_SIMPLE_AS_COMPLEX)
            ns = m.get_editor_property('nanite_settings'); ns.enabled = ('Rock' in name or 'Bush' in name); m.set_editor_property('nanite_settings', ns)
            unreal.EditorAssetLibrary.save_loaded_asset(m, False)
            b = m.get_bounding_box(); ag = bs.get_editor_property('agg_geom') if bs else None
            r['meshes'][name] = {'size_cm': [round(b.max.x - b.min.x), round(b.max.y - b.min.y), round(b.max.z - b.min.z)], 'min_z': round(b.min.z),
                                 'simple': sum(len(ag.get_editor_property(k)) for k in ('box_elems', 'sphere_elems', 'sphyl_elems', 'convex_elems')) if ag else None,
                                 'mat': mat.get_name() if mat else None, 'nanite': ns.enabled}
    elif phase == 'place':
        eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
        sds = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
        actors = eas.get_all_level_actors()
        r['deleted'] = 0
        for a in actors:
            if str(a.get_folder_path()) == FOLDER: a.destroy_actor(); r['deleted'] += 1
        # forest trunks (world XY, 5 m grid) - keep rocks and bushes out of the trees
        grid = {}
        for a in actors:
            if str(a.get_folder_path()) != 'World/Forest': continue
            for c in a.get_components_by_class(unreal.InstancedStaticMeshComponent):
                for i in range(c.get_instance_count()):
                    p = c.get_instance_transform(i, True).translation
                    grid.setdefault((int(p.x // 500), int(p.y // 500)), []).append((p.x, p.y))
        r['forest_trees'] = sum(len(v) for v in grid.values())
        def near_tree(x, y, d):
            gx, gy = int(x // 500), int(y // 500)
            for ix in (gx - 1, gx, gx + 1):
                for iy in (gy - 1, gy, gy + 1):
                    for tx, ty in grid.get((ix, iy), ()):
                        if (tx - x) ** 2 + (ty - y) ** 2 < d * d: return True
            return False
        def add_component(actor, cls):
            handles = sds.k2_gather_subobject_data_for_instance(actor)
            p = unreal.AddNewSubobjectParams(parent_handle=handles[0], new_class=cls, blueprint_context=None)
            h, fail = sds.add_new_subobject(p)
            if not fail.is_empty(): r['err'].append('add_component: ' + str(fail))
            return unreal.SubobjectDataBlueprintFunctionLibrary.get_object(unreal.SubobjectDataBlueprintFunctionLibrary.get_data(h))
        chunks = {}; skipped = 0
        for ii, it in enumerate(pts['items']):
            name = it['mesh']; scree = it.get('tag') == 'scree'
            clear = 0 if name in ('SM_Plank_W', 'SM_Beam_W', 'SM_Post_W') else (90 if scree else 140 if 'Bush' in name else 220)
            for tf in it['tf']:
                x, y, z, yaw, nx, ny, nz, sx, sy, sz = tf
                if clear and near_tree(x, y, clear + 60 * max(sx, sy)): skipped += 1; continue
                n = unreal.Vector(nx, ny, nz)
                fwd = unreal.Vector(math.cos(math.radians(yaw)), math.sin(math.radians(yaw)), 0)
                rot = unreal.MathLibrary.make_rot_from_zx(n, fwd) if abs(nz) < 0.9999 else unreal.Rotator(roll=0, pitch=0, yaw=yaw)
                t = unreal.Transform(location=unreal.Vector(x, y, z), rotation=rot, scale=unreal.Vector(sx, sy, sz))
                chunks.setdefault((math.floor(x / CHUNK), math.floor(y / CHUNK)), {}).setdefault(ii, []).append(t)
        r['skipped_in_forest'] = skipped
        keys = sorted(chunks)
        if TEST: keys = keys[:1]
        placed = 0; per = {}
        for k in keys:
            zs = [t.translation.z for lst in chunks[k].values() for t in lst]
            act = eas.spawn_actor_from_class(unreal.Actor, unreal.Vector((k[0] + .5) * CHUNK, (k[1] + .5) * CHUNK, min(zs)), unreal.Rotator(0, 0, 0))
            act.set_actor_label('Details_%d_%d' % k); act.set_folder_path(FOLDER)
            act.root_component.set_mobility(unreal.ComponentMobility.STATIC)   # else Static HISMs lose their attachment on map load
            for ii, lst in chunks[k].items():
                it = pts['items'][ii]
                mesh = unreal.load_asset(DST + '/' + it['mesh'])
                if not mesh: r['err'].append('missing mesh ' + it['mesh']); continue
                c = add_component(act, unreal.HierarchicalInstancedStaticMeshComponent)
                if c is None: r['err'].append('no component %s' % str(k)); continue
                c.set_mobility(unreal.ComponentMobility.STATIC)
                c.set_static_mesh(mesh)
                c.set_cull_distances(it['cull'][0], it['cull'][1])
                if it['col']: c.set_collision_profile_name('BlockAll')
                else: c.set_collision_profile_name('NoCollision'); c.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
                c.set_editor_property('cast_shadow', it['mesh'] not in ('SM_Rock_As',) and not (it.get('tag') == 'scree'))
                c.add_instances(lst, False, True)
                placed += c.get_instance_count(); per[it['mesh'] + ('(scree)' if it.get('tag') else '')] = per.get(it['mesh'] + ('(scree)' if it.get('tag') else ''), 0) + c.get_instance_count()
        r['chunks'] = len(keys); r['placed'] = placed; r['per_mesh'] = per
    r['ok'] = not r['err']
except Exception:
    import traceback; r['error'] = traceback.format_exc()
(saved / ('BuildDetails_%s.json' % phase)).write_text(json.dumps(r, indent=1))
