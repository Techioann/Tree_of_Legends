"""Editor tool (NOT PIE): WaterZone + WaterBodyLake + WaterBodyRiver in the open level, from Saved/World/L_World_layout.json.
    py "<project>/Tests/World/BuildWater.py"   (idempotent by label; does not save). Writes Saved/BuildWater.json."""
import unreal, json, math
from pathlib import Path
saved = Path(unreal.Paths.project_saved_dir())
lay = json.loads((saved / 'World' / 'L_World_layout.json').read_text())
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
r = {'err': []}

def sp(o, p, v):
    try:
        o.set_editor_property(p, v)
    except Exception as e:
        r['err'].append(p + ': ' + str(e)[:90])

def find(label):
    for a in eas.get_all_level_actors():
        if a.get_actor_label() == label:
            return a
def ensure(cls, label, loc, rot=unreal.Rotator(0, 0, 0)):
    a = find(label)
    if a:
        eas.destroy_actor(a)
    a = eas.spawn_actor_from_class(cls, loc, rot)
    a.set_actor_label(label)
    return a

M = 100.0
lk = lay['lake']
# zone covers lake + river area
zx0, zx1 = min(p['x'] for p in lay['river']) - 400, lk['x'] + lk['R'] + 500
zy0, zy1 = min(p['y'] for p in lay['river']) - 400, lk['y'] + lk['R'] + 500
zone = ensure(unreal.WaterZone, 'WaterZone', unreal.Vector((zx0 + zx1) / 2 * M, (zy0 + zy1) / 2 * M, 0))
sp(zone, 'zone_extent', unreal.Vector2D((zx1 - zx0) * M, (zy1 - zy0) * M))
sp(zone, 'render_target_resolution', unreal.IntPoint(2048, 2048))
r['zone'] = [zx0, zx1, zy0, zy1]

lake = ensure(unreal.WaterBodyLake, 'Lake', unreal.Vector(lk['x'] * M, lk['y'] * M, (lk['level']) * M))
spl = lake.get_component_by_class(unreal.WaterSplineComponent)
r['lake_spline'] = bool(spl)
if spl:
    spl.clear_spline_points()
    n = 14
    for i in range(n):
        a = 2 * math.pi * i / n
        spl.add_spline_point(unreal.Vector(math.cos(a) * (lk['R'] - 15) * M, math.sin(a) * (lk['R'] - 15) * M, 0), unreal.SplineCoordinateSpace.LOCAL, False)
    spl.set_closed_loop(True, True)
    spl.update_spline()
try:
    lake.on_water_body_changed(True, True)
except Exception as e:
    r['err'].append('lake changed: ' + str(e)[:80])

riv = ensure(unreal.WaterBodyRiver, 'River', unreal.Vector(0, 0, 0))
spl = riv.get_component_by_class(unreal.WaterSplineComponent)
r['river_spline'] = bool(spl)
if spl:
    spl.clear_spline_points()
    pts = lay['river']
    for p in pts:
        spl.add_spline_point(unreal.Vector(p['x'] * M, p['y'] * M, (p['z'] + 1.6) * M), unreal.SplineCoordinateSpace.WORLD, False)
    spl.set_closed_loop(False, True)
    spl.update_spline()
    try:
        wbc = riv.get_water_body_component()
        md = wbc.get_editor_property('water_spline_metadata')
        r['meta'] = str(md)
        r['meta_dir'] = [d for d in dir(md) if not d.startswith('_')][:40]
        r['wbc_dir'] = [d for d in dir(wbc) if 'spline' in d or 'width' in d or 'depth' in d][:40]
    except Exception as e:
        r['err'].append('meta: ' + str(e)[:120])
try:
    riv.on_water_body_changed(True, True)
except Exception as e:
    r['err'].append('river changed: ' + str(e)[:80])
r['ok'] = True
(saved / 'BuildWater.json').write_text(json.dumps(r, indent=1))
