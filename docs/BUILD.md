# Build and test on Windows x64

Use Visual Studio 2022 Build Tools with Desktop development with C++, a Windows 10/11 SDK, CMake 3.25+, Git, curl, tar and PowerShell 7.4+. The automated media tests also need FFmpeg with lavfi and libx264 on PATH.

Run these commands from a checkout in PowerShell.

```powershell
./scripts/sdk.ps1 -WithInstaller
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DTAKECHECK_TEST_REPORT=ON
cmake --build build --config Release --parallel
./tests/media.ps1 -Binaries build/Release -ObsBin .sdk/obs32.2.2/bin/64bit -Destination build/media
./scripts/package.ps1
./tests/package.ps1 -Artifacts artifacts -Destination build/verify-package
```

The SDK script pins the OBS source commit and verifies SHA-256 for the official Windows distribution and dependency archives. CMake generates import libraries from the OBS DLL exports. The WiX 3 binaries are used only for the installer. To build just the plugin, omit `-WithInstaller` and the packaging step. Release packages are written to `artifacts/`.

## End-to-end tests

These require an interactive Windows desktop with a working graphics device. Run one at a time. The driver creates a new portable OBS tree in a previously unused folder and adds generated tones and a test pattern. Never copy the test driver into your normal installation.

```powershell
./scripts/sdk.ps1 -WithOBS33
cmake -S . -B build -DTAKECHECK_TEST_HOST=ON
cmake --build build --config Release --parallel
./tests/portable.ps1 -ObsZip .sdk/obs32.2.2.zip -Binaries build/Release -Destination build/run32
./tests/portable.ps1 -ObsZip .sdk/obs33.0.3.zip -Binaries build/Release -Destination build/run33 -Simple -Format hybrid_mp4
```

The harness opens the actual Tools action, clicks the actual buttons, captures panel screenshots and checks the result. The full scenarios cover a clean recording, muted microphone, early cancel, an independent recording that must stay active past the automatic stop time, and an unrouted input. The separate-track run also starts, stops and seeks within the silent track. Both runs drag a real saved file onto the panel. Add `-Quick` for just the clean run. Each invocation needs a fresh destination. The recorder uses generated media in place of hardware inputs.

To exercise the release demo and capture the panel at 125% scaling, run the following from the checkout.

```powershell
./scripts/demo.ps1 -Destination build/TakeCheck-demo.mkv
./tests/portable.ps1 -ObsZip .sdk/obs32.2.2.zip -Binaries build/Release -Destination build/run-demo -Demo build/TakeCheck-demo.mkv -Scale 1.25 -Width 640
```

For the six-track layout test, run the following command. This test records six synthetic inputs, mutes one of two similarly named microphones, narrows the panel to 608 logical pixels and checks the saved tracks, labels and filename after resizing. Scrolling is expected on smaller screens.

```powershell
./tests/portable.ps1 -ObsZip .sdk/obs32.2.2.zip -Binaries build/Release -Destination build/run-six -SixTracks -Demo build/TakeCheck-demo.mkv -Scale 1.5
```

The optional `-Capture` switch saves a sequence of the test panel's frames during the run. The demo generator uses the bundled IBM Plex fonts and requires FFmpeg with drawtext and showwavespic.

The package test uses administrative extraction into an empty directory, compares the ZIP and MSI payloads byte for byte and validates artifact hashes and version metadata. Use a new destination for each run. For release testing, also check the saved demo with **Check file** and inspect the resulting OBS log. Tests are excluded from installation.
