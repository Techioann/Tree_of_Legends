// Map details for L_World_V2: procedural meshes (Saved/World/Details/SM_*.obj, cm, Z up, origin at the bottom) and placement
// (Saved/World/Details_points.json) - boulders on volcano flanks and steep slopes, scree, river-bank and lake-shore stones,
// bush clusters, plank bridges over the rivers, a camp fire ring. Heights from the heightmap (HeightmapV2.js), no traces.
// Built into HISM chunk actors by BuildDetails.py (no Foliage API: it crashed this World Partition map).
// Usage: node Tests/World/GenDetails.js [scale 0..1 = fraction of the scatter counts, default 1]
const fs = require('fs'), path = require('path');
const { lay, groundCm, slopeDeg, normal, layZ, SV } = require('./HeightmapV2.js');
const OUT = path.join(SV, 'World', 'Details'); fs.mkdirSync(OUT, { recursive: true });
const FRACTION = Math.max(0, Math.min(1, parseFloat(process.argv[2] || '1')));
let seed = 1234567;
const rnd = () => { seed |= 0; seed = seed + 0x6D2B79F5 | 0; let t = Math.imul(seed ^ seed >>> 15, 1 | seed); t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t; return ((t ^ t >>> 14) >>> 0) / 4294967296; };
const rr = (a, b) => a + (b - a) * rnd();

// ---------------- meshes
function writeObj(name, V, F) {   // V [[x,y,z]], F [[a,b,c]] CCW seen from outside; smooth vertex normals
  const N = V.map(() => [0, 0, 0]);
  for (const [a, b, c] of F) { const u = V[b].map((x, i) => x - V[a][i]), w = V[c].map((x, i) => x - V[a][i]);
    const n = [u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0]]; for (const k of [a, b, c]) for (let i = 0; i < 3; i++) N[k][i] += n[i]; }
  const L = ['# ' + name];
  V.forEach(v => L.push('v ' + v.map(x => x.toFixed(2)).join(' ')));
  N.forEach(n => { const l = Math.hypot(...n) || 1; L.push('vn ' + n.map(x => (x / l).toFixed(4)).join(' ')); });
  // UVs (the OBJ importer ensures on faces without vt): box projection along the dominant normal axis, 1 UV = 1 m
  V.forEach((v, k) => { const n = N[k].map(Math.abs), ax = n[0] >= n[1] && n[0] >= n[2] ? 0 : n[1] >= n[2] ? 1 : 2, [a, b] = [[1, 2], [0, 2], [0, 1]][ax];
    L.push('vt ' + (v[a] / 100).toFixed(4) + ' ' + (v[b] / 100).toFixed(4)); });
  F.forEach(f => L.push('f ' + f.map(i => (i + 1) + '/' + (i + 1) + '/' + (i + 1)).join(' ')));
  fs.writeFileSync(path.join(OUT, name + '.obj'), L.join('\n'));
  return { verts: V.length, tris: F.length };
}
function icosphere(sub) {
  const t = (1 + Math.sqrt(5)) / 2; let V = [[-1, t, 0], [1, t, 0], [-1, -t, 0], [1, -t, 0], [0, -1, t], [0, 1, t], [0, -1, -t], [0, 1, -t], [t, 0, -1], [t, 0, 1], [-t, 0, -1], [-t, 0, 1]].map(v => { const l = Math.hypot(...v); return v.map(x => x / l); });
  let F = [[0, 11, 5], [0, 5, 1], [0, 1, 7], [0, 7, 10], [0, 10, 11], [1, 5, 9], [5, 11, 4], [11, 10, 2], [10, 7, 6], [7, 1, 8], [3, 9, 4], [3, 4, 2], [3, 2, 6], [3, 6, 8], [3, 8, 9], [4, 9, 5], [2, 4, 11], [6, 2, 10], [8, 6, 7], [9, 8, 1]];
  for (let s = 0; s < sub; s++) { const cache = {}, mid = (a, b) => { const k = a < b ? a + '_' + b : b + '_' + a; if (cache[k] !== undefined) return cache[k];
      const m = V[a].map((x, i) => (x + V[b][i]) / 2), l = Math.hypot(...m); V.push(m.map(x => x / l)); return cache[k] = V.length - 1; };
    const F2 = []; for (const [a, b, c] of F) { const ab = mid(a, b), bc = mid(b, c), ca = mid(c, a); F2.push([a, ab, ca], [b, bc, ab], [c, ca, bc], [ab, bc, ca]); } F = F2; }
  // icosahedron above is wound clockwise seen from outside -> flip to CCW
  return { V, F: F.map(([a, b, c]) => [a, c, b]) };
}
function hash3(x, y, z, s) { let h = Math.imul(x, 374761393) + Math.imul(y, 668265263) + Math.imul(z, 2147483647) + Math.imul(s, 1274126177); h = Math.imul(h ^ h >>> 13, 1274126177); return ((h ^ h >>> 16) >>> 0) / 4294967296; }
function vnoise(x, y, z, s) { const xi = Math.floor(x), yi = Math.floor(y), zi = Math.floor(z), fx = x - xi, fy = y - yi, fz = z - zi, sm = t => t * t * (3 - 2 * t);
  const u = sm(fx), v = sm(fy), w = sm(fz); let r = 0;
  for (let dx = 0; dx < 2; dx++) for (let dy = 0; dy < 2; dy++) for (let dz = 0; dz < 2; dz++)
    r += hash3(xi + dx, yi + dy, zi + dz, s) * (dx ? u : 1 - u) * (dy ? v : 1 - v) * (dz ? w : 1 - w);
  return r; }
const fbm = (p, s) => vnoise(p[0] * 1.6, p[1] * 1.6, p[2] * 1.6, s) * 0.55 + vnoise(p[0] * 3.7, p[1] * 3.7, p[2] * 3.7, s + 7) * 0.3 + vnoise(p[0] * 8, p[1] * 8, p[2] * 8, s + 13) * 0.15;
function rock(name, s, squash, R = 50) {   // ~1 m boulder, flat-ish bottom, origin at its base
  const { V, F } = icosphere(3);
  const P = V.map(v => { const d = 0.72 + 0.55 * fbm(v, s); const facet = 1 - 0.12 * Math.abs(Math.sin(v[0] * 5 + s) * Math.cos(v[1] * 4 - s));
    return [v[0] * R * d * facet * (1 + 0.15 * Math.sin(s)), v[1] * R * d * facet, v[2] * R * d * facet * squash]; });
  const zmin = -R * squash * 0.55; P.forEach(p => { if (p[2] < zmin) p[2] = zmin + (p[2] - zmin) * 0.15; });
  const lo = Math.min(...P.map(p => p[2])); P.forEach(p => p[2] -= lo);
  return writeObj(name, P, F);
}
function bush(name, s) {   // clump of lumpy spheres, ~1.3 m wide, 1 m high
  let V = [], F = []; const n = 6 + (s % 3);
  for (let k = 0; k < n; k++) { const a = k / n * Math.PI * 2 + s, rad = k === 0 ? 0 : rr(18, 38), r = k === 0 ? 48 : rr(28, 40);
    const cx = Math.cos(a) * rad, cy = Math.sin(a) * rad, cz = k === 0 ? 48 : rr(25, 45); const ico = icosphere(2), b = V.length;
    ico.V.forEach(v => { const d = 0.8 + 0.4 * fbm(v, s * 31 + k); V.push([cx + v[0] * r * d, cy + v[1] * r * d, Math.max(0, cz + v[2] * r * d * 0.85)]); });
    ico.F.forEach(f => F.push(f.map(i => i + b))); }
  return writeObj(name, V, F);
}
function box(name, sx, sy, sz, bottom = true) {   // axis box, origin at bottom centre (or centre)
  const z0 = bottom ? 0 : -sz / 2, V = [];
  for (const z of [z0, z0 + sz]) for (const y of [-sy / 2, sy / 2]) for (const x of [-sx / 2, sx / 2]) V.push([x, y, z]);
  const F = [[0, 2, 3], [0, 3, 1], [4, 5, 7], [4, 7, 6], [0, 1, 5], [0, 5, 4], [2, 6, 7], [2, 7, 3], [0, 4, 6], [0, 6, 2], [1, 3, 7], [1, 7, 5]];
  return writeObj(name, V, F);
}
function crate(name) {   // 100 cm crate: box with a raised frame on every face (12 edge beams + core)
  const V = [], F = [], add = (cx, cy, cz, sx, sy, sz) => { const b = V.length;
    for (const z of [cz - sz / 2, cz + sz / 2]) for (const y of [cy - sy / 2, cy + sy / 2]) for (const x of [cx - sx / 2, cx + sx / 2]) V.push([x, y, z]);
    [[0, 2, 3], [0, 3, 1], [4, 5, 7], [4, 7, 6], [0, 1, 5], [0, 5, 4], [2, 6, 7], [2, 7, 3], [0, 4, 6], [0, 6, 2], [1, 3, 7], [1, 7, 5]].forEach(f => F.push(f.map(i => i + b))); };
  add(0, 0, 50, 94, 94, 94);
  const e = 100, t = 9;
  for (const a of [-1, 1]) for (const b of [-1, 1]) { add(a * (e - t) / 2, b * (e - t) / 2, 50, t, t, e); add(0, a * (e - t) / 2, 50 + b * (e - t) / 2, e, t, t); add(a * (e - t) / 2, 0, 50 + b * (e - t) / 2, t, e, t); }
  return writeObj(name, V, F);
}
const meshes = {
  SM_Rock_A: rock('SM_Rock_A', 1, 0.75), SM_Rock_B: rock('SM_Rock_B', 2, 0.55), SM_Rock_C: rock('SM_Rock_C', 3, 0.9), SM_Rock_D: rock('SM_Rock_D', 4, 0.45),
  SM_Bush_A: bush('SM_Bush_A', 5), SM_Bush_B: bush('SM_Bush_B', 6),
  SM_Plank_W: box('SM_Plank_W', 260, 24, 6), SM_Beam_W: box('SM_Beam_W', 100, 18, 18, false), SM_Post_W: box('SM_Post_W', 14, 14, 140), SM_Crate_W: crate('SM_Crate_W'),
};

// ---------------- placement helpers
const W = []; // items
const item = (mesh, opts) => { const it = { mesh, col: !!opts.col, cull: opts.cull || [0, 0], tf: [] }; W.push(it); return it; };
const rockMeshes = ['SM_Rock_A', 'SM_Rock_B', 'SM_Rock_C', 'SM_Rock_D'];
const boulders = Object.fromEntries(rockMeshes.map(m => [m, item(m, { col: true, cull: [0, 0] })]));
const scree = Object.fromEntries(rockMeshes.map(m => [m + 's', Object.assign(item(m, { col: false, cull: [9000, 14000] }), { tag: 'scree' })]));
const bushes = { SM_Bush_A: item('SM_Bush_A', { cull: [16000, 22000] }), SM_Bush_B: item('SM_Bush_B', { cull: [16000, 22000] }) };
const planks = item('SM_Plank_W', { col: true, cull: [0, 0] }), beams = item('SM_Beam_W', { col: true, cull: [0, 0] }), posts = item('SM_Post_W', { col: true, cull: [0, 0] });
const PS = [471, -8816];   // the PlayerStart (cm)
const cavesCm = lay.caves.map(c => [c.x * 100, c.y * 100]);
const rivSeg = lay.rivers.map(rv => rv.pts.map(p => [p[0] * 100, p[1] * 100, layZ(p[2]), p[3] * 100]));
function riverDist(x, y) {   // [distance to the river centreline cm, half width cm, water z cm]
  let best = [1e12, 0, 0];
  for (const P of rivSeg) for (let i = 1; i < P.length; i++) { const a = P[i - 1], b = P[i], dx = b[0] - a[0], dy = b[1] - a[1], L2 = dx * dx + dy * dy;
    const t = Math.max(0, Math.min(1, ((x - a[0]) * dx + (y - a[1]) * dy) / L2)), d = Math.hypot(x - a[0] - t * dx, y - a[1] - t * dy);
    if (d < best[0]) best = [d, (a[3] + (b[3] - a[3]) * t) / 2, a[2] + (b[2] - a[2]) * t]; }
  return best; }
const lakeZ = layZ(lake().level); function lake() { return lay.lake; }
const LK = [lay.lake.x * 100, lay.lake.y * 100];
function underWater(x, y, g) { return Math.hypot(x - LK[0], y - LK[1]) < (lay.lake.Rmax + 60) * 100 && g < lakeZ + 25; }
function blocked(x, y, g, extra = 0) {   // keep-out zones shared by all scatter
  const E = 290000; if (Math.abs(x) > E || Math.abs(y) > E) return true;
  if (Math.hypot(x - PS[0], y - PS[1]) < 2500 + extra) return true;
  for (const p of lay.pads) if (Math.hypot(x - p.x * 100, y - p.y * 100) < (p.r + 6) * 100) return true;
  for (const c of cavesCm) if (Math.hypot(x - c[0], y - c[1]) < 4500) return true;
  if (underWater(x, y, g)) return true;
  return false; }
const tilt = (n, k) => { const v = [n[0] * k, n[1] * k, 1 - k + n[2] * k], l = Math.hypot(...v); return v.map(x => x / l); };
function put(it, x, y, s, sink, k, sxyz) {   // sink = fraction of the scaled ~1 m height pushed into the ground
  const g = groundCm(x, y), n = tilt(normal(x, y), k), sc = sxyz || [s * rr(0.85, 1.15), s * rr(0.85, 1.15), s * rr(0.8, 1.1)];
  it.tf.push([Math.round(x), Math.round(y), Math.round(g - sink * 100 * sc[2]), Math.round(rr(0, 360)), +n[0].toFixed(3), +n[1].toFixed(3), +n[2].toFixed(3), +sc[0].toFixed(2), +sc[1].toFixed(2), +sc[2].toFixed(2)]);
}
const pick = o => { const k = Object.keys(o); return o[k[Math.floor(rnd() * k.length)]]; };
const N = n => Math.round(n * FRACTION);
const stats = {};
const count = (k) => stats[k] = (stats[k] || 0) + 1;

// 1) volcano flanks: boulders + scree (not inside the crater)
for (const v of lay.volcanoes) {
  for (let i = 0, made = 0; i < 40000 && made < N(v.R * 0.9); i++) {
    const a = rr(0, Math.PI * 2), d = Math.sqrt(rr(0.04, 1.1)) * v.R; if (d < v.rc + 25) continue;
    const x = (v.x + Math.cos(a) * d) * 100, y = (v.y + Math.sin(a) * d) * 100, g = groundCm(x, y); if (blocked(x, y, g)) continue;
    put(pick(boulders), x, y, rr(2, 7) * (d < v.R * 0.6 ? 1.3 : 1), 0.25, 0.5); made++; count('volcano_boulders'); }
  for (let i = 0, made = 0; i < 80000 && made < N(v.R * 1.4); i++) {
    const a = rr(0, Math.PI * 2), d = Math.sqrt(rr(0.02, 1.15)) * v.R; if (d < v.rc + 10) continue;
    const x = (v.x + Math.cos(a) * d) * 100, y = (v.y + Math.sin(a) * d) * 100, g = groundCm(x, y); if (blocked(x, y, g)) continue;
    put(pick(scree), x, y, rr(0.4, 1.3), 0.2, 0.9); made++; count('volcano_scree'); }
}
// 2) cliffs / steep slopes anywhere: boulders at and below the steep faces
for (let i = 0, made = 0; i < 400000 && made < N(3000); i++) {
  const x = rr(-290000, 290000), y = rr(-290000, 290000), s = slopeDeg(x, y); if (s < 28 || rnd() > (s - 28) / 20) continue;
  const g = groundCm(x, y); if (blocked(x, y, g) || riverDist(x, y)[0] < riverDist(x, y)[1] + 300) continue;
  put(pick(boulders), x, y, rr(1.5, 5), 0.3, 0.6); made++; count('cliff_boulders');
  for (let k = 0; k < 3; k++) { const x2 = x + rr(-1500, 1500), y2 = y + rr(-1500, 1500), g2 = groundCm(x2, y2); if (blocked(x2, y2, g2)) continue; put(pick(scree), x2, y2, rr(0.3, 0.9), 0.2, 0.9); count('cliff_scree'); }
}
// 3) lone boulders in the open land
for (let i = 0, made = 0; i < 200000 && made < N(1500); i++) {
  const x = rr(-290000, 290000), y = rr(-290000, 290000), g = groundCm(x, y); if (slopeDeg(x, y) > 25 || blocked(x, y, g, 1500)) continue;
  const rd = riverDist(x, y); if (rd[0] < rd[1] + 400) continue;
  put(pick(boulders), x, y, rr(0.9, 2.6), 0.3, 0.4); made++; count('open_boulders');
}
// 4) river banks: stones just outside the water line, both sides
for (const P of rivSeg) for (let i = 1; i < P.length; i++) {
  const a = P[i - 1], b = P[i], dx = b[0] - a[0], dy = b[1] - a[1], L = Math.hypot(dx, dy), nx = -dy / L, ny = dx / L;
  const n = Math.round(L / 450 * FRACTION);
  for (let k = 0; k < n; k++) { const t = rnd(), side = rnd() < 0.5 ? -1 : 1, hw = (a[3] + (b[3] - a[3]) * t) / 2, off = hw + rr(-40, 350);
    const x = a[0] + dx * t + nx * off * side, y = a[1] + dy * t + ny * off * side, g = groundCm(x, y); if (blocked(x, y, g)) continue;
    put(pick(scree), x, y, rr(0.3, 1.1), 0.3, 0.8); count('river_stones');
    if (rnd() < 0.08) { put(pick(boulders), x + nx * side * 150, y + ny * side * 150, rr(1, 2), 0.35, 0.5); count('river_boulders'); } }
}
// 5) lake shore ring (where the ground meets the water level)
for (let i = 0, made = 0; i < 60000 && made < N(700); i++) {
  const a = rr(0, Math.PI * 2), d = rr(lay.lake.R * 0.8, lay.lake.Rmax + 40) * 100, x = LK[0] + Math.cos(a) * d, y = LK[1] + Math.sin(a) * d, g = groundCm(x, y);
  if (g < lakeZ - 30 || g > lakeZ + 120) continue;
  const E = 290000; if (Math.abs(x) > E || Math.abs(y) > E || Math.hypot(x - PS[0], y - PS[1]) < 2500) continue;
  put(rnd() < 0.1 ? pick(boulders) : pick(scree), x, y, rr(0.3, 1.4), 0.3, 0.8); made++; count('lake_stones');
}
// 6) bush clusters on gentle, grassy ground (not on volcanoes, not on the high plateau)
for (let i = 0, made = 0; i < 300000 && made < N(4500); i++) {
  const x = rr(-290000, 290000), y = rr(-290000, 290000), g = groundCm(x, y);
  if (slopeDeg(x, y) > 22 || g > 11000 || blocked(x, y, g, -1700)) continue;
  if (lay.volcanoes.some(v => Math.hypot(x / 100 - v.x, y / 100 - v.y) < v.R * 0.95)) continue;
  const rd = riverDist(x, y); if (rd[0] < rd[1] + 150) continue;
  made++; const n = 2 + Math.floor(rnd() * 7);
  for (let k = 0; k < n; k++) { const x2 = x + rr(-900, 900), y2 = y + rr(-900, 900), g2 = groundCm(x2, y2);
    if (blocked(x2, y2, g2, -1700) || slopeDeg(x2, y2) > 26) continue; const r2 = riverDist(x2, y2); if (r2[0] < r2[1] + 120) continue;
    put(pick(bushes), x2, y2, rr(0.6, 1.5), 0.08, 0.6); count('bushes'); }
}
// 7) plank bridges over the rivers (rivers have no collision: these give a dry crossing near the bases)
const bridges = [];
function bridge(riverIdx, ptIdx) {
  const P = rivSeg[riverIdx], c = P[ptIdx], a = P[Math.max(0, ptIdx - 1)], b = P[Math.min(P.length - 1, ptIdx + 1)];
  const tx = b[0] - a[0], ty = b[1] - a[1], tl = Math.hypot(tx, ty), ux = tx / tl, uy = ty / tl;   // river direction
  const dx = -uy, dy = ux, len = c[3] + 900, yawDeck = Math.atan2(dy, dx) * 180 / Math.PI;           // deck runs across the river
  const end = s => [c[0] + dx * s * len / 2, c[1] + dy * s * len / 2];
  const gA = groundCm(...end(-1)), gB = groundCm(...end(1)), minZ = c[2] + 60;
  const deckZ = t => Math.max(gA + (gB - gA) * t + 8, minZ);   // top of the beams at t in 0..1
  const yawPlank = Math.atan2(uy, ux) * 180 / Math.PI;         // planks lie along the river direction
  for (let s = -len / 2; s <= len / 2; s += 30) { const t = (s + len / 2) / len, x = c[0] + dx * s, y = c[1] + dy * s;
    planks.tf.push([Math.round(x), Math.round(y), Math.round(deckZ(t)), +yawPlank.toFixed(1), 0, 0, 1, 1, rr(0.95, 1.05).toFixed(2) * 1, 1]); }
  for (const side of [-1, 1]) {   // two stringers under the planks + posts and a hand rail
    for (let s = -len / 2; s < len / 2; s += 100) { const t = (s + 50 + len / 2) / len, x = c[0] + dx * (s + 50) + ux * side * 95, y = c[1] + dy * (s + 50) + uy * side * 95;
      beams.tf.push([Math.round(x), Math.round(y), Math.round(deckZ(t) - 9), +yawDeck.toFixed(1), 0, 0, 1, 1.02, 1, 1]); }
    for (let s = -len / 2; s <= len / 2 + 1; s += 250) { const t = (s + len / 2) / len, x = c[0] + dx * s + ux * side * 120, y = c[1] + dy * s + uy * side * 120;
      posts.tf.push([Math.round(x), Math.round(y), Math.round(Math.min(deckZ(t), groundCm(x, y)) - 20), 0, 0, 0, 1, 1, 1, (deckZ(t) + 100 - Math.min(deckZ(t), groundCm(x, y)) + 20) / 140]); }
    for (let s = -len / 2; s < len / 2; s += 100) { const t = (s + 50 + len / 2) / len, x = c[0] + dx * (s + 50) + ux * side * 120, y = c[1] + dy * (s + 50) + uy * side * 120;
      beams.tf.push([Math.round(x), Math.round(y), Math.round(deckZ(t) + 95), +yawDeck.toFixed(1), 0, 0, 1, 1.02, 0.6, 0.6]); }
  }
  bridges.push({ river: lay.rivers[riverIdx].name, at: [Math.round(c[0]), Math.round(c[1])], len_m: +(len / 100).toFixed(1), banks_cm: [Math.round(gA), Math.round(gB)], water_cm: Math.round(c[2]), deck_cm: [Math.round(deckZ(0)), Math.round(deckZ(1))] });
}
function nearestIdx(ri, x, y) { let b = 1e12, bi = 0; rivSeg[ri].forEach((p, i) => { const d = Math.hypot(p[0] - x, p[1] - y); if (d < b) { b = d; bi = i; } }); return bi; }
bridge(0, nearestIdx(0, PS[0], PS[1]));                 // River_A, closest to the spawn / town
bridge(0, Math.max(1, nearestIdx(0, 62000, 52000) - 12)); // River_A, towards Home (a bit upstream of the lake mouth)
bridge(1, nearestIdx(1, 62000, 52000));                 // River_B, closest to Home
// 8) camp fire ring at the Camp pad (stones + 3 beam seats)
const camp = lay.pads.find(p => p.name === 'Camp'), cx = camp.x * 100 + 800, cy = camp.y * 100;
for (let k = 0; k < 11; k++) { const a = k / 11 * Math.PI * 2; put(scree.SM_Rock_As, cx + Math.cos(a) * 110, cy + Math.sin(a) * 110, 0.32, 0.25, 1); }
for (let k = 0; k < 3; k++) { const a = k / 3 * Math.PI * 2 + 0.4, x = cx + Math.cos(a) * 320, y = cy + Math.sin(a) * 320;
  beams.tf.push([Math.round(x), Math.round(y), Math.round(groundCm(x, y) + 15), +((a * 180 / Math.PI) + 90).toFixed(1), 0, 0, 1, 2.2, 1.8, 1.8]); }

const items = W.filter(it => it.tf.length);
const res = { meshes, stats, bridges, camp_fire: [Math.round(cx), Math.round(cy)], fraction: FRACTION, items };
fs.writeFileSync(path.join(SV, 'World', 'Details_points.json'), JSON.stringify(res));
console.log(JSON.stringify({ meshes, stats, bridges, instances: items.reduce((a, it) => a + it.tf.length, 0), perMesh: items.map(it => it.mesh + (it.tag ? '(scree)' : '') + ':' + it.tf.length) }, null, 1));
