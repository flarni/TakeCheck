// SPDX-License-Identifier: GPL-2.0-or-later
import { render, seconds } from './preview-mix.js';
import { tracks, sources, labels, presets, encode, decode, inspect, advice,
  summary, sampleRate, frames, readSounds, mix } from './route-model.js';

const $ = selector => document.querySelector(selector);
const page = $('link[rel=canonical]').href;
const inputs = {};
const examples = Array.from(document.querySelectorAll('#examples button'));
const clips = new Map();
const player = new Audio();
player.volume = .65;
let sounds, current, tick, plan;
let job, downloadURL;
const make = $('#make');
const download = $('#download');
const fileInfo = $('#practice-info');
const fileHint = fileInfo.textContent;
const copyHint = $('#copied').textContent;

function element(tag, text) {
  const part = document.createElement(tag);
  if (text) part.textContent = text;
  return part;
}

function readGrid() {
  const config = {};
  for (const [key,boxes] of Object.entries(inputs))
    config[key] = boxes.filter(box=>box.checked).map(box=>box.value).join('');
  return config;
}

function buildGrid() {
  for (const key of ['record', ...sources]) {
    const row = element('tr');
    row.className = key;
    const label = element('th', labels[key]);
    label.scope = 'row';
    row.append(label);
    inputs[key] = Array.from(tracks, n => {
      const cell = element('td');
      const target = element('label');
      const box = element('input');
      box.type = 'checkbox';
      box.value = n;
      const name = key === 'record' ? 'Record track ' : 'Send ' + labels[key] + ' to track ';
      box.setAttribute('aria-label', name + n);
      box.addEventListener('change', () => changePlan(readGrid()));
      target.append(box);
      cell.append(target);
      row.append(cell);
      return box;
    });
    $('#matrix').append(row);
  }
}

function stop() {
  cancelAnimationFrame(tick);
  player.pause();
  if (!current) return;
  current.row.classList.remove('playing');
  current.button.setAttribute('aria-label', 'Play ' + current.name);
  current = null;
}

function advance() {
  if (!current) return;
  current.needle.style.left = Math.min(99,100*player.currentTime*sampleRate/frames) + '%';
  tick = requestAnimationFrame(advance);
}

function failed() {
  stop();
  $('#audio-state').textContent = 'Couldn’t play the sample. You can still use the track list.';
}

function play(entry) {
  const wasCurrent = entry === current;
  stop();
  if (wasCurrent) return;
  current = entry;
  entry.row.classList.add('playing');
  entry.button.setAttribute('aria-label', 'Stop ' + entry.name);
  player.src = entry.clip.url;
  player.play().catch(error => {
    if (entry === current && error.name !== 'AbortError') failed();
  });
  advance();
}
player.addEventListener('ended', stop);
player.addEventListener('error', failed);
window.addEventListener('pagehide', stop);

// There are only seven non-empty combinations of the three fixed sounds.
// Cache each combination once for the lifetime of the page.
function getClip(keys) {
  const key = keys.join(',');
  if (clips.has(key)) return clips.get(key);
  const pcm = mix(sounds,keys);
  const {bytes,wave} = render([pcm], sampleRate, frames);
  const url = URL.createObjectURL(new Blob([bytes], {type:'audio/wav'}));
  const result = {url, bins:wave.slice(0,Math.ceil(wave.length*frames/(sampleRate*seconds)))};
  clips.set(key,result);
  return result;
}

function draw(canvas,bins,color) {
  canvas.width = bins.length * 3;
  canvas.height = 96;
  canvas.setAttribute('aria-hidden','true');
  const g = canvas.getContext('2d');
  if (!g) return;
  g.fillStyle = color;
  bins.forEach((v,i) => {
    const h = Math.max(2,Math.round(v * canvas.height / 255));
    g.fillRect(i*3,(canvas.height-h)/2,3,h);
  });
}

function trackRow(track) {
  const row = element('div');
  row.className = 'track';
  const button = element('button');
  button.type = 'button';
  const text = element('div');
  const title = 'Track ' + track.number;
  const name = track.inputs.map(key => labels[key]).join(' + ');
  const content = element('small', name || 'No source');
  if (!name) content.className = 'empty';
  text.append(element('b',title),content);
  row.append(button,text);
  const description = title + (name ? ' — ' + name : ' — no source');
  button.setAttribute('aria-label','Play ' + description);
  button.disabled = !sounds || !name;
  if (!button.disabled) {
    const lane = element('div');
    lane.className = 'listen';
    const canvas = element('canvas');
    const needle = element('span');
    const clip = getClip(track.inputs);
    const colors = {mic:'#f5be81',game:'#85e7c7',chat:'#c9afff'};
    draw(canvas,clip.bins,track.inputs.length===1 ? colors[track.inputs[0]] : '#91beff');
    lane.append(canvas,needle);
    row.append(lane);
    const entry = {button,row,needle,clip,name:description};
    button.addEventListener('click',()=>play(entry));
  }
  return row;
}

function showOutput(result) {
  const count = result.saved.length;
  $('#amount').textContent = count + (count===1 ? ' track' : ' tracks');
  $('#auditions').replaceChildren(...result.saved.map(trackRow));
  if (!count) $('#auditions').append(element('p','No tracks enabled.'));
}

function resetDownload() {
  job?.abort();
  job = null;
  if (downloadURL) URL.revokeObjectURL(downloadURL);
  downloadURL = null;
  download.removeAttribute('href');
  download.hidden = true;
  make.hidden = false;
  make.disabled = !plan.record;
  make.textContent = 'Create test MP4';
  fileInfo.textContent = plan.record ? fileHint : 'Enable a recording track to create a file.';
}

make.addEventListener('click',async () => {
  if (job || !plan.record) return;
  const config = plan;
  const controller = new AbortController();
  job = controller;
  make.disabled = true;
  make.textContent = 'Preparing…';
  fileInfo.textContent = 'Building the sample on this device…';
  const timer = setTimeout(()=>controller.abort(),30000);
  try {
    const [{makePractice}, response] = await Promise.all([
      import('./practice.js'),
      fetch('practice-bank.mp4',{signal:controller.signal})
    ]);
    if (!response.ok || job !== controller) throw Error('Sample unavailable');
    const output = await makePractice(await response.blob(),config);
    if (job !== controller) return;
    if (controller.signal.aborted) throw Error('Timed out');
    downloadURL = URL.createObjectURL(output);
    download.href = downloadURL;
    download.download = 'TakeCheck-tracks-' + config.record + '.mp4';
    download.textContent = 'Download MP4 (' + Math.round(output.size/1024) + ' KB)';
    download.hidden = false;
    make.hidden = true;
    const count = config.record.length;
    fileInfo.textContent = 'Ready · 3 seconds · H.264 video · ' + count +
      (count===1 ? ' AAC track.' : ' AAC tracks.') + ' Import the MP4 into your editor to compare.';
    if (document.activeElement===document.body || document.activeElement===make)
      download.focus({preventScroll:true});
  } catch {
    if (job !== controller) return;
    make.disabled = false;
    make.textContent = 'Try again';
    fileInfo.textContent = 'Couldn’t create the MP4. Check your connection or try a current browser.';
  } finally {
    clearTimeout(timer);
    if (job === controller) job = null;
  }
});

function apply(next) {
  stop();
  plan = next;
  resetDownload();
  for (const [key,boxes] of Object.entries(inputs)) {
    for (const box of boxes) {
      box.checked = plan[key].includes(box.value);
      box.parentElement.classList.toggle('off',key!=='record' && !plan.record.includes(box.value));
    }
  }
  for (const button of examples)
    button.setAttribute('aria-pressed', encode(presets[button.dataset.plan])===encode(plan));
  const result = inspect(plan);
  const error = !result.saved.length || result.missing.length || result.empty.length;
  $('.finding').classList.toggle('warn',Boolean(error));
  $('#diagnosis').textContent = error ? 'Check the routing' : result.shared ? 'Playback mix' : 'Separate tracks';
  $('#notes').replaceChildren(...advice(plan,result).map(text=>element('p',text)));
  $('#manual').hidden = true;
  $('#copied').textContent = copyHint;
  showOutput(result);
}

function changePlan(next) {
  apply(next);
  // Keep the address bar shareable without adding a history entry per click.
  try { history.replaceState(null, '', encode(next)); }
  catch { /* Copy setup link also works with a restricted history API. */ }
}

function loadPlan(scroll) {
  const decoded = decode(location.hash);
  apply(decoded || presets.edit);
  if (!decoded && location.hash)
    $('#copied').textContent = 'Unrecognized setup link. Showing the Mix + separate example.';
  if (scroll && decoded) $('#planner').scrollIntoView({block:'start'});
}

async function copy(text) {
  const snapshot = plan;
  try {
    await navigator.clipboard.writeText(text);
    if (snapshot !== plan) return;
    $('#copied').textContent = text.startsWith(page) ? 'Setup link copied.' : 'Settings and setup link copied.';
    $('#manual').hidden = true;
  } catch {
    if (snapshot !== plan) return;
    $('#copied').textContent = 'Select and copy the setup below.';
    const manual = $('#manual');
    manual.value = text;
    manual.hidden = false;
    manual.select();
  }
}

for (const button of examples) button.addEventListener('click',()=>changePlan(presets[button.dataset.plan]));
$('#copy-link').addEventListener('click',()=>copy(page+encode(plan)));
$('#copy-plan').addEventListener('click',()=>copy(summary(plan,page)));
window.addEventListener('hashchange',()=>loadPlan(true));
buildGrid();
loadPlan(false);
$('#planner').hidden = false;

async function loadSounds() {
  const state = $('#audio-state');
  try {
    const response = await fetch('route-sounds.wav');
    if (!response.ok) throw Error('Sample unavailable');
    sounds = readSounds(await response.arrayBuffer());
    showOutput(inspect(plan));
    state.textContent = '3-second samples · Synthetic audio · No mic access';
  } catch {
    state.textContent = 'Sample audio is unavailable. The routing plan still works.';
  }
}
loadSounds();
