// SPDX-License-Identifier: GPL-2.0-or-later
// A plan stores just the numbers checked in each row. It never contains a
// device name, a recording path, an OBS profile or any user-entered text.
export const tracks = '123456';
export const sources = ['game', 'mic', 'chat'];
export const labels = {record:'Record', game:'Game', mic:'Mic', chat:'Chat'};
export const presets = {
  mix:   {record:'1',    game:'1',  mic:'1',  chat:''},
  edit:  {record:'123',  game:'12', mic:'13', chat:''},
  chat:  {record:'1234', game:'12', mic:'13', chat:'14'},
  split: {record:'35',   game:'5',  mic:'3',  chat:''},
  lost:  {record:'12',   game:'12', mic:'3',  chat:''}
};

const keys = ['record', ...sources];
export function encode(plan) {
  return '#' + keys.map(key => key + '=' + plan[key]).join('&');
}

export function decode(hash) {
  if (!hash || hash.length > 64 || !hash.startsWith('#')) return null;
  const fields = new URLSearchParams(hash.slice(1));
  if (fields.size !== keys.length) return null;
  const plan = {};
  for (const key of keys) {
    const value = fields.get(key);
    if (value === null || !/^1?2?3?4?5?6?$/.test(value)) return null;
    plan[key] = value;
  }
  // Reject ambiguous, reordered, escaped and non-canonical representations.
  return encode(plan) === hash ? plan : null;
}

export function inspect(plan) {
  const saved = Array.from(plan.record, number => ({
    number,
    inputs:sources.filter(key => plan[key].includes(number))
  }));
  const missing = [];
  for (const key of sources) {
    if (key === 'chat' && !plan.chat) continue;
    if (!saved.some(track => track.inputs.includes(key))) missing.push(key);
  }
  const empty = saved.filter(track => !track.inputs.length).map(track => track.number);
  const shared = saved.find(t => t.inputs.includes('game') && t.inputs.includes('mic'));
  const isolated = sources.filter(key =>
    saved.some(track => track.inputs.length === 1 && track.inputs[0] === key));
  return {saved, missing, empty, shared, isolated};
}

function numbers(value) {
  return (value.length > 1 ? 'tracks ' : 'track ') + Array.from(value).join(', ');
}

export function advice(plan, result) {
  const {saved, missing, empty, shared, isolated} = result;
  if (!saved.length) return ['Select at least one track in the Record row.'];
  const notes = [];
  for (const key of missing) {
    const name = labels[key];
    notes.push(plan[key]
      ? name + ' only goes to ' + numbers(plan[key]) + '. Enable ' + numbers(plan[key]) +
        ' in the Record row or move ' + name + ' to an enabled track.'
      : name + ' has no route. Tick a box in its row under an enabled track.');
  }
  if (empty.length) notes.push('No source is assigned to ' + numbers(empty) + '.');
  if (notes.length) return notes;
  if (!shared) {
    return ['Mic and game are separate. A player may play just one. Add both to the same recorded track for easy playback.'];
  }
  const together = 'Track ' + shared.number + ' includes the game and mic. ';
  if (isolated.includes('mic') && isolated.includes('game')) {
    if (shared.inputs.includes('chat') && !isolated.includes('chat'))
      return [together + 'Chat is in this mix too. Give Chat its own recorded track if you want to keep it when you mute the mix.'];
    return [together + 'If you edit the separate tracks, mute the combined track so the sounds don’t double up.'];
  }
  if (saved.length === 1) return [together + 'To adjust their volumes separately later, choose Mix + separate.'];
  if (shared.inputs.includes('chat'))
    return [together + 'Use With chat for a separate recording of each source as well as a playback mix.'];
  return [together + 'For independent volume controls, give the game and mic a solo track each.'];
}

export function summary(plan, url) {
  const {saved} = inspect(plan);
  const list = value => Array.from(value).join(', ') || 'none';
  return [
    'OBS Studio · recording setup',
    'Settings → Output → Recording',
    'Enabled tracks — ' + list(plan.record),
    'Advanced Audio Properties',
    ...sources.filter(key => key !== 'chat' || plan.chat).map(key =>
      labels[key] + ' → ' + list(plan[key])),
    ...saved.map(t => 'Track ' + t.number + ' — ' +
      (t.inputs.map(k=>labels[k]).join(' + ') || 'no source')),
    url + encode(plan)
  ].join('\n');
}

// The bundled WAV contains three 3-second mono clips stored consecutively.
// It is the only file accepted here. No user audio is needed by the planner.
export const sampleRate = 16000;
export const frames = sampleRate * 3;
export function readSounds(buffer) {
  if (buffer.byteLength !== 44 + 2 * frames * sources.length) throw Error('Wrong audio size');
  const view = new DataView(buffer);
  if (view.getUint32(0) !== 0x52494646 || view.getUint32(8) !== 0x57415645 ||
      view.getUint16(20,true) !== 1 || view.getUint16(22,true) !== 1 ||
      view.getUint32(24,true) !== sampleRate || view.getUint16(34,true) !== 16 ||
      view.getUint32(36) !== 0x64617461) throw Error('Unexpected sample format');
  const sounds = {};
  sources.forEach((key, index) => {
    const out = new Float32Array(frames);
    const offset = 44 + 2 * index * frames;
    for (let i=0; i<frames; i++) out[i] = view.getInt16(offset + 2*i, true)/32768;
    sounds[key] = out;
  });
  return sounds;
}

export function mix(sounds, inputs) {
  const pcm = new Float32Array(frames);
  for (const key of inputs) {
    const input = sounds[key];
    for (let i=0; i<frames; i++) pcm[i] += input[i];
  }
  return pcm;
}
