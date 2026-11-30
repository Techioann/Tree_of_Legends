"""Grab-with-axe hint test. Run from the editor Cmd box during single-player PIE:
    py "<project>/Tests/Axe/GrabHintPIE.py" axe     -> axe in hand, physics cube in front, grab attempt (hint expected)
    py "<project>/Tests/Axe/GrabHintPIE.py" hand    -> put the axe away and grab the same cube (grab expected)
    py "<project>/Tests/Axe/GrabHintPIE.py" heavy   -> cube over the mass limit, empty hand ("Too heavy" expected)
    py "<project>/Tests/Axe/GrabHintPIE.py" heavyaxe -> same with the axe in hand ("Too heavy", not "switch hand")
    py "<project>/Tests/Axe/GrabHintPIE.py" clean   -> release and remove the cube
Writes Saved/GrabHintPIEResults.json. Only touches the PIE world."""
import unreal,sys,json
from pathlib import Path
out=Path(unreal.Paths.project_saved_dir())/'GrabHintPIEResults.json'
mode=sys.argv[1] if len(sys.argv)>1 else 'axe'
world=unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
player=unreal.GameplayStatics.get_player_character(world,0)
pc=unreal.GameplayStatics.get_player_controller(world,0)
grab=player.get_component_by_class(unreal.TOLGrabComponent)
axe=next(c for c in player.get_components_by_class(unreal.StaticMeshComponent) if c.get_name()=='Axe')
TAG='GrabHintPIE_Cube'
def cube():
    return next((a for a in unreal.GameplayStatics.get_all_actors_with_tag(world,TAG)),None)
r={'mode':mode}
if mode=='axe':
    axe.set_visibility(True)
    if cube() is None:
        cam=player.get_component_by_class(unreal.CameraComponent).get_world_location()
        fwd=pc.get_control_rotation().get_forward_vector()
        loc=cam+fwd*220.0
        gs=unreal.get_default_object(unreal.GameplayStatics)
        tf=unreal.Transform(location=loc,rotation=unreal.Rotator(),scale=unreal.Vector(.4,.4,.4))
        a=gs.call_method('BeginDeferredActorSpawnFromClass',(world,unreal.StaticMeshActor,tf,unreal.SpawnActorCollisionHandlingMethod.ALWAYS_SPAWN,None,unreal.SpawnActorScaleMethod.OVERRIDE_ROOT_SCALE))
        c=a.static_mesh_component;c.set_mobility(unreal.ComponentMobility.MOVABLE);c.set_static_mesh(unreal.load_asset('/Engine/BasicShapes/Cube'))
        a=gs.call_method('FinishSpawningActor',(a,tf,unreal.SpawnActorScaleMethod.OVERRIDE_ROOT_SCALE))
        a.tags=[TAG]
        c=a.static_mesh_component
        c.set_mass_override_in_kg('None',20.0,True);c.set_enable_gravity(False);c.set_simulate_physics(True)
    r['axe_visible']=axe.is_visible()
    r['grabbed']=grab.try_grab_from_player_view()
    r['status']=grab.last_status
elif mode in ('heavy','heavyaxe'):
    # Same cube, made heavier than the grab limit; with or without the axe the hint must say "Too heavy".
    a=cube();c=a.static_mesh_component
    c.set_mass_override_in_kg('None',grab.kg_per_player*grab.max_grabbers+60.0,True)
    axe.set_visibility(mode=='heavyaxe')
    r['mass']=c.get_mass()
    r['grabbed']=grab.try_grab_from_player_view()
    r['status']=grab.last_status
elif mode=='hand':
    a=cube()
    if a:a.static_mesh_component.set_mass_override_in_kg('None',20.0,True)
    axe.set_visibility(False)
    r['axe_visible']=axe.is_visible()
    r['grabbed']=grab.try_grab_from_player_view()
    r['status']=grab.last_status
    r['held']=grab.held_component.get_owner().get_name() if grab.held_component else None
else:
    grab.release_grab()
    a=cube()
    if a:a.destroy_actor()
    axe.set_visibility(True)
    r['status']=grab.last_status
out.write_text(json.dumps(r,indent=1))
unreal.log('GrabHintPIE: '+json.dumps(r))
