// SPDX-License-Identifier: GPL-2.0-or-later
// Runs in a disposable worker. Only the File and fixed sample blobs enter here.
import { Input, BlobSource, MP4, QTFF, MATROSKA, WEBM, AudioSampleSink } from './track-reader.js';
import { render, seconds } from './preview-mix.js';

const maxTracks = 6;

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
    return {...row, start, rate, ...render(channels,rate,n)};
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
