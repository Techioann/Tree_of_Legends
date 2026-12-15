"""Editor tool: step-by-step foliage probe for the World Partition map (finds which call crashed BuildForestV2).
Writes Saved/ForestProbe.json after EVERY step (last written step = last call that returned)."""
import unreal, json, os
from pathlib import Path
out = Path(unreal.Paths.project_saved_dir()) / 'ForestProbe.json'
log = []
def step(name):
    log.append(name)
    with open(out, 'w') as f:
        f.write(json.dumps(log)); f.flush(); os.fsync(f.fileno())
step('start')
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
step('world')
ifas = unreal.GameplayStatics.get_all_actors_of_class(world, unreal.InstancedFoliageActor)
step('ifas=%d' % len(ifas))
hit = unreal.SystemLibrary.line_trace_single(world, unreal.Vector(30000, 30000, 150000), unreal.Vector(30000, 30000, -20000), unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, True, [], unreal.DrawDebugTrace.NONE, True)
z = hit.to_tuple()[4].z if hit else 0
step('trace z=%.0f' % z)
ft = unreal.load_asset('/Game/Meshes/Foliage/FT_Tree')
step('load FT_Tree %s' % (ft is not None))
s = ft.get_editor_property('scale_x')
step('scale %s %s' % (s.min, s.max))
tfs = [unreal.Transform(location=unreal.Vector(30000 + i * 800, 30000, z), rotation=unreal.Rotator(0, 0, 0), scale=unreal.Vector(0.5, 0.5, 0.5)) for i in range(10)]
step('transforms')
unreal.InstancedFoliageActor.add_instances(world, ft, tfs)
step('add_instances done')
ifas = unreal.GameplayStatics.get_all_actors_of_class(world, unreal.InstancedFoliageActor)
step('ifas after=%d' % len(ifas))
