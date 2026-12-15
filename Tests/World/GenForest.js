// Forest for L_World_V2 (denser than BuildForestHISM.py) -> Saved/World/Forest_points.json {wood:[[x,y,z,yaw,s]], iron:[...]} (cm).
// Wood: noise-driven forests on a 12 m jittered grid. Iron: groves on the uplands, >= 400 m from the spawn (rarer, worth more,
// need axe level 2 = the steel axe). Heights from the heightmap (HeightmapV2.js). Keeps clear of water, pads, caves, craters,
// the spawn/home, structures, bridges, camp fire and collidable detail rocks (Details_points.json).
// Built by BuildForestV3.py. Usage: node Tests/World/GenForest.js [maxWood=30000] [maxIron=2500]
const fs = require('fs'), path = require('path');
const { lay, groundCm, slopeDeg, layZ, SV } = require('./HeightmapV2.js');
const MAXW = parseInt(process.argv[2] || '30000'), MAXI = parseInt(process.argv[3] || '2500');
let seed = 20261215;
const rnd = () => { seed |= 0; seed = seed + 0x6D2B79F5 | 0; let t = Math.imul(seed ^ seed >>> 15, 1 | seed); t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t; return ((t ^ t >>> 14) >>> 0) / 4294967296; };
const rr = (a, b) => a + (b - a) * rnd();
function hsh(ix, iy, s) { let h = Math.imul(ix, 374761393) + Math.imul(iy, 668265263) + Math.imul(s, 1442695041); h = Math.imul(h ^ h >>> 13, 1274126177); return ((h ^ h >>> 16) >>> 0) / 4294967296; }
function vn(x, y, s) { const ix = Math.floor(x), iy = Math.floor(y); let fx = x - ix, fy = y - iy; fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
  const a = hsh(ix, iy, s), b = hsh(ix + 1, iy, s), c = hsh(ix, iy + 1, s), d = hsh(ix + 1, iy + 1, s); return (a + (b - a) * fx) + ((c + (d - c) * fx) - (a + (b - a) * fx)) * fy; }
const density = (x, y) => 0.6 * vn(x / 520, y / 520, 7) + 0.3 * vn(x / 170, y / 170, 8) + 0.1 * vn(x / 60, y / 60, 9);   // metres

// keep-out (metres unless noted)
const det = JSON.parse(fs.readFileSync(path.join(SV, 'World', 'Details_points.json'), 'utf8'));
const rocks = [];   // collidable detail instances [x m, y m, radius m]
for (const it of det.items) if (it.col && it.mesh.startsWith('SM_Rock')) for (const t of it.tf) rocks.push([t[0] / 100, t[1] / 100, 0.6 * Math.max(t[7], t[8]) + 1.5]);
const rgrid = new Map(); for (const r of rocks) { const k = Math.floor(r[0] / 20) + ',' + Math.floor(r[1] / 20); if (!rgrid.has(k)) rgrid.set(k, []); rgrid.get(k).push(r); }
const nearRock = (x, y) => { const gx = Math.floor(x / 20), gy = Math.floor(y / 20); for (let i = -1; i <= 1; i++) for (let j = -1; j <= 1; j++) for (const r of rgrid.get((gx + i) + ',' + (gy + j)) || []) if (Math.hypot(x - r[0], y - r[1]) < r[2]) return true; return false; };
const spots = [[4.71, -88.16, 40], [4.61, -94.14, 30], [45.13, 150.02, 25], [-35, 319.3, 20],   // spawn, home, shop, seller
  ...det.bridges.map(b => [b.at[0] / 100, b.at[1] / 100, 18]), [det.camp_fire[0] / 100, det.camp_fire[1] / 100, 12]];
const rpts = lay.rivers.flatMap(rv => rv.pts);
const lk = lay.lake;
function allowed(x, y) {
  if (Math.max(Math.abs(x), Math.abs(y)) > 2900) return false;
  if (Math.hypot(x - lk.x, y - lk.y) < lk.Rmax + 35) return false;
  for (const p of lay.pads) if (Math.hypot(x - p.x, y - p.y) < p.r * 1.6) return false;
  for (const c of lay.caves) if (Math.hypot(x - c.x, y - c.y) < 50) return false;
  for (const v of lay.volcanoes) if (Math.hypot(x - v.x, y - v.y) < v.rc * 2.6) return false;
  for (const s of spots) if (Math.hypot(x - s[0], y - s[1]) < s[2]) return false;
  for (const p of rpts) if (Math.abs(x - p[0]) < 60 && Math.abs(y - p[1]) < 60 && Math.hypot(x - p[0], y - p[1]) < p[3] + 22) return false;
  return !nearRock(x, y);
}
const hOk = (g) => { const h = g / 100 + lay.minH; return h >= lk.level + 1.5 && h <= 210; };   // layout metres
const rej = { xy: 0, height: 0, slope: 0 };

// iron groves first (they claim their ground)
const iron = [], groves = [];
for (let i = 0; i < 60000 && iron.length < MAXI; i++) {
  const x = rr(-2700, 2700), y = rr(-2700, 2700); if (Math.hypot(x - 4.71, y + 88.16) < 400 || !allowed(x, y)) continue;
  const g = groundCm(x * 100, y * 100), h = g / 100 + lay.minH; if (h < 40 || h > 200 || slopeDeg(x * 100, y * 100) > 24) continue;
  if (groves.some(q => Math.hypot(x - q[0], y - q[1]) < 250)) continue;
  const R = rr(25, 60), n = Math.round(rr(15, 50)); groves.push([x, y, R]);
  for (let k = 0, made = 0; k < n * 6 && made < n && iron.length < MAXI; k++) {
    const a = rr(0, Math.PI * 2), d = Math.sqrt(rnd()) * R, tx = x + Math.cos(a) * d, ty = y + Math.sin(a) * d;
    if (!allowed(tx, ty) || iron.some(t => Math.abs(t[0] / 100 - tx) < 9 && Math.hypot(t[0] / 100 - tx, t[1] / 100 - ty) < 9)) continue;
    const tg = groundCm(tx * 100, ty * 100); if (!hOk(tg) || slopeDeg(tx * 100, ty * 100) > 28) continue;
    iron.push([Math.round(tx * 100), Math.round(ty * 100), Math.round(tg - 5), Math.round(rr(0, 360)), +rr(0.64, 0.96).toFixed(3)]); made++;
  }
}
// wood
const SP = 12, wood = [];
for (let gx = -2900; gx < 2900; gx += SP) for (let gy = -2900; gy < 2900; gy += SP) {
  const x = gx + rr(-SP * .45, SP * .45), y = gy + rr(-SP * .45, SP * .45), d = density(x, y);
  if (!(d > 0.46 && rnd() < Math.min(1, (d - 0.46) * 6 + 0.25))) continue;
  if (!allowed(x, y) || groves.some(q => Math.hypot(x - q[0], y - q[1]) < q[2] + 8)) { rej.xy++; continue; }
  const g = groundCm(x * 100, y * 100); if (!hOk(g)) { rej.height++; continue; }
  if (slopeDeg(x * 100, y * 100) > 28) { rej.slope++; continue; }
  wood.push([Math.round(x * 100), Math.round(y * 100), Math.round(g - 5), Math.round(rr(0, 360)), +rr(0.2, 0.7).toFixed(3)]);
}
// small dense groves next to the home and the shops (starter wood, axe level 1): 2-3 groves each, 25-70 m from the building,
// trees 3.5 m apart and smaller; kept off the spawn, the home fence, the buildings and the straight path between them.
const bases = [['Home', 461, -9414, 2400], ['Shop', 4513, 15002, 2000], ['Seller', -3500, 31930, 1800]];   // cm, keep-out radius cm
const near = [];
const segDist = (x, y, a, b) => { const dx = b[0] - a[0], dy = b[1] - a[1], t = Math.max(0, Math.min(1, ((x - a[0]) * dx + (y - a[1]) * dy) / (dx * dx + dy * dy))); return Math.hypot(x - a[0] - t * dx, y - a[1] - t * dy); };
const path1 = [[461, -9414], [4513, 15002]], path2 = [[4513, 15002], [-3500, 31930]];
function nearOk(x, y) {   // cm
  if (Math.hypot(x - 471, y + 8816) < 2500) return false;
  for (const b of bases) if (Math.hypot(x - b[1], y - b[2]) < b[3]) return false;
  if (segDist(x, y, ...path1) < 700 || segDist(x, y, ...path2) < 700) return false;
  if (Math.hypot(x / 100 - lk.x, y / 100 - lk.y) < lk.Rmax + 35 || nearRock(x / 100, y / 100)) return false;
  for (const p of rpts) if (Math.hypot(x / 100 - p[0], y / 100 - p[1]) < p[3] + 15) return false;
  return slopeDeg(x, y) < 25 && hOk(groundCm(x, y));
}
const nearGroves = [];
for (const [name, bx, by] of bases) {
  for (let g = 0, tries = 0; g < (name === 'Home' ? 3 : 2) && tries < 400; tries++) {
    const a = rr(0, Math.PI * 2), d = rr(2800, 7000), cx = bx + Math.cos(a) * d, cy = by + Math.sin(a) * d;
    if (!nearOk(cx, cy) || nearGroves.some(q => Math.hypot(cx - q[1], cy - q[2]) < 3500)) continue;
    const R = rr(900, 1500), n = Math.round(rr(22, 38)); let made = 0;
    for (let k = 0; k < n * 8 && made < n; k++) {
      const aa = rr(0, Math.PI * 2), dd = Math.sqrt(rnd()) * R, x = cx + Math.cos(aa) * dd, y = cy + Math.sin(aa) * dd;
      if (!nearOk(x, y) || near.some(t => Math.hypot(t[0] - x, t[1] - y) < 350)) continue;
      near.push([Math.round(x), Math.round(y), Math.round(groundCm(x, y) - 5), Math.round(rr(0, 360)), +rr(0.2, 0.42).toFixed(3)]); made++;
    }
    nearGroves.push([name, Math.round(cx), Math.round(cy), Math.round(R), made]); g++;
  }
}
const candidates = wood.length;
for (let i = wood.length - 1; i > 0; i--) { const j = Math.floor(rnd() * (i + 1)); [wood[i], wood[j]] = [wood[j], wood[i]]; }
wood.length = Math.min(wood.length, MAXW);
const nearKept = near.filter(t => !wood.some(w => Math.abs(w[0] - t[0]) < 300 && Math.hypot(w[0] - t[0], w[1] - t[1]) < 300));
wood.push(...nearKept);
fs.writeFileSync(path.join(SV, 'World', 'Forest_points.json'), JSON.stringify({ wood, iron, groves: groves.map(g => g.map(v => Math.round(v))) }));
const nearest = iron.reduce((b, t) => Math.min(b, Math.hypot(t[0] - 471, t[1] + 8816) / 100), 1e9);
console.log(JSON.stringify({ near_bases: nearKept.length, nearGroves, wood: wood.length, wood_candidates: candidates, rejected: rej, iron: iron.length, groves: groves.length, nearest_iron_to_spawn_m: Math.round(nearest) }));
