"""Editor tool: probes Python API for Mesh Partition / World Partition conversion. Writes Saved/ProbeMeshTerrain.json."""
import unreal, json, inspect
from pathlib import Path
r = {}
keys = ('MeshPartition', 'Modifier', 'Boolean', 'SplineModifier', 'Heightmap', 'WorldPartition', 'MegaMesh', 'MeshTerrain')
r['names'] = sorted(n for n in dir(unreal) if any(k in n for k in keys))[:300]
les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
r['new_level_doc'] = (les.new_level.__doc__ or '')[:600]
for cls in ('BooleanModifier', 'SplineModifier', 'ModifierActor', 'MeshPartition', 'ModifierComponent', 'MeshBasedModifierBase'):
    c = getattr(unreal, cls, None)
    r[cls] = sorted(n for n in dir(c) if not n.startswith('_') and n not in dir(unreal.ActorComponent) and n not in dir(unreal.Actor))[:120] if c else None
for en in ('BooleanOperation', 'BooleanToolMeshEmbedding', 'ModifierMeshSourceMode', 'SplineModifierBlendMode'):
    e = getattr(unreal, en, None)
    r['enum_' + en] = [n for n in dir(e) if n.isupper()] if e else None
Path(unreal.Paths.project_saved_dir(), 'ProbeMeshTerrain.json').write_text(json.dumps(r, indent=1))
