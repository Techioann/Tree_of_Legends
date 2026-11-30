"""Sprint jump test. Run from the editor Cmd box during single-player PIE:
    py "<project>/Tests/Sprint/SprintJumpPIE.py"
Runs the real character in a slow circle: walk, sprint, bunny-hop with Shift held, then keep hopping after
releasing Shift. Checks that a sprint continues in the air and keeps costing stamina, and that sprint speed is
not kept for free once Shift is released. Writes Saved/SprintJumpPIEResults.json. Only touches the PIE world."""
import unreal,json,math,traceback
from pathlib import Path
out=Path(unreal.Paths.project_saved_dir())/'SprintJumpPIEResults.json'
world=unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
player=unreal.GameplayStatics.get_player_character(world,0)
r={'completed':False,'samples':[]}
state={'phase':'walk','t0':None,'handle':None}
PHASES=[('walk',1.0),('sprint',2.5),('hop',5.5),('hop_noshift',9.0)]

def now():return unreal.GameplayStatics.get_time_seconds(world)
def stats():
    for c in player.get_components_by_class(unreal.ActorComponent):
        if 'PlayerStats' in c.get_class().get_name():return c

def summarize():
    s=r['samples'];walk=r['max_walk_speed']
    hop=[x for x in s if x['phase']=='hop']
    air=[x for x in hop if x['falling']]
    late=[x for x in s if x['phase']=='hop_noshift' and x['t']>6.5]
    r['hop_air_samples']=len(air)
    r['hop_air_sprinting_fraction']=round(sum(x['sprinting'] for x in air)/max(1,len(air)),3)
    r['hop_stamina_start']=hop[0]['stamina'] if hop else None
    r['hop_stamina_end']=hop[-1]['stamina'] if hop else None
    r['hop_mean_speed']=round(sum(x['speed'] for x in hop)/max(1,len(hop)),1)
    r['noshift_late_max_speed']=max((x['speed'] for x in late),default=None)
    r['noshift_late_mean_speed']=round(sum(x['speed'] for x in late)/max(1,len(late)),1)
    r['pass_air_sprint']=bool(air) and r['hop_air_sprinting_fraction']>0.9
    r['pass_air_drain']=bool(hop) and hop[-1]['stamina']<hop[0]['stamina']-1.0
    r['pass_no_free_speed']=bool(late) and r['noshift_late_max_speed']<=walk*1.05

def finish(err=None):
    if err:r['error']=err
    try:
        if not err:summarize()
    except Exception:r['error']=traceback.format_exc()
    r['completed']=True
    unreal.unregister_slate_post_tick_callback(state['handle'])
    sprint.set_sprint_held(False)
    out.write_text(json.dumps(r,indent=1))
    unreal.log('SprintJumpPIE: done')

def tick(dt):
    try:
        t=now()
        if state['t0'] is None:state['t0']=t
        el=t-state['t0']
        phase=next((p for p,end in PHASES if el<end),None)
        if phase is None:return finish()
        if phase!=state['phase']:
            state['phase']=phase
            sprint.set_sprint_held(phase in ('sprint','hop'))
        a=el*2*math.pi/10.0  # one lap per 10 s keeps the run on a ~15 m circle
        player.add_movement_input(unreal.Vector(math.cos(a),math.sin(a),0),1.0,False)
        move=player.character_movement
        falling=move.is_falling()
        if phase.startswith('hop') and not falling:player.jump()
        v=player.get_velocity()
        r['samples'].append({'t':round(el,3),'phase':phase,'speed':round(math.hypot(v.x,v.y),1),
            'max_speed':round(move.get_max_speed(),1),'falling':falling,
            'stamina':round(stats().get_editor_property('Stamina'),3),'sprinting':sprint.sprinting})
    except Exception:
        finish(traceback.format_exc())

try:
    sprint=player.get_component_by_class(unreal.TOLSprintComponent)
    assert sprint,'no TOLSprintComponent on the player'
    st=stats()
    try:st.set_editor_property('Stamina',st.get_editor_property('Max Stamina'))
    except Exception:r['refill_warning']=traceback.format_exc()
    r['multiplier']=sprint.speed_multiplier
    r['max_walk_speed']=player.character_movement.max_walk_speed
    state['handle']=unreal.register_slate_post_tick_callback(tick)
except Exception:
    r['error']=traceback.format_exc();r['completed']=True
    out.write_text(json.dumps(r,indent=1))
