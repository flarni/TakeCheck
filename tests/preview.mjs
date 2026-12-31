// SPDX-License-Identifier: GPL-2.0-or-later
// Run with node --test tests/preview.mjs (Node 22.12+).
import test from 'node:test';
import assert from 'node:assert/strict';
import { render, combine } from '../docs/preview-mix.js';

function track(index, start, duration, level, rate=48000) {
  const n = Math.round(duration * rate);
  const samples = level.map(v => new Float32Array(n).fill(v));
  return {index, start, rate, channels:samples.length, ...render(samples, rate, n)};
}

function sample(mix, n, channel) {
  return new DataView(mix.bytes).getInt16(44 + 4*n + channel*2, true) / 32768;
}

test('stereo sides stay separate and mono is centered', () => {
  const a = track(0, 0, 1, [0.25, -0.5]);
  const b = track(1, 0, 1, [0.5]);
  const m = combine(a,b);
  assert.equal(sample(m, 0, 0), 0.375);
  assert.equal(sample(m, 47999, 1), 0);
  assert.equal(m.duration, 1);
  assert.deepEqual(combine(b,a), m);
  assert.equal(m.bytes.byteLength, 44 + 48000*4);
  assert.equal(m.peak, 0.375);
});

test('uses first packet offsets and fills the tail with the remaining source', () => {
  const a = track(1, -0.125, .5, [.25],44100);
  const b = track(4, 0.125, .5, [.5],48000);
  const m = combine(a,b);
  assert.equal(m.duration, .75);
  assert.equal(sample(m, 11999, 1), .125);
  assert.equal(sample(m, 12000, 1), .375);
  assert.equal(sample(m, 24000, 1), .25);
  assert.equal(new DataView(m.bytes).getUint32(24, true), 48000);
});

test('a late source cannot extend the ten-second preview or clip it', () => {
  const a = track(0, 0, 10, [1]);
  const b = track(1, 9.9, 1, [1]);
  const m = combine(a,b);
  assert.equal(m.duration, 10);
  assert.equal(sample(m,479999,0), 32767/32768);
  assert.equal(m.wave.length,400);
});

test('fails visibly for self-mixes, missing timing and nonoverlapping sources', () => {
  const a = track(0, 0, 1, [.25]);
  const b = track(1, 1, 1, [.25]);
  assert.match(combine(a,a).reason,/different/);
  assert.match(combine(a,b).reason,/overlap/);
  assert.match(combine(a,{...b,start:NaN}).reason,/Timing/);
});

test('opposite channels cancel, producing a silent preview', () => {
  const m = combine(track(1,0,1,[.75]), track(2,0,1,[-.75]));
  assert.equal(m.peak,0);
  assert.ok(m.wave.every(x=>x===0));
});

test('a slower track interpolates between samples and ends without a click from wrapping', () => {
  const a = track(1,0,2/8000,[0],8000);
  Object.assign(a,render([Float32Array.of(0, .5)],8000,2));
  const m = combine(a, track(2,0,4/16000,[0],16000));
  assert.deepEqual([0,1,2,3].map(n=>sample(m,n,0)), [0,.125,.25,.25]);
  const header = new DataView(m.bytes);
  assert.equal(header.getUint16(22,true), 2);
  assert.equal(header.getUint32(24,true), 16000);
  assert.equal(header.getUint16(34,true), 16);
  assert.equal(header.getUint32(40,true), 16);
});
