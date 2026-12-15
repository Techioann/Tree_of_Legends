// Generates L_World terrain: Saved/World/L_World.r16 (4033x4033, 16-bit LE) + L_World_layout.json (sites, river, lake, volcanoes, caves).
// Landscape import settings: Scale X/Y = 150, Z = 300, 32x32 components, 2x2 sections of 63 quads (4033 verts => 6.05 km).
// Height meters m -> value = 32768 + m*100*128/ZScale  (ZScale 300 => 42.667 per meter, range +-768 m).
const fs = require('fs'), path = require('path');
const N = 4033, XY = 150, ZS = 300, HALF = (N - 1) * XY / 200;  // HALF in meters = 3024.75
const outDir = path.join(__dirname, '..', '..', 'Saved', 'World'); fs.mkdirSync(outDir, { recursive: true });
function hash(ix, iy, s) { let h = (ix * 374761393 + iy * 668265263 + s * 1442695041) | 0; h = (h ^ (h >>> 13)) * 1274126177 | 0; return ((h ^ (h >>> 16)) >>> 0) / 4294967295; }
const sm = t => t * t * (3 - 2 * t);
function vnoise(x, y, s) { const ix = Math.floor(x), iy = Math.floor(y), fx = sm(x - ix), fy = sm(y - iy);
  const a = hash(ix, iy, s), b = hash(ix + 1, iy, s), c = hash(ix, iy + 1, s), d = hash(ix + 1, iy + 1, s);
  return (a + (b - a) * fx) + ((c + (d - c) * fx) - (a + (b - a) * fx)) * fy; }
function fbm(x, y, s, oct = 5) { let v = 0, a = 0.5, f = 1, n = 0; for (let i = 0; i < oct; i++) { v += a * vnoise(x * f, y * f, s + i * 17); n += a; a *= 0.5; f *= 2.03; } return v / n; }
const ss = (e0, e1, x) => { const t = Math.min(1, Math.max(0, (x - e0) / (e1 - e0))); return t * t * (3 - 2 * t); };
function distSeg(px, py, ax, ay, bx, by) { const dx = bx - ax, dy = by - ay; let t = ((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy); t = Math.max(0, Math.min(1, t)); const qx = ax + t * dx, qy = ay + t * dy; return { d: Math.hypot(px - qx, py - qy), t, side: Math.sign(dx * (py - ay) - dy * (px - ax)) }; }

const volcanoes = [{ name: 'V1', x: -1700, y: -1300, R: 1300, H: 620, rc: 150 }, { name: 'V2', x: 1900, y: -1800, R: 900, H: 420, rc: 110 }];
const lake = { x: 1300, y: 250, R: 450, level: 2 };
const cliff = [[-3100, 1250], [-1500, 1450], [0, 1050], [1500, 1500], [3100, 1300]];
const riverPts = [[-1150, -520], [-800, -760], [-300, -620], [100, -760], [500, -420], [700, -100], [880, 200]];
const pads = [{ name: 'Town', x: 0, y: 200, r: 170, h: 5 }, { name: 'Home', x: 600, y: 420, r: 80, h: 6 }, { name: 'Camp', x: -900, y: 700, r: 80, h: 5 }];

function baseH(x, y) {
  let h = 5 + 9 * (fbm(x / 700, y / 700, 1) - 0.5) * 2 + 3 * (fbm(x / 140, y / 140, 2) - 0.5) * 2 + 1.0 * (fbm(x / 35, y / 35, 3) - 0.5);
  // cliff: plateau (north side) +100 m with noisy edge
  let best = null; for (let i = 0; i < cliff.length - 1; i++) { const r = distSeg(x, y, ...cliff[i], ...cliff[i + 1]); if (!best || r.d < best.d) best = r; }
  const wob = (fbm(x / 160, y / 160, 9) - 0.5) * 120;
  const sd = best.side * best.d + wob;                                 // >0 north side
  h += 100 * ss(-14, 14, sd) + 14 * ss(40, 700, sd) * (fbm(x / 500, y / 500, 4));
  // volcanoes
  for (const v of volcanoes) {
    const r = Math.hypot(x - v.x, y - v.y), ang = Math.atan2(y - v.y, x - v.x);
    const gul = 1 + 0.16 * (fbm(Math.cos(ang) * 6 + 7, Math.sin(ang) * 6 + 3, 5, 3) - 0.5) * 2 + 0.05 * (fbm(x / 90, y / 90, 6) - 0.5) * 2;
    const rr = r * (1 + 0.1 * (fbm(x / 400, y / 400, 11) - 0.5));
    let f = 0;
    if (rr < v.R) f = Math.pow(1 - rr / v.R, 1.7) * v.H * gul;
    if (rr < v.rc * 2.2) { const rim = v.H * Math.pow(1 - (v.rc) / v.R, 1.7); const inner = ss(v.rc * 1.0, v.rc * 0.45, rr); f = f * (1 - inner) + (rim * 0.80 - 8 * (1 - rr / v.rc)) * inner; }
    h += f;
  }
  // outer wall: mountain ring
  const e = Math.max(Math.abs(x), Math.abs(y)) / HALF; h += 380 * Math.pow(ss(0.80, 1.0, e), 1.4) * (0.75 + 0.5 * fbm(x / 350, y / 350, 12));
  return h;
}
// flatten: lake basin, pads
function finalH(x, y, riverBed) {
  let h = baseH(x, y);
  const dl = Math.hypot(x - lake.x, y - lake.y), wl = ss(lake.R + 170, lake.R + 30, dl);
  if (wl > 0) { const bed = lake.level - 3 - 22 * Math.max(0, 1 - (dl / lake.R) ** 2) ; const flat = 6 + 1.5 * (fbm(x / 120, y / 120, 31) - 0.5); const target = dl < lake.R + 20 ? Math.min(flat, bed + 26 * ss(lake.R - 40, lake.R + 20, dl) ) : flat; h = h * (1 - wl) + (dl < lake.R + 30 ? bed + (flat - bed) * ss(lake.R * 0.55, lake.R + 40, dl) : flat) * wl; }
  for (const p of pads) { const d = Math.hypot(x - p.x, y - p.y), w = ss(p.r * 1.8, p.r, d); h = h * (1 - w) + (p.h + 0.5 * (fbm(x / 60, y / 60, 41) - 0.5)) * w; }
  return h;
}
// river bed profile: sample terrain along polyline, make monotone non-increasing
const river = []; { const pts = []; for (let i = 0; i < riverPts.length - 1; i++) for (let s = 0; s < 12; s++) { const t = s / 12; pts.push([riverPts[i][0] + (riverPts[i + 1][0] - riverPts[i][0]) * t, riverPts[i][1] + (riverPts[i + 1][1] - riverPts[i][1]) * t]); } pts.push(riverPts[riverPts.length - 1]);
  let run = 1e9; for (const p of pts) { const ph = finalH(p[0], p[1]); run = Math.min(run, ph - 2.0); river.push({ x: p[0], y: p[1], bed: run }); } river[river.length - 1].bed = Math.min(river[river.length - 1].bed, lake.level - 1.5); }
const buf = Buffer.alloc(N * N * 2); const kv = 100 * 128 / ZS; let minH = 1e9, maxH = -1e9;
for (let j = 0; j < N; j++) for (let i = 0; i < N; i++) {
  const x = (i - (N - 1) / 2) * XY / 100, y = (j - (N - 1) / 2) * XY / 100;     // meters; +y = +Y world (south in image row order is Y+)
  let h = finalH(x, y);
  // river carve
  let bd = 1e9, bi = 0; for (let k = 0; k < river.length - 1; k++) { const r = distSeg(x, y, river[k].x, river[k].y, river[k + 1].x, river[k + 1].y); if (r.d < bd) { bd = r.d; bi = k + r.t; } }
  if (bd < 70) { const k0 = Math.floor(bi), kf = bi - k0, k1 = Math.min(river.length - 1, k0 + 1); const bed = river[k0].bed + (river[k1].bed - river[k0].bed) * kf; const w = 18 + 6 * fbm(x / 200, y / 200, 51); const profile = bed + 5 * Math.pow(Math.max(0, bd - w * 0.6) / (w * 0.9), 1.5) * 0 + Math.max(0, bd - w * 0.7) * 0.28; if (profile < h) h = h * ss(w * 3.2, w * 1.6, bd) * 0 + (bd > w * 1.6 ? h + (profile - h) * ss(70, w * 1.6, bd) : profile); }
  if (h < minH) minH = h; if (h > maxH) maxH = h;
  let v = Math.round(32768 + h * kv); v = Math.max(0, Math.min(65535, v)); buf.writeUInt16LE(v, (j * N + i) * 2);
}
fs.writeFileSync(path.join(outDir, 'L_World.r16'), buf);
function hAt(x, y) { const i = Math.round(x * 100 / XY + (N - 1) / 2), j = Math.round(y * 100 / XY + (N - 1) / 2); return (buf.readUInt16LE((j * N + i) * 2) - 32768) / kv; }
const layout = { N, XY, ZS, halfMeters: HALF, minH, maxH, lake: { ...lake, bedH: hAt(lake.x, lake.y) }, volcanoes: volcanoes.map(v => ({ ...v, craterH: hAt(v.x, v.y), rimH: hAt(v.x + v.rc, v.y) })),
  river: river.map(p => ({ x: p.x, y: p.y, z: p.bed, ground: hAt(p.x, p.y) })), cliff, pads: pads.map(p => ({ ...p, h: hAt(p.x, p.y) })),
  caves: [{ name: 'CaveCliff', x: -700, y: 1250 }, { name: 'CaveVolcano', x: -1100, y: -750 }, { name: 'CaveV2', x: 1500, y: -1500 }].map(c => ({ ...c, h: hAt(c.x, c.y) })) };
fs.writeFileSync(path.join(outDir, 'L_World_layout.json'), JSON.stringify(layout, null, 1));
console.log('done', minH.toFixed(1), maxH.toFixed(1)); console.log(JSON.stringify(layout.pads), JSON.stringify(layout.lake), JSON.stringify(layout.caves));
