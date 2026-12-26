# Generate a two-track test signal without using the desktop or microphone.
param([string]$Destination = 'TakeCheck-demo.mkv')
$ErrorActionPreference = 'Stop'
$path = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Destination)
# The visible waveform comes from the same signal that is encoded in the MKV.
$filters = @'
[1:a]asplit=2[pulses][sound];
[pulses]showwavespic=s=864x140:colors=0x86baff:scale=sqrt:draw=full:filter=peak,format=rgba[wave];
[0:v]drawbox=x=0:y=0:w=1280:h=86:color=0x272a33:t=fill,
drawtext=fontfile=assets/plex/IBMPlexSans-SemiBold.ttf:text='TakeCheck':fontsize=35:fontcolor=0xedf0f6:x=64:y=28,
drawtext=fontfile=assets/plex/IBMPlexSans-Regular.ttf:text='Sample recording':fontsize=25:fontcolor=0xc0c5d2:x=262:y=36,
drawtext=fontfile=assets/plex/IBMPlexMono-Regular.ttf:text='10 s    /    48 kHz':fontsize=22:fontcolor=0xc0c5d2:x=1216-tw:y=35,
drawtext=fontfile=assets/plex/IBMPlexSans-Medium.ttf:text='Which track is silent?':fontsize=60:fontcolor=0xedf0f6:x=62:y=122,
drawtext=fontfile=assets/plex/IBMPlexSans-Regular.ttf:text='Drop this file into TakeCheck and listen to each track separately.':fontsize=28:fontcolor=0xc0c5d2:x=64:y=206,
drawbox=x=64:y=308:w=1152:h=140:color=0x272a33:t=fill,
drawbox=x=64:y=452:w=1152:h=140:color=0x272a33:t=fill,
drawbox=x=352:y=308:w=864:h=140:color=0x1c2736:t=fill,
drawbox=x=352:y=452:w=864:h=140:color=0x361f21:t=fill,
drawtext=fontfile=assets/plex/IBMPlexSans-Medium.ttf:text='Track 1':fontsize=32:fontcolor=0xedf0f6:x=92:y=340,
drawtext=fontfile=assets/plex/IBMPlexSans-Regular.ttf:text='440 Hz pulses':fontsize=24:fontcolor=0xc0c5d2:x=92:y=391,
drawtext=fontfile=assets/plex/IBMPlexSans-Medium.ttf:text='Track 2':fontsize=32:fontcolor=0xedf0f6:x=92:y=484,
drawtext=fontfile=assets/plex/IBMPlexSans-Regular.ttf:text='No signal':fontsize=24:fontcolor=0xff9196:x=92:y=535,
drawbox=x=352:y=521:w=864:h=2:color=0xff9196:t=fill,
drawtext=fontfile=assets/plex/IBMPlexSans-Regular.ttf:text='In OBS Studio, open Tools → TakeCheck → Check file.':fontsize=27:fontcolor=0xc0c5d2:x=64:y=642,
drawtext=fontfile=assets/plex/IBMPlexMono-Regular.ttf:text='%{pts\:hms}':fontsize=22:fontcolor=0xedf0f6:x=1216-tw:y=642[bg];
[bg][wave]overlay=x=352:y=308:repeatlast=1[lanes];
[lanes]drawtext=fontfile=assets/plex/IBMPlexMono-Regular.ttf:text='0s':fontsize=21:fontcolor=0xa0a9be:x=352:y=270,
drawtext=fontfile=assets/plex/IBMPlexMono-Regular.ttf:text='2s':fontsize=21:fontcolor=0xa0a9be:x=525-tw/2:y=270,
drawtext=fontfile=assets/plex/IBMPlexMono-Regular.ttf:text='4s':fontsize=21:fontcolor=0xa0a9be:x=698-tw/2:y=270,
drawtext=fontfile=assets/plex/IBMPlexMono-Regular.ttf:text='6s':fontsize=21:fontcolor=0xa0a9be:x=870-tw/2:y=270,
drawtext=fontfile=assets/plex/IBMPlexMono-Regular.ttf:text='8s':fontsize=21:fontcolor=0xa0a9be:x=1043-tw/2:y=270,
drawtext=fontfile=assets/plex/IBMPlexMono-Regular.ttf:text='10s':fontsize=21:fontcolor=0xa0a9be:x=1216-tw:y=270[scale];
[scale][3:v]overlay=x='352+856*t/10':y=296:shortest=1[v]
'@
Push-Location "$PSScriptRoot/.."
try {
    $tone = 'aevalsrc=0.16*sin(2*PI*440*t)*pow(sin(PI*2*t)\,2)*(0.65+0.35*cos(2*PI*1.5*t)):s=48000:d=10'
    $ff = @('-v','error','-nostdin','-y',
        '-f','lavfi','-i','color=c=0x1d1f26:s=1280x720:r=30:d=10',
        '-f','lavfi','-i',$tone,
        '-f','lavfi','-i','anullsrc=r=48000:cl=stereo:d=10',
        '-f','lavfi','-i','color=c=0xffc46a:s=8x308:r=30:d=10',
        '-filter_complex',$filters,'-map','[v]','-map','[sound]','-map','2:a',
        '-c:v','libx264','-pix_fmt','yuv420p','-crf','17','-c:a','aac','-b:a','128k',
        '-metadata:s:a:0','title=Test pulses','-metadata:s:a:1','title=Silent track',$path)
    ffmpeg @ff
    if ($LASTEXITCODE) { throw 'Could not create demo clip' }
} finally {
    Pop-Location
}
