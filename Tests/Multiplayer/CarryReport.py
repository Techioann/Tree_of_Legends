"""Offline analysis of Saved/ReplicationCarry.json (run with any Python 3): jitter of the carried log per world.
jerk = |p[i+1] - 2 p[i] + p[i-1]| per frame (cm); a smooth swing stays low and even, snapping gives spikes."""
import json, sys, math
from pathlib import Path

path = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[2] / 'Saved' / 'ReplicationCarry.json'
d = json.loads(path.read_text())
frames = [f for f in d['frames'] if f['held']]
print('carrier=%s log=%s mass=%.0f kg held frames=%d of %d' % (d['who'], d['log'], d['mass'], len(frames), len(d['frames'])))


def stats(key):
    p = [f[key] for f in frames]
    step = [math.dist(a, b) for a, b in zip(p, p[1:])]
    jerk = [math.dist([c - 2 * b2 + a2 for a2, b2, c in zip(a, b, c3)], [0, 0, 0]) for a, b, c3 in zip(p, p[1:], p[2:])]
    still = sum(1 for s in step if s < 0.01)  # frames without any movement (stepped updates)
    jerk.sort()
    return {'travel_cm': round(sum(step)), 'max_step': round(max(step or [0]), 1), 'jerk_p50': round(jerk[len(jerk) // 2], 2) if jerk else 0,
            'jerk_p95': round(jerk[int(len(jerk) * .95)], 2) if jerk else 0, 'jerk_max': round(jerk[-1], 1) if jerk else 0,
            'frozen_frames': still}


for key in ('carrier', 'observer'):
    print(key.ljust(9), stats(key))
gap = [math.dist(f['carrier'], f['observer']) for f in frames]
print('carrier-observer gap cm: mean %.1f max %.1f' % (sum(gap) / max(1, len(gap)), max(gap or [0])))
