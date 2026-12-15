"""Editor tool: lists Python API names for World Partition loading. Writes Saved/ProbeWPApi.json."""
import unreal, json
from pathlib import Path
r = {'names': sorted(n for n in dir(unreal) if 'WorldPartition' in n or 'LoaderAdapter' in n or 'LocationVolume' in n)}
r['lib'] = [n for n in dir(unreal.WorldPartitionBlueprintLibrary) if not n.startswith('_')]
Path(unreal.Paths.project_saved_dir(), 'ProbeWPApi.json').write_text(json.dumps(r, indent=1))
