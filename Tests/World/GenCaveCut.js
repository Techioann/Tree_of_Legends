// Closed, watertight cave cutter for the Mesh Partition Boolean (Subtract) modifier -> Saved/World/SM_CaveCut.obj (cm, Z up).
// One swept tube (genus 0): +X goes into the rock. Origin = mouth floor. Flat-ish floor, winding path, chamber at the end, domed caps.
const fs = require('fs'), path = require('path');
function hash(i, s) { let h = (i * 374761393 + s * 668265263) | 0; h = (h ^ (h >>> 13)) * 1274126177 | 0; return ((h ^ (h >>> 16)) >>> 0) / 4294967295; }
function vn(x, s) { const i = Math.floor(x), f = x - i, t = f * f * (3 - 2 * f); return hash(i, s) + (hash(i + 1, s) - hash(i, s)) * t; }
const ss = (a, b, x) => { const t = Math.min(1, Math.max(0, (x - a) / (b - a))); return t * t * (3 - 2 * t); };
const X0 = -16, X1 = 112, NS = 140, NR = 40;
const W = x => 5.2 + .8 * vn(x / 9, 1) + 11 * ss(70, 88, x) * ss(112, 96, x) - .8 * ss(10, 0, x);   // half-width (m)
const H = x => 4.6 + .6 * vn(x / 7, 2) + 6.5 * ss(70, 88, x) * ss(112, 96, x);                      // half-height (m)
const Y = x => 6 * Math.sin(x / 26) * ss(0, 25, x) + 3 * (vn(x / 15, 3) - .5);                         // lateral wiggle (m)
const Zf = x => -.25 * ss(30, 90, x);                                                                     // floor slowly dips (m)
const st = [];
for (let k = 0; k <= NS; k++) { const x = X0 + (X1 - X0) * k / NS; const e0 = Math.min(1, (x - X0) / 7), e1 = Math.min(1, (X1 - x) / 12);
  const cap = Math.sqrt(Math.max(0, 1 - Math.pow(1 - Math.min(e0, e1), 2))); st.push({ x, cap }); }
const V = [], F = [];
V.push([X0, Y(X0), Zf(X0) + H(X0) * .3]);   // front pole
for (let k = 1; k < NS; k++) { const { x, cap } = st[k]; const w = W(x) * cap, h = H(x) * cap; const y = Y(x), dy = (Y(x + .5) - Y(x - .5)), l = Math.hypot(1, dy), nx = -dy / l, ny = 1 / l;
  const zc = Zf(x) + .3 * H(x);   // floor ~ (zc - 0.3 h) stays near 0
  for (let j = 0; j < NR; j++) { const th = 2 * Math.PI * j / NR, c = Math.cos(th), s = Math.sin(th); const rn = 1 + .07 * (vn(j * .7 + k * .37, 4) - .5) * 2;
    const lat = w * c * rn, up = s >= 0 ? h * s * rn : -.3 * h * Math.pow(-s, .35); V.push([x + nx * lat, y + ny * lat, zc + up]); } }
V.push([X1, Y(X1), Zf(X1) + H(X1) * .3]);   // back pole
const ring = k => 1 + (k - 1) * NR;   // first vertex index (0-based) of station k (1..NS-1)
for (let j = 0; j < NR; j++) F.push([0, ring(1) + (j + 1) % NR, ring(1) + j]);
for (let k = 1; k < NS - 1; k++) for (let j = 0; j < NR; j++) { const a = ring(k) + j, b = ring(k) + (j + 1) % NR, c = ring(k + 1) + (j + 1) % NR, d = ring(k + 1) + j; F.push([a, b, c]); F.push([a, c, d]); }
const last = V.length - 1; for (let j = 0; j < NR; j++) F.push([last, ring(NS - 1) + j, ring(NS - 1) + (j + 1) % NR]);
// orientation: signed volume must be positive (outward normals)
let vol = 0; for (const [a, b, c] of F) { const A = V[a], B = V[b], C = V[c]; vol += (A[0] * (B[1] * C[2] - B[2] * C[1]) - A[1] * (B[0] * C[2] - B[2] * C[0]) + A[2] * (B[0] * C[1] - B[1] * C[0])) / 6; }
if (vol < 0) { for (const f of F) f.reverse(); vol = -vol; }
// watertight check: every edge used exactly twice, once per direction
const E = new Map(); for (const f of F) for (let i = 0; i < 3; i++) { const k = f[i] + ',' + f[(i + 1) % 3]; E.set(k, (E.get(k) || 0) + 1); }
let bad = 0; for (const [k, n] of E) { const [a, b] = k.split(','); if (n !== 1 || E.get(b + ',' + a) !== 1) bad++; }
module.exports = { V, F };   // reused by GenCaveInterior.js (same tube, inward + trimmed)
if (require.main === module) {
let s = 'o CaveCut\n'; for (const v of V) s += `v ${(v[0] * 100).toFixed(1)} ${(v[1] * 100).toFixed(1)} ${(v[2] * 100).toFixed(1)}\n`;
// UVs (Boolean modifier needs a UV layer): planar-ish, 4 m tiles; per-vertex normals from adjacent faces
const N = V.map(() => [0, 0, 0]); for (const [a, b, c] of F) { const A = V[a], B = V[b], C = V[c]; const u = [B[0] - A[0], B[1] - A[1], B[2] - A[2]], w = [C[0] - A[0], C[1] - A[1], C[2] - A[2]]; const n = [u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0]]; for (const i of [a, b, c]) for (let q = 0; q < 3; q++) N[i][q] += n[q]; }
for (const v of V) s += `vt ${(v[0] / 4).toFixed(4)} ${((v[1] + v[2]) / 4).toFixed(4)}\n`;
for (const n of N) { const l = Math.hypot(...n) || 1; s += `vn ${(n[0] / l).toFixed(4)} ${(n[1] / l).toFixed(4)} ${(n[2] / l).toFixed(4)}\n`; }
for (const f of F) s += 'f ' + f.map(i => (i + 1) + '/' + (i + 1) + '/' + (i + 1)).join(' ') + '\n';
fs.writeFileSync(path.join(__dirname, '..', '..', 'Saved', 'World', 'SM_CaveCut.obj'), s);
let mn = [1e9, 1e9, 1e9], mx = [-1e9, -1e9, -1e9]; for (const v of V) for (let i = 0; i < 3; i++) { mn[i] = Math.min(mn[i], v[i]); mx[i] = Math.max(mx[i], v[i]); }
console.log('verts', V.length, 'tris', F.length, 'volume m3', vol.toFixed(0), 'bad edges', bad, 'bounds m', mn.map(v => v.toFixed(1)), mx.map(v => v.toFixed(1)));
}
