// SPDX-License-Identifier: GPL-2.0-or-later
import { Input, BlobSource, MP4, Output, BufferTarget, Mp4OutputFormat,
  EncodedPacketSink, EncodedAudioPacketSource, EncodedVideoPacketSource } from './track-reader.js?v=2';
import { inspect, sources, labels } from './route-model.js';

// Each bit selects one of three sounds. Bank audio stream zero is silent.
// Only the plan's selected streams get copied into the downloadable file.
export function bankIndex(inputs) {
  return sources.reduce((mask, key, i) => inputs.includes(key) ? mask | (1 << i) : mask, 0);
}

async function copyPackets(track, writer) {
  const sink = new EncodedPacketSink(track);
  let metadata = {decoderConfig:await track.getDecoderConfig()};
  for await (const packet of sink.packets()) {
    await writer.add(packet,metadata);
    metadata = undefined;
  }
  writer.close();
}

export async function makePractice(bank, plan) {
  const {saved} = inspect(plan);
  if (!saved.length || saved.length>6) throw Error('Select one to six recording tracks.');
  const input = new Input({formats:[MP4], source:new BlobSource(bank)});
  try {
    const video = await input.getPrimaryVideoTrack();
    const audio = await input.getAudioTracks();
    if (!video || audio.length!==8) throw Error('Sample data unavailable.');
    const target = new BufferTarget();
    const output = new Output({format:new Mp4OutputFormat({fastStart:'in-memory'}), target});
    const image = new EncodedVideoPacketSource('avc');
    output.addVideoTrack(image,{name:'TakeCheck practice video'});
    const copies = [[video,image]];
    for (const track of saved) {
      const source = audio[bankIndex(track.inputs)];
      const stream = new EncodedAudioPacketSource('aac');
      const detail = track.inputs.map(key=>labels[key]).join(' + ') || 'Silent';
      output.addAudioTrack(stream, {
        name:'Track ' + track.number + ' - ' + detail,
        disposition:{default:copies.length===1}
      });
      copies.push([source,stream]);
    }
    await output.start();
    await Promise.all(copies.map(([track,writer])=>copyPackets(track,writer)));
    await output.finalize();
    return new Blob([target.buffer],{type:'video/mp4'});
  } finally { input.dispose(); }
}
