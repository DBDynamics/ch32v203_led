/*
 * 生成 src/fx_tables.c —— 灯光引擎用的常量表。
 * 用法：node tools/gen_tables.mjs > src/fx_tables.c
 *
 * 为什么在构建外生成：固件里没有 libm（工具链没带 newlib 的数学库），
 * 所以正弦和指数包络都在这里算好，烧进 flash，运行时只做查表 + 线性插值。
 */

const lines = [];
const w = (s) => lines.push(s);

/* ---- 1/4 周期正弦：0..90°，Q8（0..256），257 点 ---- */
const SINE_N = 256;
const sine = [];
for (let i = 0; i <= SINE_N; i++) {
  sine.push(Math.round(Math.sin((i / SINE_N) * Math.PI / 2) * 256));
}
sine[SINE_N] = 256;

/* ---- 心跳包络：10ms 步进，0..700ms ---- */
/* 35ms 快速起搏，之后指数衰减，两个脉冲在运行时叠加 */
const BEAT_MS = 700, BEAT_STEP = 10;
const beat = [];
for (let t = 0; t <= BEAT_MS; t += BEAT_STEP) {
  let v;
  if (t < 35) v = Math.round((t / 35) * 255);
  else v = Math.round(255 * Math.exp(-(t - 35) / 95));
  beat.push(Math.min(255, Math.max(0, v)));
}

w('/*');
w(' * 自动生成，请勿手改 —— 见 tools/gen_tables.mjs');
w(' *');
w(' * fx_sin_q8 : 0..90 度正弦，257 点，Q8（0..256）');
w(' * fx_beat   : 心跳单次搏动包络，10ms 一点，0..700ms');
w(' */');
w('');
w('#include <stdint.h>');
w('');
w(`const int16_t fx_sin_q8[${sine.length}] = {`);
for (let i = 0; i < sine.length; i += 16) {
  w('    ' + sine.slice(i, i + 16).map((v) => String(v).padStart(4)).join(', ') + ',');
}
w('};');
w('');
w(`const uint8_t fx_beat[${beat.length}] = {`);
for (let i = 0; i < beat.length; i += 16) {
  w('    ' + beat.slice(i, i + 16).map((v) => String(v).padStart(3)).join(', ') + ',');
}
w('};');
w('');
console.log(lines.join('\n'));
