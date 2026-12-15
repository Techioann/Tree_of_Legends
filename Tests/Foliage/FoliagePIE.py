"""Foliage -> cuttable tree acceptance test. Run from the editor Cmd box (Python) during single-player PIE on World:
    py "<project>/Tests/Foliage/FoliagePIE.py" [iron] [anyism]      (iron: test an Iron Tree foliage instance, FT_TreeIron;
    anyism: any InstancedStaticMeshComponent, e.g. the HISM forest chunks of L_World_V2, nearest to the player first)
Writes Saved/FoliagePIEResults.json. Only touches the PIE world."""
import unreal,json,math,traceback
from pathlib import Path
exec((Path(unreal.Paths.project_dir())/'Tests/Grabbing/Fixtures.py').read_text(encoding='utf-8-sig'))
gs=unreal.get_default_object(unreal.GameplayStatics)
r={'completed':False,'passed':False,'checks':[],'mode':'real PIE, foliage instance'}
import sys
IRON='iron' in sys.argv[1:]
if IRON:
    wood=unreal.load_asset('/Game/Meshes/Trees/SM_Tree_Iron')  # the tested foliage mesh
    r['mode']+=' (Iron)'
ANY='anyism' in sys.argv[1:]
out=p/('FoliagePIEResults%s%s.json'%('_iron' if IRON else '','_anyism' if ANY else ''))

def hit_fields(h):
    t=gs.call_method('BreakHitResult',(h,))
    # BreakHitResult: blocking, initial overlap, time, distance, location, impact point, normal, impact normal,
    # phys mat, actor, component, bone, bone, item, element, face, start, end
    return {'component':t[10],'item':t[13]}

def trace_instance(ism,index,tf,heights=(150,100,200,60,250)):
    for z in heights:
        for angle in [0,math.pi/2,math.pi,-math.pi/2,math.pi/4,-math.pi/4]:
            c=tf.transform_location(unreal.Vector(0,0,z))
            d=unreal.Vector(math.cos(angle)*400,math.sin(angle)*400,0)
            h=unreal.SystemLibrary.line_trace_single(world,c+d,c-d,unreal.TraceTypeQuery.ECC_VISIBILITY,True,[player],unreal.DrawDebugTrace.NONE)
            if h is None:continue
            f=hit_fields(h)
            if f['component']==ism and f['item']==index:return h,c+d,c-d
    return None

try:
    ifas=unreal.GameplayStatics.get_all_actors_of_class(world,unreal.Actor if ANY else unreal.InstancedFoliageActor)
    comps=[c for a in ifas for c in a.get_components_by_class(unreal.InstancedStaticMeshComponent)
           if c.static_mesh==wood and c.get_instance_count()>0 and not c.component_has_tag('TOLLeaf')]
    if ANY:  # nearest chunk first (HISM forest of L_World_V2)
        pl=player.get_actor_location()
        def first_tf(c,i):
            tf=c.get_instance_transform(i,True)
            return tf[-1] if isinstance(tf,tuple) else tf
        comps.sort(key=lambda c:min((first_tf(c,i).translation-pl).length() for i in range(min(c.get_instance_count(),40))))
        r['mode']+=' (any ISM, nearest)'
    r['foliage_components']=len(comps);r['foliage_instances']=sum(c.get_instance_count() for c in comps)
    assert comps,'No SM_Tree_Wood foliage instances in the PIE world'
    ok('foliage instances found')
    target=None
    for ism in comps:
        for i in range(min(ism.get_instance_count(),40)):
            tf=ism.get_instance_transform(i,True)
            if isinstance(tf,tuple):tf=tf[-1]
            t=trace_instance(ism,i,tf)
            if t:target=(ism,i,tf)+t;break
        if target:break
    assert target,'Could not trace a single foliage instance without hitting something else first'
    ism,index,tf,h,start,end=target
    ok('trace hits foliage instance %d'%index)
    equip(10000)
    before=ism.get_instance_count();trees_before=active_count()
    chop=apply(h)
    assert chop.applied and chop.progress_gain>0,'first chop not applied'
    ok('first chop applied (gain %.3f)'%chop.progress_gain)
    assert ism.get_instance_count()==before-1,'foliage instance was not removed'
    ok('foliage instance removed')
    tree=cut.last_activated_tree
    assert tree and active_count()==trees_before+1,'no BP_Tree_Procedural spawned'
    assert close_tf(tree.get_actor_transform(),tf) or (tree.get_actor_location()-tf.translation).length()<1.0,'tree transform differs from instance'
    ok('BP_Tree_Procedural spawned at the instance transform')
    r['tree_value']=str(data(tree).get_value_text())
    if IRON:
        row=str(data(tree).tree_data.row_name)
        r['tree_row']=row
        assert row=='Tree_Iron','Iron foliage became %s, expected Tree_Iron (CutTrace DormantTreeProfiles)'%row
        ok('activated tree uses DT_Tree row Tree_Iron')
        # Iron needs axe level 4; the game has Wa (1) and Sw (2). Measure the real gain, then (PIE only)
        # drop the weak-tool penalty so the test can finish the cut in a few hits.
        r['gain_per_hit']={}
        for axe in ('Wa','Sw'):
            assert cut.equip_axe(unreal.DataTableRowHandle(data_table=axes,row_name=axe),10000)
            c2=apply(unreal.SystemLibrary.line_trace_single(world,start,end,unreal.TraceTypeQuery.ECC_VISIBILITY,True,[player],unreal.DrawDebugTrace.NONE))
            r['gain_per_hit'][axe]=round(c2.progress_gain,4)
        r['hits_needed_estimate']={a:(round(60/g) if g>0 else None) for a,g in r['gain_per_hit'].items()}
        assert r['gain_per_hit']['Sw']>r['gain_per_hit']['Wa']>0,'stronger axe should chop Iron faster'
        ok('Iron chops slower with weaker axe (Wa %.3f, Sw %.3f per hit)'%(r['gain_per_hit']['Wa'],r['gain_per_hit']['Sw']))
        weak_before=cut.weak_tool_efficiency;cut.weak_tool_efficiency=1.0
    hits=1
    while not cut.last_chop_result.tree_cut and hits<400:
        h2=unreal.SystemLibrary.line_trace_single(world,start,end,unreal.TraceTypeQuery.ECC_VISIBILITY,True,[player],unreal.DrawDebugTrace.NONE)
        assert h2 is not None,'second trace missed the activated tree'
        assert hit_fields(h2)['component'].get_owner()==tree,'follow-up chop does not hit the activated tree'
        apply(h2);hits+=1
    r['hits_to_cut']=hits
    if IRON:cut.weak_tool_efficiency=weak_before
    assert cut.last_chop_result.tree_cut,'tree not cut after %d hits'%hits
    ok('tree cut after %d hits'%hits)
    frag=cut.last_cut_fragment
    assert frag and frag.cut_mesh.is_simulating_physics(),'no simulating fragment'
    ok('fragment simulates physics (grabbable)')
    r['fragment_value_minor']=data(frag).value_minor;r['fragment_value']=str(data(frag).get_value_text())
    r['fragment_mass_kg']=frag.cut_mesh.get_mass()
    assert data(frag).value_minor>0,'fragment has no coin value (check DT_Tree Price Per M3 for the SM_Tree_Wood row)'
    ok('fragment has coin value')
    r['passed']=True
except Exception:
    r['error']=traceback.format_exc()
r['completed']=True;r['checks']=report['checks']
out.write_text(json.dumps(r,indent=2))
unreal.log('FoliagePIE: '+('PASSED' if r['passed'] else 'FAILED'))
