// SPDX-License-Identifier: GPL-2.0-or-later
import { Input, BlobSource, MP4, MATROSKA, EncodedPacketSink, AudioSampleSink,
  Output, BufferTarget, Mp4OutputFormat, EncodedVideoPacketSource, AudioSample,
  AudioSampleSource } from './track-reader.js?v=3';

export class MixError extends Error {}
const unsupported = 'Choose one H.264 video with two mono or stereo AAC-LC tracks at the same sample rate (44.1 or 48 kHz).';
const timing = 'The tracks have gaps or different timing. Check the original clip in a multitrack editor.';
const limit = 'This clip exceeds 60 seconds or 100 MB. Use the longer video instructions below.';

export function checkSelection(size, pair) {
  if (!Number.isSafeInteger(size) || size <= 0) throw new MixError('No usable video found.');
  if (size > 100000000) throw new MixError(limit);
  if (!Array.isArray(pair) || pair.length !== 2 || pair[0] === pair[1] ||
      !pair.every(n=>Number.isInteger(n) && n>=0 && n<6))
    throw new MixError('Select two different audio tracks from 1 to 6.');
}

export async function inspectClip(input, size, pair) {
  checkSelection(size,pair);
  const videos = await input.getVideoTracks();
  const video = videos[0];
  if (videos.length !== 1 || await video.getCodec() !== 'avc') throw new MixError(unsupported);
  const aspect = await video.getPixelAspectRatio();
  if (aspect.num !== aspect.den || await video.getFlip() || await video.getRotation())
    throw new MixError('Use an unrotated video with square pixels, or export it in an editor.');
  const start = await video.getFirstTimestampOrNull();
  const end = await video.computeDurationOrNull();
  if (![start,end].every(Number.isFinite) || Math.abs(start) > .25) throw new MixError(timing);
  const duration = end - start;
  if (duration <= 0) throw new MixError('No usable video found.');
  if (duration > 60.001) throw new MixError(limit);
  const tracks = await input.getAudioTracks();
  const audio = pair.map(n=>tracks[n]);
  let rate;
  for (const track of audio) {
    if (!track || await track.getCodec() !== 'aac') throw new MixError(unsupported);
    const config = await track.getDecoderConfig();
    if (config?.codec !== 'mp4a.40.2' || ![1,2].includes(config.numberOfChannels) ||
        ![44100,48000].includes(config.sampleRate) || (rate && config.sampleRate !== rate))
      throw new MixError(unsupported);
    rate = config.sampleRate;
    const a = await track.getFirstTimestampOrNull();
    const b = await track.computeDurationOrNull();
    // Allow encoder padding and millisecond-rounded MKV timestamps.
    if (![a,b].every(Number.isFinite) || Math.abs(a-start) > .1 || Math.abs(b-end) > .1)
      throw new MixError(timing);
  }
  return {video, audio, start, duration, rate};
}

// The output starts on the first picture. Mix normalized float PCM in place
// at half gain per source. Mono goes to both sides, stereo stays stereo.
export function addSamples(mix, channels, offset) {
  const count = channels[0].length;
  const left = channels[0], right = channels[1] || left;
  let peak = 0;
  for (let i=Math.max(0,-offset); i<count && i+offset<mix.length/2; i++) {
    const j = 2*(offset+i);
    if (!Number.isFinite(left[i]) || !Number.isFinite(right[i]))
      throw new MixError('Invalid audio samples. Check the original clip.');
    mix[j] += left[i]*.5;
    mix[j+1] += right[i]*.5;
    peak = Math.max(peak,Math.abs(left[i]),Math.abs(right[i]));
  }
  return peak;
}

async function decodeInto(track, mix, {rate,start}, onProgress) {
  const channels = await track.getNumberOfChannels();
  const sink = new AudioSampleSink(track);
  let next, peak = 0, packets = 0;
  for await (const sample of sink.samples()) {
    try {
      if (++packets > 6000 || sample.sampleRate !== rate || sample.numberOfChannels !== channels ||
          !Number.isFinite(sample.timestamp) || sample.numberOfFrames > 8192) throw new MixError(timing);
      const raw = Math.round((sample.timestamp-start)*rate);
      const frame = next ?? raw;
      if ((next === undefined && Math.abs(raw) > rate*.1) || Math.abs(frame-raw) > rate*.002)
        throw new MixError(timing);
      const planes = Array.from({length:channels},(_,planeIndex)=>{
        const data = new Float32Array(sample.numberOfFrames);
        sample.copyTo(data,{format:'f32-planar',planeIndex});
        return data;
      });
      peak = Math.max(peak,addSamples(mix,planes,frame));
      next = frame + sample.numberOfFrames;
      if (next > mix.length/2 + rate*.13) throw new MixError(timing);
      onProgress(2*next/mix.length);
    } finally { sample.close(); }
  }
  if (!packets || Math.abs(next-mix.length/2) > rate*.13) throw new MixError(timing);
  return peak;
}

export async function copyVideo({video,start,duration}, writer) {
  let metadata = {decoderConfig:await video.getDecoderConfig()};
  const times = [];
  let bytes = 0;
  for await (const packet of new EncodedPacketSink(video).packets()) {
    const t = packet.timestamp - start;
    bytes += packet.data.byteLength;
    if (!Number.isFinite(t) || t < -.0001 || t >= duration || times.length >= 14400 ||
        bytes > 100000000 || !(packet.duration > 0) || !Number.isFinite(packet.duration) ||
        (!times.length && (packet.type !== 'key' || Math.abs(t) > .0001))) throw new MixError(timing);
    times.push([t,packet.duration]);
    await writer.add(start ? packet.clone({timestamp:t}) : packet,metadata);
    metadata = undefined;
  }
  // H.264 B-frames arrive in decode order. Check coverage in display order.
  let end = 0;
  for (const [t,length] of times.sort((a,b)=>a[0]-b[0])) {
    if (Math.abs(t-end) > .003) throw new MixError(timing);
    end = t+length;
  }
  if (!times.length || Math.abs(end-duration) > .003) throw new MixError(timing);
  writer.close();
}

async function encodeMix(mix, rate, writer, onProgress) {
  const step = 8192;
  for (let i=0; i<mix.length; i+=step) {
    const sample = new AudioSample({format:'f32',numberOfChannels:2,sampleRate:rate,
      timestamp:i/(2*rate),data:mix.subarray(i,i+step)});
    try { await writer.add(sample); }
    finally { sample.close(); }
    onProgress(i/mix.length);
  }
  writer.close();
}

export function checkMix(mix,a,b) {
  let peak = 0;
  for (const value of mix) peak = Math.max(peak,Math.abs(value));
  if (peak < .001 && Math.min(a,b) > .01)
    throw new MixError('The tracks cancel each other out. Check each track separately.');
  if (peak < .001) throw new MixError('This mix is nearly silent. Check the original recording.');
  if (!Number.isFinite(peak) || peak > 1) throw new MixError('This mix may clip. Lower the levels in an editor.');
}

export async function mixClip(file, pair, report = () => {}) {
  const input = new Input({formats:[MP4,MATROSKA],
    source:new BlobSource(file,{maxCacheSize:4*1024*1024})});
  let previous = 0;
  const stage = n => fraction => {
    const percent = n*30 + Math.min(30,Math.floor(fraction*30));
    if (percent > previous) report(previous=percent);
  };
  try {
    const plan = await inspectClip(input,file.size,pair);
    const {rate,duration} = plan;
    if (!globalThis.AudioEncoder || !(await AudioEncoder.isConfigSupported({
      codec:'mp4a.40.2',numberOfChannels:2,sampleRate:rate,bitrate:192000
    })).supported) throw new MixError('AAC encoding is unavailable. Try the FFmpeg steps below.');
    const mix = new Float32Array(2*Math.round(duration*rate));
    const a = await decodeInto(plan.audio[0],mix,plan,stage(0));
    const b = await decodeInto(plan.audio[1],mix,plan,stage(1));
    checkMix(mix,a,b);
    const target = new BufferTarget();
    const out = new Output({format:new Mp4OutputFormat({fastStart:false}),target});
    const video = new EncodedVideoPacketSource('avc');
    const audio = new AudioSampleSource({codec:'aac',bitrate:192000});
    out.addVideoTrack(video);
    out.addAudioTrack(audio);
    await out.start();
    await Promise.all([copyVideo(plan,video), encodeMix(mix,rate,audio,stage(2))]);
    await out.finalize();
    return {buffer:target.buffer,duration,quiet:Math.min(a,b)<.001};
  } finally { input.dispose(); }
}
