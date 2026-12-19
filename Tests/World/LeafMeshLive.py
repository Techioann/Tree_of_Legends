"""Editor tool: applies TOLCutSettings.LeafMesh to the running editor (DefaultGame.ini is only read at start).  args: [asset path]. Writes Saved/LeafMeshLive.json."""
import unreal, json, sys, traceback
from pathlib import Path
p = sys.argv[1] if len(sys.argv) > 1 else '/Game/Meshes/Foliage/SM_LeafBall'; r = {}
try:
    s = unreal.get_default_object(unreal.load_object(None, '/Script/Tree_of_Legends.TOLCutSettings')); r['before'] = str(s.get_editor_property('LeafMesh').get_path_name())
    s.set_editor_property('LeafMesh', unreal.load_asset(p)); r['after'] = str(s.get_editor_property('LeafMesh').get_path_name())
    n = {}
    for a in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors():
        for c in a.get_components_by_class(unreal.InstancedStaticMeshComponent):
            if c.component_has_tag('TOLLeaf') and c.static_mesh: k = c.static_mesh.get_name(); n[k] = n.get(k, 0) + c.get_instance_count()
    r['leaves_now'] = n
    perf = unreal.get_default_object(unreal.load_object(None, '/Script/UnrealEd.EditorPerformanceSettings')); r['throttle'] = perf.get_editor_property('bThrottleCPUWhenNotForeground')
except Exception: r['error'] = traceback.format_exc()
Path(unreal.Paths.project_saved_dir(), 'LeafMeshLive.json').write_text(json.dumps(r))
