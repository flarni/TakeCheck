// SPDX-License-Identifier: GPL-2.0-or-later
// Run with node --test tests/preview.mjs tests/routes.mjs (Node 22.12+).
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { tracks, sources, presets, encode, decode, inspect, advice, summary,
  readSounds, frames, mix } from '../docs/route-model.js';

test('the play-and-edit example has a mix and two separate sources', () => {
  const x = inspect(presets.edit);
  assert.deepEqual(x.saved, [
    {number:'1',inputs:['game','mic']},
    {number:'2',inputs:['game']},
    {number:'3',inputs:['mic']}
  ]);
  assert.equal(x.shared.number,'1');
  assert.deepEqual(x.isolated,['game','mic']);
  assert.deepEqual(x.missing,[]);
  assert.deepEqual(x.empty,[]);
});

test('disabled tracks never leak their sources into the saved list', () => {
  const x = inspect(presets.lost);
  assert.deepEqual(x.missing,['mic']);
  assert.equal(x.saved.some(row=>row.inputs.includes('mic')),false);
  assert.match(advice(presets.lost,x).join(' '),/Enable track 3/);
  const none = {...presets.edit,record:''};
  assert.deepEqual(inspect(none).saved,[]);
  assert.match(advice(none,inspect(none))[0],/at least one/);
});

test('track numbers can have gaps and empty tracks remain visible', () => {
  const x = inspect(presets.split);
  assert.deepEqual(x.saved,[{number:'3',inputs:['mic']},{number:'5',inputs:['game']}]);
  assert.equal(x.shared,undefined);
  assert.deepEqual(inspect({...presets.split,record:'1356'}).empty,['1','6']);
});

test('chat can be separated without putting it into the playback mix', () => {
  const privateMix = {...presets.chat,chat:'4'};
  const x = inspect(privateMix);
  assert.deepEqual(x.shared.inputs,['game','mic']);
  assert.deepEqual(x.saved[3].inputs,['chat']);
  assert.deepEqual(inspect({...privateMix,record:'123'}).missing,['chat']);
  assert.deepEqual(inspect({...privateMix,chat:''}).empty,['4']);
  const fragile = {...presets.edit,chat:'1'};
  assert.match(advice(fragile,inspect(fragile))[0],/keep it when you mute/);
});

test('all examples and all 64 choices in each row round-trip in a setup link', () => {
  const cases = Object.values(presets);
  for (const key of ['record',...sources]) {
    for (let i=0; i<64; i++) {
      const row = [...tracks].filter(n=>i & (1 << (Number(n)-1))).join('');
      cases.push({...presets.chat,[key]:row});
    }
  }
  for (const cfg of cases) assert.deepEqual(decode(encode(cfg)),cfg);
  const all = {record:tracks,game:tracks,mic:tracks,chat:tracks};
  assert.deepEqual(decode(encode(all)),all);
  assert.equal(decode(encode({record:'',game:'',mic:'',chat:''})).game,'');
});

test('unknown keys, duplicate tracks and malformed fragments fall back safely', () => {
  const valid = encode(presets.edit);
  for (const s of ['', '#', '#record=1', valid+'&name=a',valid+'&chat=',valid+'1234567',
    valid+'22',valid+'56%3c',valid+'32',valid+'<em>',valid+'a'.repeat(10000)]) {
    assert.equal(decode(s),null);
  }
  const link = 'https://example.org/obs-tracks.html';
  const lines = summary(presets.chat,link);
  assert.match(lines,/Chat → 1, 4/);
  assert.match(lines,/Track 1 — Game \+ Mic \+ Chat/);
  assert.equal(lines.split('\n').at(-1),link+encode(presets.chat));
});

test('real sample audio is bounded, nonempty and contains only selected sources', () => {
  const bytes = readFileSync(new URL('../docs/route-sounds.wav',import.meta.url));
  const wav = bytes.buffer.slice(bytes.byteOffset,bytes.byteOffset+bytes.byteLength);
  const sounds = readSounds(wav);
  const audible = a=>a.some(x=>Math.abs(x)>.01);
  assert.ok(audible(sounds.mic.slice(0,16000)));
  assert.equal(audible(sounds.mic.slice(16000)),false);
  assert.equal(audible(sounds.chat.slice(0,16000)),false);
  assert.ok(audible(sounds.chat.slice(16000)));
  for (let i=0; i<8; i++) {
    const keys = sources.filter((_,k)=>i & (1<<k));
    const a = mix(sounds,keys);
    assert.equal(a.length,frames);
    assert.equal(audible(a),i!==0);
    assert.ok(a.every(x=>Number.isFinite(x) && Math.abs(x)<.8));
    if (keys.length===1) assert.deepEqual(a,sounds[keys[0]]);
  }
  assert.throws(()=>readSounds(wav.slice(1)),/size/);
  new DataView(wav).setUint16(22,2,true);
  assert.throws(()=>readSounds(wav),/format/);
});
