# TakeCheck for OBS Studio

**Check your mic, game audio and video before a long recording.**

Game audio can make a track sound healthy even when your mic is muted. TakeCheck makes a **10-second test recording** and compares your live inputs with what OBS saved. Play each track and see which setting to check first.

[**Hear the mic muted and unmuted**](https://flarni.github.io/TakeCheck/) · [**Play both tracks in an existing recording**](https://flarni.github.io/TakeCheck/obs-audio.html) · [Watch the 45-second walkthrough](https://flarni.github.io/TakeCheck/test-obs-mic.html)

[Download the Windows installer](https://github.com/flarni/TakeCheck/releases/download/v1.1.1/TakeCheck-1.1.1-Windows-x64.msi) · [Manual ZIP](https://github.com/flarni/TakeCheck/releases/download/v1.1.1/TakeCheck-1.1.1-Windows-x64.zip) · [Demo and checksums](https://github.com/flarni/TakeCheck/releases/latest) · [Report a recording problem](https://github.com/flarni/TakeCheck/issues/new?template=recording.yml)

Windows x64 · Tested in OBS Studio 32.2.2 and 33.0.3 · GPL-2.0-or-later · Local processing

![TakeCheck detecting a silent track and a muted microphone in a real OBS test](docs/listen/report-off.png)

The game plays on track 1. The mic was muted, so track 3 is flat. [Compare the second test after unmuting the mic](docs/listen/report-on.png). Both tests use synthetic audio and video in real OBS sessions.

## Only hear your game or your mic?

Try the [two-track sample](https://flarni.github.io/TakeCheck/obs-audio.html), then choose your own MP4 or MKV. Listen to the first ten seconds of each stream or the mix and save short WAV previews. These tools run in the browser without an account, upload or microphone access.

| What you need | What to try |
| --- | --- |
| [One video with both sounds](https://flarni.github.io/TakeCheck/obs-audio.html#video) | Keep the H.264 picture and mix two synchronized AAC-LC tracks. Both need the same rate (44.1 or 48 kHz). Up to 60 seconds and 100 MB in browsers with AAC encoding. [Longer recordings](https://flarni.github.io/TakeCheck/obs-audio.html#combine) |
| [Only the mic as M4A](https://flarni.github.io/TakeCheck/obs-audio.html#extract) | If the mic has its own track, copy the full AAC-LC track without re-encoding. Up to 1 hour and 96 MB of audio. |
| [A test MP4 for your editor](https://flarni.github.io/TakeCheck/obs-tracks.html#record=1234&game=12&mic=13&chat=14) | Pick where game, mic and chat should go. Download a three-second clip with synthetic sounds and check which tracks your editor imports. |

The audio tools support mono and stereo. They cannot separate voices already mixed into one track. Keep your original when exporting a copy.

## Try it in a minute

1. Close OBS and install the MSI. The unsigned installer may prompt Windows to show a warning. Verify its SHA-256 against the [release checksums](https://github.com/flarni/TakeCheck/releases/download/v1.1.1/SHA256SUMS.txt) or build from source.
2. Open **OBS → Tools → TakeCheck**. Check the live meters. Hover over a shortened input name to see its full name, then choose **Run 10-second test**.
3. Speak, play game or desktop audio, and move something in the scene. The test stops automatically and OBS keeps the clip in your usual recording folder.
4. Click a waveform to hear that track from that point, or use its play button to start at the beginning. Press the square to stop. Audio plays at reduced volume on your default Windows output.
5. Correct any issues in OBS and repeat. **Copy report** omits source names and file paths.

Already have a clip? Drop it on the panel or choose **Check file**. TakeCheck checks up to the first 15 seconds of a finished recording. Try the [two-track demo](https://github.com/flarni/TakeCheck/releases/download/v1.1.1/TakeCheck-demo.mkv). Track 1 contains pulses of a 440 Hz tone and track 2 is silent. The demo has no speech or personal footage.

<details>
<summary>Watch TakeCheck run in OBS</summary>

![Animated capture of the live meters, a recording test and the saved tracks](docs/walkthrough.gif)

The recording is sped up for this preview. In OBS you have ten seconds to make sound and move the scene. [Download the silent walkthrough as an MP4](https://github.com/flarni/TakeCheck/releases/download/v1.1.1/TakeCheck-in-OBS.mp4).
</details>

<details>
<summary>What if my mic and game share a track?</summary>

The saved track can still be audible. TakeCheck checks active inputs during the test as well.

![A shared track is audible while the live microphone is muted](docs/shared-track.png)
</details>

## What the results mean

| Result | What to check |
| --- | --- |
| Muted / No signal | Unmute the source, confirm its device and make sound during the test. |
| Not routed | Select a track under Settings → Output → Recording and assign the source to that track under Advanced Audio Properties. |
| Silent | A saved audio stream has no appreciable signal. Check the mixer, routing and monitoring. |
| Weak signal / Very loud | Listen back and adjust gain. A very loud peak can indicate clipping. |
| Black screen / Still image | Check source visibility and capture target. Dark scenes and slides can trigger this intentionally. |
| Low space | Free space on the recording drive. Remaining time is an estimate based on this short clip. |

A track is a mix. A live signal and an enabled route cannot prove which sounds survived that mix. Listen to the result. TakeCheck cannot identify speech, recover missing audio, predict later failures or monitor a whole session. A test covers the current scene and active sources only. A file check has no live input information and uses stream order.

## Installation details

- **Standard installation** — The MSI places files under `%ProgramData%\obs-studio\plugins\takecheck`. Remove it from Windows Installed apps with OBS closed.
- **Manual installation** — Extract the ZIP and copy the entire `takecheck` folder into `%ProgramData%\obs-studio\plugins\`. The plugin DLL and its helper belong together in `takecheck\bin\64bit`. Remove only this plugin's folder to uninstall a manual copy.
- **Portable OBS** — Copy `takecheck.dll` and `takecheck-probe.exe` from the ZIP's `takecheck\bin\64bit` into `obs-plugins\64bit` in your portable OBS folder. Create that directory if necessary. Copy the ZIP’s `takecheck\data\manifest.json` to `data\obs-plugins\takecheck\manifest.json` in the same OBS tree. Remove those three files to uninstall.
- Choose one method. Restart OBS after installing. If the menu is missing, check the OBS log for `[TakeCheck]` and make sure OBS is running normally with third-party plugins enabled.

Use Simple output with a lossy recording preset or Advanced → Standard. Disable automatic file splitting and file overwrite for a live test. Finish any recording, stream or replay buffer first. Cancel keeps partial clips. Existing files are never deleted. File checks support common OBS formats including MKV, MP4 and MOV when the installed OBS libraries can decode them. Use trusted recordings.

## Under the hood

TakeCheck uses OBS frontend recording events, mixer meters and encoder track assignments. A separate local process uses the Qt and FFmpeg libraries included with OBS. No separate FFmpeg installation, account, API key, telemetry or network service is required. The panel renders a waveform from each decoded audio stream and a filmstrip from sampled video frames. Audio previews and thumbnails stay in memory. A copied report excludes media, file paths and source names. Screenshots may reveal all three.

[Build and test](docs/BUILD.md) · [Detection rules and limitations](docs/CHECKS.md) · [Contributing](CONTRIBUTING.md) · [License](LICENSE)

The panel uses [IBM Plex](https://github.com/IBM/plex) under the [SIL Open Font License](assets/plex/LICENSE.txt) and [Lucide](https://lucide.dev/) icons under their [included licenses](assets/lucide/LICENSE). Both notices ship in `data/THIRD_PARTY.txt`.

TakeCheck is an independent community plugin. OBS Studio is a project of the OBS Project.

OpenAI Codex assisted substantially with the code, tests and documentation. [How we recorded the listening demo](docs/listen/README.md).
