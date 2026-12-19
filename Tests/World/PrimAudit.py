"""PIE/editor tool (read-only): every visible primitive that is not a plain Nanite static mesh. Writes Saved/PrimAudit.json."""
import unreal, json
from pathlib import Path
ues = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem); pie = ues.get_game_world(); world = pie or ues.get_editor_world(); r = {'pie': pie is not None, 'prims': []}
for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor):
    for c in a.get_components_by_class(unreal.PrimitiveComponent):
        if not c.is_visible() or a.is_hidden_ed() and not pie: continue
        m = c.static_mesh if isinstance(c, unreal.StaticMeshComponent) else None
        if m and m.get_editor_property('nanite_settings').enabled: continue
        if isinstance(c, (unreal.ShapeComponent, unreal.BillboardComponent, unreal.ArrowComponent)): continue
        try: b = c.bounds.sphere_radius
        except Exception: b = unreal.SystemLibrary.get_component_bounds(c)[2]
        r['prims'].append([a.get_class().get_name(), a.get_actor_label() if not pie else a.get_name(), c.get_class().get_name(), c.get_name(), m.get_name() if m else '', round(b), bool(c.get_editor_property('hidden_in_game')), [c.get_material(i).get_name() if c.get_material(i) else None for i in range(min(c.get_num_materials(), 2))]])
Path(unreal.Paths.project_saved_dir(), 'PrimAudit.json').write_text(json.dumps(r))
