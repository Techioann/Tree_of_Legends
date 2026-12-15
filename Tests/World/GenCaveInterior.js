// Cave interiors for L_World_V2 -> Saved/World/SM_CaveIn_<cave>.obj (cm, local to the cave ModifierActor, same axes as SM_CaveCut).
// Why: the Mesh Terrain is a heightfield SURFACE, not a solid. The Boolean modifier only cuts the hole into the cliff face; behind it is
// the void under the terrain (player falls through - WorldV2PIE.py 15.12.2026). This mesh is the same tube as SM_CaveCut with inward
// faces (floor/walls/ceiling), trimmed to the part that lies under the terrain, so it fills exactly the hole the Boolean cut.
// Input: Saved/World/L_World_V2.png + layout (heights), Saved/BuildCavesV2.json (cave actor loc cm + yaw from the editor build).
// Usage: node Tests/World/GenCaveInterior.js
const fs = require('fs'), path = require('path'), zlib = require('zlib');
const SV = path.join(__dirname, '..', '..', 'Saved');
const lay = JSON.parse(fs.readFileSync(path.join(SV, 'World', 'L_World_V2_layout.json'), 'utf8'));
const caves = JSON.parse(fs.readFileSync(path.join(SV, 'BuildCavesV2.json'), 'utf8')).caves;
const { V, F } = require('./GenCaveCut.js');
// ---- heightmap (16-bit gray PNG written by GenTerrainV2.js: filter 0 on every row)
const png = fs.readFileSync(path.join(SV, 'World', 'L_World_V2.png'));
let o = 8, idat = [], RES = 0;
while (o < png.length) { const len = png.readUInt32BE(o), type = png.toString('ascii', o + 4, o + 8);
  if (type === 'IHDR') RES = png.readUInt32BE(o + 8); if (type === 'IDAT') idat.push(png.slice(o + 8, o + 8 + len)); o += 12 + len; }
const raw = zlib.inflateSync(Buffer.concat(idat)), RB = 1 + RES * 2;
const PX = lay.SIZE / (RES - 1), HALF = lay.SIZE / 2, SPAN = lay.maxH - lay.minH;
const hv = (i, j) => { i = Math.max(0, Math.min(RES - 1, i)); j = Math.max(0, Math.min(RES - 1, j)); if (raw[j * RB] !== 0) throw new Error('PNG filter'); return raw.readUInt16BE(j * RB + 1 + i * 2) / 65535 * SPAN; };
function groundCm(xcm, ycm) {   // world Z (cm) of the terrain surface: actor at Z=0, heights shifted by -minH
  const fx = (xcm / 100 + HALF) / PX, fy = (ycm / 100 + HALF) / PX, i = Math.floor(fx), j = Math.floor(fy), a = fx - i, b = fy - j;
  return 100 * ((hv(i, j) * (1 - a) + hv(i + 1, j) * a) * (1 - b) + (hv(i, j + 1) * (1 - a) + hv(i + 1, j + 1) * a) * b); }
// sanity: editor/PIE traces measured 15.12.2026 (cm)
const known = [['town', 0, 13500, 2206], ['camp', -95000, 65000, 2225], ['plateau', 0, 200000, 12775]];
for (const [n, x, y, z] of known) console.log('check', n, 'heightmap', groundCm(x, y).toFixed(0), 'trace', z);
// tunnel centerline probes (local tube stations): center y, floor z, ceiling z -> world points for CaveInteriorTrace.py / WorldV2PIE.py
const probesLocal = [10, 30, 60, 95].map(px => { const ring = V.filter(v => Math.abs(v[0] - px) < .5); const ys = ring.map(v => v[1]), zs = ring.map(v => v[2]);
  return { x: px, y: ys.reduce((a, b) => a + b, 0) / ys.length, floor: Math.min(...zs), ceil: Math.max(...zs) }; });
const probes = {};
const MARGIN = 60;   // keep faces reaching up to 60 cm above the surface (closes the seam with the Boolean hole)
for (const c of caves) {
  const [lx, ly, lz] = c.loc, yaw = c.yaw * Math.PI / 180, cs = Math.cos(yaw), sn = Math.sin(yaw);
  // imported mesh = OBJ with Y mirrored (OBJ importer handedness), then actor rotation (yaw) + location
  const W = V.map(([x, y, z]) => { const X = x * 100, Y = -y * 100, Z = z * 100; return [lx + X * cs - Y * sn, ly + X * sn + Y * cs, lz + Z]; });
  const below = W.map(p => p[2] < groundCm(p[0], p[1]) + MARGIN);
  const keep = F.filter(f => f.some(i => below[i]));
  const used = new Map(); const out = [];
  for (const f of keep) for (const i of f) if (!used.has(i)) { used.set(i, out.length); out.push(i); }
  // normals inward (negated vertex normals), faces reversed (inward winding)
  const N = V.map(() => [0, 0, 0]); for (const [a, b, d] of F) { const A = V[a], B = V[b], C = V[d]; const u = [B[0] - A[0], B[1] - A[1], B[2] - A[2]], w = [C[0] - A[0], C[1] - A[1], C[2] - A[2]]; const n = [u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0]]; for (const i of [a, b, d]) for (let q = 0; q < 3; q++) N[i][q] += n[q]; }
  let s = 'o CaveIn_' + c.name + '\n';
  for (const i of out) { const v = V[i]; s += `v ${(v[0] * 100).toFixed(1)} ${(v[1] * 100).toFixed(1)} ${(v[2] * 100).toFixed(1)}\n`; }
  for (const i of out) { const v = V[i]; s += `vt ${(v[0] / 4).toFixed(4)} ${((v[1] + v[2]) / 4).toFixed(4)}\n`; }
  for (const i of out) { const n = N[i], l = Math.hypot(...n) || 1; s += `vn ${(-n[0] / l).toFixed(4)} ${(-n[1] / l).toFixed(4)} ${(-n[2] / l).toFixed(4)}\n`; }
  for (const f of keep) s += 'f ' + f.slice().reverse().map(i => { const k = used.get(i) + 1; return k + '/' + k + '/' + k; }).join(' ') + '\n';
  fs.writeFileSync(path.join(SV, 'World', 'SM_CaveIn_' + c.name + '.obj'), s);
  probes[c.name] = probesLocal.map(p => { const X = p.x * 100, Y = -p.y * 100; return { x_m: p.x, world: [lx + X * cs - Y * sn, ly + X * sn + Y * cs, lz + p.floor * 100 + 250], floor_cm: lz + p.floor * 100, ceil_cm: lz + p.ceil * 100,
    terrain_cm: groundCm(lx + X * cs - Y * sn, ly + X * sn + Y * cs) }; });
  const xs = out.map(i => V[i][0]);
  console.log(c.name, 'faces', keep.length, '/', F.length, 'local x range m', Math.min(...xs).toFixed(1), Math.max(...xs).toFixed(1),
    'mouth ground cm', groundCm(lx, ly).toFixed(0), 'actor z', lz.toFixed(0));
}
fs.writeFileSync(path.join(SV, 'World', 'CaveInterior_probes.json'), JSON.stringify(probes, null, 1));
console.log('probes', JSON.stringify(Object.fromEntries(Object.entries(probes).map(([k, v]) => [k, v.map(p => [p.x_m, Math.round(p.floor_cm), Math.round(p.ceil_cm), Math.round(p.terrain_cm)])]))));
