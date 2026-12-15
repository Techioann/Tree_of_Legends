"""Editor tool (NOT PIE): read-only probe for building L_World. Run from the editor Cmd box:
    py "<project>/Tests/World/ProbeWorld.py"
Writes Saved/ProbeWorld.json (current level, World Partition, Landscape/Water API names, actors of World.umap-like
types in the open level, relevant assets in Content)."""
import unreal, json
from pathlib import Path

out = Path(unreal.Paths.project_saved_dir()) / 'ProbeWorld.json'
r = {}
ues = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
world = ues.get_editor_world()
r['world'] = world.get_path_name()
try:
    r['world_partition'] = bool(world.get_world_partition()) if hasattr(world, 'get_world_partition') else 'n/a'
except Exception as e:
    r['world_partition'] = 'err ' + str(e)
r['api'] = sorted(n for n in dir(unreal) if any(k in n for k in ('Landscape', 'WaterBody', 'WaterZone', 'VolumetricCloud', 'SkyAtmosphere', 'SkyLight', 'ExponentialHeightFog', 'TOLTimeOfDay')))
r['actors'] = {}
for a in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors():
    c = a.get_class().get_name()
    r['actors'][c] = r['actors'].get(c, 0) + 1
reg = unreal.AssetRegistryHelpers.get_asset_registry()
def find(path_prefix, classes=None):
    res = []
    for ad in reg.get_assets_by_path(path_prefix, recursive=True):
        res.append(str(ad.package_name) + ' [' + str(ad.asset_class_path.asset_name) + ']')
    return res
r['maps'] = find('/Game/Maps')
r['meshes'] = find('/Game/Meshes')[:200]
r['bp'] = find('/Game/Blueprints')[:200]
r['materials'] = find('/Game/Materials')[:100]
out.write_text(json.dumps(r, indent=1))
unreal.log('ProbeWorld written ' + str(out))
