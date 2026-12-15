"""Editor tool: duplicates /MeshPartition/DataAssets/MPD_Default to /Game/Maps/World/MPD_LWorldV2, sets its Material
(arg1, default /Game/Materials/M_LWorld_TerrainV2) and assigns it to the MeshPartition actor of the open level. Writes Saved/SetupMegaMesh.json."""
import unreal, json, sys
from pathlib import Path
r = {}
MAT = sys.argv[1] if len(sys.argv) > 1 else '/Game/Materials/M_LWorld_TerrainV2'
DST = '/Game/Maps/World/MPD_LWorldV2'
eal = unreal.EditorAssetLibrary
if not eal.does_asset_exist(DST):
    r['dup'] = str(eal.duplicate_asset('/MeshPartition/DataAssets/MPD_Default', DST))
d = unreal.load_asset(DST)
mat = unreal.load_asset(MAT)
try:
    d.set_editor_property('material', mat)
    r['mat_set'] = str(d.get_editor_property('material'))
except Exception as e:
    r['mat_err'] = str(e)
r['saved'] = eal.save_asset(DST)
for a in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors():
    if a.get_class().get_name() == 'MeshPartition':
        try:
            a.set_editor_property('mega_mesh_definition', d)
            r['assigned'] = a.get_mesh_partition_definition().get_path_name()
        except Exception as e:
            r['assign_err'] = str(e)
Path(unreal.Paths.project_saved_dir(), 'SetupMegaMesh.json').write_text(json.dumps(r, indent=1))
