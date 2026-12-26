// Two fixed captures. Playback and comparison never request an input device.
(() => {
  const $ = (selector) => document.querySelector(selector);
  const player = $('.player');
  const movie = $('.movie');
  const transport = $('.play');
  const range = $('input[type=range]');
  const needle = $('.needle');
  const timer = $('#time');
  const words = $('.subtitles');
  const graph = $('canvas');
  const drawing = graph.getContext('2d');
  const off = $('#off');
  const on = $('#on');
  let video = off;
  let frame;
  let counter = 0;
  let pendingSeek = 0;

  if (typeof captures === 'undefined' || !drawing) return;
  const captions = [
    [0.26, 1.15, 'Mic check.'], [1.32, 2.62, 'One, two.'],
    [3.25, 4.12, 'Okay.'], [4.34, 5.84, 'You can hear me now.'],
    [6.52, 9.64, 'Let’s try that level one more time.']
  ];

  function waveform() {
    // Pool together the sample bins covered by each pixel, preserving transients.
    const dpr = Math.min(window.devicePixelRatio || 1, 3);
    const width = Math.max(1, Math.round(graph.clientWidth * dpr));
    const height = 2 * Math.max(1, Math.round(graph.clientHeight * dpr / 2));
    graph.width = width;
    graph.height = height;
    for (const [channel, bins] of captures[video.id].entries()) {
      const silent = channel === 1 && video === off;
      const top = channel * height / 2;
      const center = top + height / 4;
      drawing.fillStyle = silent ? '#352329' : '#1c2633';
      drawing.fillRect(0, top, width, height / 2 - 1);
      drawing.fillStyle = silent ? '#513239' : '#2c3b4c';
      for (let t = 0; t < 10; t++)
        drawing.fillRect(Math.floor(t * width / 10), top, Math.ceil(dpr), height / 2 - 1);
      drawing.fillStyle = silent ? '#ff8b82' : '#8dbdff';
      for (let i = 0; i < width; i++) {
        const first = Math.floor(i * bins.length / width);
        const limit = Math.ceil((i + 1) * bins.length / width);
        let max = 0;
        for (let k = first; k < limit; k++) max = Math.max(max, bins[k]);
        const amplitude = Math.round(max / 255 * height * 0.235);
        drawing.fillRect(i, Math.floor(center) - amplitude, 1, Math.max(Math.ceil(dpr), amplitude * 2));
      }
    }
  }

  function progress() {
    const t = Math.min(10, Math.max(0, video.currentTime || pendingSeek));
    timer.textContent = '0:' + String(Math.floor(t)).padStart(2, '0');
    range.value = t;
    needle.style.left = (t * 10) + '%';
    const cue = video === on && captions.find(c => t >= c[0] && t < c[1]);
    const content = cue ? cue[2] : '';
    if (words.textContent !== content) words.textContent = content;
  }
  function tick() {
    progress();
    if (!video.paused && !video.ended) frame = requestAnimationFrame(tick);
  }
  function state() {
    cancelAnimationFrame(frame);
    const playing = !video.paused && !video.ended;
    for (const button of [movie, transport])
      button.setAttribute('aria-label', playing ? 'Pause sample' : 'Play sample');
    player.classList.toggle('playing', playing);
    tick();
  }
  function errorMessage() {
    $('#help').textContent = 'Playback unavailable. Open the OBS report to see both tracks.';
    state();
  }
  function play() {
    const request = ++counter;
    if (video.ended || video.currentTime >= 9.99) video.currentTime = 0;
    video.play().catch(() => { if (request === counter) errorMessage(); });
  }
  function toggle() {
    if (video.paused) play();
    else { counter++; video.pause(); }
  }
  function select(next) {
    // Each button is also a replay control so the count starts at the same spot.
    counter++;
    video.pause();
    video.hidden = true;
    video = next;
    video.hidden = false;
    pendingSeek = 0;
    video.currentTime = 0;
    const good = video === on;
    $('#a').setAttribute('aria-pressed', String(!good));
    $('#b').setAttribute('aria-pressed', String(good));
    player.classList.toggle('good', good);
    $('#finding').textContent = good ? 'Both tracks audible' : 'Track 3 is silent';
    $('#help').textContent = good ? 'Choose Mic muted to hear the game alone.' : 'Choose Mic on to hear the other recording.';
    $('#report').href = good ? 'listen/report-on.png' : 'listen/report-off.png';
    waveform();
    progress();
    play();
  }
  for (const sample of [off, on]) {
    for (const event of ['play', 'pause', 'ended', 'seeked', 'timeupdate'])
      sample.addEventListener(event, () => {
        if (sample !== video) return;
        if (event === 'timeupdate') progress();
        else state();
      });
    sample.addEventListener('error', () => { if (sample === video) errorMessage(); });
    sample.addEventListener('loadedmetadata', () => {
      if (sample === video && pendingSeek) {
        video.currentTime = pendingSeek;
        pendingSeek = 0;
      }
    });
  }
  off.controls = false;
  movie.hidden = false;
  $('#help').hidden = false;
  $('.deck').hidden = false;
  $('.transcript').hidden = false;
  $('#a').onclick = () => select(off);
  $('#b').onclick = () => select(on);
  movie.onclick = transport.onclick = toggle;
  range.oninput = () => {
    pendingSeek = video.readyState ? 0 : range.valueAsNumber;
    video.currentTime = range.valueAsNumber;
    progress();
  };
  $('.transcript').onclick = event => {
    const section = $('#words');
    section.hidden = !section.hidden;
    event.currentTarget.setAttribute('aria-expanded', String(!section.hidden));
  };
  if (window.ResizeObserver) new ResizeObserver(waveform).observe(graph);
  else window.addEventListener('resize', waveform);
  document.addEventListener('visibilitychange', () => { if (document.hidden) video.pause(); });
  waveform();
  state();
})();
