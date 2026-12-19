// Branching caves for L_World_V2 (19.12.2026): signed distance field of tunnels + halls -> surface nets mesh. Per system writes to Saved/World/CaveNet:
//   SM_CaveNet_<name>.obj   interior (inward faces, trimmed to the part under the terrain)      -> StaticMeshActor, complex collision
//   SM_CaveMouth_<mouth>.obj  closed cutter around one mouth (same grid = same vertices as the interior) -> Boolean Subtract modifier
// and CaveNet.json (mouths, lights, lava/water discs, centreline probes, mine frames, breach report). World metres, Z = HeightmapV2 groundCm/100.
// Breach test: apart from the first BREACH_OK metres at a mouth no part of a cave may reach the terrain surface.
// Usage: node Tests/World/GenCaveNet.js
const fs = require('fs'), path = require('path');
const { groundCm, SV } = require('./HeightmapV2.js');
const OUT = path.join(SV, 'World', 'CaveNet'); fs.mkdirSync(OUT, { recursive: true });
const G = (x, y) => groundCm(x * 100, y * 100) / 100, C = 0.8, BREACH_OK = 14, MOUTH_R = 24;
const hash = (x, y, z) => { let h = Math.imul(x, 374761393) + Math.imul(y, 668265263) + Math.imul(z, 1440662683); h = Math.imul(h ^ h >>> 13, 1274126177); return ((h ^ h >>> 16) >>> 0) / 4294967296; };
const sm = t => t * t * (3 - 2 * t), ss = (a, b, x) => sm(Math.min(1, Math.max(0, (x - a) / (b - a))));
function vn(x, y, z) { const X = Math.floor(x), Y = Math.floor(y), Z = Math.floor(z), u = sm(x - X), v = sm(y - Y), w = sm(z - Z); let r = 0;
  for (let i = 0; i < 2; i++) for (let j = 0; j < 2; j++) for (let k = 0; k < 2; k++) r += hash(X + i, Y + j, Z + k) * (i ? u : 1 - u) * (j ? v : 1 - v) * (k ? w : 1 - w); return r; }
const D2R = Math.PI / 180;

// ---------------- systems. tunnel: {m: mouth name, at:[x,y], yaw, via:[[x,y],...], to:[x,y], z1: floor at the end (world m), w, h}; hall: {c:[x,y], z, a, b, h, pit, fill}
const H0 = 11; // layout height -> world metres
const systems = [
  { name: 'Volcano_East', tone: 'lava', halls: [{ c: [1562, -1455], z: 72 + H0, a: 34, b: 30, h: 25, pit: 15, fill: 'lava', pillars: [[20, 9, 3], [-19, -12, 3.5], [3, -23, 2.5]] }, { c: [1440, -1545], z: 69 + H0, a: 13, b: 11, h: 11 }],
    tunnels: [{ m: 'Cave_VolcanoE_West', at: [1350, -1480], yaw: -55, via: [[1378, -1518], [1440, -1545], [1495, -1500]], to: [1538, -1468], z1: 72 + H0 },
      { m: 'Cave_VolcanoE_North', at: [1670, -1230], yaw: -45, via: [[1692, -1258], [1690, -1330], [1640, -1390]], to: [1583, -1442], z1: 72 + H0 },
      { m: 'Cave_VolcanoE_Upper', at: [1580, -1350], yaw: -35, via: [[1604, -1370], [1612, -1400]], to: [1576, -1436], z1: 72 + H0 }] },
  { name: 'Volcano_West', tone: 'lava', halls: [{ c: [-1425, -1345], z: 258 + H0, a: 32, b: 28, h: 24, pit: 14, fill: 'lava', pillars: [[19, -9, 3], [-17, 13, 3], [-8, -21, 2.5]] }, { c: [-1450, -1440], z: 278 + H0, a: 11, b: 10, h: 10 }],
    tunnels: [{ m: 'Cave_VolcanoW_North', at: [-1330, -1250], yaw: 171, via: [[-1362, -1247], [-1410, -1275]], to: [-1418, -1324], z1: 258 + H0 },
      { m: 'Cave_VolcanoW_East', at: [-1270, -1330], yaw: -135, via: [[-1295, -1355], [-1345, -1370]], to: [-1403, -1352], z1: 258 + H0 },
      { m: 'Cave_VolcanoW_South', at: [-1400, -1530], yaw: 110, via: [[-1410, -1503], [-1450, -1440], [-1455, -1395]], to: [-1436, -1364], z1: 258 + H0 }] },
  { name: 'Crystal', tone: 'crystal', halls: [{ c: [-75, 1225], z: 27 + H0, a: 19, b: 16, h: 15 }, { c: [-150, 1262], z: 24 + H0, a: 12, b: 14, h: 11 }, { c: [2, 1268], z: 31 + H0, a: 11, b: 10, h: 9 }],
    tunnels: [{ m: 'Cave_Crystal', at: [-90, 1130], yaw: 91, via: [[-90, 1162], [-104, 1192]], to: [-80, 1216], z1: 27 + H0 },
      { from: [-88, 1232, 27 + H0], via: [[-118, 1236]], to: [-146, 1256], z1: 24 + H0, w: 3.4, h: 4.4 }, { from: [-62, 1232, 27 + H0], via: [[-35, 1238], [-20, 1262]], to: [-2, 1267], z1: 31 + H0, w: 3.2, h: 4.2 }] },
  { name: 'Through', tone: 'warm', halls: [{ c: [452, 1298], z: 38 + H0, a: 24, b: 20, h: 18, pillars: [[8, 5, 2.6], [-9, -4, 3]] }],
    tunnels: [{ m: 'Cave_Through_West', at: [310, 1170], yaw: 100, via: [[304, 1203], [335, 1245], [390, 1262]], to: [438, 1292], z1: 38 + H0 },
      { m: 'Cave_Through_East', at: [600, 1250], yaw: 117, via: [[585, 1279], [548, 1318], [505, 1302]], to: [466, 1302], z1: 38 + H0 }] },
  { name: 'Pool', tone: 'pool', halls: [{ c: [-725, 1338], z: 22 + H0, a: 25, b: 21, h: 16, pit: 14, fill: 'water' }],
    tunnels: [{ m: 'Cave_Pool', at: [-810, 1200], yaw: 56, via: [[-792, 1227], [-795, 1270], [-762, 1300]], to: [-741, 1322], z1: 22 + H0 }] },
  { name: 'Mine', tone: 'mine', halls: [{ c: [-300, 1322], z: 34 + H0, a: 13, b: 12, h: 10 }, { c: [-396, 1318], z: 33 + H0, a: 10, b: 9, h: 8 }],
    tunnels: [{ m: 'Cave_Mine', at: [-380, 1190], yaw: 69, via: [[-368, 1221], [-345, 1262]], to: [-306, 1312], z1: 34 + H0, w: 3.8, h: 5 }, { from: [-345, 1262, 34.5 + H0], via: [[-370, 1280]], to: [-392, 1310], z1: 33 + H0, w: 3.4, h: 4.6 }] },
];
function spline(P) { const o = []; for (let i = 0; i < P.length - 1; i++) { const a = P[Math.max(0, i - 1)], b = P[i], c = P[i + 1], d = P[Math.min(P.length - 1, i + 2)], n = Math.ceil(Math.hypot(c[0] - b[0], c[1] - b[1]) / 2);
  for (let k = 0; k < n; k++) { const t = k / n, f = q => .5 * (2 * b[q] + (c[q] - a[q]) * t + (2 * a[q] - 5 * b[q] + 4 * c[q] - d[q]) * t * t + (3 * b[q] - a[q] - 3 * c[q] + d[q]) * t * t * t); o.push([f(0), f(1)]); } } o.push(P[P.length - 1].slice()); return o; }
function buildPaths(S) { for (const t of S.tunnels) { const mw = t.w || 4.4, mh = t.h || 5.6; let P, z0, s0 = 0;
    if (t.m) { const u = [Math.cos(t.yaw * D2R), Math.sin(t.yaw * D2R)]; t.u = u; z0 = Math.min(...[0, 2, 4, 6, 8].map(d => G(t.at[0] - d * u[0], t.at[1] - d * u[1]))) - .25; /* doorway floor at the foot of the slope in front */ t.z0 = z0; s0 = -8;
      P = [[t.at[0] - 8 * u[0], t.at[1] - 8 * u[1]], t.at, [t.at[0] + 16 * u[0], t.at[1] + 16 * u[1]], ...t.via.slice(1), t.to]; } else { P = [t.from.slice(0, 2), ...t.via, t.to]; z0 = t.from[2]; }
    const L = spline(P); let s = s0; t.path = L.map((p, i) => { if (i) s += Math.hypot(p[0] - L[i - 1][0], p[1] - L[i - 1][1]); return { x: p[0], y: p[1], s }; }); t.len = s;
    for (const p of t.path) { p.z = z0 + (t.z1 - z0) * (t.m ? ss(3, t.len, p.s) * .5 + .5 * Math.min(1, Math.max(0, (p.s - 3) / (t.len - 3))) : Math.max(0, p.s) / t.len); p.w = mw * (1 + .22 * Math.sin(p.s / 9 + mw)); p.h = mh * (1 + .18 * Math.sin(p.s / 13 + 1)); }
    t.slope = Math.max(...t.path.slice(1).map((p, i) => Math.atan2(Math.abs(p.z - t.path[i].z), Math.max(.01, Math.hypot(p.x - t.path[i].x, p.y - t.path[i].y))) / D2R)); } }
const smin = (a, b, k) => { const h = Math.max(0, k - Math.abs(a - b)) / k; return Math.min(a, b) - h * h * k / 4; };
function field(S) { return (x, y, z) => { let D = 1e3;
    const rough = (vn(x / 5.5, y / 5.5, z / 5.5) - .5) * 2.2 + (vn(x / 2, y / 2, z / 2) - .5) * .8, bump = (vn(x / 3, y / 3, 7) - .5) * .35;
    for (const t of S.tunnels) { const P = t.path; let b = 1e9, q = null; for (let i = 1; i < P.length; i++) { const a = P[i - 1], c = P[i], dx = c.x - a.x, dy = c.y - a.y, k = Math.max(0, Math.min(1, ((x - a.x) * dx + (y - a.y) * dy) / (dx * dx + dy * dy || 1))), ex = x - a.x - k * dx, ey = y - a.y - k * dy, d = ex * ex + ey * ey; if (d < b) { b = d; q = [a, c, k]; } }
      const [a, c, k] = q, I = n => a[n] + (c[n] - a[n]) * k, w = I('w'), h = I('h'), f = I('z'), v = z - f; if (b > 3600) { D = Math.min(D, Math.sqrt(b) - w); continue; }
      const d1 = (Math.hypot(Math.sqrt(b) / w, Math.max(0, v) / h) - 1) * Math.min(w, h) + rough * .55; D = smin(D, Math.max(d1, -v + bump), 1.2); }
    for (const H of S.halls) { const dx = x - H.c[0], dy = y - H.c[1], r = Math.hypot(dx, dy), e = Math.hypot(dx / H.a, dy / H.b); let f = H.z; if (H.pit) f -= 2.6 * (1 - ss(H.pit - 5, H.pit, r)); const v = z - f;
      let d = Math.max((Math.hypot(e, Math.max(0, z - H.z) / H.h) - 1) * Math.min(H.a, H.b, H.h) + rough * 1.5, -v + bump);
      for (const [px, py, pr] of H.pillars || []) { const k = Math.max(0, Math.min(1, (z - H.z) / H.h)), R = pr * (1 + 1.6 * Math.pow(Math.abs(k * 2 - .8), 2.2)); d = Math.max(d, R - Math.hypot(dx - px, dy - py) + rough * .5); }
      D = smin(D, d, 1.2); }
    return D; }; }
// surface nets on the lattice C (air = negative); returns verts + CCW outward (away from the air) quads split in triangles
function nets(f, lo, n) { const [nx, ny, nz] = n, id = (i, j, k) => i + nx * (j + ny * k), A = new Float32Array(nx * ny * nz).fill(5), B = 6, at = (i, j, k) => f((lo[0] + i) * C, (lo[1] + j) * C, (lo[2] + k) * C);
  for (let K = 0; K < nz; K += B) for (let J = 0; J < ny; J += B) for (let I = 0; I < nx; I += B) { const c = at(I + B / 2, J + B / 2, K + B / 2), far = Math.abs(c) > B * C * 2.6;
    for (let k = K; k < Math.min(nz, K + B); k++) for (let j = J; j < Math.min(ny, J + B); j++) for (let i = I; i < Math.min(nx, I + B); i++) A[id(i, j, k)] = far ? c : at(i, j, k) || 1e-6; }
  const vi = new Int32Array(nx * ny * nz).fill(-1), V = [], F = [];
  for (let k = 0; k < nz - 1; k++) for (let j = 0; j < ny - 1; j++) for (let i = 0; i < nx - 1; i++) { let c = 0, s = [0, 0, 0];
    const E = (a, b) => { const u = A[id(i + a[0], j + a[1], k + a[2])], w = A[id(i + b[0], j + b[1], k + b[2])]; if (u < 0 !== w < 0) { const t = u / (u - w); c++; for (let q = 0; q < 3; q++) s[q] += a[q] + (b[q] - a[q]) * t; } };
    for (let a = 0; a < 2; a++) for (let b = 0; b < 2; b++) { E([0, a, b], [1, a, b]); E([a, 0, b], [a, 1, b]); E([a, b, 0], [a, b, 1]); }
    if (c) { vi[id(i, j, k)] = V.length; V.push([(lo[0] + i + s[0] / c) * C, (lo[1] + j + s[1] / c) * C, (lo[2] + k + s[2] / c) * C]); } }
  const quad = (a, b, c, d, fl) => { const q = fl ? [a, d, c, b] : [a, b, c, d]; F.push([q[0], q[1], q[2]], [q[0], q[2], q[3]]); };
  for (let k = 1; k < nz - 1; k++) for (let j = 1; j < ny - 1; j++) for (let i = 1; i < nx - 1; i++) { const a = A[id(i, j, k)] < 0;
    if (a !== A[id(i + 1, j, k)] < 0) quad(vi[id(i, j - 1, k - 1)], vi[id(i, j, k - 1)], vi[id(i, j, k)], vi[id(i, j - 1, k)], !a);
    if (a !== A[id(i, j + 1, k)] < 0) quad(vi[id(i - 1, j, k - 1)], vi[id(i - 1, j, k)], vi[id(i, j, k)], vi[id(i, j, k - 1)], !a);
    if (a !== A[id(i, j, k + 1)] < 0) quad(vi[id(i - 1, j - 1, k)], vi[id(i, j - 1, k)], vi[id(i, j, k)], vi[id(i - 1, j, k)], !a); }
  return { V, F }; }
function volume(V, F) { const o = V[0] || [0, 0, 0]; let v = 0; for (const [a, b, c] of F) { const [A, B, D] = [a, b, c].map(i => V[i].map((x, q) => x - o[q])); v += (A[0] * (B[1] * D[2] - B[2] * D[1]) - A[1] * (B[0] * D[2] - B[2] * D[0]) + A[2] * (B[0] * D[1] - B[1] * D[0])) / 6; } return v; }
function openEdges(F) { const E = new Set(F.flatMap(f => [0, 1, 2].map(i => f[i] + ',' + f[(i + 1) % 3]))); let b = 0; for (const e of E) { const [a, c] = e.split(','); if (!E.has(c + ',' + a)) b++; } return b; }
// OBJ in cm around the origin O, Y negated (the importer mirrors Y); negating Y flips the winding, so faces are reversed here to keep their side
function writeObj(file, V, F, O, f, inward) { const used = new Map(), L = []; F.forEach(t => t.forEach(i => { if (!used.has(i)) { used.set(i, L.length); L.push(i); } }));
  const e = .4, N = L.map(i => { const [x, y, z] = V[i], n = [f(x + e, y, z) - f(x - e, y, z), f(x, y + e, z) - f(x, y - e, z), f(x, y, z + e) - f(x, y, z - e)], l = Math.hypot(...n) || 1; return n.map(q => q / l * (inward ? -1 : 1)); });
  const s = ['o ' + path.basename(file, '.obj')]; L.forEach(i => s.push(`v ${((V[i][0] - O[0]) * 100).toFixed(1)} ${(-(V[i][1] - O[1]) * 100).toFixed(1)} ${((V[i][2] - O[2]) * 100).toFixed(1)}`));
  L.forEach((i, k) => { const n = N[k].map(Math.abs), [x, y, z] = V[i].map(q => q / 4), [a, b] = n[2] > .6 ? [x, y] : n[0] > n[1] ? [y, z] : [x, z]; s.push(`vt ${a.toFixed(4)} ${b.toFixed(4)}`); });
  N.forEach(n => s.push(`vn ${n[0].toFixed(4)} ${(-n[1]).toFixed(4)} ${n[2].toFixed(4)}`));
  F.forEach(t => { const q = inward ? t : [t[0], t[2], t[1]]; s.push('f ' + q.map(i => { const k = used.get(i) + 1; return k + '/' + k + '/' + k; }).join(' ')); });   // outward CCW + Y mirror = reversed
  fs.writeFileSync(path.join(OUT, file), s.join('\n')); }
const result = { systems: [] }; let fail = 0;
for (const S of systems) { buildPaths(S); const f = field(S), mouths = S.tunnels.filter(t => t.m), O = [Math.round(S.halls[0].c[0]), Math.round(S.halls[0].c[1]), Math.round(S.halls[0].z)];
  const pts = [...S.tunnels.flatMap(t => t.path.map(p => [p.x, p.y, p.z, 8, p.h + 4])), ...S.halls.map(h => [h.c[0], h.c[1], h.z, Math.max(h.a, h.b) + 6, h.h + 5])];
  const lo = [0, 1].map(q => Math.floor(Math.min(...pts.map(p => p[q] - p[3])) / C)).concat(Math.floor((Math.min(...pts.map(p => p[2])) - 6) / C)), hi = [0, 1].map(q => Math.ceil(Math.max(...pts.map(p => p[q] + p[3])) / C)).concat(Math.ceil(Math.max(...pts.map(p => p[2] + p[4])) / C));
  const M = nets(f, lo, hi.map((h, q) => h - lo[q] + 1)); const oe = openEdges(M.F), vol = volume(M.V, M.F);
  // breach report: distance (m) from the nearest mouth of everything that reaches the surface
  let worst = 0, cover = 1e9, wp = null; for (const v of M.V) { const cov = G(v[0], v[1]) - v[2], in_ = Math.min(...mouths.map(t => { const a = (v[0] - t.at[0]) * t.u[0] + (v[1] - t.at[1]) * t.u[1]; return a < 0 && Math.hypot(v[0] - t.at[0], v[1] - t.at[1]) < 20 ? 0 : Math.hypot(v[0] - t.at[0], v[1] - t.at[1]); })); if (cov < .5 && in_ > worst) { worst = in_; wp = v; } if (in_ > 25 && cov < cover) cover = cov; }
  const gz = M.V.map(v => G(v[0], v[1])), keep = M.F.filter(t => t.some(i => M.V[i][2] < gz[i])), VT = M.V.map((v, i) => v[2] > gz[i] + .05 ? [v[0], v[1], gz[i] + .05] : v);   // the rim is snapped onto the terrain: no fins at the mouth
  writeObj(`SM_CaveNet_${S.name}.obj`, VT, keep, O, f, true);
  const ms = mouths.map(t => { const g = (x, y, z) => Math.max(f(x, y, z), Math.hypot(x - t.at[0], y - t.at[1], z - t.z0 - 2) - MOUTH_R), c = [t.at[0], t.at[1], t.z0 + 2], l = c.map(q => Math.floor((q - MOUTH_R - 2) / C)), n = c.map((q, i) => Math.ceil((q + MOUTH_R + 2) / C) - l[i] + 1), T = nets(g, l, n);
    const moe = openEdges(T.F), mv = volume(T.V, T.F); writeObj(`SM_CaveMouth_${t.m}.obj`, T.V, T.F, [t.at[0], t.at[1], t.z0], g, false); if (moe || mv <= 0) fail++;
    return { name: t.m, loc: [t.at[0] * 100, t.at[1] * 100, t.z0 * 100], yaw: t.yaw, open_edges: moe, volume: Math.round(mv), tris: T.F.length }; });
  const probes = S.tunnels.flatMap((t, ti) => t.path.filter((p, i) => p.s > 18 && i % 5 === 0).map(p => ({ t: ti, s: Math.round(p.s), x: p.x * 100, y: p.y * 100, floor: p.z * 100, w: p.w * 100, h: p.h * 100 })));
  const yawAt = (t, i) => { const a = t.path[Math.max(0, i - 1)], b = t.path[Math.min(t.path.length - 1, i + 1)]; return Math.atan2(b.y - a.y, b.x - a.x) / D2R; };
  const lights = S.tunnels.flatMap(t => { const o = []; let next = t.m ? 14 : 12; t.path.forEach(p => { if (p.s >= next && p.s < t.len - 8) { o.push([p.x * 100, p.y * 100, (p.z + p.h * .7) * 100, 'tunnel']); next += 34; } }); return o; }).concat(S.halls.map(h => [h.c[0] * 100, h.c[1] * 100, (h.z + (h.fill === 'lava' ? h.h * .5 : h.h * .6)) * 100, h.fill || (h.a > 15 ? 'hall' : 'room')]));
  const frames = S.name === 'Mine' ? S.tunnels.flatMap(t => { const o = []; let next = t.m ? 9 : 10; t.path.forEach((p, i) => { if (p.s >= next && p.s < t.len - 7) { o.push({ x: p.x * 100, y: p.y * 100, z: p.z * 100, yaw: yawAt(t, i), w: p.w * 100, h: p.h * 100 }); next += 11; } }); return o; }) : [];
  if (oe || vol <= 0 || worst > BREACH_OK || cover < 3) fail++;
  console.log(S.name, 'tris', keep.length, 'vol', Math.round(vol), 'open', oe, '| surface reached up to', worst.toFixed(1), 'm from a mouth', wp && wp.map(q => q.toFixed(0)).join(','), '| min cover beyond 25 m:', cover.toFixed(1), 'm | len', S.tunnels.map(t => Math.round(t.len)).join('+'), '| max slope', S.tunnels.map(t => t.slope.toFixed(0)).join('/'), '| mouths', ms.map(m => `${m.open_edges}/${m.volume}`).join(' '));
  result.systems.push({ name: S.name, tone: S.tone, origin: O.map(q => q * 100), tris: keep.length, mouths: ms, probes, lights, frames, breach_m: +worst.toFixed(1), min_cover_m: +cover.toFixed(1),
    halls: S.halls.map(h => ({ c: [h.c[0] * 100, h.c[1] * 100, h.z * 100], a: h.a * 100, b: h.b * 100, h: h.h * 100 })), discs: S.halls.filter(h => h.fill).map(h => ({ kind: h.fill, at: [h.c[0] * 100, h.c[1] * 100, (h.z - .9) * 100], r: (h.pit - 1) * 100 })) }); }
fs.writeFileSync(path.join(OUT, 'CaveNet.json'), JSON.stringify(result)); console.log(fail ? 'FAIL ' + fail : 'ALL OK'); process.exitCode = fail ? 1 : 0;
