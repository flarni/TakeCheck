// SPDX-License-Identifier: GPL-2.0-or-later
'use strict';

const $ = selector => document.querySelector(selector);
const rows = $('#rows');
const statusLine = $('#status');
const fileInput = $('#file');
const sampleNote = $('#explain').textContent;
const pageURL = $('link[rel=canonical]').href;
const players = new Set();
const seconds = 10;
let busy;
let sample;

function el(type, cls, text) {
  const element = document.createElement(type);
  if (cls) element.className = cls;
  if (text != null) element.textContent = text;
  return element;
}

function stopWorker() {
  if (!busy) return;
  busy.worker?.terminate();
  busy.fetch?.abort();
  clearTimeout(busy.timeout);
  busy = null;
}

function clear() {
  stopWorker();
  for (const player of players) player.dispose();
  players.clear();
  rows.replaceChildren();
  fileInput.value = '';
  $('#summary').textContent = '';
  $('.ruler').hidden = true;
  statusLine.classList.remove('warn');
}

function say(text, warning = false) {
  statusLine.textContent = text;
  statusLine.classList.toggle('warn', warning);
}

function finish(text, warning = false) {
  stopWorker();
  say(text, warning);
}

// Draw only measurements from the decoder. Time is aligned to the first
// packet of each stream. Empty space after a short clip is not measured.
function waveform(container, row, quiet) {
  const canvas = el('canvas');
  canvas.setAttribute('aria-hidden', 'true');
  canvas.width = 1600;
  canvas.height = 144;
  const ctx = canvas.getContext('2d');
  if (ctx) {
    const end = Math.round(canvas.width * row.duration / seconds);
    ctx.fillStyle = quiet ? '#37262c' : '#1a2737';
    ctx.fillRect(0, 0, end, canvas.height);
    for (let i=0; i<10; i++) {
      ctx.fillStyle = i%2 ? '#ffffff0d' : '#ffffff22';
      ctx.fillRect(160*i, 0, 2, canvas.height);
    }
    ctx.fillStyle = quiet ? '#ff978e' : '#91beff';
    const width = canvas.width / row.wave.length;
    for (let i=0; i<row.wave.length && i*width<end; i++) {
      const height = Math.max(3, Math.round(134 * row.wave[i]/255));
      ctx.fillRect(i*width, (canvas.height-height)/2, Math.min(end-i*width,width), height);
    }
  }
  container.append(canvas);
}

function addRow(row) {
  const n = row.index + 1;
  const label = sample ? ['Game','Mic'][row.index] : 'Track ' + n;
  const name = sample ? label + ' · ' + n : label;
  const section = el('div', 'stream');
  const controls = el('div', 'controls');
  const meta = el('div', 'meta');
  const codec = [row.codec, row.channels ? row.channels===2 ? 'Stereo' :
    row.channels===1 ? 'Mono' : row.channels + ' ch' : ''].filter(Boolean).join(' · ');
  meta.append(el('b','',name), el('small','',codec));
  section.append(controls);
  rows.append(section);
  if (row.reason) {
    controls.append(meta);
    section.classList.add('unavailable');
    section.append(el('p','warn',row.reason));
    return;
  }

  const silent = row.peak === 0;
  const quiet = row.peak < .001;
  const length = row.duration;
  const gain = Math.round(20*Math.log10(row.peak));
  const level = silent ? 'Silent' : quiet ? 'Very quiet' : gain + ' dBFS';
  const audio = new Audio();
  const url = URL.createObjectURL(new Blob([row.bytes], {type:'audio/wav'}));
  audio.src = url;
  audio.volume = .65;
  audio.preload = 'auto';
  const button = el('button','solo');
  button.type = 'button';
  const icon = el('span','glyph');
  icon.setAttribute('aria-hidden','true');
  button.append(icon);
  controls.append(button, meta);
  const lane = el('div', 'lane');
  waveform(lane, row, quiet);
  const indicator = el('span','needle');
  const slider = el('input');
  slider.type = 'range';
  slider.min = '0';
  slider.max = String(length);
  slider.step = 'any';
  slider.value = '0';
  slider.setAttribute('aria-label','Seek in ' + label + ' preview');
  slider.style.width = (100 * length / seconds) + '%';
  lane.append(indicator, slider);
  const output = el('div','readout');
  const levelText = el('span',quiet ? 'level warn' : 'level',level);
  levelText.title = silent ? 'All preview samples are zero' : 'Sample peak ' + gain + ' dBFS';
  const time = el('span','time');
  const download = el('a','save','WAV');
  download.href = url;
  download.download = 'track-' + n + '-preview.wav';
  download.setAttribute('aria-label','Download ' + label + ' preview as WAV');
  download.title = 'Save up to 10 seconds as WAV';
  output.append(levelText,time);
  section.append(lane,output,download);
  let frame = 0;
  let disposed = false;
  function paint() {
    const t = Math.min(length, audio.currentTime);
    time.textContent = t.toFixed(1) + ' / ' + length.toFixed(1) + 's';
    indicator.style.left = (100*t/seconds) + '%';
    slider.value = String(t);
    slider.setAttribute('aria-valuetext',t.toFixed(1) + ' of ' + length.toFixed(1) + ' seconds');
  }
  function advance() {
    if (disposed || audio.paused) return;
    paint();
    frame = requestAnimationFrame(advance);
  }
  function state() {
    if (disposed) return;
    const playing = !audio.paused;
    button.setAttribute('aria-label',(playing ? 'Pause ' : 'Play ') + label + ' preview');
    section.classList.toggle('running',playing);
    cancelAnimationFrame(frame);
    paint();
    if (playing) frame = requestAnimationFrame(advance);
  }
  const player = {
    audio,
    dispose() {
      disposed = true;
      cancelAnimationFrame(frame);
      audio.pause();
      audio.removeAttribute('src');
      audio.load();
      URL.revokeObjectURL(url);
    }
  };
  players.add(player);
  audio.onplay = state;
  audio.onpause = state;
  audio.onended = state;
  slider.addEventListener('keydown', event => {
    const change = {ArrowRight:.25, ArrowLeft:-.25, ArrowUp:.25, ArrowDown:-.25,
      PageUp:1, PageDown:-1, Home:-length, End:length}[event.key];
    if (typeof change !== 'number') return;
    event.preventDefault();
    audio.currentTime = Math.max(0, Math.min(length, audio.currentTime + change));
    paint();
  });
  slider.addEventListener('input', () => {
    audio.currentTime = Number(slider.value);
    paint();
  });
  button.addEventListener('click', async () => {
    if (!audio.paused) { audio.pause(); return; }
    for (const other of players) if (other !== player) other.audio.pause();
    if (audio.ended || audio.currentTime >= length-.01) audio.currentTime = 0;
    try { await audio.play(); }
    catch (error) {
      if (!disposed && error.name !== 'AbortError') say('Playback failed. Try the WAV preview or open the clip in VLC.', true);
    }
  });
  state();
}

function decode(file, job) {
  if (busy !== job) return;
  if (!file.size) { finish('This file is empty. Choose a finished recording.',true); return; }
  let worker;
  try { worker = new Worker('read-tracks.js',{type:'module'}); }
  catch { finish('This browser can’t start the checker. Try VLC using the steps below.',true); return; }
  job.worker = worker;
  job.timeout = setTimeout(() => {
    if (busy===job) finish('Reading took too long. Try a shorter recording or check it in VLC.',true);
  },30000);
  let count = 0;
  let playable = 0;
  let quiet = 0;
  worker.onerror = () => {
    if (busy===job) finish('The audio reader couldn’t start. Reload the page or try VLC.',true);
  };
  worker.onmessage = ({data}) => {
    if (busy!==job) return;
    if (data.type==='found') {
      count = data.count;
      $('#summary').textContent = count + (count===1 ? ' audio track' : ' audio tracks') +
        (count>6 ? ' · first 6 shown' : '');
      if (count) say('Reading audio…');
    } else if (data.type==='row') {
      if (!data.row.reason) {
        $('.ruler').hidden = false;
        playable++;
        if (data.row.peak < .001) quiet++;
      }
      addRow(data.row);
    } else if (data.type==='error') {
      finish('Couldn’t read this file. Try a finished MP4, MKV, MOV or WebM, or open it in VLC.', true);
    } else if (data.type==='done') {
      if (!count) finish('This file has no audio tracks. Check the original recording and OBS output settings.',true);
      else if (!playable) finish('Tracks found, but this browser couldn’t preview them. Try VLC.',true);
      else if (quiet) finish('Check the quiet preview. There may be sound later in the recording.',true);
      else if (playable<Math.min(6,count)) finish('Some tracks couldn’t be previewed. Check those in VLC.',true);
      else if (count===1) finish('One audio track. Listen for both sources in the mix.');
      else finish(sample ? 'Play Game and Mic separately. Both are in the same MP4.' :
        'Play one track at a time. Track numbers follow file order.');
    }
  };
  worker.postMessage(file);
}

async function openFile(file) {
  clear();
  const job = {};
  busy = job;
  sample = !file;
  $('#reset').hidden = sample;
  $('#name').textContent = sample ? 'Sample recording' : file.name;
  $('#name').title = sample ? '' : file.name;
  $('#explain').textContent = sample ? sampleNote : 'WAV saves a short preview. Clear file to release the audio and return to the sample.';
  if (!sample) {
    say('Opening the recording on this device…');
    decode(file,job);
    return;
  }
  say('Reading the sample…');
  job.fetch = new AbortController();
  job.timeout = setTimeout(() => job.fetch.abort(),15000);
  try {
    const res = await fetch('two-tracks.mp4',{signal:job.fetch.signal});
    if (!res.ok) throw Error();
    const blob = await res.blob();
    clearTimeout(job.timeout);
    decode(blob,job);
  } catch {
    if (busy===job) finish('The example didn’t load. You can still choose your own recording.',true);
  }
}

function copyButton(id,text) {
  const button = $(id);
  if (!navigator.clipboard?.writeText) return;
  const label = button.textContent;
  let timer;
  button.hidden = false;
  button.onclick = async () => {
    clearTimeout(timer);
    try { await navigator.clipboard.writeText(text); button.textContent = 'Copied'; }
    catch { button.textContent = 'Copy failed'; }
    timer = setTimeout(() => {button.textContent=label;},1800);
  };
}

copyButton('#share',pageURL);
copyButton('#copy',$('#command').textContent);
$('.tools').hidden = false;
$('#console').hidden = false;
$('#pick').onclick = () => fileInput.click();
fileInput.onchange = () => { if (fileInput.files[0]) openFile(fileInput.files[0]); };
$('#reset').onclick = () => { $('#pick').focus(); openFile(); };
const target = $('#check');
window.addEventListener('dragover',event => {
  if (!event.dataTransfer.types.includes('Files')) return;
  event.preventDefault();
  target.classList.add('dropping');
});
window.addEventListener('dragleave',event => {
  if (!event.relatedTarget) target.classList.remove('dropping');
});
window.addEventListener('drop',event => {
  target.classList.remove('dropping');
  if (!event.dataTransfer.types.includes('Files')) return;
  event.preventDefault();
  const files = event.dataTransfer.files;
  if (files.length === 1) openFile(files[0]);
  else say('Choose just one recording at a time.',true);
});
window.addEventListener('pagehide',clear);
window.addEventListener('pageshow',event => { if (event.persisted) openFile(); });
openFile();
