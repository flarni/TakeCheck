// SPDX-License-Identifier: GPL-2.0-or-later
import { Input, BlobSource, MP4, QTFF, MATROSKA, EncodedPacketSink,
  Output, BufferTarget, Mp4OutputFormat, EncodedAudioPacketSource } from './track-reader.js?v=2';

// Limit the compressed audio we collect, independent of the video size.
// One export runs at a time in a dedicated worker.
export const maxSeconds = 3600;
export const maxBytes = 96000000;
export class TrackError extends Error {}

export function checkSize(seconds, bytes) {
  if (!Number.isFinite(seconds) || seconds <= 0 || !Number.isSafeInteger(bytes) || bytes < 0)
    throw new TrackError('This track has no usable timing or audio.');
  if (seconds > maxSeconds + .05 || bytes > maxBytes)
    throw new TrackError('This track exceeds an hour or 96 MB of audio. Use the full WAV instructions below.');
}

export async function extract(file, index, report = () => {}) {
  if (!Number.isInteger(index) || index < 0 || index >= 6)
    throw new TrackError('Select an audio track from 1 to 6.');
  const input = new Input({formats:[MP4,QTFF,MATROSKA],
    source:new BlobSource(file,{maxCacheSize:4*1024*1024})});
  try {
    const track = (await input.getAudioTracks())[index];
    if (!track) throw new TrackError('The selected track is missing.');
    const codec = await track.getCodec();
    const config = await track.getDecoderConfig();
    if (codec !== 'aac' || config?.codec !== 'mp4a.40.2' ||
        ![1,2].includes(config.numberOfChannels) || !Number.isInteger(config.sampleRate) ||
        config.sampleRate < 8000 || config.sampleRate > 96000)
      throw new TrackError('Choose a mono or stereo AAC-LC track. For other formats see the WAV instructions below.');
    const first = await track.getFirstTimestampOrNull();
    const end = await track.computeDurationOrNull();
    if (first === null || end === null || first < -.25)
      throw new TrackError('This track has no usable start or end time.');
    // Preserve negative AAC encoder delay. A positive offset in the video
    // should not turn into leading silence in a standalone sound file.
    const offset = Math.max(0,first);
    checkSize(end - offset,0);
    const sink = new EncodedPacketSink(track);
    const target = new BufferTarget();
    const output = new Output({format:new Mp4OutputFormat({fastStart:false}), target});
    const audio = new EncodedAudioPacketSource('aac');
    output.addAudioTrack(audio);
    await output.start();
    let packets = 0, bytes = 0, last = first, lastEnd = first, progress = 0;
    for await (const packet of sink.packets()) {
      // AAC-LC frames normally contain 1024 samples. Allow millisecond
      // rounding in MKV but decline gaps rather than close them silently.
      const dt = packet.timestamp - last;
      if (!Number.isFinite(packet.timestamp) || !Number.isFinite(packet.duration) ||
          packet.duration <= 0 || packet.duration > 1024/config.sampleRate + .003 ||
          (packets && (Math.abs(dt - 1024/config.sampleRate) > .003 ||
            Math.abs(packet.timestamp - lastEnd) > .003)) || ++packets > 360000)
        throw new TrackError('This track has irregular timing. Use the original recording in a multitrack editor.');
      bytes += packet.data.byteLength;
      last = packet.timestamp;
      lastEnd = last + packet.duration;
      checkSize(lastEnd - first,bytes);
      await audio.add(offset ? packet.clone({timestamp:last - offset}) : packet,
        packets === 1 ? {decoderConfig:config} : undefined);
      const pct = Math.min(99,Math.floor(100 * (lastEnd-first) / (end-first)));
      if (pct > progress) report(progress = pct);
    }
    if (!bytes || Math.abs(lastEnd-end) > .003)
      throw new TrackError('Couldn’t read this track through to the end. Try the original recording.');
    audio.close();
    await output.finalize();
    return {buffer:target.buffer, duration:lastEnd-offset, offset, packets};
  } finally { input.dispose(); }
}
