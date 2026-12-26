# PowerShell 7.4+, FFmpeg with libx264 and lavfi. Each case uses a new synthetic file.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Binaries,
    [Parameter(Mandatory)][string]$ObsBin,
    [Parameter(Mandatory)][string]$Destination
)
$ErrorActionPreference = 'Stop'
$root = (New-Item $Destination -ItemType Directory -Force).FullName
$probe = (Resolve-Path "$Binaries/takecheck-probe.exe").Path
$report = (Resolve-Path "$Binaries/tc-report-test.exe").Path
$original = $env:PATH
$env:PATH = (Resolve-Path $ObsBin).Path + ';' + $original
$script:checks = 0

function Assert-Case([bool]$Pass, [string]$Label) {
    if (!$Pass) { throw "FAIL $Label" }
    $script:checks++
    Write-Output "PASS $Label"
}

function New-Clip([string]$Name,[string]$Video,[string[]]$Audio,[string]$Codec='aac',[double]$Seconds=3) {
    $ff = @('-nostdin','-v','error','-y')
    $maps = @()
    $i = 0
    if ($Video) {
        $ff += '-f','lavfi','-i',$Video
        $maps += '-map',"$i"
        $i++
    }
    foreach($a in $Audio) {
        $ff += '-f','lavfi','-i',$a
        $maps += '-map',"$i"
        $i++
    }
    $ff += $maps
    $ff += '-t',"$Seconds",'-c:v','libx264','-preset','ultrafast','-c:a',$Codec,"$root/$Name"
    ffmpeg @ff
    if ($LASTEXITCODE) { throw "Error creating $Name" }
}

function Read-Clip([string]$File) {
    $json = & $probe "$root/$File"
    if ($LASTEXITCODE) { throw "Error reading $File $json" }
    $script:result = $json | ConvertFrom-Json
    $script:text = ($json | & $report) -join " "
    if ($LASTEXITCODE) { throw "Report failed $File" }
    $script:raw = $json
}

try {
    $v='testsrc2=s=320x180:r=30'
    $tone='sine=f=512:r=48000'
    $silent='anullsrc=r=48000:cl=stereo'
    New-Clip 'clean.mp4' $v @($tone)
    Read-Clip 'clean.mp4'
    Assert-Case ($text -match 'Sample passed' -and $text -match 'Audible') 'Clean H.264 / AAC'
    Assert-Case ($result.video.frames -eq 90 -and $result.video.changes -gt 10) 'Full video decode and motion'
    Assert-Case ($result.audio[0].peak -gt -20 -and $result.audio[0].peak -lt -14) 'Peak dBFS'
    New-Clip 'Δοκιμή 🎤 sample.mkv' $v @($tone,$silent)
    Read-Clip 'Δοκιμή 🎤 sample.mkv'
    Assert-Case ($text -match 'Track 2 \[Silent\]' -and $text -match 'Track 1 \[Audible\]') 'Independent tracks and Unicode paths'
    $live = ($raw | & $report 'live') -join " "
    Assert-Case ($live -match 'Track 5 \[Silent\]' -and $live -notmatch 'Track 2 \[') 'Nonconsecutive OBS tracks'
    foreach ($flag in 'Muted','Monitor only','Not routed','Changed','No signal','Quiet','Low space') {
        Assert-Case ($live.Contains("[$flag]")) "Report includes $flag"
    }
    Assert-Case (!$live.Contains('Private name') -and !$live.Contains($root)) 'Anonymized report'
    Assert-Case ($raw -notmatch '"strip"|"envelope"') 'Private previews absent from normal JSON'
    $inspection = & $probe --inspect "$root/Δοκιμή 🎤 sample.mkv" | ConvertFrom-Json
    Assert-Case ($inspection.video.strip.Count -eq 3) 'One preview per second'
    Assert-Case ([Convert]::FromBase64String($inspection.video.strip[0]).Length -eq 43200) '160 by 90 RGB thumbnail'
    $signal = [Convert]::FromBase64String($inspection.audio[0].envelope)
    $flat = [Convert]::FromBase64String($inspection.audio[1].envelope)
    Assert-Case ($signal.Length -ge 600 -and ($signal | Measure-Object -Maximum).Maximum -gt 70) '200 Hz waveform follows real audio'
    Assert-Case ($flat.Length -ge 600 -and ($flat | Measure-Object -Maximum).Maximum -eq 0) 'Silent track stays flat'
    foreach ($index in 1,2) {
        & $probe --wav $index "$root/Δοκιμή 🎤 sample.mkv" > "$root/track$index.wav"
        Assert-Case ($LASTEXITCODE -eq 0 -and (Get-Item "$root/track$index.wav").Length -gt 540000) "Preview $index PCM"
        $bytes = [IO.File]::ReadAllBytes("$root/track$index.wav")
        $nonzero = [Array]::FindIndex[byte]($bytes,44,[Predicate[byte]]{param($b) $b -ne 0})
        Assert-Case (($index -eq 1) -eq ($nonzero -ge 44)) "Preview $index isolated"
    }
    & $probe --wav 1 "$root/Δοκιμή 🎤 sample.mkv" 1000 > "$root/seek.wav"
    Assert-Case ($LASTEXITCODE -eq 0 -and ((Get-Item "$root/track1.wav").Length - (Get-Item "$root/seek.wav").Length) -eq 192000) 'Seek drops exactly one second of stereo PCM'
    $badOffset = & $probe --wav 1 "$root/Δοκιμή 🎤 sample.mkv" 20000
    Assert-Case ($LASTEXITCODE -ne 0 -and ($badOffset | ConvertFrom-Json).error) 'Seek past end fails cleanly'
    New-Clip 'empty.mkv' $v @()
    Read-Clip 'empty.mkv'
    Assert-Case ($text -match 'Audio \[Missing\]') 'No audio stream'
    New-Clip 'novideo.mkv' '' @($tone)
    Read-Clip 'novideo.mkv'
    Assert-Case ($text -match 'Video \[Missing\]') 'No video stream'
    New-Clip 'black.mkv' 'color=c=black:s=320x180:r=24' @($tone) 'pcm_s16le'
    Read-Clip 'black.mkv'
    Assert-Case ($text -match 'Black screen' -and $text -match 'Audible') 'Black video and PCM'
    New-Clip 'static.mov' 'color=c=blue:s=320x180:r=24' @($tone) 'pcm_s24le'
    Read-Clip 'static.mov'
    Assert-Case ($text -match 'Still image' -and $text -match 'Audible') 'Still scene and 24-bit PCM'
    New-Clip 'quiet.mkv' $v @("$tone,volume=0.025") 'flac'
    Read-Clip 'quiet.mkv'
    Assert-Case ($text -match 'Weak signal') 'Quiet FLAC audio'
    New-Clip 'clip.mkv' $v @("$tone,volume=12") 'pcm_s16le'
    Read-Clip 'clip.mkv'
    Assert-Case ($text -match 'Very loud') 'Clipped samples'
    New-Clip 'drop.mkv' "$v,drawbox=t=fill:color=black:enable='between(t,1,4)'" @($tone) 'aac' 5
    Read-Clip 'drop.mkv'
    Assert-Case ($text -match 'Black interval') 'Black interval'
    New-Clip 'freeze.mkv' "$v,trim=duration=1,tpad=stop_mode=clone:stop_duration=5" @($tone) 'aac' 6
    Read-Clip 'freeze.mkv'
    Assert-Case ($text -match 'Still image') 'Partial freeze'
    New-Clip 'short.mkv' $v @($tone) 'aac' 0.6
    Read-Clip 'short.mkv'
    Assert-Case ($text -match 'Check again') 'Insufficient sample'
    New-Clip 'long.mkv' $v @($tone) 'aac' 18
    Read-Clip 'long.mkv'
    Assert-Case ($result.partial -and $result.video.frames -le 451 -and $result.video.frames -gt 430 -and $text -match 'First') '15-second scan cap'
    $inspection = & $probe --inspect "$root/long.mkv" | ConvertFrom-Json
    Assert-Case ($inspection.video.strip.Count -eq 15 -and [Convert]::FromBase64String($inspection.audio[0].envelope).Length -le 3000) 'Preview data capped at 15 seconds'
    Set-Content "$root/broken.mkv" 'This is not a recording.'
    foreach ($bad in 'broken.mkv','missing.mkv') {
        $badResult = & $probe "$root/$bad" 2>$null
        Assert-Case ($LASTEXITCODE -ne 0 -and ($badResult | ConvertFrom-Json).error) "Reject $bad"
    }
    Write-Output "$script:checks checks passed"
} finally {
    $env:PATH = $original
}

# The final probe deliberately rejects a missing file. Return the result of the
# suite to the calling PowerShell process after every assertion has passed.
exit 0
