// SPDX-License-Identifier: GPL-2.0-or-later
export const seconds = 10;
const bins = 400;

// PCM16 for the downloadable, individually playable preview. Samples in different
// channels stay separate. Short gaps are silent and timestamp rounding is ignored.
export function render(samples, rate, count, peak = 0) {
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

// Only consume the bounded PCM previews produced by render(), never raw file
// bytes. Origin is the earlier of the two first packets. Align even when one
// source starts late, and don't imply a successful mix if there is no overlap.
export function combine(left, right) {
  const tracks = [left, right];
  if (left.index === right.index) return {reason:'Choose two different tracks.'};
  if (!tracks.every(t => Number.isFinite(t.start) && Number.isInteger(t.rate) &&
      t.rate >= 8000 && t.rate <= 96000 && (t.channels === 1 || t.channels === 2)))
    return {reason:'Timing unavailable. Reload the page and try again.'};
  const rate = Math.max(left.rate, right.rate);
  const origin = Math.min(left.start, right.start);
  const offsets = tracks.map(t => Math.round((t.start - origin) * rate));
  const ends = tracks.map((t, i) => offsets[i] + Math.round(t.duration * rate));
  const limit = seconds * rate;
  if (Math.max(...offsets) >= Math.min(limit, ...ends))
    return {reason:'These previews don’t overlap. Check the full recording in your editor.'};
  const count = Math.min(limit, Math.max(...ends));
  const output = [new Float32Array(count), new Float32Array(count)];
  // Half gain per source protects against clipping. Duplicate mono to both
  // channels. Linear interpolation is for previewing mixed sample rates only.
  tracks.forEach(({bytes, rate: inputRate, channels}, t) => {
    const pcm = new DataView(bytes, 44);
    const last = pcm.byteLength / (2 * channels) - 1;
    for (let i=offsets[t]; i<Math.min(count,ends[t]); i++) {
      const position = (i - offsets[t]) * inputRate / rate;
      const a = Math.min(Math.floor(position), last);
      const b = Math.min(a + 1, last);
      for (let c=0; c<2; c++) {
        const ch = c % channels;
        const first = pcm.getInt16(2 * (a * channels + ch), true);
        const next = pcm.getInt16(2 * (b * channels + ch), true);
        output[c][i] += (first + (next - first) * (position - a)) / 65536;
      }
    }
  });
  return {channels:2, codec:'Preview', ...render(output, rate, count)};
}
