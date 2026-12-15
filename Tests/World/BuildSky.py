"""Editor tool (NOT PIE): sky, sun, clouds, fog, PlayerStart and GameMode for L_World.
    py "<project>/Tests/World/BuildSky.py"
Idempotent (actors are found by label). ATOLTimeOfDay is spawned at runtime by its subsystem; it needs the DirectionalLight
(atmosphere sun), SkyLight (real-time capture) and ExponentialHeightFog placed here. Does not save. Writes Saved/BuildSky.json."""
import unreal, json
from pathlib import Path
out = Path(unreal.Paths.project_saved_dir()) / 'BuildSky.json'
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
r = {}

def sp(o, p, v):
    try:
        o.set_editor_property(p, v)
    except Exception as e:
        r.setdefault('prop_errors', []).append(p + ': ' + str(e)[:80])

def find(label):
    for a in eas.get_all_level_actors():
        if a.get_actor_label() == label:
            return a
    return None

def ensure(cls, label, loc=unreal.Vector(0, 0, 0), rot=unreal.Rotator(0, 0, 0)):
    a = find(label)
    if not a:
        a = eas.spawn_actor_from_class(cls, loc, rot)
        a.set_actor_label(label)
        r.setdefault('created', []).append(label)
    return a

sun = ensure(unreal.DirectionalLight, 'Sun', unreal.Vector(0, 0, 100000), unreal.Rotator(0, -50, 30))
c = sun.get_component_by_class(unreal.DirectionalLightComponent)
sp(c, 'mobility', unreal.ComponentMobility.MOVABLE)
sp(c, 'intensity', 10.0)
sp(c, 'atmosphere_sun_light', True)
sp(c, 'atmosphere_sun_light_index', 0)
sp(c, 'cast_cloud_shadows', True)
sp(c, 'cast_shadows', True)

sa = ensure(unreal.SkyAtmosphere, 'SkyAtmosphere')
sl = ensure(unreal.SkyLight, 'SkyLight', unreal.Vector(0, 0, 50000))
slc = sl.get_component_by_class(unreal.SkyLightComponent)
sp(slc, 'mobility', unreal.ComponentMobility.MOVABLE)
sp(slc, 'real_time_capture', True)
sp(slc, 'source_type', unreal.SkyLightSourceType.SLS_CAPTURED_SCENE)

vc = ensure(unreal.VolumetricCloud, 'VolumetricClouds')
vcc = vc.get_component_by_class(unreal.VolumetricCloudComponent)
try:
    vcc.set_editor_property('layer_bottom_altitude', 6.0)
    vcc.set_editor_property('layer_height', 10.0)
    vcc.set_editor_property('tracing_start_max_distance', 350.0)
except Exception as e:
    r['cloud_props_err'] = str(e)

fog = ensure(unreal.ExponentialHeightFog, 'HeightFog', unreal.Vector(0, 0, 3000))
fc = fog.get_component_by_class(unreal.ExponentialHeightFogComponent)
sp(fc, 'fog_density', 0.012)
sp(fc, 'fog_height_falloff', 0.2)
sp(fc, 'enable_volumetric_fog', True)
sp(fc, 'volumetric_fog', True)

# PlayerStart at the town pad (x=0 m, y=200 m, ground ~5 m)
# optional arg1: layout json in Saved/World (V2: L_World_V2_layout.json) -> PlayerStart at its Town pad, Z from a ground trace
import sys
psx, psy, psz = 0, 20000 - 1500, 700
if len(sys.argv) > 1:
    lay = json.loads((Path(unreal.Paths.project_saved_dir()) / 'World' / sys.argv[1]).read_text())
    town = [p for p in lay['pads'] if p['name'] == 'Town'][0]
    psx, psy = town['x'] * 100, town['y'] * 100 - 1500
    wld = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    hit = unreal.SystemLibrary.line_trace_single(wld, unreal.Vector(psx, psy, 200000), unreal.Vector(psx, psy, -50000), unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, False, [], unreal.DrawDebugTrace.NONE, True)
    psz = (hit.to_tuple()[4].z + 120) if hit else 3000
ps = ensure(unreal.PlayerStart, 'PlayerStart_Town', unreal.Vector(psx, psy, psz))
r['player_start'] = [psx, psy, psz]
# GameMode override: same as World map
w = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
ws = w.get_world_settings()
gm = unreal.load_class(None, '/Game/Blueprints/Core/BP_GM_WorldM.BP_GM_WorldM_C')
if gm:
    ws.set_editor_property('default_game_mode', gm)
    r['gamemode'] = 'BP_GM_WorldM'
else:
    r['gamemode'] = 'class not found'
r['ok'] = True
out.write_text(json.dumps(r, indent=1))
