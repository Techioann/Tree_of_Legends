// Hillshade preview of a 16-bit gray PNG heightmap: node PreviewTerrain.js <in.png> <layout.json> <out.png> [size]
const fs = require('fs'), zlib = require('zlib');
const [inp, layp, outp, S0] = process.argv.slice(2); const S = +(S0 || 1024);
const buf = fs.readFileSync(inp); let o = 8, W, Hh, idat = [];
while (o < buf.length) { const len = buf.readUInt32BE(o), type = buf.toString('ascii', o + 4, o + 8); const d = buf.subarray(o + 8, o + 8 + len); if (type == 'IHDR') { W = d.readUInt32BE(0); Hh = d.readUInt32BE(4); } if (type == 'IDAT') idat.push(d); o += 12 + len; }
const raw = zlib.inflateSync(Buffer.concat(idat)); const lay = JSON.parse(fs.readFileSync(layp)); const k = (lay.maxH - lay.minH) / 65535;
const h = (i, j) => { i = Math.min(W - 1, Math.max(0, i)); j = Math.min(Hh - 1, Math.max(0, j)); return raw.readUInt16BE(j * (1 + W * 2) + 1 + i * 2) * k + lay.minH; };
const px = lay.SIZE / (W - 1), img = Buffer.alloc(S * (1 + S * 3));
for (let y = 0; y < S; y++) { img[y * (1 + S * 3)] = 0; for (let x = 0; x < S; x++) { const i = Math.round(x / (S - 1) * (W - 1)), j = Math.round(y / (S - 1) * (Hh - 1)); const z = h(i, j);
  const gx = (h(i + 2, j) - h(i - 2, j)) / (4 * px), gy = (h(i, j + 2) - h(i, j - 2)) / (4 * px); const n = [-gx, -gy, 1], l = Math.hypot(...n); const sh = Math.max(0, (n[0] * -.5 + n[1] * -.5 + n[2] * .7) / l / 1.0);
  const slope = Math.atan(Math.hypot(gx, gy)) * 180 / Math.PI; let c;
  if (z < lay.lake.level && Math.hypot(i * px - lay.SIZE / 2 - lay.lake.x, j * px - lay.SIZE / 2 - lay.lake.y) < lay.lake.Rmax + 50) c = [40, 90, 140];
  else if (slope > 32) c = [120, 112, 104]; else if (z > 300) c = [70, 66, 62]; else if (z > 80) c = [95, 120, 60]; else c = [80, 140, 60];
  const p = y * (1 + S * 3) + 1 + x * 3; for (let q = 0; q < 3; q++) img[p + q] = Math.min(255, c[q] * (.35 + .9 * sh)); } }
for (const rv of lay.rivers) for (const p of rv.pts) { const x = Math.round((p[0] + lay.SIZE / 2) / lay.SIZE * (S - 1)), y = Math.round((p[1] + lay.SIZE / 2) / lay.SIZE * (S - 1)); for (let dy = -1; dy <= 1; dy++) for (let dx = -1; dx <= 1; dx++) { const q = (y + dy) * (1 + S * 3) + 1 + (x + dx) * 3; if (q > 0 && q < img.length - 3) { img[q] = 50; img[q + 1] = 120; img[q + 2] = 220; } } }
for (const c of lay.caves) { const x = Math.round((c.x + lay.SIZE / 2) / lay.SIZE * (S - 1)), y = Math.round((c.y + lay.SIZE / 2) / lay.SIZE * (S - 1)); for (let dy = -4; dy <= 4; dy++) for (let dx = -4; dx <= 4; dx++) { const q = (y + dy) * (1 + S * 3) + 1 + (x + dx) * 3; if (q > 0 && q < img.length - 3) { img[q] = 255; img[q + 1] = 0; img[q + 2] = 255; } } }
function crc(b) { let c = 0xffffffff; for (let i = 0; i < b.length; i++) { c ^= b[i]; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; } return (c ^ 0xffffffff) >>> 0; }
function chunk(t, d) { const l = Buffer.alloc(4); l.writeUInt32BE(d.length); const td = Buffer.concat([Buffer.from(t), d]); const c = Buffer.alloc(4); c.writeUInt32BE(crc(td)); return Buffer.concat([l, td, c]); }
const ih = Buffer.alloc(13); ih.writeUInt32BE(S, 0); ih.writeUInt32BE(S, 4); ih[8] = 8; ih[9] = 2;
fs.writeFileSync(outp, Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', ih), chunk('IDAT', zlib.deflateSync(img)), chunk('IEND', Buffer.alloc(0))])); console.log('ok');
