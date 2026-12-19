// Cave decoration for L_World_V2: meshes SM_Stalag_A/B, SM_Crystal_A, SM_Mushroom_A (Saved/World/CaveNet/*.obj, cm, origin at the base, CCW outward)
// and placement on the real interior triangles (floor / ceiling / wall) of all caves -> Saved/World/CaveNet/CaveDetails_points.json.
// Keeps a free path along the tunnel centrelines. Input: GenCaveNet.js output + SM_CaveIn_* of the older caves. Usage: node Tests/World/GenCaveDetails.js
const fs = require('fs'), path = require('path');
const { groundCm, SV } = require('./HeightmapV2.js');
const DIR = path.join(SV, 'World', 'CaveNet'), net = JSON.parse(fs.readFileSync(path.join(DIR, 'CaveNet.json'), 'utf8'));
const old = JSON.parse(fs.readFileSync(path.join(SV, 'BuildCavesV2.json'), 'utf8')).caves.filter(c => ['Cave_Cliff_W', 'Cave_Cliff_E', 'Cave_Ring'].includes(c.name));
const oldProbes = JSON.parse(fs.readFileSync(path.join(SV, 'World', 'CaveInterior_probes.json'), 'utf8'));
let seed = 191226; const rnd = () => { seed = seed + 0x6D2B79F5 | 0; let t = Math.imul(seed ^ seed >>> 15, 1 | seed); t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t; return ((t ^ t >>> 14) >>> 0) / 4294967296; }, rr = (a, b) => a + (b - a) * rnd();
// ---- meshes
function writeObj(name, V, F) { const N = V.map(() => [0, 0, 0]); let vol = 0;
  for (const f of F) { const [A, B, D] = f.map(i => V[i]), u = B.map((x, i) => x - A[i]), w = D.map((x, i) => x - A[i]), n = [u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0]]; vol += (A[0] * n[0] + A[1] * n[1] + A[2] * n[2]) / 6; f.forEach(k => n.forEach((q, i) => N[k][i] += q)); }
  if (vol <= 0) throw new Error(name + ' is inside out');
  const s = ['o ' + name]; V.forEach(v => s.push('v ' + v.map(q => q.toFixed(2)).join(' '))); V.forEach((v, k) => { const n = N[k].map(Math.abs), [a, b] = n[2] > n[0] && n[2] > n[1] ? [0, 1] : n[0] > n[1] ? [1, 2] : [0, 2]; s.push(`vt ${(v[a] / 100).toFixed(4)} ${(v[b] / 100).toFixed(4)}`); });
  N.forEach(n => { const l = Math.hypot(...n) || 1; s.push('vn ' + n.map(q => (q / l).toFixed(4)).join(' ')); }); F.forEach(f => s.push('f ' + f.map(i => `${i + 1}/${i + 1}/${i + 1}`).join(' '))); fs.writeFileSync(path.join(DIR, name + '.obj'), s.join('\n')); return +(vol / 1e6).toFixed(4); }
function lathe(V, F, prof, n, pos, flat) {   // prof [[radius, z]...] bottom -> top, closed with poles; pos(angle, ring, r, z) -> xyz
  const b = V.length; V.push(pos(0, 0, 0, prof[0][1])); prof.forEach(([r, z], k) => { for (let j = 0; j < n; j++) V.push(pos(j / n * Math.PI * 2, k, r, z)); }); V.push(pos(0, prof.length - 1, 0, flat || prof[prof.length - 1][1]));
  const R = k => b + 1 + k * n, top = V.length - 1; for (let j = 0; j < n; j++) { const q = (j + 1) % n; F.push([b, R(0) + q, R(0) + j]); F.push([top, R(prof.length - 1) + j, R(prof.length - 1) + q]); for (let k = 0; k < prof.length - 1; k++) F.push([R(k) + j, R(k) + q, R(k + 1) + q], [R(k) + j, R(k + 1) + q, R(k + 1) + j]); } }
const vols = {};
for (const [name, s] of [['SM_Stalag_A', 1], ['SM_Stalag_B', 2]]) { const V = [], F = [], P = []; for (let k = 0; k <= 9; k++) { const t = k / 9; P.push([24 * Math.pow(1 - t, s === 1 ? 1.5 : .95) * (1 + .12 * Math.sin(k * 2.3 + s)) + 1.2, t * 100]); }
  lathe(V, F, P, 10, (a, k, r, z) => { const q = r * (1 + .16 * Math.sin(a * 3 + k * .5 + s) + .08 * Math.sin(a * 5 - k)); return [Math.cos(a) * q + Math.sin(z / 40 + s) * 4 * (z / 100), Math.sin(a) * q + Math.cos(z / 33) * 3 * (z / 100), z]; }, 104); vols[name] = writeObj(name, V, F); }
{ const V = [], F = []; for (const [x, y, h, r, tx, ty] of [[0, 0, 100, 13, .05, .03], [15, 6, 66, 9, .45, .15], [-14, 8, 74, 10, -.4, .25], [4, -16, 58, 8, .1, -.5], [-9, -12, 42, 7, -.45, -.45], [17, -9, 38, 6, .65, -.35]])   // one flat-ended hex prism per crystal with a pointed tip
    lathe(V, F, [[r * .8, -8], [r, h * .25], [r * .95, h * .78]], 6, (a, k, q, z) => [x + Math.cos(a) * q + tx * z, y + Math.sin(a) * q + ty * z, z], h); vols.SM_Crystal_A = writeObj('SM_Crystal_A', V, F); }
{ const V = [], F = []; for (const [x, y, s] of [[0, 0, 1], [26, 8, .62], [-16, 22, .48]]) lathe(V, F, [[5, -5], [4, 20], [3.5, 46], [22, 44], [24, 50], [17, 62], [8, 68]], 10, (a, k, r, z) => [x + Math.cos(a) * r * s, y + Math.sin(a) * r * s, z * s], 70); vols.SM_Mushroom_A = writeObj('SM_Mushroom_A', V, F); }
// ---- interior triangles in world cm, normal pointing into the cave
function load(file, loc, yaw) { const V = [], T = [], c = Math.cos(yaw * Math.PI / 180), s = Math.sin(yaw * Math.PI / 180);
  for (const l of fs.readFileSync(file, 'utf8').split('\n')) { const p = l.trim().split(/\s+/); if (p[0] === 'v') { const x = +p[1], y = -p[2], z = +p[3]; V.push([loc[0] + x * c - y * s, loc[1] + x * s + y * c, loc[2] + z]); } else if (p[0] === 'f') T.push(p.slice(1).map(q => parseInt(q) - 1)); }
  return T.map(t => { const [A, B, D] = t.map(i => V[i]), u = B.map((x, i) => x - A[i]), w = D.map((x, i) => x - A[i]); let n = [u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0]].map(q => -q), l = Math.hypot(...n) || 1;   // the Y mirror flips the cross product
    return { A, B, D, n: n.map(q => q / l), area: l / 2e4 }; }); }
const caves = net.systems.map(S => ({ name: S.name, tone: S.tone, tris: load(path.join(DIR, `SM_CaveNet_${S.name}.obj`), S.origin, 0), path: S.probes.map(p => [p.x, p.y]), mouths: S.mouths.map(m => m.loc), discs: S.discs }))
  .concat(old.map(c => ({ name: c.name.replace('Cave_', ''), tone: c.name === 'Cave_Ring' ? 'crystal' : 'warm', tris: load(path.join(SV, 'World', `SM_CaveIn_${c.name}.obj`), c.loc, c.yaw), path: oldProbes[c.name].map(p => p.world), mouths: [c.loc], discs: [] })));
const pal = { lava: 'Amber', crystal: 'Blue', pool: 'Teal', warm: 'Amber', mine: 'Violet' }, out = { vols, caves: [] };
for (const c of caves) { const sets = {}, add = (mesh, mat, col, p, n, s) => { const k = mesh + '|' + mat + '|' + (col ? 1 : 0); (sets[k] = sets[k] || { mesh, mat, col, tf: [] }).tf.push([...p.map(Math.round), Math.round(rr(0, 360)), ...n.map(q => +q.toFixed(3)), ...s.map(q => +q.toFixed(2))]); };
  const under = c.tris.filter(t => groundCm(t.A[0], t.A[1]) - t.A[2] > 500 && c.mouths.every(m => Math.hypot(t.A[0] - m[0], t.A[1] - m[1]) > 900));
  const K = { floor: under.filter(t => t.n[2] > .75), ceil: under.filter(t => t.n[2] < -.6), wall: under.filter(t => Math.abs(t.n[2]) < .45) }, area = k => K[k].reduce((a, t) => a + t.area, 0);
  const segs = c.path.slice(1).map((b, i) => [c.path[i], b]).filter(([a, b]) => Math.hypot(a[0] - b[0], a[1] - b[1]) < 4500);
  const pathD = p => Math.min(...segs.map(([a, b]) => { const dx = b[0] - a[0], dy = b[1] - a[1], k = Math.max(0, Math.min(1, ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / (dx * dx + dy * dy || 1))); return Math.hypot(p[0] - a[0] - k * dx, p[1] - a[1] - k * dy); }));
  const inDisc = p => c.discs.some(d => Math.hypot(p[0] - d.at[0], p[1] - d.at[1]) < d.r + 60);
  const spots = [];
  const scatter = (kind, n, clear, gap, put) => { const L = K[kind]; if (!L.length) return; const cum = []; let s = 0; L.forEach(t => cum.push(s += t.area)); for (let i = 0, made = 0; i < n * 12 && made < n; i++) { const r = rnd() * s; let a = 0, b = cum.length - 1; while (a < b) { const m = a + b >> 1; cum[m] < r ? a = m + 1 : b = m; } const t = L[a]; let u = rnd(), v = rnd(); if (u + v > 1) { u = 1 - u; v = 1 - v; }
      const p = t.A.map((q, i) => q + (t.B[i] - q) * u + (t.D[i] - q) * v); if (clear && pathD(p) < clear) continue; if (kind === 'floor' && inDisc(p)) continue; if (spots.some(q => q[3] === kind && Math.hypot(p[0] - q[0], p[1] - q[1], p[2] - q[2]) < gap)) continue; spots.push([...p, kind]); made++; put(p, t.n); } };
  const N = (k, per) => Math.round(area(k) / per), st = () => rnd() < .5 ? 'SM_Stalag_A' : 'SM_Stalag_B', glow = 'Crystal_' + pal[c.tone], back = (p, n, d) => p.map((q, i) => q - n[i] * d);
  scatter('ceil', Math.min(260, N('ceil', 14)), 0, 110, (p, n) => { const h = rr(.5, 2.4); add(st(), 'Rock', 0, back(p, n, 18), [0, 0, -1], [h * rr(.6, .9), h * rr(.6, .9), h]); });
  scatter('floor', Math.min(120, N('floor', 34)), 190, 150, (p, n) => { const h = rr(.5, 2.2); add(st(), 'Rock', 1, back(p, n, 12), [0, 0, 1], [h * .9, h * .9, h]); });
  scatter('floor', Math.min(160, N('floor', 22)), 150, 100, p => { const s = rr(.3, 1.3), m = 'SM_Rock_' + 'ABCD'[Math.floor(rnd() * 4)]; add(m, 'Rock', s > .7, [p[0], p[1], p[2] - 18 * s], [0, 0, 1], [s, s, s]); });
  const cr = { crystal: 1, pool: .4, lava: .3, warm: .35, mine: .5 }[c.tone];
  scatter('wall', Math.round(Math.min(110, N('wall', 30)) * cr), 0, 200, (p, n) => { const s = rr(.5, 1.8); add('SM_Crystal_A', glow, 0, back(p, n, 10), n, [s, s, s]); });
  scatter('floor', Math.round(Math.min(50, N('floor', 60)) * cr), 170, 200, (p, n) => { const s = rr(.6, 2.6); add('SM_Crystal_A', glow, s > 1.2, p, n, [s, s, s]); });
  if (c.tone === 'pool' || c.tone === 'crystal' || c.name === 'Cliff_W') scatter('floor', Math.min(90, N('floor', 25)), 130, 90, (p, n) => { const s = rr(.4, 1.5); add('SM_Mushroom_A', 'Crystal_Teal', 0, p, n, [s, s, s]); });
  const S = net.systems.find(q => q.name === c.name);
  for (const m of (S && S.mouths) || []) { const a = m.yaw * Math.PI / 180, u = [Math.cos(a), Math.sin(a)];   // boulders on both sides of the entrance (hide the rim), the doorway itself stays free
    for (const k of [-1, 1]) for (const [d, w] of [[-5, 6.6], [-2, 6.2], [1, 6.4]]) { const s = rr(1.3, 2.3), W = (w + rr(0, 1)) * 100 * k, x = m.loc[0] + u[0] * d * 100 - u[1] * W, y = m.loc[1] + u[1] * d * 100 + u[0] * W; add('SM_Rock_' + 'ABCD'[Math.floor(rnd() * 4)], 'Rock', 1, [x, y, groundCm(x, y) - 22 * s], [0, 0, 1], [s, s, s]); } }
  for (const f of (S && S.frames) || []) { const a = f.yaw * Math.PI / 180, nx = -Math.sin(a), ny = Math.cos(a), half = f.w * .62, top = f.h * .66; for (const k of [-1, 1]) sets.post = sets.post || { mesh: 'SM_Post_W', mat: 'Wood', col: 1, tf: [] }, sets.post.tf.push([Math.round(f.x + nx * half * k), Math.round(f.y + ny * half * k), Math.round(f.z - 25), Math.round(f.yaw), 0, 0, 1, 1.5, 1.5, +((top + 25) / 140).toFixed(2)]);
    (sets.beam = sets.beam || { mesh: 'SM_Beam_W', mat: 'Wood', col: 1, tf: [] }).tf.push([Math.round(f.x), Math.round(f.y), Math.round(f.z + top), Math.round(f.yaw + 90), 0, 0, 1, +((half * 2 + 60) / 100).toFixed(2), 1.4, 1.4]); }
  if (c.name === 'Mine') scatter('floor', 14, 200, 140, p => (sets.crate = sets.crate || { mesh: 'SM_Crate_W', mat: 'Wood', col: 1, tf: [] }).tf.push([Math.round(p[0]), Math.round(p[1]), Math.round(p[2] - 4), Math.round(rr(0, 360)), 0, 0, 1, .9, .9, .9]));
  const items = Object.values(sets); out.caves.push({ name: c.name, items }); console.log(c.name, 'floor', area('floor').toFixed(0), 'ceil', area('ceil').toFixed(0), 'wall', area('wall').toFixed(0), 'm2 ->', items.map(i => i.mesh.slice(3) + (i.col ? '*' : '') + ':' + i.tf.length).join(' ')); }
console.log('volumes m3', vols, 'total', out.caves.reduce((a, c) => a + c.items.reduce((b, i) => b + i.tf.length, 0), 0));
fs.writeFileSync(path.join(DIR, 'CaveDetails_points.json'), JSON.stringify(out));
