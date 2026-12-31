// SPDX-License-Identifier: GPL-2.0-or-later
// Run with node --test tests/*.mjs on Node 22.12+.
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { createHash } from 'node:crypto';
import { Input, BlobSource, MP4, EncodedPacketSink, Output, BufferTarget,
  Mp4OutputFormat, EncodedVideoPacketSource } from '../docs/track-reader.js?v=3';
import { checkSelection, inspectClip, addSamples, checkMix, copyVideo, MixError }
  from '../docs/mix-video.js';

const sample = new Blob([readFileSync(new URL('../docs/two-tracks.mp4',import.meta.url))]);
const open = file => new Input({formats:[MP4], source:new BlobSource(file)});

test('accepts distinct selections through track six and enforces the input byte limit', () => {
  checkSelection(100000000,[5,0]);
  for (const pair of [null, [], [2], [1,1], [1,2,3], [0,6], [0,-1], [0,'1'], [1,.1]])
    assert.throws(()=>checkSelection(1024,pair),MixError);
  for (const size of [0,-1,Infinity,NaN,100000001])
    assert.throws(()=>checkSelection(size,[0,1]),MixError);
});

test('clips to picture boundaries, centers mono and preserves the stereo sides at half gain', () => {
  const pcm = new Float32Array(6);
  assert.equal(addSamples(pcm,[[1,.5,-.5,.25]],-1),.5);
  assert.equal(addSamples(pcm,[[.5,.25,1],[-.25,.25,1]],1),.5);
  assert.deepEqual([...pcm],[.25,.25,0,-.375,.25,.25]);
  checkMix(pcm,.5,.5);
  assert.throws(()=>addSamples(pcm,[[NaN]],0),MixError);
});

test('refuses silence, opposite polarity cancellation and out-of-range samples', () => {
  const pcm = new Float32Array(4);
  assert.throws(()=>checkMix(pcm,0,0),/silent/);
  const a=addSamples(pcm,[[.8,-.4]],0);
  const b=addSamples(pcm,[[-.8,.4]],0);
  assert.throws(()=>checkMix(pcm,a,b),/cancel/);
  for (const value of [-1.1,1.1,NaN])
    assert.throws(()=>checkMix([value],1,1),MixError);
});

function fixture({duration=60,codec='avc',rate=48000,rateB=rate,startB=0,endB=duration,
  flipped=false,rotated=0,channels=2,profile='mp4a.40.2',videoCount=1}={}) {
  const video = {
    getCodec:()=>codec, getPixelAspectRatio:()=>({num:1,den:1}), getFlip:()=>flipped,
    getRotation:()=>rotated,getFirstTimestampOrNull:()=>0,computeDurationOrNull:()=>duration
  };
  const audio = (sampleRate,start,end,numberOfChannels)=>({
    getCodec:()=>'aac',getDecoderConfig:()=>({codec:profile,sampleRate,numberOfChannels}),
    getFirstTimestampOrNull:()=>start,computeDurationOrNull:()=>end
  });
  return {getVideoTracks:()=>Array(videoCount).fill(video),
    getAudioTracks:()=>[audio(rate,-.021,duration+.01,1),audio(rateB,startB,endB,channels)]};
}

test('accepts synchronized 44.1 and 48 kHz pairs through one minute, including encoder padding',async () => {
  for (const rate of [44100,48000]) {
    const plan = await inspectClip(fixture({rate}),100000000,[1,0]);
    assert.deepEqual([plan.duration,plan.rate,plan.start],[60,rate,0]);
  }
});

test('rejects incompatible streams, transforms, long videos and timing errors',async () => {
  for (const data of [{duration:61},{duration:0},{codec:'hevc'},{rate:32000},{rateB:44100},
    {startB:.5},{endB:59},{endB:null},{flipped:true},{rotated:90},{channels:6},
    {profile:'mp4a.40.5'},{videoCount:0},{videoCount:2}])
    await assert.rejects(inspectClip(fixture(data),1024,[0,1]),MixError);
});

async function fingerprint(track) {
  const hash = createHash('sha256');
  const times = [];
  for await (const packet of new EncodedPacketSink(track).packets()) {
    hash.update(packet.data);
    times.push(Math.round(packet.timestamp*1000000));
  }
  return {times,digest:hash.digest('hex')};
}

test('the real B-frame sample retains every compressed picture and presentation timestamp',async () => {
  const input = open(sample);
  try {
    await assert.rejects(inspectClip(input,sample.size,[0,3]),MixError);
    const plan = await inspectClip(input,sample.size,[0,1]);
    const original = await fingerprint(plan.video);
    assert.ok(original.times.some((n,i)=>n<original.times[i-1]));
    const target = new BufferTarget();
    const out = new Output({format:new Mp4OutputFormat({fastStart:false}),target});
    const video = new EncodedVideoPacketSource('avc');
    out.addVideoTrack(video);
    await out.start();
    await copyVideo(plan,video);
    await out.finalize();
    const result = open(new Blob([target.buffer]));
    try {
      assert.deepEqual(await fingerprint(await result.getPrimaryVideoTrack()),original);
    } finally { result.dispose(); }
  } finally { input.dispose(); }
});
