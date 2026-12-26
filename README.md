# TakeCheck for OBS Studio

**Find out if your mic made it into the recording before you start the real session.**

TakeCheck runs a 10-second test in OBS, checks the saved file, and lets you listen to each recorded track separately. It also checks live mixer inputs, so game audio on a shared track won't hide a muted mic.

[Download the Windows installer](https://github.com/Loukas-777/TakeCheck/releases/latest/download/TakeCheck-1.0.0-Windows-x64.msi) · [ZIP and demo clip](https://github.com/Loukas-777/TakeCheck/releases/latest) · [Report an issue](https://github.com/Loukas-777/TakeCheck/issues)

Windows x64 · Tested in OBS Studio 32.2.2 and 33.0.3 · GPL-2.0-or-later · Local processing

![TakeCheck detecting a silent track and a muted microphone in a real OBS test](docs/muted.png)

## Try it in a minute

1. Close OBS and install the MSI. The unsigned installer may prompt Windows to show a warning. Verify its SHA-256 against the release checksums or build from source.
2. Open **OBS → Tools → TakeCheck**. Choose **Run 10 s test**.
3. Speak, play game or desktop audio, and move something in the scene. The test stops automatically and OBS keeps the clip in your usual recording folder.
4. Review the saved tracks and the live inputs. Press **Listen** to play one saved track on your Windows default audio output. Press **Stop** to interrupt playback.
5. Correct any issues in OBS and repeat. **Copy report** omits source names and file paths.

Already have a clip? Drop it on the panel or choose **Check file**. TakeCheck checks up to the first 15 seconds of a finished recording. Try the [two-track demo](https://github.com/Loukas-777/TakeCheck/releases/download/v1.0.0/TakeCheck-demo.mkv). Track 1 contains a tone and track 2 is silent. The demo has no speech or personal footage.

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
- **Portable OBS** — Copy `takecheck.dll` and `takecheck-probe.exe` from the ZIP's `takecheck\bin\64bit` into `obs-plugins\64bit` in your portable OBS folder. Create that directory if necessary. Remove both files to uninstall.
- Choose one method. Restart OBS after installing. If the menu is missing, check the OBS log for `[TakeCheck]` and make sure OBS is running normally with third-party plugins enabled.

Use Simple output with a lossy recording preset or Advanced → Standard. Disable automatic file splitting and file overwrite for a live test. Finish any recording, stream or replay buffer first. Cancel keeps partial clips. Existing files are never deleted. File checks support common OBS formats including MKV, MP4 and MOV when the installed OBS libraries can decode them. Use trusted recordings.

## Under the hood

TakeCheck uses OBS frontend recording events, mixer meters and encoder track assignments. A separate local process uses the Qt and FFmpeg libraries included with OBS. No separate FFmpeg installation, account, API key, telemetry or network service is required. Preview audio is converted to stereo in memory at reduced volume. No extracted audio files are written by the plugin.

[Build and test](docs/BUILD.md) · [Detection rules and limitations](docs/CHECKS.md) · [Contributing](CONTRIBUTING.md) · [License](LICENSE)

TakeCheck is an independent community plugin. OBS Studio is a project of the OBS Project.
