# Listening demo

Open [the demo](../index.html) in a browser from a local checkout, or serve the docs directory as a static site. There is no build step. The player runs offline and never asks for permission to record.

## What the two takes show

We ran TakeCheck 1.1.1 in an isolated OBS Studio 32.2.2 profile with an original animated scene, synthesized arcade music on track 1 and a synthetic voice on track 3. The microphone source was muted in one run. The two recordings are separate takes. TakeCheck does not unmute the mic or repair a recording.

- [Mic muted](mic-off.mp4) · [Native report](report-off.png). Music plays throughout. The mic track is flat.
- [Mic on](mic-on.mp4) · [Native report](report-on.png). A mic check is audible over the same tune.

The player shows the first ten seconds of each take. The MP4s mix the two streams for web playback. The waveforms come from the separate streams in the original MKV files. Each displayed data point in waves.js preserves the largest of five consecutive 5 ms values from the TakeCheck helper's inspection output. See [the measurement details](../CHECKS.md).

To try the native per-track controls yourself, use the [two-track MKV](https://github.com/flarni/TakeCheck/releases/download/v1.1.1/TakeCheck-demo.mkv) in the plugin. That separate example contains a test tone and a silent track.

The game scene is a synthetic test pattern made for this demo. OpenAI Sound generated the voice and music. IBM Plex is bundled under the [SIL Open Font License](plex-license.txt). No user footage, camera feed or physical microphone was captured.
