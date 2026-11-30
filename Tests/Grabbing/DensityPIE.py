"""DT_Tree "Density Kg M3" -> mass of cut pieces (Krok 7B). Single-player PIE on TEST, run from the editor Cmd box:
    py "<project>/Tests/Grabbing/DensityPIE.py"
Spawns a Wood and an Iron tree at the scales used on the map, cuts each once at several heights (a fresh tree per
cut) and reports every piece: volume, mass of the physics body, mass/volume (= density used) and how many players
(50 kg each) it needs. Writes Saved/DensityPIEResults.json. Only touches the PIE world (spawned trees are removed)."""
import unreal,json,math,traceback
from pathlib import Path
exec((Path(unreal.Paths.project_dir())/'Tests/Grabbing/Fixtures.py').read_text(encoding='utf-8-sig'))
out=p/'DensityPIEResults.json'
KG_PER_PLAYER=50.0
HEIGHTS=(0.05,0.3,0.5,0.7,0.9)  # fraction along the trunk segment where the cut is made
r={'completed':False,'kg_per_player':KG_PER_PLAYER,'map_tree_scales':[],'pieces':[]}

def row_density(row):
    rows=json.loads(unreal.DataTableFunctionLibrary.export_data_table_to_json_string(unreal.load_asset('/Game/Data/DT_Tree')))
    for x in rows:
        if x.get('Name')==row:
            return next((v for k,v in x.items() if k.replace(' ','').lower().startswith('densitykgm3')),None)
    return None

def map_scales():
    s=[]
    for a in unreal.GameplayStatics.get_all_actors_of_class(world,unreal.StaticMeshActor):
        c=a.static_mesh_component
        m=c.static_mesh if c else None
        if m and m.get_name().startswith('SM_Tree_'):s.append((m.get_name(),round(a.get_actor_scale3d().z,3)))
    for a in unreal.GameplayStatics.get_all_actors_of_class(world,unreal.Actor):
        for c in a.get_components_by_class(unreal.InstancedStaticMeshComponent):
            m=c.static_mesh
            if m and m.get_name().startswith('SM_Tree_') and c.get_instance_count()>0:
                t=c.get_instance_transform(0,True)
                s.append((m.get_name()+' (foliage x%d)'%c.get_instance_count(),round(t.scale3d.z,3)))
    return s

def activate(mesh,location,scale):
    dormant=spawn_dormant(mesh,location,scale=unreal.Vector(scale,scale,scale))
    equip(100000)
    tf=source(dormant).get_world_transform()
    for z in (60,100,150,40,200):
        for angle in (0,math.pi/2,math.pi,-math.pi/2):
            c=tf.transform_location(unreal.Vector(0,0,z/scale))
            d=unreal.Vector(math.cos(angle)*800,math.sin(angle)*800,0)
            h=unreal.SystemLibrary.line_trace_single(world,c+d,c-d,unreal.TraceTypeQuery.ECC_VISIBILITY,True,[player],unreal.DrawDebugTrace.NONE)
            if h is None or unreal.get_default_object(unreal.GameplayStatics).call_method('BreakHitResult',(h,))[9]!=dormant:continue
            if cut.apply_tree_hit(h) is None:continue
            if cut.last_activated_tree:return cut.last_activated_tree
    dormant.destroy_actor()
    return None

def cleanup():
    for a in unreal.GameplayStatics.get_all_actors_of_class(world,unreal.TOLCutFragment):a.destroy_actor()
    for a in unreal.GameplayStatics.get_all_actors_of_class(world,tree_class):
        if 'DENSITY' in [str(t) for t in a.tags]:a.destroy_actor()

def body_mass(c):
    return c.get_mass() if c.is_simulating_physics() else None

def measure(kind,mesh,scale,base):
    for t in HEIGHTS:
        tree=activate(mesh,base,scale)
        assert tree,'could not activate %s at scale %s'%(kind,scale)
        tree.tags=[unreal.Name('DENSITY')]
        seg=data(tree).segments[0]
        center=[seg.start.x+(seg.end.x-seg.start.x)*t,seg.start.y+(seg.end.y-seg.start.y)*t,seg.start.z+(seg.end.z-seg.start.z)*t]
        axis=norm([seg.end.x-seg.start.x,seg.end.y-seg.start.y,seg.end.z-seg.start.z])
        rec={'tree':kind,'scale':scale,'cut_at':t}
        try:
            h=trace_at(proc(tree),center,axis)
            plane=cut.compute_cut_plane_from_hit(h)
            res=cut.cut_hit_segment(plane) if plane else None
            frag=res[-1] if isinstance(res,tuple) else res
        except AssertionError as e:
            frag=None;rec['error']=str(e)
        if frag:
            for part,actor,comp in (('detached',frag,frag.cut_mesh),('stump side',tree,proc(tree))):
                v=data(actor).volume_m3
                m=body_mass(comp)
                entry=dict(rec,part=part,volume_m3=round(v,4),mass_kg=round(m,1) if m else None,
                           density=round(m/v,1) if m and v>0 else None,
                           players_needed=math.ceil(m/KG_PER_PLAYER) if m else None)
                r['pieces'].append(entry)
        else:
            rec['result']='no cut';r['pieces'].append(rec)
        cleanup()

try:
    r['map_tree_scales']=map_scales()
    r['dt_density']={'Tree_Birch':row_density('Tree_Birch'),'Tree_Iron':row_density('Tree_Iron')}
    base=player.get_actor_location()+unreal.Vector(4000,-4000,0);base.z=0
    # Map scales (TEST: SM_Tree_Wood 0.25, SM_Tree_Iron 0.5).
    for kind,mesh,scale in (('Wood',wood,0.25),('Iron',iron,0.5)):
        measure(kind,mesh,scale,base)
    r['completed']=True
except Exception:
    r['error']=traceback.format_exc()
    cleanup()
out.write_text(json.dumps(r,indent=1,default=str))
unreal.log('DensityPIE done')
