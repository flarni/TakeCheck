# Rebuilding the track planner examples

[Open the planner](https://flarni.github.io/TakeCheck/obs-tracks.html) in a browser. The planner and file builder work on the static GitHub Pages site. To test locally, serve `docs` over HTTP. The listening examples never request microphone access.

The source sounds are in [route-sounds.wav](route-sounds.wav), a nine-second, 16 kHz, mono PCM16 file. The three consecutive sections are each three seconds long.

| Section | Contents | Source |
| --- | --- | --- |
| Game | Arcade music | First audio stream from [two-tracks.mp4](two-tracks.mp4) |
| Mic | “Mic check” | Second stream of the same recording |
| Chat | “Ready. Go!” | Synthetic speech rendered locally with Kokoro |

The [listening demo notes](listen/README.md) describe the original OBS scene. No user recordings or private conversations appear in the examples.

## Audio and video

`practice-bank.mp4` contains the first three seconds of that scene plus eight stereo AAC streams. Their zero-based index is the sum of the included sources’ values. Game is 1, mic is 2 and chat is 4. Index 0 is silent. The eight-stream file is a build asset. The download has one to six audio streams in order of the enabled OBS track numbers.

[practice.js](practice.js) builds the file by copying encoded packets from that asset in the browser. The first audio stream is flagged as the default. Each audio stream has a name indicating the corresponding track and sources. Players can choose a different default or display only the stream order. The file is synthetic and cannot verify an actual OBS setup.

To reproduce the bank, run the following Python 3 script in `docs` with FFmpeg on the path. This creates a separate file named `practice-bank-new.mp4`. Compare it before replacing the original. Different encoder versions can produce different compressed bytes.

```python
"""Rebuild the planner's demonstration MP4. Only static sample assets are read."""
from pathlib import Path
import tempfile,subprocess as sp,wave,struct
docs=Path.cwd()
with wave.open(str(docs/'route-sounds.wav')) as w:
    assert (w.getframerate(),w.getsampwidth(),w.getnchannels(),w.getnframes())==(16000,2,1,144000)
    channels=[struct.unpack('<48000h',w.readframes(48000)) for i in range(3)]
with tempfile.TemporaryDirectory() as folder:
    cmd=['ffmpeg','-hide_banner','-loglevel','error','-n','-i',str(docs/'two-tracks.mp4')]
    maps=['-map','0:v:0']
    for mask in range(8):
        name=str(Path(folder)/f'mix{mask}.wav')
        parts=[data for i,data in enumerate(channels) if mask & (1<<i)]
        samples=[sum(x) for x in zip(*parts)] if parts else [0]*48000
        assert max(map(abs,samples))<28000
        with wave.open(name,'wb') as w:
            w.setparams((1,2,16000,0,'NONE',''))
            w.writeframes(struct.pack('<48000h',*samples))
        cmd+=['-i',name]
        maps+=['-map',f'{mask+1}:a:0']
    sp.run(cmd+maps+['-map_metadata','-1','-t','3','-c:v','libx264','-preset','medium','-crf','20','-pix_fmt','yuv420p','-bf','0','-g','30',
         '-c:a','aac','-b:a','112k','-ac','2','-ar','48000','-movflags','+faststart',str(docs/'practice-bank-new.mp4')],check=True)
```

## Check a mixed MP4 in the browser

1. Choose [With chat](https://flarni.github.io/TakeCheck/obs-tracks.html#record=1234&game=12&mic=13&chat=14), create the test MP4 and download it. Open that file in the [audio checker](https://flarni.github.io/TakeCheck/obs-audio.html#video).
2. Pick tracks 2 and 3. Play the mix. You should hear the game and “Mic check” without “Ready. Go!” Track 1 already contains all three sounds, so leave it out.
3. Choose **Save both tracks in one MP4 → Prepare MP4** in a browser with AAC encoding, then download the copy. Open it in the checker. You should find one stereo stream with the same two sounds. Compare its picture with the original in a player.
4. Reopen the practice file, select tracks 3 and 4 and prepare the MP4 again. Changing either selection must clear the old download. The new copy should contain both voices without game music.

The browser copies the H.264 frames and re-encodes the two selected audio tracks at half gain each. The new file keeps the video timeline, so a short encoder delay or audio padding can fall outside it. Check sync before sharing. A browser without an AAC encoder can still offer previews if it can decode the audio. The [editor and FFmpeg instructions](https://flarni.github.io/TakeCheck/obs-audio.html#combine) describe alternatives.

## Verification

From the repository root, run `node --test tests/*.mjs` with Node.js 22.12 or newer. The tests cover the checkbox model, link validation, PCM mixing and packet identity of exported layouts. The browser library and its build instructions are in [media-license.txt](media-license.txt).
