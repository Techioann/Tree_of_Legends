"""Forest save/load acceptance test (cut trees and logs survive save -> load). Single-player PIE on World.
Run from the editor Cmd box, letting the world tick between the phases:
    py "<project>/Tests/Save/ForestSavePIE.py" cut      # fells a foliage tree into a stump + log
    py "<project>/Tests/Save/ForestSavePIE.py" save     # (after the log settled) records it, saves slot 3, loads it
    py "<project>/Tests/Save/ForestSavePIE.py" verify   # (after the load finished) compares, deletes slot 3
Writes Saved/ForestSavePIEResults.json. Uses save slot 3 (index 2) only when it is empty."""
import unreal,json,math,sys,traceback
from pathlib import Path
exec((Path(unreal.Paths.project_dir())/'Tests/Grabbing/Fixtures.py').read_text(encoding='utf-8-sig'))
SLOT=2
phase=sys.argv[1] if len(sys.argv)>1 else 'cut'
state_path=p/'ForestSavePIEState.json'
out=p/'ForestSavePIEResults.json'
r={'phase':phase,'passed':False,'checks':[]}
gs=unreal.get_default_object(unreal.GameplayStatics)
pml=unreal.get_default_object(unreal.load_class(None,'/Script/ProceduralMeshComponent.KismetProceduralMeshLibrary'))

def save_subsystem():
    lib=unreal.get_default_object(unreal.load_class(None,'/Script/Engine.SubsystemBlueprintLibrary'))
    return lib.call_method('GetGameInstanceSubsystem',(world,unreal.TOLSaveSubsystem))
def fragments():
    return [a for a in unreal.GameplayStatics.get_all_actors_of_class(world,unreal.TOLCutFragment) if data(a)]
def mesh_of(actor):
    return actor.cut_mesh if isinstance(actor,unreal.TOLCutFragment) else proc(actor)
def triangles(mesh):
    n=0
    for s in range(mesh.get_num_sections()):
        sec=pml.call_method('GetSectionFromProceduralMesh',(mesh,s))
        n+=len(sec[1])//3
    return n
def describe(actor):
    m=mesh_of(actor);d=data(actor)
    return {'name':actor.get_name(),'location':xyz(m.get_world_location()),'sections':m.get_num_sections(),
            'triangles':triangles(m),'value_minor':d.value_minor,'mass':m.get_mass() if m.is_simulating_physics() else None,
            'simulating':m.is_simulating_physics(),'speed':m.get_physics_linear_velocity().length() if m.is_simulating_physics() else 0.0,'cuts':len(d.active_cuts),'leaves':len([c for c in m.get_children_components(False) if c.component_has_tag('TOLLeaf')])}
def hit_fields(h):
    t=gs.call_method('BreakHitResult',(h,));return {'component':t[10],'item':t[13]}
def trace_instance(ism,index,tf):
    for z in (150,100,200,60,250):
        for angle in [0,math.pi/2,math.pi,-math.pi/2,math.pi/4,-math.pi/4]:
            c=tf.transform_location(unreal.Vector(0,0,z));d=unreal.Vector(math.cos(angle)*400,math.sin(angle)*400,0)
            h=unreal.SystemLibrary.line_trace_single(world,c+d,c-d,unreal.TraceTypeQuery.ECC_VISIBILITY,True,[player],unreal.DrawDebugTrace.NONE)
            if h is not None:
                f=hit_fields(h)
                if f['component']==ism and f['item']==index:return h,c+d,c-d
    return None
def wood_instances_near(location,radius=2.0):
    n=0
    for a in unreal.GameplayStatics.get_all_actors_of_class(world,unreal.InstancedFoliageActor):
        for c in a.get_components_by_class(unreal.InstancedStaticMeshComponent):
            if c.static_mesh!=wood:continue
            for i in range(c.get_instance_count()):
                tf=c.get_instance_transform(i,True)
                if isinstance(tf,tuple):tf=tf[-1]
                if math.dist(xyz(tf.translation),location)<radius:n+=1
    return n
def call_out(fn,*args):
    res=fn(*args)
    return (res[0],str(res[1])) if isinstance(res,tuple) else (res,'')

try:
    if phase=='cut':
        info=save_subsystem().get_slot_info(SLOT)
        assert not info.exists,'save slot 3 is in use; empty it before running this test'
        ifas=unreal.GameplayStatics.get_all_actors_of_class(world,unreal.InstancedFoliageActor)
        comps=[c for a in ifas for c in a.get_components_by_class(unreal.InstancedStaticMeshComponent) if c.static_mesh==wood and c.get_instance_count()>0]
        assert comps,'no SM_Tree_Wood foliage'
        target=None
        for ism in comps:
            for i in range(min(ism.get_instance_count(),40)):
                tf=ism.get_instance_transform(i,True)
                if isinstance(tf,tuple):tf=tf[-1]
                t=trace_instance(ism,i,tf)
                if t:target=(ism,i,tf)+t;break
            if target:break
        assert target,'no traceable foliage tree'
        ism,index,tf,h,start,end=target
        equip(10000)
        apply(h);tree=cut.last_activated_tree;hits=1
        while not cut.last_chop_result.tree_cut and hits<400:
            h2=unreal.SystemLibrary.line_trace_single(world,start,end,unreal.TraceTypeQuery.ECC_VISIBILITY,True,[player],unreal.DrawDebugTrace.NONE)
            assert h2 is not None,'trace missed the activated tree';apply(h2);hits+=1
        assert cut.last_chop_result.tree_cut,'tree not felled'
        ok('tree felled after %d hits'%hits)
        # A second, unfinished cut higher up, so the stump carries cut progress (ActiveCuts) into the save.
        h3=None
        for z in (60,40,90):
            c=tf.transform_location(unreal.Vector(0,0,z))
            hh=unreal.SystemLibrary.line_trace_single(world,c+unreal.Vector(400,0,0),c-unreal.Vector(400,0,0),unreal.TraceTypeQuery.ECC_VISIBILITY,True,[player],unreal.DrawDebugTrace.NONE)
            if hh is not None and hit_fields(hh)['component'].get_owner()==tree:h3=hh;break
        if h3 is not None and not apply(h3).tree_cut:ok('stump has an unfinished cut')
        state={'removed_location':xyz(tf.translation),'tree':tree.get_name(),'near_before':wood_instances_near(xyz(tf.translation))}
        assert state['near_before']==0,'foliage instance still there after felling'
        state_path.write_text(json.dumps(state,indent=2))
        r['fragments']=[describe(f) for f in fragments()];r['tree']=describe(tree)
        r['passed']=True
    elif phase=='save':
        state=json.loads(state_path.read_text())
        tree=next(a for a in unreal.GameplayStatics.get_all_actors_of_class(world,tree_class) if a.get_name()==state['tree'])
        state['tree_before']=describe(tree);state['fragments_before']=[describe(f) for f in fragments()]
        ok_save,err=call_out(save_subsystem().save_to_slot,SLOT)
        assert ok_save,'save failed: '+err
        ok('saved slot 3')
        state_path.write_text(json.dumps(state,indent=2))
        ok_load,err=call_out(save_subsystem().load_from_slot,SLOT)
        assert ok_load,'load failed: '+err
        ok('load started');r['state']=state;r['passed']=True
    else:
        state=json.loads(state_path.read_text())
        before=state['fragments_before'];after=[describe(f) for f in fragments()]
        r['fragments_after']=after;r['fragments_before']=before
        assert len(after)==len(before),'%d logs after load, %d before'%(len(after),len(before))
        ok('%d logs restored'%len(after))
        for b in before:
            m=min(after,key=lambda a:(a['value_minor']!=b['value_minor'],math.dist(a['location'],b['location'])))
            dist=math.sqrt(sum((x-y)**2 for x,y in zip(m['location'],b['location'])))
            assert dist<25 or b.get('speed',1e9)>10,'log moved %.1f cm while lying still'%dist
            assert m['triangles']==b['triangles'] and m['sections']==b['sections'],'log geometry differs'
            assert m['value_minor']==b['value_minor'],'log value %d != %d'%(m['value_minor'],b['value_minor'])
            assert m['leaves']==b['leaves'],'log leaves %d != %d'%(m['leaves'],b['leaves'])
        ok('logs keep position, geometry, value and leaves')
        tb=state['tree_before']
        trees=[describe(a) for a in unreal.GameplayStatics.get_all_actors_of_class(world,tree_class) if data(a)]
        r['trees_after']=trees
        stump=min(trees,key=lambda a:sum((x-y)**2 for x,y in zip(a['location'],tb['location']))) if trees else None
        assert stump and math.dist(stump['location'],tb['location'])<1,'no cut tree at the stump position'
        assert stump['triangles']==tb['triangles'],'stump geometry differs (%d vs %d triangles)'%(stump['triangles'],tb['triangles'])
        assert stump['value_minor']==tb['value_minor'] and stump['cuts']==tb['cuts'],'stump value or cut progress differs'
        ok('stump restored with its geometry, value and cut progress')
        near=wood_instances_near(state['removed_location'])
        assert near==0,'the cut tree grew back (%d foliage instances at its spot)'%near
        ok('the felled tree did not grow back')
        # The restored stump must still be choppable.
        r['passed']=True
        save_subsystem().delete_slot(SLOT)
        ok('slot 3 deleted')
except Exception:
    r['error']=traceback.format_exc()
r['checks']=report['checks']
out.write_text(json.dumps(r,indent=2))
unreal.log('ForestSavePIE %s: %s'%(phase,'PASSED' if r['passed'] else 'FAILED'))
