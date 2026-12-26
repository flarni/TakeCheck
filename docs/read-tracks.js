// SPDX-License-Identifier: GPL-2.0-or-later
// Runs in a disposable worker. Only the File and fixed sample blobs enter here.
import { Input, BlobSource, MP4, QTFF, MATROSKA, WEBM, AudioSampleSink } from './track-reader.js';

const seconds = 10;
const maxTracks = 6;
const bins = 400;

// PCM16 for the downloadable, individually playable preview. Samples in different
// channels stay separate. Short gaps are silent and timestamp rounding is ignored.
function render(samples, rate, count, peak) {
  const width = samples.length * 2;
  const bytes = new ArrayBuffer(44 + count * width);
  const out = new DataView(bytes);
  const label = (n, s) => [...s].forEach((ch, i) => out.setUint8(n+i, ch.charCodeAt(0)));
  const u32 = (n, v) => out.setUint32(n, v, true);
  const u16 = (n, v) => out.setUint16(n, v, true);
  label(0,'RIFF'); u32(4,bytes.byteLength - 8); label(8,'WAVEfmt ');
  u32(16,16); u16(20,1); u16(22,samples.length); u32(24,rate);
  u32(28,rate * width); u16(32,width); u16(34,16); label(36,'data');
  u32(40,bytes.byteLength - 44);
  const wave = new Uint8Array(bins);
  let p = 44;
  for (let i=0; i<count; i++) {
    const b = Math.floor(bins * i / (seconds * rate));
    let magnitude = 0;
    for (const data of samples) {
      const value = Number.isFinite(data[i]) ? data[i] : 0;
      magnitude = Math.max(magnitude, Math.abs(value));
      const pcm = Math.max(-32768, Math.min(32767, Math.round(32768 * value)));
      out.setInt16(p,pcm,true);
      p += 2;
    }
    peak = Math.max(peak,magnitude);
    wave[b] = Math.max(wave[b], Math.round(255*Math.sqrt(Math.min(1,magnitude))));
  }
  return {bytes, wave, peak, duration: count / rate};
}

async function preview(track, index) {
  const row = { index, codec:'', channels:0 };
  try {
    row.codec = (await track.getCodec() || 'unknown').toUpperCase();
    row.channels = await track.getNumberOfChannels();
    if (!Number.isInteger(row.channels) || row.channels < 1 || row.channels > 2)
      return {...row, reason:'Preview supports mono or stereo only.'};
    if (!await track.canDecode())
      return {...row, reason:'This browser cannot decode this track. Try VLC.'};
    const start = await track.getFirstTimestampOrNull();
    if (!Number.isFinite(start)) return {...row, reason:'No audio packets found.'};
    const sink = new AudioSampleSink(track);
    let channels, rate, n = 0, packets = 0;
    for await (const audio of sink.samples(start, start + seconds)) {
      try {
        if (++packets > 12000 || !Number.isFinite(audio.timestamp)) throw Error('Invalid timestamp');
        if (!channels) {
          rate = audio.sampleRate;
          if (!Number.isInteger(rate) || rate < 8000 || rate > 96000)
            return {...row, reason:'Preview needs an 8–96 kHz recording.'};
          channels = Array.from({length:row.channels}, () => new Float32Array(rate * seconds));
        }
        if (rate !== audio.sampleRate || row.channels !== audio.numberOfChannels)
          return {...row, reason:'Audio format changed during the preview.'};
        const raw = Math.round((audio.timestamp - start) * rate);
        const offset = Math.abs(raw - n) <= rate * .002 ? n : raw;
        const skip = Math.max(0, n - offset);
        const dest = offset + skip;
        const length = Math.min(audio.numberOfFrames - skip, channels[0].length - dest);
        if (length <= 0) continue;
        for (let ch = 0; ch < row.channels; ch++) {
          audio.copyTo(channels[ch].subarray(dest, dest + length), {
            format: 'f32-planar', planeIndex: ch, frameOffset: skip, frameCount: length
          });
        }
        n = dest + length;
        if (n >= channels[0].length) break;
      } finally { audio.close(); }
    }
    if (!n) return {...row, reason:'No readable samples in the opening segment.'};
    return {...row, ...render(channels,rate,n,0)};
  } catch {
    return {...row, reason:'Could not read the audio. Try opening the file in VLC.'};
  }
}

self.onmessage = async ({data}) => {
  let input;
  try {
    input = new Input({formats:[MP4,QTFF,MATROSKA,WEBM],
      source:new BlobSource(data, {maxCacheSize: 4*1024*1024})});
    const tracks = await input.getAudioTracks();
    self.postMessage({type:'found',count:tracks.length});
    for (let i=0; i<Math.min(tracks.length,maxTracks); i++) {
      const row = await preview(tracks[i],i);
      self.postMessage({type:'row',row}, row.bytes ? [row.bytes] : []);
    }
    self.postMessage({type:'done'});
  } catch { self.postMessage({type:'error'}); }
  finally { if (input) input.dispose(); }
};
