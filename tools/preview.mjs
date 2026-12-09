/*
 * 把 tools/preview.c 抓到的帧渲染成 PNG（横轴时间，纵轴 4 路 LED 亮度）。
 *
 *   node tools/preview.mjs <frames.bin> <out.png> <from> <to> <px_per_frame>
 *
 * 帧格式：每帧 9 字节 = [场景号, L0..L3, D0..D3]
 * 画的是 L（gamma 之后、余晖滤波之后的亮度），也就是人眼看到的那一档。
 */
import fs from 'node:fs';
import zlib from 'node:zlib';

const [, , inFile, outFile, fromArg, toArg, scaleArg] = process.argv;
const from  = Number(fromArg ?? 0);
const to    = Number(toArg ?? 22000);
const scale = Number(scaleArg ?? 1);

const buf = fs.readFileSync(inFile);
const nFrames = buf.length / 9;

const W = Math.floor((to - from) / scale);
const ROW = 40, GAP = 4, H = 4 * ROW + 3 * GAP;

/* 缓冲：每像素一行，前面加 filter 字节 */
const raw = Buffer.alloc((W * 3 + 1) * H);

for (let y = 0; y < H; y++) {
  raw[y * (W * 3 + 1)] = 0;
}

const rowOf = (y) => {
  for (let i = 0; i < 4; i++) {
    const y0 = i * (ROW + GAP);
    if (y >= y0 && y < y0 + ROW) return i;
  }
  return -1;
};

for (let x = 0; x < W; x++) {
  const f0 = from + x * scale;
  const f1 = Math.min(nFrames, f0 + scale);
  let scene = 0;
  const v = [0, 0, 0, 0];
  for (let f = f0; f < f1; f++) {
    scene = buf[f * 9];
    for (let i = 0; i < 4; i++) {
      const b = buf[f * 9 + 1 + i];
      if (b > v[i]) v[i] = b;      /* 缩小时取峰值，避免亮点被平均掉 */
    }
  }
  for (let y = 0; y < H; y++) {
    const r = rowOf(y);
    const o = y * (W * 3 + 1) + 1 + x * 3;
    let g;
    if (r < 0) {
      g = 10;                                   /* 行间空隙 */
    } else {
      g = Math.min(255, Math.round(v[r] * 1.0));
      g = 8 + Math.round((g / 255) * 247);
    }
    /* 场景切换处画一条细线，方便读图 */
    if (r >= 0 && scene !== buf[Math.max(0, (f0 - 1)) * 9] && x > 0) {
      g = Math.max(g, 40);
    }
    raw[o] = g;
    raw[o + 1] = g;
    raw[o + 2] = g;
  }
}

/* ---- 最小 PNG 编码器 ---- */
const crcTable = (() => {
  const t = new Int32Array(256);
  for (let n = 0; n < 256; n++) {
    let c = n;
    for (let k = 0; k < 8; k++) c = (c & 1) ? (0xEDB88320 ^ (c >>> 1)) : (c >>> 1);
    t[n] = c;
  }
  return t;
})();
const crc32 = (b) => {
  let c = 0xFFFFFFFF;
  for (let i = 0; i < b.length; i++) c = crcTable[(c ^ b[i]) & 0xFF] ^ (c >>> 8);
  return (c ^ 0xFFFFFFFF) >>> 0;
};
const chunk = (type, data) => {
  const len = Buffer.alloc(4);
  len.writeUInt32BE(data.length);
  const td = Buffer.concat([Buffer.from(type, 'latin1'), data]);
  const crc = Buffer.alloc(4);
  crc.writeUInt32BE(crc32(td));
  return Buffer.concat([len, td, crc]);
};

const ihdr = Buffer.alloc(13);
ihdr.writeUInt32BE(W, 0);
ihdr.writeUInt32BE(H, 4);
ihdr[8] = 8;      /* bit depth */
ihdr[9] = 2;      /* truecolor RGB */

const png = Buffer.concat([
  Buffer.from([0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A]),
  chunk('IHDR', ihdr),
  chunk('IDAT', zlib.deflateSync(raw, { level: 9 })),
  chunk('IEND', Buffer.alloc(0)),
]);

fs.writeFileSync(outFile, png);
console.log(`${outFile}  ${W}x${H}  frames ${from}..${to}  scale ${scale}`);
