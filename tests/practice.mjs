// SPDX-License-Identifier: GPL-2.0-or-later
// Run with node --test tests/*.mjs on Node 22.12+.
import test from 'node:test';
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { readFileSync } from 'node:fs';
import { Input, BlobSource, MP4, EncodedPacketSink } from '../docs/track-reader.js?v=2';
import { makePractice, bankIndex } from '../docs/practice.js';
import { presets, inspect } from '../docs/route-model.js';

const bank = new Blob([readFileSync(new URL('../docs/practice-bank.mp4',import.meta.url))]);
const open = file => new Input({formats:[MP4], source:new BlobSource(file)});

async function hashPackets(track) {
  const sink = new EncodedPacketSink(track);
  const digest = createHash('sha256');
  for await (const packet of sink.packets()) digest.update(packet.data);
  return digest.digest('hex');
}

test('the bank and every downloadable track use the same source order', () => {
  for (const [i,list] of [[],['game'],['mic'],['game','mic'],['chat'],
    ['chat','game'],['mic','chat'],['game','mic','chat']].entries()) {
    assert.equal(bankIndex(list),i);
  }
});

test('each layout exports exactly its intended streams, including six tracks, gaps and silence',async () => {
  const source = open(bank);
  try {
    const sourceVideo = await hashPackets(await source.getPrimaryVideoTrack());
    const bankAudio = await Promise.all((await source.getAudioTracks()).map(hashPackets));
    assert.equal(new Set(bankAudio).size,8);
    const cases = [
      ...Object.values(presets),
      {record:'123456',game:'124',mic:'135',chat:'145'},
      {record:'26',game:'6',mic:'2',chat:'2'},
      {record:'1',game:'',mic:'',chat:''}
    ];
    for (const config of cases) {
      const file = await makePractice(bank,config);
      assert.equal(file.type,'video/mp4');
      const output = open(file);
      try {
        const video = await output.getVideoTracks();
        const audio = await output.getAudioTracks();
        const {saved} = inspect(config);
        assert.equal(video.length,1);
        assert.equal(await video[0].getCodec(),'avc');
        assert.equal(await video[0].computeDuration(),3);
        assert.equal(await hashPackets(video[0]),sourceVideo);
        assert.equal(audio.length,saved.length);
        for (const [i,track] of audio.entries()) {
          const layout = saved[i];
          assert.equal(await track.getCodec(),'aac');
          assert.equal(await track.getNumberOfChannels(),2);
          assert.equal(await track.getSampleRate(),48000);
          assert.equal(await track.computeDuration(),3);
          assert.equal((await track.getDisposition()).default, i===0);
          assert.ok((await track.getName()).startsWith('Track ' + layout.number + ' - '));
          assert.equal(await hashPackets(track),bankAudio[bankIndex(layout.inputs)]);
        }
      } finally { output.dispose(); }
    }
  } finally { source.dispose(); }
});

test('a practice file requires at least one track and the expected source bank',async () => {
  await assert.rejects(makePractice(bank,{...presets.edit,record:''}),/one to six/);
  const two = new Blob([readFileSync(new URL('../docs/two-tracks.mp4',import.meta.url))]);
  await assert.rejects(makePractice(two,presets.edit),/unavailable/);
});
