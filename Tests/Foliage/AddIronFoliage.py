"""Editor tool (NOT PIE): adds Iron Tree foliage to the open map, among the existing Wood trees (FT_Tree).
Run from the editor Cmd box with the World map open and PIE stopped:
    py "<project>/Tests/Foliage/AddIronFoliage.py" probe            - only report (meshes, existing trees, area)
    py "<project>/Tests/Foliage/AddIronFoliage.py" apply [count]    - create FT_TreeIron if missing and place trees
count = how many Iron trees (default: 10% of the Wood trees). Placement: random spots inside the area the Wood trees
cover, on the landscape (trace down), slope <= 30 deg, >= 4 m from any tree and >= 8 m from other Iron trees, random
yaw, scale chosen so an Iron tree is about as tall as an average Wood tree. Seeded (same result every run).
Does not save: save from the editor (File > Save All) after checking. Writes Saved/AddIronFoliage.json."""
import unreal, sys, json, math, random
from pathlib import Path

args = sys.argv[1:]
mode = args[0] if args else 'probe'
out = Path(unreal.Paths.project_saved_dir()) / 'AddIronFoliage.json'
FT_WOOD = '/Game/Meshes/Foliage/FT_Tree'
FT_IRON_DIR, FT_IRON_NAME = '/Game/Meshes/Foliage', 'FT_TreeIron'
IRON_MESH = '/Game/Meshes/Trees/SM_Tree_Iron'
MIN_TREE_GAP, MIN_IRON_GAP, MAX_SLOPE = 400.0, 800.0, 30.0
r = {'mode': mode}

world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
ft_wood = unreal.load_asset(FT_WOOD)
wood_mesh = ft_wood.get_editor_property('mesh')
iron_mesh = unreal.load_asset(IRON_MESH)


def height(mesh):
    b = mesh.get_bounding_box()
    return b.max.z - b.min.z


r['wood_mesh'] = wood_mesh.get_path_name()
r['wood_height_cm'] = round(height(wood_mesh), 1)
r['iron_height_cm'] = round(height(iron_mesh), 1)

# Existing foliage instances per foliage type (all foliage actors of the loaded map).
ifas = unreal.GameplayStatics.get_all_actors_of_class(world, unreal.InstancedFoliageActor)
trees = []  # (x, y, z, scale, type)
for ifa in ifas:
    for comp in ifa.get_components_by_class(unreal.InstancedStaticMeshComponent):
        mesh = comp.static_mesh
        name = mesh.get_name() if mesh else '?'
        for i in range(comp.get_instance_count()):
            tf = comp.get_instance_transform(i, True)
            trees.append((tf.translation.x, tf.translation.y, tf.translation.z, tf.scale3d.z, name))
r['foliage_actors'] = len(ifas)
counts = {}
for t in trees:
    counts[t[4]] = counts.get(t[4], 0) + 1
r['instances_by_mesh'] = counts
wood = [t for t in trees if t[4] == wood_mesh.get_name()]
r['iron_sample'] = [[round(v) for v in t[:3]] + [round(t[3], 2)] for t in trees if t[4] == iron_mesh.get_name()][:5]
r['wood_count'] = len(wood)
if wood:
    xs, ys = [t[0] for t in wood], [t[1] for t in wood]
    r['area'] = [round(min(xs)), round(min(ys)), round(max(xs)), round(max(ys))]
    r['wood_scale_avg'] = round(sum(t[3] for t in wood) / len(wood), 3)

if mode == 'apply':
    assert wood, 'no Wood foliage trees on this map'
    count = int(args[1]) if len(args) > 1 else max(1, round(len(wood) * .1))
    # Foliage type: a copy of FT_Tree (same collision, culling, painting settings) with the Iron mesh.
    path = FT_IRON_DIR + '/' + FT_IRON_NAME
    ft_iron = unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
    if not ft_iron:
        ft_iron = unreal.AssetToolsHelpers.get_asset_tools().duplicate_asset(FT_IRON_NAME, FT_IRON_DIR, ft_wood)
        r['created'] = path
    ft_iron.set_editor_property('mesh', iron_mesh)
    # Same drawn height as an average Wood tree.
    k = height(wood_mesh) / max(1.0, height(iron_mesh))
    lo, hi = .8 * r['wood_scale_avg'] * k, 1.2 * r['wood_scale_avg'] * k
    for prop in ('scale_x', 'scale_y', 'scale_z'):
        ft_iron.set_editor_property(prop, unreal.FloatInterval(lo, hi))
    unreal.EditorAssetLibrary.save_loaded_asset(ft_iron)
    r['iron_scale'] = [round(lo, 3), round(hi, 3)]

    rng = random.Random(1234)
    x0, y0, x1, y1 = r['area']
    taken = [(t[0], t[1]) for t in trees]
    placed, tries = [], 0
    while len(placed) < count and tries < count * 400:
        tries += 1
        x, y = rng.uniform(x0, x1), rng.uniform(y0, y1)
        if any((x - a) ** 2 + (y - b) ** 2 < MIN_TREE_GAP ** 2 for a, b in taken):
            continue
        if any((x - a) ** 2 + (y - b) ** 2 < MIN_IRON_GAP ** 2 for a, b, *_ in placed):
            continue
        hit = unreal.SystemLibrary.line_trace_single(world, unreal.Vector(x, y, 200000), unreal.Vector(x, y, -200000),
                                                     unreal.TraceTypeQuery.ECC_VISIBILITY, False, [], unreal.DrawDebugTrace.NONE)
        if not hit:
            continue
        parts = unreal.get_default_object(unreal.GameplayStatics).call_method('BreakHitResult', (hit,))
        loc, normal, actor = parts[4], parts[7], parts[9]
        if not actor or not isinstance(actor, unreal.LandscapeProxy):
            continue  # only on the ground, not on rocks / buildings / other trees
        if math.degrees(math.acos(max(-1.0, min(1.0, normal.z)))) > MAX_SLOPE:
            continue
        placed.append((loc.x, loc.y, loc.z, rng.uniform(0, 360), rng.uniform(lo, hi)))
    transforms = [unreal.Transform(location=unreal.Vector(x, y, z), rotation=unreal.Rotator(roll=0, pitch=0, yaw=yaw),
                                   scale=unreal.Vector(s, s, s)) for x, y, z, yaw, s in placed]
    unreal.InstancedFoliageActor.add_instances(world, ft_iron, transforms)
    r['requested'] = count
    r['placed'] = len(placed)
    r['tries'] = tries
    r['positions'] = [[round(p[0]), round(p[1]), round(p[2])] for p in placed]

out.write_text(json.dumps(r, indent=1, default=str))
unreal.log('AddIronFoliage %s: %s' % (mode, json.dumps({k: v for k, v in r.items() if k != 'positions'}, default=str)))
