"""Editor tool (NOT PIE): repairs Details_* chunk actors whose HISM component lost its attachment after a map load (bushes flying over the map).
    py "<project>/Tests/World/FixDetailsAttach.py" fix      re-attach to the actor root (relative 0), fix the closing fence rails, save only these actors
    py "<project>/Tests/World/FixDetailsAttach.py" unload   unload the Details_* actors (World Partition)
    py "<project>/Tests/World/FixDetailsAttach.py" load     load them again from disk; run ProbeDetailsXf.py afterwards
Writes Saved/FixDetailsAttach_<phase>.json."""
import unreal, json, math, sys, traceback
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir()); phase = sys.argv[1]
r = {'phase': phase, 'err': []}
def attach(c, root):
    K = unreal.AttachmentRule.KEEP_RELATIVE
    return c.attach_to_component(root, '', K, K, K, False)
try:
    assert unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world() is None, 'stop PIE first'
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    if phase == 'fix':
        pk = []; r['fixed'] = 0; r['mobility'] = {}
        acts = eas.get_all_level_actors()
        for a in acts:
            if str(a.get_folder_path()) != 'World/Details': continue
            root = a.root_component; bad = [c for c in a.get_components_by_class(unreal.InstancedStaticMeshComponent) if c.get_attach_parent() is None and c != root]
            k = str(root.get_editor_property('mobility')) + ('/bad' if bad else '/ok'); r['mobility'][k] = r['mobility'].get(k, 0) + 1
            if not bad: continue
            a.modify(); root.modify(); root.set_mobility(unreal.ComponentMobility.STATIC)   # a Static HISM cannot attach to a Movable root
            for c in bad:
                c.modify(); c.set_editor_property('relative_location', unreal.Vector(0, 0, 0))
                if not attach(c, root): r['err'].append('attach failed ' + a.get_actor_label())
                elif (c.get_world_location() - a.get_actor_location()).length() > 1: r['err'].append('still off ' + a.get_actor_label())
                else: r['fixed'] += 1
            pk.append(a.get_package())
        byl = {a.get_actor_label(): a for a in acts if str(a.get_folder_path()) == 'World/Details/Props'}
        posts = {int(k.split('_')[1]): a for k, a in byl.items() if k.startswith('FencePost_')}
        n = max(posts) + 1; p0, p1 = posts[n - 1].get_actor_location(), posts[0].get_actor_location()
        L = math.hypot(p1.x - p0.x, p1.y - p0.y); r['rails'] = []
        for hz in (45, 95):
            a = byl['FenceRail_%d_%d' % (n, hz)]; old = a.get_actor_rotation().pitch
            a.modify(); a.set_actor_location_and_rotation(unreal.Vector((p0.x + p1.x) / 2, (p0.y + p1.y) / 2, (p0.z + p1.z) / 2 + 30 + hz),
                unreal.Rotator(roll=0, pitch=math.degrees(math.atan2(p1.z - p0.z, L)), yaw=math.degrees(math.atan2(p1.y - p0.y, p1.x - p0.x))), False, False)
            r['rails'].append([round(old, 1), round(a.get_actor_rotation().pitch, 1)]); pk.append(a.get_package())
        r['max_rail_pitch'] = max(abs(a.get_actor_rotation().pitch) for k, a in byl.items() if k.startswith('FenceRail_'))
        r['packages'] = len(pk)
        if not r['err']: r['saved'] = unreal.EditorLoadingAndSavingUtils.save_packages(pk, False)
    else:
        W = unreal.WorldPartitionBlueprintLibrary
        f = saved / 'World' / 'Details_guids.json'
        if phase == 'unload':
            out = W.get_actor_descs(); descs = out[-1] if isinstance(out, tuple) else out
            g = [d.guid for d in descs if str(d.label).startswith('Details_')]
            f.write_text(json.dumps([x.to_string() for x in g])); W.unload_actors(g)
        else:
            g = [unreal.GuidLibrary.parse_string_to_guid(s)[0] if isinstance(unreal.GuidLibrary.parse_string_to_guid(s), tuple) else unreal.GuidLibrary.parse_string_to_guid(s) for s in json.loads(f.read_text())]
            W.load_actors(g)
        r['guids'] = len(g)
        r['loaded_now'] = sum(str(a.get_folder_path()) == 'World/Details' for a in eas.get_all_level_actors())
    r['ok'] = not r['err']
except Exception: r['error'] = traceback.format_exc()
(saved / ('FixDetailsAttach_%s.json' % phase)).write_text(json.dumps(r, indent=1))
