// SPDX-License-Identifier: GPL-2.0-or-later
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { readFileSync } from 'node:fs';
import { Input, BlobSource, MP4, EncodedPacketSink, Output, BufferTarget,
  Mp4OutputFormat, EncodedAudioPacketSource } from '../docs/track-reader.js?v=2';
import { extract, checkSize, maxBytes, maxSeconds } from '../docs/extract.js';

const file = new Blob([readFileSync(new URL('../docs/two-tracks.mp4',import.meta.url))]);
const open = blob => new Input({formats:[MP4],source:new BlobSource(blob)});

async function payload(track) {
  const sink = new EncodedPacketSink(track);
  const digest = createHash('sha256');
  let count = 0;
  for await (const packet of sink.packets()) {
    digest.update(packet.data);
    count++;
  }
  return {count, hash:digest.digest('hex')};
}

test('each M4A contains exactly the requested AAC audio and keeps encoder delay', async () => {
  const src = open(file);
  try {
    const tracks = await src.getAudioTracks();
    assert.equal(tracks.length,2);
    const signatures = new Set();
    for (const [i,track] of tracks.entries()) {
      const expected = await payload(track);
      signatures.add(expected.hash);
      const progress = [];
      const result = await extract(file,i,p=>progress.push(p));
      assert.ok(progress.length > 0 && progress.length < 101);
      assert.ok(progress.every((p,i)=>p > (progress[i-1] || 0) && p < 100));
      assert.equal(result.packets,expected.count);
      const saved = open(new Blob([result.buffer]));
      try {
        const audio = await saved.getAudioTracks();
        assert.equal(audio.length,1);
        assert.equal((await saved.getVideoTracks()).length,0);
        assert.equal(await audio[0].getCodec(),'aac');
        assert.equal(await audio[0].getNumberOfChannels(),2);
        assert.deepEqual(await payload(audio[0]),expected);
        const timing = async t=>[await t.getFirstTimestampOrNull(), await t.computeDurationOrNull()];
        const actual = await timing(audio[0]), original = await timing(track);
        assert.ok(actual.every((n,i)=>Math.abs(n-original[i]) < .001));
      } finally { saved.dispose(); }
    }
    assert.equal(signatures.size,2);
  } finally { src.dispose(); }
});

// Reuse real AAC packets to exercise output beyond the ten-second preview.
async function longerFile(gap = 0) {
  const source = open(file);
  try {
    const track = (await source.getAudioTracks())[1];
    const writer = new EncodedAudioPacketSource('aac');
    const target = new BufferTarget();
    const out = new Output({format:new Mp4OutputFormat(),target});
    out.addAudioTrack(writer);
    await out.start();
    let config = {decoderConfig:await track.getDecoderConfig()};
    let n=0;
    for (let loop=0; loop<2; loop++) {
      for await (const packet of new EncodedPacketSink(track).packets()) {
        const timestamp = .5 + n++ * 1024 / 48000 + loop * gap;
        await writer.add(packet.clone({timestamp,duration:1024/48000}),config);
        config = undefined;
      }
    }
    writer.close();
    await out.finalize();
    return new Blob([target.buffer]);
  } finally { source.dispose(); }
}

test('a later start is reported and the whole track is saved from zero', async () => {
  const fixture = await longerFile();
  const result = await extract(fixture,0);
  assert.ok(result.duration>20 && Math.abs(result.offset-.5)<.001);
  const src = open(fixture), output = open(new Blob([result.buffer]));
  try {
    const audio = (await output.getAudioTracks())[0];
    assert.equal(await audio.getFirstTimestampOrNull(),0);
    assert.ok(Math.abs((await audio.computeDuration()) - result.duration) < .001);
    assert.deepEqual(await payload(audio),await payload((await src.getAudioTracks())[0]));
  } finally { src.dispose(); output.dispose(); }
});

test('invalid selectors, missing streams and timestamp gaps never return partial audio', async () => {
  for (const bad of [NaN,-1,'1',.5,6]) await assert.rejects(extract(file,bad),/Select/);
  await assert.rejects(extract(file,3),/missing/);
  await assert.rejects(extract(new Blob(['bad media']),0));
  await assert.rejects(extract(await longerFile(.2),0),/irregular/);
});

test('duration and compressed audio size have independent limits', () => {
  assert.doesNotThrow(()=>checkSize(maxSeconds,maxBytes));
  assert.throws(()=>checkSize(maxSeconds+1,2500),/hour/);
  assert.throws(()=>checkSize(90,maxBytes+1),/96 MB/);
  for (const pair of [[0,0],[NaN,4],[Infinity,0],[55,-1],[5,NaN]])
    assert.throws(()=>checkSize(...pair),/usable/);
});
