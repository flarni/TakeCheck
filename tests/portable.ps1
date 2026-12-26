# Windows / PowerShell 7. Uses an entirely new OBS instance and synthetic media.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$ObsZip,
    [Parameter(Mandatory)][string]$Binaries,
    [Parameter(Mandatory)][string]$Destination,
    [switch]$Simple, [switch]$Quick,
    [string]$Format = 'mkv'
)
$ErrorActionPreference = 'Stop'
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
RecTracks=5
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
ffmpeg -v error -f lavfi -i testsrc2=s=640x360:r=30 -f lavfi -i sine=frequency=440:sample_rate=48000 -t 12 -c:v libx264 -preset ultrafast -c:a aac "$root/game.mkv"
if ($LASTEXITCODE) { throw 'Failed to create video' }
ffmpeg -v error -f lavfi -i sine=frequency=900:sample_rate=48000 -t 12 "$root/mic.wav"
if ($LASTEXITCODE) { throw 'Failed to create audio' }
$bin = "$obs/bin/64bit"
$vars = @{TC_FIXTURE=$root.Replace('\','/')}
if ($Simple) { $vars.TC_SIMPLE = '1' }
if ($Quick) { $vars.TC_QUICK = '1' }
$proc = Start-Process "$bin/obs64.exe" -ArgumentList '--portable','--multi','--disable-updater' -WorkingDirectory $bin -WindowStyle Hidden -Environment $vars -PassThru
Write-Output "Portable OBS PID $($proc.Id) in $root"
if (!$proc.WaitForExit(115000)) { throw "Portable OBS PID $($proc.Id) timed out. Inspect $cfg/logs." }
if (!(Test-Path "$root/host.txt")) { throw "No driver output. Inspect $cfg/logs." }
Get-Content "$root/host.txt"
if ($proc.ExitCode -ne 0 -or (Get-Content "$root/host.txt" -Tail 1) -ne 'PASS') { throw "Integration test failed. Exit $($proc.ExitCode)" }
if (!$Quick) {
    if (!(Select-String "$root/muted.txt" -Pattern '^Muted$' -Quiet)) { throw 'Missing muted input' }
    if (!(Select-String "$root/unrouted.txt" -Pattern '^Not routed$' -Quiet)) { throw 'Missing route warning' }
    if (!$Simple -and !(Select-String "$root/muted.txt" -Pattern '^Silent$' -Quiet)) { throw 'Missing silent track' }
}
