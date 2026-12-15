// Procedural rock tunnel (cave mouth): Saved/World/SM_CaveTunnel.obj, units cm, +X = along the tunnel (entrance at -X), Z up, origin at floor level, mid-length.
// Lumpy outer mound ~ 40 m x 26 m x 13 m, inner tunnel 9 m wide / 5 m high / 36 m deep, closed rear, flat floor, skirt 3 m below floor.
const fs = require('fs'), path = require('path');
const out = path.join(__dirname, '..', '..', 'Saved', 'World'); fs.mkdirSync(out, { recursive: true });
function hash(ix, iy, iz) { let h = (ix * 374761393 + iy * 668265263 + iz * 2147483647) | 0; h = (h ^ (h >>> 13)) * 1274126177 | 0; return ((h ^ (h >>> 16)) >>> 0) / 4294967295; }
const sm = t => t * t * (3 - 2 * t);
function vn(x, y, z) { const ix = Math.floor(x), iy = Math.floor(y), iz = Math.floor(z), fx = sm(x - ix), fy = sm(y - iy), fz = sm(z - iz); let v = 0;
  for (let a = 0; a < 2; a++) for (let b = 0; b < 2; b++) for (let c = 0; c < 2; c++) v += hash(ix + a, iy + b, iz + c) * (a ? fx : 1 - fx) * (b ? fy : 1 - fy) * (c ? fz : 1 - fz); return v; }
const fbm = (x, y, z) => vn(x, y, z) * 0.6 + vn(x * 2.1, y * 2.1, z * 2.1) * 0.28 + vn(x * 4.3, y * 4.3, z * 4.3) * 0.12 - 0.5;
const L = 4000, HX = L / 2, TUN_W = 450, TUN_H = 520, OUT_W = 1300, OUT_H = 1300, SKIRT = 300;   // cm
const U = 64, T = 36;
const V = [], F = [];
function addGrid(fn, flip) {            // fn(u in 0..1, t in 0..1) -> [x,y,z]; grid (U+1)x(T+1)
  const base = V.length;
  for (let i = 0; i <= U; i++) for (let j = 0; j <= T; j++) V.push(fn(i / U, j / T));
  for (let i = 0; i < U; i++) for (let j = 0; j < T; j++) { const a = base + i * (T + 1) + j, b = a + 1, c = a + (T + 1), d = c + 1; if (flip) { F.push([a, c, b], [b, c, d]); } else { F.push([a, b, c], [b, d, c]); } }
}
// profile around the arch, t: 0 -> right skirt bottom, wall up, arch over, left wall down -> left skirt bottom. returns [y,z]
function prof(t, W, H, sk) { const wallH = H * 0.35; const total = sk + wallH + Math.PI * 0.5 * Math.sqrt((W * W + (H - wallH) ** 2) / 2) * 1.0 + wallH + sk; // not exact; param by segments
  const s1 = (sk + wallH) / total, s3 = (wallH + sk) / total; if (t < s1) { const k = t / s1; return [W, -sk + k * (sk + wallH)]; }
  if (t > 1 - s3) { const k = (t - (1 - s3)) / s3; return [-W, wallH - k * (wallH + sk)]; }
  const k = (t - s1) / (1 - s1 - s3); const th = k * Math.PI; return [W * Math.cos(th), wallH + (H - wallH) * Math.sin(th)]; }
const lump = (x, y, z, a, s) => a * fbm(x / s, y / s, z / s);
// outer mound
addGrid((u, t) => { const x = -HX + u * L; const [y, z] = prof(t, OUT_W / 2, OUT_H, SKIRT); const taper = Math.sin(Math.min(1, Math.max(0.02, u)) * Math.PI) ** 0.35; const k = 0.78 + 0.22 * taper;
  let py = y * k, pz = z >= 0 ? z * k : z; const n = z > -SKIRT * 0.5 ? lump(x, py, pz, 170, 260) : 0; const len = Math.hypot(py, Math.max(pz, 0)) || 1; return [x + lump(x, py, pz, 90, 400), py + n * py / len, pz + (pz > 0 ? n * pz / len : 0)]; }, false);
// inner tunnel (faces inward), rear closed with a rear cap added below
const innerBase = V.length;
addGrid((u, t) => { const x = -HX + u * (L - 400) ; const [y, z] = prof(t, TUN_W / 2, TUN_H, 0); const ripple = (z > 30 ? lump(x, y, z, 45, 150) : 0); const len = Math.hypot(y, z) || 1; return [x, y + ripple * y / len, Math.max(0, z + ripple * z / len)]; }, true);
// floor strip & rear cap & front ring are simple quads/fans
const fl = V.length; V.push([-HX, -TUN_W / 2, 0], [-HX + L - 400, -TUN_W / 2, 0], [-HX + L - 400, TUN_W / 2, 0], [-HX, TUN_W / 2, 0]); F.push([fl, fl + 2, fl + 1], [fl, fl + 3, fl + 2]);
// rear cap of inner tunnel: fan from centre to last ring of inner grid
const rc = V.length; V.push([-HX + L - 400, 0, TUN_H * 0.4]); const lastRow = innerBase + U * (T + 1);
for (let j = 0; j < T; j++) F.push([rc, lastRow + j, lastRow + j + 1]);
// front ring: connect first inner row to first outer row
const outFirst = 0, inFirst = innerBase; for (let j = 0; j < T; j++) { const o0 = outFirst + j, o1 = o0 + 1, i0 = inFirst + j, i1 = i0 + 1; F.push([o0, i0, o1], [o1, i0, i1]); }
// outer rear cap (fan)
const orc = V.length; V.push([HX, 0, 300]); const oLast = U * (T + 1); for (let j = 0; j < T; j++) F.push([orc, oLast + j + 1, oLast + j]);
// orientation fix: outer faces point away from the X axis, inner/floor handled by construction; make outer-grid faces consistent
function nrm(f) { const a = V[f[0]], b = V[f[1]], c = V[f[2]]; const u = [b[0] - a[0], b[1] - a[1], b[2] - a[2]], v = [c[0] - a[0], c[1] - a[1], c[2] - a[2]]; const n = [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]]; const l = Math.hypot(...n) || 1; return n.map(q => q / l); }
const nOuterFaces = U * T * 2; let flipped = 0;
for (let k = 0; k < nOuterFaces; k++) { const f = F[k], n = nrm(f); const c = [(V[f[0]][1] + V[f[1]][1] + V[f[2]][1]) / 3, (Math.max(0, (V[f[0]][2] + V[f[1]][2] + V[f[2]][2]) / 3))]; if (n[1] * c[0] + n[2] * c[1] < 0) { F[k] = [f[0], f[2], f[1]]; flipped++; } }
// vertex normals
const N = V.map(() => [0, 0, 0]); for (const f of F) { const n = nrm(f); for (const i of f) { N[i][0] += n[0]; N[i][1] += n[1]; N[i][2] += n[2]; } }
let s = '# SM_CaveTunnel\no CaveTunnel\n'; for (const v of V) s += `v ${v[0].toFixed(1)} ${v[1].toFixed(1)} ${v[2].toFixed(1)}\n`;
for (const n of N) { const l = Math.hypot(...n) || 1; s += `vn ${(n[0] / l).toFixed(4)} ${(n[1] / l).toFixed(4)} ${(n[2] / l).toFixed(4)}\n`; }
for (const f of F) s += `f ${f[0] + 1}//${f[0] + 1} ${f[1] + 1}//${f[1] + 1} ${f[2] + 1}//${f[2] + 1}\n`;
fs.writeFileSync(path.join(out, 'SM_CaveTunnel.obj'), s); console.log('verts', V.length, 'faces', F.length, 'flippedOuter', flipped);
