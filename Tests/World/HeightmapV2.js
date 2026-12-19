// L_World_V2 heightmap reader (shared): groundCm(x, y) = world Z (cm) of the Mesh Terrain surface, slopeDeg(x, y).
// Same mapping as GenCaveInterior.js (verified against editor/PIE traces to +-5 cm on 15.12.2026).
const fs = require('fs'), path = require('path'), zlib = require('zlib');
const SV = path.join(__dirname, '..', '..', 'Saved');
const lay = JSON.parse(fs.readFileSync(path.join(SV, 'World', 'L_World_V2_layout.json'), 'utf8'));
const png = fs.readFileSync(path.join(SV, 'World', 'L_World_V2.png'));
let o = 8, idat = [], RES = 0;
while (o < png.length) { const len = png.readUInt32BE(o), type = png.toString('ascii', o + 4, o + 8);
  if (type === 'IHDR') RES = png.readUInt32BE(o + 8); if (type === 'IDAT') idat.push(png.slice(o + 8, o + 8 + len)); o += 12 + len; }
const raw = zlib.inflateSync(Buffer.concat(idat)), RB = 1 + RES * 2;
const PX = lay.SIZE / (RES - 1), HALF = lay.SIZE / 2, SPAN = lay.maxH - lay.minH;
const hv = (i, j) => { i = Math.max(0, Math.min(RES - 1, i)); j = Math.max(0, Math.min(RES - 1, j)); return raw.readUInt16BE(j * RB + 1 + i * 2) / 65535 * SPAN; };
// The imported Mesh Terrain maps RES pixels (not RES-1) onto SIZE, about the centre: measured 19.12.2026 with SampleTerrain.py (slope error 35 -> 4.5 cm).
const KM = RES / (RES - 1);
function groundCm(xcm, ycm) {
  xcm *= KM; ycm *= KM;
  const fx = (xcm / 100 + HALF) / PX, fy = (ycm / 100 + HALF) / PX, i = Math.floor(fx), j = Math.floor(fy), a = fx - i, b = fy - j;
  return 100 * ((hv(i, j) * (1 - a) + hv(i + 1, j) * a) * (1 - b) + (hv(i, j + 1) * (1 - a) + hv(i + 1, j + 1) * a) * b); }
function slopeDeg(xcm, ycm) {
  const d = 150, gx = (groundCm(xcm + d, ycm) - groundCm(xcm - d, ycm)) / (2 * d), gy = (groundCm(xcm, ycm + d) - groundCm(xcm, ycm - d)) / (2 * d);
  return Math.atan(Math.hypot(gx, gy)) * 180 / Math.PI; }
function normal(xcm, ycm) {
  const d = 150, gx = (groundCm(xcm + d, ycm) - groundCm(xcm - d, ycm)) / (2 * d), gy = (groundCm(xcm, ycm + d) - groundCm(xcm, ycm - d)) / (2 * d);
  const l = Math.hypot(gx, gy, 1); return [-gx / l, -gy / l, 1 / l]; }
// world Z (cm) of a layout height in metres (layout heights are before the -minH shift)
const layZ = h => (h - lay.minH) * 100;
module.exports = { lay, groundCm, slopeDeg, normal, layZ, SV };
