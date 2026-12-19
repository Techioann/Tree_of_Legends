"""Editor tool (NOT PIE): builds the branching caves of L_World_V2 from GenCaveNet.js + GenCaveDetails.js output. Run the phases in this order:
    meshes     import interiors (complex collision, no Nanite), mouth cutters, stalagmites/crystals/mushrooms; crystal materials
    place      remove the old Cave_Volcano; one Boolean Trim modifier per mouth; interiors, lava/water discs, lights; repair swapped (blue) light colours
    details    one HISM actor per cave (folder World/Caves/Details, Static root); clears trees/rocks/bushes that stand in the new entrances
Idempotent. Nothing but the assets is saved (run SaveAll.py). After 'place': Build > Build Mesh Partition. Writes Saved/BuildCaveNet_<phase>.json."""
import unreal, json, math, sys, traceback
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir()); D = saved / 'World' / 'CaveNet'; phase = sys.argv[1]
r = {'phase': phase, 'err': []}; net = json.loads((D / 'CaveNet.json').read_text())
SD, DD, FOLDER = '/Game/Meshes/Structures/Caves', '/Game/Meshes/Details', 'World/Caves/Net'
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem); sds = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
load = unreal.load_asset; V = unreal.Vector; STATIC = unreal.ComponentMobility.STATIC
def add_component(actor, cls):
    p = unreal.AddNewSubobjectParams(parent_handle=sds.k2_gather_subobject_data_for_instance(actor)[0], new_class=cls, blueprint_context=None)
    h, fail = sds.add_new_subobject(p)
    if not fail.is_empty(): r['err'].append('add_component: ' + str(fail))
    L = unreal.SubobjectDataBlueprintFunctionLibrary; return L.get_object(L.get_data(h))
def import_obj(names, dst):
    T = []
    for n in names:
        t = unreal.AssetImportTask()
        for k, v in (('filename', str(D / (n + '.obj'))), ('destination_path', dst), ('destination_name', n), ('automated', True), ('save', False), ('replace_existing', True)): t.set_editor_property(k, v)
        T.append(t)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(T)
def glow(name, c, e):
    full = '/Game/Materials/' + name
    mel = unreal.MaterialEditingLibrary
    if unreal.EditorAssetLibrary.does_asset_exist(full):   # only retune the glow
        m = load(full)
        if 'Lava' in name: mel.get_material_property_input_node(m, unreal.MaterialProperty.MP_BASE_COLOR).set_editor_property('constant', unreal.LinearColor(0.02, 0.004, 0.001, 1)); mel.get_material_property_input_node(m, unreal.MaterialProperty.MP_ROUGHNESS).set_editor_property('r', 1.0)
        x = mel.get_material_property_input_node(m, unreal.MaterialProperty.MP_EMISSIVE_COLOR); x.set_editor_property('constant', unreal.LinearColor(c[0] * e, c[1] * e, c[2] * e, 1)); mel.recompile_material(m); unreal.EditorAssetLibrary.save_asset(full); return m
    m = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, '/Game/Materials', unreal.Material, unreal.MaterialFactoryNew())
    for k, (f, pr) in enumerate(((0.6, unreal.MaterialProperty.MP_BASE_COLOR), (e, unreal.MaterialProperty.MP_EMISSIVE_COLOR))):
        x = mel.create_material_expression(m, unreal.MaterialExpressionConstant3Vector, -300, k * 200); x.set_editor_property('constant', unreal.LinearColor(c[0] * f, c[1] * f, c[2] * f, 1)); mel.connect_material_property(x, '', pr)
    x = mel.create_material_expression(m, unreal.MaterialExpressionConstant, -300, 400); x.set_editor_property('r', 0.2); mel.connect_material_property(x, '', unreal.MaterialProperty.MP_ROUGHNESS)
    mel.set_material_usage(m, unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES); mel.recompile_material(m); unreal.EditorAssetLibrary.save_asset(full); return m
def glows():
    for n, c, e in (('Crystal_Blue', (0.04, 0.35, 1.0), 0.6), ('Crystal_Amber', (1.0, 0.25, 0.02), 0.6), ('Crystal_Teal', (0.03, 0.8, 0.5), 0.4), ('Crystal_Violet', (0.4, 0.06, 1.0), 0.6), ('LavaCave', (1.0, 0.085, 0.003), 0.45)): glow('M_LWorld_' + n, c, e)
def spawn(cls, label, loc, yaw=0.0, folder=FOLDER):
    a = eas.spawn_actor_from_class(cls, loc, unreal.Rotator(roll=0, pitch=0, yaw=yaw)); a.set_actor_label(label); a.set_folder_path(folder); return a
TONE = {'lava': (255, 110, 35), 'tunnel_lava': (255, 150, 80), 'crystal': (90, 170, 255), 'pool': (70, 230, 200), 'water': (70, 230, 200), 'warm': (255, 190, 120), 'mine': (255, 180, 100)}
try:
    assert unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world() is None, 'stop PIE first'
    rock = load('/Game/Materials/M_LWorld_Rock')
    if phase == 'glow': glows()   # only retune the emissive materials
    elif phase == 'meshes':
        inner = ['SM_CaveNet_' + s['name'] for s in net['systems']]; cut = ['SM_CaveMouth_' + m['name'] for s in net['systems'] for m in s['mouths']]; deco = ['SM_Stalag_A', 'SM_Stalag_B', 'SM_Crystal_A', 'SM_Mushroom_A']
        glows(); import_obj(inner + cut, SD); import_obj(deco, DD)
        sme = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem); r['meshes'] = {}
        for n in inner + cut + deco:
            m = load((DD if n in deco else SD) + '/' + n)
            if not m: r['err'].append('import failed ' + n); continue
            m.set_material(0, rock); ns = m.get_editor_property('nanite_settings'); ns.enabled = n in deco and 'Stalag' in n; m.set_editor_property('nanite_settings', ns)
            sme.remove_collisions(m)
            if n in deco: sme.add_simple_collisions(m, unreal.ScriptCollisionShapeType.NDOP18)
            m.get_editor_property('body_setup').set_editor_property('collision_trace_flag', unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE if n in inner else unreal.CollisionTraceFlag.CTF_USE_SIMPLE_AS_COMPLEX)
            unreal.EditorAssetLibrary.save_loaded_asset(m, False); b = m.get_bounding_box(); r['meshes'][n] = [m.get_num_triangles(0), [round(b.min.x), round(b.min.y), round(b.min.z), round(b.max.x), round(b.max.y), round(b.max.z)]]
    elif phase == 'place':
        acts = eas.get_all_level_actors(); mp = [a for a in acts if a.get_class().get_name() == 'MeshPartition'][0]; r['removed'] = []; r['relit'] = 0
        for a in acts:
            f, l = str(a.get_folder_path()), a.get_actor_label()
            if f == FOLDER or (f == 'World/Caves' and l.startswith('Cave_Volcano')): r['removed'].append(l); eas.destroy_actor(a); continue
            if f == 'World/Caves' and isinstance(a, unreal.PointLight):   # unreal.Color(...) is positional B,G,R: these warm lights were blue
                c = a.point_light_component; k = c.get_editor_property('light_color')
                if k.b > k.r: c.set_editor_property('light_color', unreal.Color(r=k.b, g=k.g, b=k.r, a=255)); r['relit'] += 1
        cyl = load('/Engine/BasicShapes/Cylinder'); r['mouths'] = 0; r['lights'] = 0
        for s in net['systems']:
            for m in s['mouths']:
                a = spawn(unreal.ModifierActor, m['name'], V(*m['loc'])); c = add_component(a, unreal.BooleanModifier)
                c.set_editor_property('mesh_source_mode', unreal.ModifierMeshSourceMode.STATIC_MESH); c.bp_set_static_mesh(load(SD + '/SM_CaveMouth_' + m['name']))
                c.set_editor_property('boolean_op', unreal.BooleanOperation.TRIM)   # hole only: SUBTRACT also adds the cutter walls + its end cap (blocks the tunnel)
                c.set_editor_property('simplify_along_new_edges', False)   # simplified rims leave gaps to the interior mesh
                c.set_editor_property('tool_mesh_embedding', unreal.BooleanToolMeshEmbedding.INTERSECTING); c.bp_set_affected_mega_mesh(mp); r['mouths'] += 1
            a = spawn(unreal.StaticMeshActor, 'Cave_%s_Interior' % s['name'], V(*s['origin'])); c = a.static_mesh_component
            c.set_static_mesh(load(SD + '/SM_CaveNet_' + s['name'])); c.set_mobility(STATIC); c.set_collision_profile_name('BlockAll')
            for d in s['discs']:
                a = spawn(unreal.StaticMeshActor, 'Cave_%s_%s' % (s['name'], d['kind']), V(*d['at'])); c = a.static_mesh_component; c.set_static_mesh(cyl); c.set_material(0, load('/Game/Materials/M_LWorld_' + ('LavaCave' if d['kind'] == 'lava' else 'Water')))
                a.set_actor_scale3d(V(d['r'] / 50, d['r'] / 50, 0.04)); c.set_mobility(STATIC); c.set_collision_profile_name('NoCollision')
            for i, (x, y, z, k) in enumerate(s['lights']):
                a = spawn(unreal.PointLight, 'Cave_%s_Light%d' % (s['name'], i), V(x, y, z)); c = a.point_light_component; big = k != 'tunnel' and k != 'room'
                col = TONE[k] if k in TONE else TONE['tunnel_lava'] if s['tone'] == 'lava' else TONE[s['tone']]
                for p, v in (('mobility', unreal.ComponentMobility.MOVABLE), ('intensity', 2200.0 if big else 220.0), ('light_color', unreal.Color(r=col[0], g=col[1], b=col[2], a=255)), ('attenuation_radius', 5000.0 if big else 2200.0), ('cast_shadows', False), ('max_draw_distance', 30000.0), ('max_distance_fade_range', 5000.0)): c.set_editor_property(p, v)
                r['lights'] += 1
        # list used by WorldV2PIE.py / CaveInteriorTrace.py
        p = saved / 'BuildCavesV2.json'; j = json.loads(p.read_text()); new = [{'name': m['name'], 'loc': m['loc'], 'yaw': m['yaw'], 'comp': 'BooleanModifier', 'net': s['name']} for s in net['systems'] for m in s['mouths']]
        j['caves'] = [c for c in j['caves'] if c['name'] != 'Cave_Volcano' and 'net' not in c] + new; p.write_text(json.dumps(j, indent=1))
    elif phase == 'details':
        F2 = 'World/Caves/Details'; pts = json.loads((D / 'CaveDetails_points.json').read_text()); acts = eas.get_all_level_actors(); r['placed'] = {}; r['cleared'] = {}
        for a in acts:
            if str(a.get_folder_path()) == F2: eas.destroy_actor(a)
        for cv in pts['caves']:
            p0 = cv['items'][0]['tf'][0]; act = spawn(unreal.Actor, 'CaveDetails_' + cv['name'], V(*p0[:3]), 0, F2); act.root_component.set_mobility(STATIC); n = 0
            for it in cv['items']:
                c = add_component(act, unreal.HierarchicalInstancedStaticMeshComponent); c.set_mobility(STATIC); c.set_static_mesh(load(DD + '/' + it['mesh'])); c.set_material(0, load('/Game/Materials/M_LWorld_' + it['mat']))
                c.set_cull_distances(9000, 14000); c.set_editor_property('cast_shadow', False); c.set_collision_profile_name('BlockAll' if it['col'] else 'NoCollision'); L = []
                for x, y, z, yaw, nx, ny, nz, sx, sy, sz in it['tf']:
                    w = math.radians(yaw); f = V(math.cos(w), math.sin(w), 0)
                    if nz > .9999: rot = unreal.Rotator(roll=0, pitch=0, yaw=yaw)
                    else: rot = unreal.MathLibrary.make_rot_from_zx(V(nx, ny, nz), f if abs(nx * f.x + ny * f.y) < .9 else V(-f.y, f.x, .2))
                    L.append(unreal.Transform(location=V(x, y, z), rotation=rot, scale=V(sx, sy, sz)))
                c.add_instances(L, False, True); n += c.get_instance_count()
            r['placed'][cv['name']] = n
        ms = [(m['loc'], math.cos(math.radians(m['yaw'])), math.sin(math.radians(m['yaw']))) for s in net['systems'] for m in s['mouths']]
        for a in acts:
            if str(a.get_folder_path()) not in ('World/Forest', 'World/Details'): continue
            for c in a.get_components_by_class(unreal.InstancedStaticMeshComponent):
                kill = []
                if not c.static_mesh or c.component_has_tag('TOLLeaf') or c.get_attach_parent() is None: continue
                for i in range(c.get_instance_count()):
                    p = c.get_instance_transform(i, True).translation
                    for (x, y, z), ux, uy in ms:
                        dx, dy = p.x - x, p.y - y
                        if abs(dx) < 4000 and abs(dy) < 4000 and -2600 < dx * ux + dy * uy < 1300 and abs(dy * ux - dx * uy) < 900: kill.append(i); break
                if kill: a.modify(); c.modify(); c.remove_instances(kill); k = c.static_mesh.get_name(); r['cleared'][k] = r['cleared'].get(k, 0) + len(kill)
    r['ok'] = not r['err']
except Exception: r['error'] = traceback.format_exc()
(saved / ('BuildCaveNet_%s.json' % phase)).write_text(json.dumps(r))
