// L_World_V2 terrain for Mesh Terrain (Mesh Partition) import.
// Out (Saved/World/): L_World_V2.png (16-bit gray, big-endian, RES x RES), L_World_V2_layout.json,
//   River_A.obj / River_B.obj (water ribbons, world cm, local to river origin 0,0,0).
// Import: Mesh Terrain Mode > Heightmap Import, Size = (SIZE*100, SIZE*100, (maxH-minH)*100), then move actor Z to minH*100.
const fs = require('fs'), path = require('path'), zlib = require('zlib');
const RES = 2049, SIZE = 6050, HALF = SIZE / 2, PX = SIZE / (RES - 1);
const out = path.join(__dirname, '..', '..', 'Saved', 'World'); fs.mkdirSync(out, { recursive: true });
// ---------- noise
function hash(ix, iy, s) { let h = (ix * 374761393 + iy * 668265263 + s * 1442695041) | 0; h = (h ^ (h >>> 13)) * 1274126177 | 0; return ((h ^ (h >>> 16)) >>> 0) / 4294967295; }
const sm = t => t * t * (3 - 2 * t);
function vn(x, y, s) { const ix = Math.floor(x), iy = Math.floor(y), fx = sm(x - ix), fy = sm(y - iy); const a = hash(ix, iy, s), b = hash(ix + 1, iy, s), c = hash(ix, iy + 1, s), d = hash(ix + 1, iy + 1, s); return a + (b - a) * fx + (c - a) * fy + (a - b - c + d) * fx * fy; }
function fbm(x, y, s, o = 5) { let v = 0, a = .5, f = 1, n = 0; for (let i = 0; i < o; i++) { v += a * vn(x * f, y * f, s + i * 31); n += a; a *= .5; f *= 2.07; } return v / n; }
function ridged(x, y, s, o = 5) { let v = 0, a = .5, f = 1, n = 0, w = 1; for (let i = 0; i < o; i++) { let r = 1 - Math.abs(2 * vn(x * f, y * f, s + i * 13) - 1); r = r * r * w; w = Math.min(1, r * 2); v += a * r; n += a; a *= .5; f *= 2.1; } return v / n; }
const ss = (e0, e1, x) => { const t = Math.min(1, Math.max(0, (x - e0) / (e1 - e0))); return t * t * (3 - 2 * t); };
const lerp = (a, b, t) => a + (b - a) * t;
function segInfo(px, py, ax, ay, bx, by) { const dx = bx - ax, dy = by - ay; let t = ((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy); t = Math.max(0, Math.min(1, t)); return { d: Math.hypot(px - ax - t * dx, py - ay - t * dy), side: Math.sign(dx * (py - ay) - dy * (px - ax)) }; }
// ---------- features
const volcanoes = [{ name: 'V1', x: -1750, y: -1350, R: 1250, H: 560, rc: 150 }, { name: 'V2', x: 1850, y: -1750, R: 900, H: 380, rc: 110 }];
const cliff = [[-3200, 1300], [-2000, 1500], [-900, 1250], [0, 1150], [900, 1350], [1800, 1550], [3200, 1350]];
const lake = { x: 1300, y: 250, R: 430, level: 9 };
const pads = [{ name: 'Town', x: 0, y: 150, r: 150 }, { name: 'Home', x: 620, y: 520, r: 70 }, { name: 'Camp', x: -950, y: 650, r: 70 }];
function lakeR(ang) { return lake.R * (1 + 0.22 * (fbm(Math.cos(ang) * 2 + 5, Math.sin(ang) * 2 + 5, 71, 3) - .5) * 2); }
function base(x, y) {
  // domain-warped rolling hills
  const wx = x + 160 * (fbm(x / 1100, y / 1100, 1) - .5) * 2, wy = y + 160 * (fbm(x / 1100, y / 1100, 2) - .5) * 2;
  let h = 18 + 48 * (fbm(wx / 850, wy / 850, 3) - .5) * 2 + 14 * (fbm(wx / 260, wy / 260, 4) - .5) * 2 + 2.2 * (fbm(x / 55, y / 55, 5, 3) - .5) * 2;
  // ridged hill chains in some regions
  const mreg = ss(.46, .68, fbm(x / 1700 + 3, y / 1700 + 7, 6, 3));
  h += 120 * mreg * Math.pow(ridged(wx / 700, wy / 700, 7), 1.6);
  if (h < 12) h = 12 - (12 - h) * .12;   // soft floor: no dry pits below lake level
  // cliff / plateau
  let best = null; for (let i = 0; i < cliff.length - 1; i++) { const r = segInfo(x, y, ...cliff[i], ...cliff[i + 1]); if (!best || r.d < best.d) best = r; }
  const sd = best.side * best.d + (fbm(x / 260, y / 260, 9) - .5) * 140;
  const ramp = Math.max(ss(380, 0, Math.abs(x + 2350)), ss(380, 0, Math.abs(x - 2350)));   // two walkable ramps
  const cw = lerp(12 + 30 * fbm(x / 400, 3, 21, 2), 260, ramp);
  const step = ss(-cw, cw, sd);
  const plat = h * .55 + 70 + 70 * fbm(x / 900, 7, 22, 3) + 25 * (fbm(x / 600, y / 600, 10) - .5);
  const face = step * (1 - step) * 4;   // 1 on the cliff face
  h = lerp(h, plat, step) + face * (1 - ramp) * (7 * (ridged(x / 35, y / 35, 23, 3) - .5) * 2 + 3 * Math.sin(h / 4.5)) + 6 * ss(-60, -10, sd) * (1 - step) * fbm(x / 40, y / 40, 11);
  // volcanoes
  for (const v of volcanoes) {
    const r = Math.hypot(x - v.x, y - v.y), ang = Math.atan2(y - v.y, x - v.x);
    const rr = r * (1 + .12 * (fbm(x / 500, y / 500, 12) - .5) * 2);
    if (rr < v.R) {
      const g = 1 + .07 * (fbm(Math.cos(ang) * 2.5 + 9, Math.sin(ang) * 2.5 + 2, 13, 3) - .5) * 2;
      let f = Math.pow(1 - rr / v.R, 1.55) * v.H * g;
      const rim = v.H * Math.pow(1 - v.rc / v.R, 1.55);
      const inner = ss(v.rc * 1.05, v.rc * .5, rr);
      f = f * (1 - inner) + (rim * .82 - 6 * (1 - rr / v.rc)) * inner;
      f -= 28 * Math.pow(ridged(x / 160, y / 160, 20, 4), 2) * ss(v.R, v.R * .55, rr) * ss(v.rc * 1.2, v.rc * 2.5, rr);
      h = Math.max(h, h * (1 - ss(v.R, v.R * .6, rr)) + f);
    }
  }
  // ring mountains
  const e = Math.pow(Math.pow(Math.abs(x), 6) + Math.pow(Math.abs(y), 6), 1 / 6) / HALF;
  h += 420 * Math.pow(ss(.80, 1, e), 1.3) * (.55 + .65 * ridged(x / 450, y / 450, 14));
  // lake basin + shore flattening
  const dl = Math.hypot(x - lake.x, y - lake.y), LR = lakeR(Math.atan2(y - lake.y, x - lake.x));
  const shore = lake.level + 1.5 + 2 * fbm(x / 90, y / 90, 15);
  const wfl = ss(LR + 380, LR + 40, dl); h = lerp(h, Math.min(h, shore + (dl - LR) * .04), wfl);
  if (dl < LR + 40) { const t = Math.max(0, 1 - dl / LR); const bed = lake.level - 1.5 - 17 * Math.pow(t, .7); h = dl < LR ? bed : lerp(bed, h, ss(LR, LR + 40, dl)); }
  // pads
  for (const p of pads) { if (p.h === undefined) continue; const d = Math.hypot(x - p.x, y - p.y), w = ss(p.r * 2.2, p.r, d); h = lerp(h, p.h + .4 * (fbm(x / 50, y / 50, 16) - .5), w); }
  return h;
}
for (const p of pads) p.h = base(p.x, p.y);   // pads keep their natural height (computed before flattening)
// ---------- rivers: meandering paths
function catmull(pts, step) { const o = []; for (let i = 0; i < pts.length - 1; i++) { const p0 = pts[Math.max(0, i - 1)], p1 = pts[i], p2 = pts[i + 1], p3 = pts[Math.min(pts.length - 1, i + 2)]; const L = Math.hypot(p2[0] - p1[0], p2[1] - p1[1]), n = Math.max(2, Math.ceil(L / step));
  for (let k = 0; k < n; k++) { const t = k / n, t2 = t * t, t3 = t2 * t; o.push([0, 1].map(c => .5 * (2 * p1[c] + (-p0[c] + p2[c]) * t + (2 * p0[c] - 5 * p1[c] + 4 * p2[c] - p3[c]) * t2 + (-p0[c] + 3 * p1[c] - 3 * p2[c] + p3[c]) * t3))); } } o.push(pts[pts.length - 1]); return o; }
function resample(pts, step) { const o = [pts[0]]; let acc = 0; for (let i = 1; i < pts.length; i++) { let [ax, ay] = o[o.length - 1]; const [bx, by] = pts[i]; let d = Math.hypot(bx - ax, by - ay); while (d >= step) { const t = step / d; ax += (bx - ax) * t; ay += (by - ay) * t; o.push([ax, ay]); d = Math.hypot(bx - ax, by - ay); } } return o; }
function meander(ctrl, A, lam, seed) {
  let p = resample(catmull(ctrl, 10), 4); const n = p.length; const res = [];
  for (let i = 0; i < n; i++) { const a = p[Math.max(0, i - 1)], b = p[Math.min(n - 1, i + 1)]; let tx = b[0] - a[0], ty = b[1] - a[1]; const l = Math.hypot(tx, ty) || 1; tx /= l; ty /= l; const s = i * 4, taper = ss(0, 120, s) * ss(0, 120, (n - 1 - i) * 4);
    const off = A * taper * (Math.sin(2 * Math.PI * s / lam + seed) + .3 * Math.sin(2 * Math.PI * s / (lam * .53) + seed * 2.3) + .35 * (fbm(s / 600, seed, 17, 2) - .5) * 2);
    res.push([p[i][0] - ty * off, p[i][1] + tx * off]); }
  return resample(catmull(resample(res, 24), 4), 4);
}
const rivers = [
  { name: 'River_A', pts: meander([[-1150, -560], [-700, -820], [-200, -700], [250, -600], [600, -250], [860, 120], [lake.x - lake.R * .95, lake.y]], 60, 430, 1.3), w0: 7, w1: 15, depth: 3.2 },
  { name: 'River_B', pts: meander([[150, 2350], [300, 1900], [420, 1500], [560, 1240], [800, 950], [1100, 760], [lake.x - 60, lake.y + lake.R * .9]], 45, 380, 4.1), w0: 6, w1: 12, depth: 2.8 },
];
for (const rv of rivers) {   // bed profile: terrain along the path, monotone down, smoothed
  const n = rv.pts.length; let g = rv.pts.map(p => base(p[0], p[1]));
  let run = 1e9; const bed = g.map(v => (run = Math.min(run, v - rv.depth * .6)));
  for (let it = 0; it < 3; it++) { const c = bed.slice(); for (let i = 2; i < n - 2; i++) c[i] = (bed[i - 2] + bed[i - 1] + bed[i] + bed[i + 1] + bed[i + 2]) / 5; run = 1e9; for (let i = 0; i < n; i++) bed[i] = (run = Math.min(run, c[i])); }
  bed[n - 1] = Math.min(bed[n - 1], lake.level - 2); for (let i = n - 2; i >= 0 && bed[i] < bed[i + 1]; i--) bed[i] = bed[i + 1];
  rv.bed = bed; rv.width = rv.pts.map((p, i) => lerp(rv.w0, rv.w1, i / (n - 1)) * (.85 + .3 * fbm(i / 40, 3, 18, 2)));
}
// rasterize river influence: nearest distance + bed + half width
const N = RES * RES, rDist = new Float32Array(N).fill(1e9), rBed = new Float32Array(N), rW = new Float32Array(N), rDep = new Float32Array(N);
for (const rv of rivers) for (let k = 0; k < rv.pts.length; k++) { const [x, y] = rv.pts[k], W = rv.width[k], R = W + 170; const ci = Math.round((x + HALF) / PX), cj = Math.round((y + HALF) / PX), rp = Math.ceil(R / PX);
  for (let j = cj - rp; j <= cj + rp; j++) for (let i = ci - rp; i <= ci + rp; i++) { if (i < 0 || j < 0 || i >= RES || j >= RES) continue; const px = i * PX - HALF, py = j * PX - HALF; const d = Math.hypot(px - x, py - y); const idx = j * RES + i; if (d < rDist[idx]) { rDist[idx] = d; rBed[idx] = rv.bed[k]; rW[idx] = W; rDep[idx] = rv.depth; } } }
// ---------- render
const H = new Float32Array(N); let minH = 1e9, maxH = -1e9;
for (let j = 0; j < RES; j++) for (let i = 0; i < RES; i++) { const x = i * PX - HALF, y = j * PX - HALF, idx = j * RES + i; let h = base(x, y);
  const d = rDist[idx]; if (d < 1e8) { const W = rW[idx], b = rBed[idx], dep = rDep[idx]; const prof = d < W ? b + dep * Math.pow(d / W, 2) - dep * .0 : b + dep + Math.min(d - W, 30) * .3 + Math.max(0, d - W - 30) * .75; h = Math.min(h, prof); }
  H[idx] = h; if (h < minH) minH = h; if (h > maxH) maxH = h; }
minH = Math.floor(minH) - 1; maxH = Math.ceil(maxH) + 1;
// ---------- PNG16
const raw = Buffer.alloc(RES * (1 + RES * 2)); for (let j = 0; j < RES; j++) { const o = j * (1 + RES * 2); raw[o] = 0; for (let i = 0; i < RES; i++) raw.writeUInt16BE(Math.round((H[j * RES + i] - minH) / (maxH - minH) * 65535), o + 1 + i * 2); }
function crc32(b) { let c, crc = 0xffffffff; for (let n = 0; n < b.length; n++) { c = (crc ^ b[n]) & 0xff; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; crc = (crc >>> 8) ^ c; } return (crc ^ 0xffffffff) >>> 0; }
const CRC_T = new Uint32Array(256).map((_, n) => { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; return c >>> 0; });
function crcFast(b) { let crc = 0xffffffff; for (let i = 0; i < b.length; i++) crc = CRC_T[(crc ^ b[i]) & 0xff] ^ (crc >>> 8); return (crc ^ 0xffffffff) >>> 0; }
function chunk(type, data) { const len = Buffer.alloc(4); len.writeUInt32BE(data.length); const td = Buffer.concat([Buffer.from(type), data]); const c = Buffer.alloc(4); c.writeUInt32BE(crcFast(td)); return Buffer.concat([len, td, c]); }
const ihdr = Buffer.alloc(13); ihdr.writeUInt32BE(RES, 0); ihdr.writeUInt32BE(RES, 4); ihdr[8] = 16; ihdr[9] = 0; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
fs.writeFileSync(path.join(out, 'L_World_V2.png'), Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', ihdr), chunk('IDAT', zlib.deflateSync(raw, { level: 6 })), chunk('IEND', Buffer.alloc(0))]));
function hAt(x, y) { const fx = (x + HALF) / PX, fy = (y + HALF) / PX, i = Math.floor(fx), j = Math.floor(fy), tx = fx - i, ty = fy - j; const g = (a, b) => H[Math.min(RES - 1, Math.max(0, b)) * RES + Math.min(RES - 1, Math.max(0, a))]; return lerp(lerp(g(i, j), g(i + 1, j), tx), lerp(g(i, j + 1), g(i + 1, j + 1), tx), ty); }
// ---------- water ribbons (OBJ, cm, world coords; Y written negated because the UE OBJ importer mirrors Y)
for (const rv of rivers) { let s = 'o ' + rv.name + '\n', f = ''; const n = rv.pts.length;
  for (let k = 0; k < n; k++) { const a = rv.pts[Math.max(0, k - 1)], b = rv.pts[Math.min(n - 1, k + 1)]; let tx = b[0] - a[0], ty = b[1] - a[1]; const l = Math.hypot(tx, ty) || 1; tx /= l; ty /= l; const z = rv.bed[k] + rv.depth * .72, hw = rv.width[k] * Math.sqrt(.72) + .8;
    s += `v ${((rv.pts[k][0] + ty * hw) * 100).toFixed(1)} ${(-(rv.pts[k][1] - tx * hw) * 100).toFixed(1)} ${(z * 100).toFixed(1)}\n`; s += `v ${((rv.pts[k][0] - ty * hw) * 100).toFixed(1)} ${(-(rv.pts[k][1] + tx * hw) * 100).toFixed(1)} ${(z * 100).toFixed(1)}\n`;
    s += `vt 0 ${(k * .25).toFixed(3)}\nvt 1 ${(k * .25).toFixed(3)}\n`; }
  s += 'vn 0 0 1\n'; for (let k = 0; k < n - 1; k++) { const a = 2 * k + 1, b = a + 1, c = a + 2, d = a + 3; f += `f ${a}/${a}/1 ${c}/${c}/1 ${b}/${b}/1\nf ${b}/${b}/1 ${c}/${c}/1 ${d}/${d}/1\n`; }
  fs.writeFileSync(path.join(out, rv.name + '.obj'), s + f); }
// cave cutter mesh: see GenCaveCut.js (closed, watertight tube - required by the Boolean modifier)
// caves: mouth points. Cliff caves: foot of cliff found by scanning; volcano cave on V2 flank; hill cave in ring mountains (south).
function cliffY(x) { for (let i = 0; i < cliff.length - 1; i++) if (x >= cliff[i][0] && x <= cliff[i + 1][0]) return lerp(cliff[i][1], cliff[i + 1][1], (x - cliff[i][0]) / (cliff[i + 1][0] - cliff[i][0])); return cliff[0][1]; }
function cliffCave(x) { let y = cliffY(x) - 180; const b0 = hAt(x, y); while (y < 2200 && hAt(x, y) < b0 + 35) y += 3; const foot = y - 14; return { x, y: foot, z: hAt(x, foot - 6), yaw: 90 }; }
function flankCave(cx, cy, ang, dist) { const x = cx + Math.cos(ang) * dist, y = cy + Math.sin(ang) * dist; return { x, y, z: hAt(x, y) - .5, yaw: (ang * 180 / Math.PI + 180) % 360 }; }
const caves = [Object.assign({ name: 'Cave_Cliff_W' }, cliffCave(-1350)), Object.assign({ name: 'Cave_Cliff_E' }, cliffCave(1150)),
  Object.assign({ name: 'Cave_Volcano' }, flankCave(volcanoes[1].x, volcanoes[1].y, Math.atan2(1, -1), 560)),
  Object.assign({ name: 'Cave_Ring' }, (() => { const x = -300; let y = -2300; while (y > -2950 && hAt(x, y) < hAt(x, -2300) + 30) y -= 3; y += 12; return { x, y, z: hAt(x, y + 5), yaw: 270 }; })())];
const layout = { RES, SIZE, minH, maxH, meshSizeCm: [SIZE * 100, SIZE * 100, (maxH - minH) * 100], actorZcm: minH * 100,
  lake: { ...lake, bedH: hAt(lake.x, lake.y), Rmax: lake.R * 1.25 }, volcanoes: volcanoes.map(v => ({ ...v, craterH: hAt(v.x, v.y) })), pads: pads.map(p => ({ ...p, h: hAt(p.x, p.y) })), caves,
  rivers: rivers.map(rv => ({ name: rv.name, n: rv.pts.length, pts: rv.pts.filter((_, i) => i % 5 == 0).map((p, k) => [Math.round(p[0] * 10) / 10, Math.round(p[1] * 10) / 10, Math.round(rv.bed[k * 5] * 10) / 10, Math.round(rv.width[k * 5] * 10) / 10]) })) };
fs.writeFileSync(path.join(out, 'L_World_V2_layout.json'), JSON.stringify(layout));
console.log('minH', minH, 'maxH', maxH, 'pads', JSON.stringify(layout.pads.map(p => [p.name, +p.h.toFixed(1)])), 'caves', JSON.stringify(caves.map(c => [c.name, Math.round(c.x), Math.round(c.y), +c.z.toFixed(1)])), 'rivers', rivers.map(r => r.pts.length + ' pts, bed ' + r.bed[0].toFixed(1) + '->' + r.bed[r.bed.length - 1].toFixed(1)).join(' | '));
