# How checks work in 1.1.1

A live run asks the OBS frontend to record normally. The controller accepts a start event during its own request and verifies the output object and path before stopping. It leaves an unfamiliar output alone. If a user stops early, the result is incomplete or marked for review. The test requires at least 500 MB free when free space is known. Allow headroom for your recording bitrate. Other OBS plugins and built-in actions that react to recording events can still run.

## Saved tracks

The analyzer opens one read-only recording in a helper process. It accepts a limited set of demuxers and rejects requests for additional files. It decodes the first video stream and up to 16 audio streams. It stops near 15 seconds, with a 60-second process timeout. Compressed streams can differ slightly at the sample boundary. Very short, damaged or unsupported streams may be unverified. A container that was cut short can still contain playable frames.

- Each track is measured independently. Peak below −60 dBFS counts as silence. Peak below −40 dBFS or less than 120 ms of audio frames above −50 dBFS RMS counts as weak signal.
- Peaks over +0.5 dBFS or more than 0.05% of samples near full scale trigger a loudness warning. These are sample peaks, not true-peak or LUFS measurements.
- Live tests use 1-based OBS mixer numbers when the current encoder list matches the saved audio stream count. Otherwise TakeCheck flags the mismatch and uses file order.
- **Playback** decodes a selected stream again, downmixes to 48 kHz stereo PCM and halves sample amplitudes for playback. Clicking a waveform skips the corresponding number of PCM samples. It is disabled while recording, streaming or using the replay buffer. Any playback can be audible to other applications capturing your desktop audio.
- A live test shorter than 8.5 seconds, a file sample shorter than 2 seconds or a substantial duration mismatch warrants review.

## Reading the timeline

The top ruler shows seconds from the start of the sample. Saved waveforms use the largest absolute sample across channels in each 5 ms interval. The renderer uses a square-root amplitude scale and keeps the peak of each group of intervals that shares a screen pixel. The number next to a waveform is the measured peak in dBFS. The live history uses OBS meter updates at about 20 Hz. It is less detailed than the saved waveform.

The filmstrip uses up to 15 small RGB previews sampled at roughly one-second intervals. The panel displays a subset to fit the available width. The moving playhead is an elapsed-time guide. Independent streams can have different start offsets, and playback goes through the default Windows device. Use an editor for precise synchronization.

## Video and storage

The analyzer samples downscaled 128 × 72 luma frames about every 120 ms. Frames with at least 98.5% near-black pixels count as dark. A sample with at least 95% dark frames is flagged as black. A continuous dark interval of about two seconds is flagged separately. Nearly constant luma for four seconds or no measurable motion triggers a still-image warning. Subtle movement, games with loading screens, slides, very dark scenes and tiny animated overlays can fool these heuristics. A moving overlay can hide a frozen game. Play the clip before relying on it.

The free-space estimate divides available bytes by the average file size per second. TakeCheck warns below 1 GB or 30 minutes at that rate. Variable bitrate, remuxing and competing disk usage can make estimates optimistic.

## Live inputs

The test samples active OBS audio inputs. It follows the mixer level, mute or disabled state, monitoring mode on OBS 32, and recorded track assignments. OBS 33 uses track routing independently of monitoring. Inputs that never become active, delayed signals, very brief changes, removed devices, custom plugins and complex nested scenes can require manual verification. An intentionally muted source can be ignored. If audio is mixed into one track, a single track cannot prove each source was recorded.

The shared report contains generic input numbers, measurements, estimated space and diagnostic text. The local window shows source names, the filename and sampled video. The default helper JSON has no images or audio envelopes. The panel requests them explicitly with `--inspect`. Check screenshots and OBS logs for private data before sharing.
