# Package an existing Release build. The test module is never included.
[CmdletBinding()]
param([string]$Sdk = "$PSScriptRoot/../.sdk",[string]$Build = "$PSScriptRoot/../build",
      [string]$Output = "$PSScriptRoot/../artifacts")
$ErrorActionPreference = 'Stop'
$Build = (Resolve-Path $Build).Path
$Sdk = (Resolve-Path $Sdk).Path
$Output = (New-Item -Force -ItemType Directory $Output).FullName
$stage = (New-Item -ItemType Directory "$Build/package-$([guid]::NewGuid())").FullName
cmake --install $Build --config Release --prefix $stage
if ($LASTEXITCODE) { throw 'Installation to staging directory failed.' }
$version = (Get-Item "$stage/takecheck/bin/64bit/takecheck.dll").VersionInfo.ProductVersion
if ($version -notmatch '^\d+\.\d+\.\d+$') { throw 'Missing version' }
$name = "TakeCheck-$version-Windows-x64"
$zip = "$Output/$name.zip"
$msi = "$Output/$name.msi"
$files = Get-ChildItem "$stage/takecheck" -File -Recurse | Select-Object -ExpandProperty Name
$expected = 'takecheck.dll','takecheck-probe.exe','LICENSE','manifest.json','README.md','THIRD_PARTY.txt'
if (Compare-Object $files $expected) { throw 'Unexpected files in package.' }
Compress-Archive -Path "$stage/takecheck" -DestinationPath $zip -Force
$license = Get-Content "$stage/takecheck/data/LICENSE" -Raw
$rtf = '{\rtf1\ansi{\fonttbl\f0 Segoe UI;}\f0\fs18 ' + $license.Replace('\','\\').Replace('{','\{').Replace('}','\}').Replace("`r",'').Replace("`n",'\par ') + '}'
[IO.File]::WriteAllText("$stage/license.rtf", $rtf, [Text.Encoding]::ASCII)
& "$Sdk/wix/candle.exe" -nologo -arch x64 "-dStage=$stage" "-dVersion=$version" -out "$stage/installer.wixobj" "$PSScriptRoot/installer.wxs"
if ($LASTEXITCODE) { throw 'WiX compilation failed.' }
& "$Sdk/wix/light.exe" -nologo -ext WixUIExtension -spdb -out $msi "$stage/installer.wixobj"
if ($LASTEXITCODE) { throw 'WiX linking failed.' }
$artifacts = @($msi,$zip)
foreach ($sample in 'TakeCheck-demo.mkv','TakeCheck-in-OBS.mp4') {
    if (Test-Path -LiteralPath "$Output/$sample" -PathType Leaf) { $artifacts += "$Output/$sample" }
}
Get-FileHash $artifacts | ForEach-Object { "$($_.Hash.ToLowerInvariant())  $(Split-Path $_.Path -Leaf)" } |
    Set-Content "$Output/SHA256SUMS.txt" -Encoding ascii
Get-Content "$Output/SHA256SUMS.txt"
