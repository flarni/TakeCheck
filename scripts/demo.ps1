# Generate the two-track demo without capturing the desktop or microphone.
param([string]$Destination = 'TakeCheck-demo.mkv')
$ErrorActionPreference = 'Stop'
$filters = @'
[0:v]drawbox=x=80:y=70:w=48:h=8:color=0x65e4c0:t=fill,
drawtext=fontfile='C\:/Windows/Fonts/segoeuib.ttf':text='TAKECHECK    /    SAMPLE RECORDING':fontsize=22:fontcolor=0x65e4c0:x=80:y=108,
drawtext=fontfile='C\:/Windows/Fonts/segoeuib.ttf':text='Can you spot the silent track?':fontsize=65:fontcolor=0xeef4fa:x=78:y=168,
drawtext=fontfile='C\:/Windows/Fonts/segoeui.ttf':text='Drop this file into TakeCheck to inspect both audio streams.':fontsize=32:fontcolor=0xb3c2d7:x=80:y=272,
drawbox=x=80:y=365:w=1120:h=120:color=0x202c3c:t=fill,
drawtext=fontfile='C\:/Windows/Fonts/segoeuib.ttf':text='01   /   TEST TONE':fontsize=28:fontcolor=0x65e4c0:x=80:y=548,
drawtext=fontfile='C\:/Windows/Fonts/segoeuib.ttf':text='02   /   INTENTIONAL SILENCE':fontsize=28:fontcolor=0xffca76:x=640:y=548,
drawtext=fontfile='C\:/Windows/Fonts/segoeui.ttf':text='440 Hz    ·    Mono':fontsize=23:fontcolor=0xb3c2d7:x=80:y=605,
drawtext=fontfile='C\:/Windows/Fonts/segoeui.ttf':text='No signal    ·    Stereo':fontsize=23:fontcolor=0xb3c2d7:x=640:y=605[base];
[base][1:v]overlay=x='552-472*cos(t*PI/2)':y=365:shortest=1[v]
'@
ffmpeg -v error -nostdin -y -f lavfi -i color=c=0x10151e:s=1280x720:r=30:d=10 -f lavfi -i color=c=0x65e4c0:s=176x120:r=30:d=10 -f lavfi -i 'sine=frequency=440:sample_rate=48000:duration=10,volume=0.4,afade=in:d=0.15,afade=out:st=9.8:d=0.2' -f lavfi -i 'anullsrc=r=48000:cl=stereo:d=10' -filter_complex $filters -map '[v]' -map '2:a' -map '3:a' -c:v libx264 -pix_fmt yuv420p -crf 18 -c:a aac -b:a 128k -metadata:s:a:0 'title=Test tone' -metadata:s:a:1 'title=Silent track' $Destination
if ($LASTEXITCODE) { throw 'Could not create demo clip' }
