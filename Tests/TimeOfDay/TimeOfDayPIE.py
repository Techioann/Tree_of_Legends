"""Day and night + HUD clock. PIE on map TEST, 1 player or Listen Server with 2 instances:
    py "<project>/Tests/TimeOfDay/TimeOfDayPIE.py"
Checks (every PIE world):
  - one TOLTimeOfDay per world, clients show the same hour as the server (within 1 game minute);
  - the clock runs at 24 game hours per TOL.DayLengthMinutes real minutes;
  - server SetHours(13.5/18.5/22.25/22.75/4.75/0/6.5): clients follow; sunrise 05:00, sunset 22:00 (TOL.SunriseHour /
    TOL.SunsetHour): the sun is highest at 13:30 (~60 deg), still up at 18:30, off just after sunset; at night the dim
    blue moon is NOT the atmosphere sun (no "morning" sky after dusk); 04:45 is not pitch black; the light is Movable;
  - client SetHours is rejected (the server decides);
  - WBP_HUD has the ClockHud widget showing the same time.
Leaves the time at 10:00. Writes Saved/TimeOfDayPIEResults.json. Only touches PIE worlds."""
import unreal, json, math
from pathlib import Path

out = Path(unreal.Paths.project_saved_dir()) / 'TimeOfDayPIEResults.json'


def pie_worlds():
    ws = []
    for w in unreal.ObjectIterator(unreal.World):
        try:
            if 'UEDPIE' in w.get_path_name() and unreal.GameplayStatics.get_game_instance(w):
                ws.append(w)
        except Exception:
            pass
    return sorted(ws, key=lambda w: w.get_path_name())


def tod(w):
    a = unreal.GameplayStatics.get_all_actors_of_class(w, unreal.TOLTimeOfDay)
    return a


def sun(w):
    lights = unreal.GameplayStatics.get_all_actors_of_class(w, unreal.DirectionalLight)
    return lights[0].get_component_by_class(unreal.DirectionalLightComponent) if lights else None


def hour_diff(a, b):
    d = abs(a - b) % 24
    return min(d, 24 - d)


worlds = pie_worlds()
server = next((w for w in worlds if unreal.SystemLibrary.is_server(w)), None)
clients = [w for w in worlds if w != server]
r = {'worlds': len(worlds), 'steps': []}
checks = []
state = {'t': 0.0, 'handle': None, 'step': 0, 'step_t': 0.0}


def check(name, ok):
    checks.append({'check': name, 'pass': bool(ok)})


def sample(tag):
    s = {'tag': tag, 't': round(state['t'], 3)}
    for i, w in enumerate(worlds):
        key = 'server' if w == server else 'client%d' % i
        a = tod(w)
        light = sun(w)
        s[key] = {
            'actors': len(a),
            'hours': round(a[0].get_hours(), 4) if a else None,
            'clock': str(a[0].get_clock_text()) if a else None,
            'night': round(a[0].get_night_amount(), 3) if a else None,
            'sun_elev': round(a[0].get_sun_elevation_degrees(), 2) if a else None,
            'light_pitch': round(light.get_world_rotation().pitch, 2) if light else None,
            'light_intensity': round(light.intensity, 4) if light else None,
            'light_movable': str(light.mobility) if light else None,
            'atmosphere_sun': bool(light.get_editor_property('atmosphere_sun_light')) if light else None,
            'light_color': [round(c, 3) for c in (light.light_color.r, light.light_color.g, light.light_color.b)] if light else None}
    r['steps'].append(s)
    return s


# (seconds after the previous step, action, sample tag)
PLAN = [
    (0.5, None, 'start'),
    (2.0, None, 'after 2 s'),
    (0.0, 13.5, None), (0.8, None, 'noon'),
    (0.0, 18.5, None), (0.8, None, 'evening'),
    (0.0, 22.25, None), (0.8, None, 'after sunset'),
    (0.0, 22.75, None), (0.8, None, 'night'),
    (0.0, 4.75, None), (0.8, None, 'before sunrise'),
    (0.0, 0.0, None), (0.8, None, 'midnight'),
    (0.0, 6.5, None), (0.8, None, 'morning'),
    (0.0, 'client', None), (0.8, None, 'after client set'),
    (0.0, 10.0, None), (0.5, None, 'end'),
]


def finish():
    unreal.unregister_slate_post_tick_callback(state['handle'])
    S = {s['tag']: s for s in r['steps']}
    keys = [k for k in S['start'] if k not in ('tag', 't')]
    check('one TOLTimeOfDay in every world (%s)' % [S['start'][k]['actors'] for k in keys], all(S['start'][k]['actors'] == 1 for k in keys))
    srv = S['start']['server']
    for k in keys:
        if k != 'server':
            check('%s hour %.4f == server %.4f (within 1 game min)' % (k, S['start'][k]['hours'], srv['hours']),
                  hour_diff(S['start'][k]['hours'], srv['hours']) < 1 / 60)
    a, b = S['start']['server'], S['after 2 s']['server']
    day_min = r.get('day_length_min', 24.0)
    expect = (b['t'] if 't' in b else 0)
    dt = S['after 2 s']['t'] - S['start']['t']
    rate = hour_diff(b['hours'], a['hours']) / dt
    check('clock speed %.5f h/s ~ %.5f h/s (24 h / %.1f min)' % (rate, 24 / (day_min * 60), day_min),
          abs(rate - 24 / (day_min * 60)) < .25 * 24 / (day_min * 60))
    for tag, hour in (('noon', 13.5), ('evening', 18.5), ('after sunset', 22.25), ('night', 22.75),
                      ('before sunrise', 4.75), ('midnight', 0.0), ('morning', 6.5)):
        for k in keys:
            check('%s: %s hour %.3f ~ %.2f' % (tag, k, S[tag][k]['hours'], hour), hour_diff(S[tag][k]['hours'], hour) < .05)
    n = S['noon']['server']
    check('13:30: sun highest (elev %.1f, light pitch %.1f ~ -60) at full brightness %.2f, lights the sky (%s)' % (
        n['sun_elev'], n['light_pitch'], n['light_intensity'], n['atmosphere_sun']),
          n['sun_elev'] > 59 and abs(n['light_pitch'] + n['sun_elev']) < 2 and n['light_intensity'] > 5 and n['atmosphere_sun'])
    check('noon: light is Movable (%s)' % n['light_movable'], 'MOVABLE' in n['light_movable'].upper())
    ev = S['evening']['server']
    check('18:30 is still day (sunset 22:00): elev %.1f, intensity %.2f, sun lights the sky (%s)' % (
        ev['sun_elev'], ev['light_intensity'], ev['atmosphere_sun']),
          ev['sun_elev'] > 20 and ev['light_intensity'] > 5 and ev['atmosphere_sun'])
    ss = S['after sunset']['server']
    check('after sunset: sun below horizon (elev %.1f), light dim (%.3f)' % (ss['sun_elev'], ss['light_intensity']),
          ss['sun_elev'] < 0 and ss['light_intensity'] < 3)
    ni = S['night']['server']
    check('22:45: moon (bluish %s, intensity %.3f > 0) does NOT light the sky (no morning sky): atmosphere sun %s' % (
        ni['light_color'], ni['light_intensity'], ni['atmosphere_sun']),
          ni['light_color'][2] > ni['light_color'][0] and ni['light_intensity'] > 0 and not ni['atmosphere_sun'])
    br = S['before sunrise']['server']
    check('04:45: not pitch black (elev %.1f, intensity %.3f > 0.05, light from just above the horizon: pitch %.1f < 0)' % (
        br['sun_elev'], br['light_intensity'], br['light_pitch']),
          br['sun_elev'] < 0 and br['light_intensity'] > .05 and br['light_pitch'] < 0)
    m = S['midnight']['server']
    check('midnight: moon light (night %.2f, intensity %.3f <= 0.5, bluish %s, pointing down: pitch %.1f)' % (
        m['night'], m['light_intensity'], m['light_color'], m['light_pitch']),
          m['night'] > .99 and 0 < m['light_intensity'] <= .5 and m['light_color'][2] > m['light_color'][0] and m['light_pitch'] < -10)
    mo = S['morning']['server']
    check('morning 06:30: sun up again (elev %.1f, intensity %.2f)' % (mo['sun_elev'], mo['light_intensity']),
          0 < mo['sun_elev'] < 15 and mo['light_intensity'] > 0)
    if clients:
        c = S['after client set']
        check('client SetHours(3) rejected: server stays at ~06:30 (%.3f)' % c['server']['hours'], hour_diff(c['server']['hours'], 6.5) < .1)
    for w in worlds:
        pawn = unreal.GameplayStatics.get_player_character(w, 0)
        hud = pawn.get_editor_property('HUD') if pawn else None
        clock = None
        if hud:
            try:
                clock = hud.get_editor_property('ClockHud')
            except Exception:
                clock = None
            if not clock:
                # widget_tree isn't exposed to Python: find the clock whose path lies inside this HUD instance.
                hp = hud.get_path_name() + '.'
                clock = next((x for x in unreal.ObjectIterator(unreal.TOLClockHud) if x.get_path_name().startswith(hp)), None)
        check('%s: HUD has the clock widget (%s)' % ('server' if w == server else 'client', clock.get_name() if clock else None), clock is not None)
    r['checks'] = checks
    r['pass'] = all(c['pass'] for c in checks)
    out.write_text(json.dumps(r, indent=1, default=str))
    unreal.log('TimeOfDayPIE: %s | %s' % ('PASS' if r['pass'] else 'FAIL',
                                          '; '.join(c['check'] for c in checks if not c['pass']) or 'all checks ok'))


def tick(dt):
    try:
        state['t'] += dt
        state['step_t'] += dt
        while state['step'] < len(PLAN):
            wait, action, tag = PLAN[state['step']]
            if state['step_t'] < wait:
                return
            state['step_t'] = 0.0
            state['step'] += 1
            if action == 'client':
                if clients:
                    tod(clients[0])[0].set_hours(3.0)  # must be refused (not the server)
            elif action is not None:
                tod(server)[0].set_hours(float(action))
            if tag:
                sample(tag)
        finish()
    except Exception:
        import traceback
        r['error'] = traceback.format_exc()
        unreal.unregister_slate_post_tick_callback(state['handle'])
        out.write_text(json.dumps(r, indent=1, default=str))
        unreal.log('TimeOfDayPIE: FAIL (exception)')


try:
    assert server, 'no PIE world'
    r['day_length_min'] = tod(server)[0].get_day_length_minutes() if tod(server) else None
    state['handle'] = unreal.register_slate_post_tick_callback(tick)
except Exception:
    import traceback
    r['error'] = traceback.format_exc()
    out.write_text(json.dumps(r, indent=1, default=str))
    unreal.log('TimeOfDayPIE: FAIL (setup exception)')
