"""Editor tool: lists Landscape-related Python API (methods of Landscape/LandscapeProxy, helper classes). Writes Saved/ProbeLandscapeApi.json."""
import unreal, json
from pathlib import Path
r = {}
for cls in ('Landscape', 'LandscapeProxy', 'LandscapeEditLayerBase', 'LandscapeEditorSubsystem', 'LandscapeEditorUtils', 'LandscapeLibrary', 'WaterBodyLake', 'WaterBodyRiver', 'WaterZone', 'TOLTimeOfDay'):
    c = getattr(unreal, cls, None)
    r[cls] = sorted(n for n in dir(c) if not n.startswith('_')) if c else None
r['unreal_land'] = sorted(n for n in dir(unreal) if 'Landscape' in n and ('Library' in n or 'Subsystem' in n or 'Util' in n or 'Import' in n))
r['import_like'] = sorted(n for n in dir(unreal) if 'import' in n.lower() or 'Heightmap' in n)
Path(unreal.Paths.project_saved_dir(), 'ProbeLandscapeApi.json').write_text(json.dumps(r, indent=1))
