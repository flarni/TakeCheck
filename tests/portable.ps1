# Windows / PowerShell 7. Uses an entirely new OBS instance and synthetic media.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$ObsZip,
    [Parameter(Mandatory)][string]$Binaries,
    [Parameter(Mandatory)][string]$Destination,
    [switch]$Simple, [switch]$Quick,
    [string]$Format = 'mkv',
    [int]$Width = 0, [string]$Scale = '',
    [string]$Demo = '', [switch]$Capture, [switch]$SixTracks
)
$ErrorActionPreference = 'Stop'
if ($Simple -and $SixTracks) { throw 'The six-track test uses Advanced mode.' }
if (Test-Path $Destination) { throw 'Choose a new test directory.' }
$root = (New-Item $Destination -ItemType Directory).FullName
$obs = (New-Item "$root/obs" -ItemType Directory).FullName
tar.exe -xf $ObsZip -C $obs
if ($LASTEXITCODE) { throw 'Failed to unpack OBS' }
$plugin = "$obs/obs-plugins/64bit"
New-Item $plugin -ItemType Directory -Force | Out-Null
if (Test-Path "$Binaries/../manifest.json") {
    New-Item "$obs/data/obs-plugins/takecheck" -ItemType Directory -Force | Out-Null
    Copy-Item "$Binaries/../manifest.json" "$obs/data/obs-plugins/takecheck/manifest.json"
}
'takecheck.dll','takecheck-probe.exe','tc-test-host.dll' | ForEach-Object {
    Copy-Item "$Binaries/$_" $plugin
}
$cfg = "$obs/config/obs-studio"
$profile = "$cfg/basic/profiles/TakeCheck"
$clips = "$root/clips"
New-Item -ItemType Directory $profile,$clips,"$cfg/basic/scenes" | Out-Null
@'
[General]
LastVersion=537001986
EnableAutoUpdates=false
Language=en-US
'@ | Set-Content "$cfg/global.ini" -Encoding utf8NoBOM
@'
[General]
FirstRun=true
ConfirmOnExit=false
[Basic]
Profile=TakeCheck
ProfileDir=TakeCheck
SceneCollection=TakeCheck
SceneCollectionFile=TakeCheck
[BasicWindow]
PreviewEnabled=false
WarnBeforeStoppingRecord=false
'@ | Set-Content "$cfg/user.ini" -Encoding utf8NoBOM
$mode = if ($Simple) {'Simple'} else {'Advanced'}
$tracks = if ($SixTracks) {63} else {5}
$folder = $clips.Replace('\','/')
@"
[General]
Name=TakeCheck
[Output]
Mode=$mode
[SimpleOutput]
FilePath=$folder
RecFormat2=$Format
RecQuality=Small
StreamEncoder=x264
RecEncoder=x264
RecTracks=1
[AdvOut]
RecType=Standard
RecFilePath=$folder
RecFormat2=$Format
Encoder=obs_x264
RecEncoder=none
RecTracks=$tracks
[Video]
BaseCX=640
BaseCY=360
OutputCX=640
OutputCY=360
FPSCommon=30
[Audio]
SampleRate=48000
ChannelSetup=Stereo
"@ | Set-Content "$profile/basic.ini" -Encoding utf8NoBOM
ffmpeg -v error -f lavfi -i "mandelbrot=s=640x360:r=30:maxiter=180:end_scale=0.005:end_pts=360,format=yuv420p,hue=s=0.35,eq=contrast=1.04:brightness=-0.08,colorbalance=bs=0.11:gs=0.04:rh=0.05" -f lavfi -i "aevalsrc=0.55*sin(2764*t)*pow(0.5+0.5*sin(5*t+sin(11*t))\,2)*(0.55+0.3*sin(24*t)+0.15*sin(63*t)):s=48000" -t 12 -c:v libx264 -preset ultrafast -c:a aac "$root/game.mkv"
if ($LASTEXITCODE) { throw 'Failed to create video' }
ffmpeg -v error -f lavfi -i "aevalsrc=0.48*sin(5655*t)*pow(0.5+0.5*cos(3*t)\,3)*abs(cos(17*t+sin(25*t))):s=48000" -t 12 "$root/mic.wav"
if ($LASTEXITCODE) { throw 'Failed to create audio' }
$bin = "$obs/bin/64bit"
$vars = @{TC_FIXTURE=$root.Replace('\','/')}
if ($Demo) { Copy-Item -LiteralPath $Demo -Destination "$root/TakeCheck-demo.mkv" }
if ($Capture) {
    New-Item "$root/frames" -ItemType Directory | Out-Null
    $vars.TC_FRAMES = '1'
}
if ($Width) { $vars.TC_WIDTH = [string]$Width }
if ($Scale) { $vars.QT_SCALE_FACTOR = $Scale }
if ($Simple) { $vars.TC_SIMPLE = '1' }
if ($SixTracks) { $vars.TC_SIX_TRACKS = '1' }
if ($Quick) { $vars.TC_QUICK = '1' }
$proc = Start-Process "$bin/obs64.exe" -ArgumentList '--portable','--multi','--disable-updater' -WorkingDirectory $bin -WindowStyle Hidden -Environment $vars -PassThru
Write-Output "Portable OBS PID $($proc.Id) in $root"
if (!$proc.WaitForExit(115000)) { throw "Portable OBS PID $($proc.Id) timed out. Inspect $cfg/logs." }
if (!(Test-Path "$root/host.txt")) { throw "No driver output. Inspect $cfg/logs." }
Get-Content "$root/host.txt"
if (!$SixTracks -and (Select-String "$root/host.txt" -Pattern 'overflow=[1-9]' -Quiet)) {
    throw 'The test scene does not fit the panel. Inspect the screenshots.'
}
if (Select-String "$cfg/logs/*.txt" -Pattern 'QProcess: Destroyed while process .*takecheck-probe' -Quiet) {
    throw 'Preview process was not shut down cleanly.'
}
if ($proc.ExitCode -ne 0 -or (Get-Content "$root/host.txt" -Tail 1) -ne 'PASS') { throw "Integration test failed. Exit $($proc.ExitCode)" }
if (!$Quick) {
    if (!(Select-String "$root/muted.txt" -Pattern '^Muted$' -Quiet)) { throw 'Missing muted input' }
    if (!$SixTracks -and !(Select-String "$root/unrouted.txt" -Pattern '^Not routed$' -Quiet)) { throw 'Missing route warning' }
    if (!$Simple -and !(Select-String "$root/muted.txt" -Pattern '^Silent$' -Quiet)) { throw 'Missing silent track' }
}
