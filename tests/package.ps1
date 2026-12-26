# Verify matching plugin payloads without installing an MSI or running a plugin.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Artifacts,
    [Parameter(Mandatory)][string]$Destination
)
$ErrorActionPreference = 'Stop'
if (Test-Path -LiteralPath $Destination) { throw 'Choose a new test directory.' }
$root = (New-Item $Destination -ItemType Directory).FullName
$sums = Get-Content -LiteralPath "$Artifacts/SHA256SUMS.txt"
$packages = @{}
foreach ($line in $sums) {
    if ($line -notmatch '^([a-f0-9]{64})  ([a-z0-9.-]+)$') { throw 'Invalid checksum entry.' }
    $name = $Matches[2]
    $file = Get-Item -LiteralPath "$Artifacts/$name"
    if ((Get-FileHash -LiteralPath $file.FullName).Hash -ne $Matches[1]) { throw "Checksum mismatch for $name" }
    $packages[$file.Extension] = $file.FullName
    Write-Output "PASS $name"
}
if (!$packages['.msi'] -or !$packages['.zip']) { throw 'Both packages are required.' }
$msi = $packages['.msi']
Expand-Archive -LiteralPath $packages['.zip'] -DestinationPath "$root/zip"
$admin = "$root\msi"
$argsMsi = '/a',('"{0}"' -f $msi),'/qn',('TARGETDIR="{0}"' -f $admin)
$result = Start-Process msiexec.exe -ArgumentList $argsMsi -WindowStyle Hidden -PassThru -Wait
if ($result.ExitCode) { throw "Could not extract installer. Error $($result.ExitCode)" }
$expected = 'bin/64bit/takecheck.dll','bin/64bit/takecheck-probe.exe','data/manifest.json',
            'data/README.md','data/LICENSE','data/THIRD_PARTY.txt'
$zipRoot = "$root/zip/takecheck"
$msiRoot = "$admin/obs-studio/plugins/takecheck"
foreach ($folder in $zipRoot, $msiRoot) {
    $payload = Get-ChildItem -LiteralPath $folder -File -Recurse | ForEach-Object {
        [IO.Path]::GetRelativePath($folder,$_.FullName).Replace('\','/')
    }
    if (Compare-Object $payload $expected) { throw "Unexpected plugin files in $folder" }
}
foreach ($item in $expected) {
    if ((Get-FileHash -LiteralPath "$zipRoot/$item").Hash -ne (Get-FileHash -LiteralPath "$msiRoot/$item").Hash) {
        throw "MSI payload differs from ZIP at $item"
    }
}
$metadata = Get-Content -LiteralPath "$zipRoot/data/manifest.json" -Raw | ConvertFrom-Json
foreach($file in 'takecheck.dll','takecheck-probe.exe') {
    $version = (Get-Item -LiteralPath "$zipRoot/bin/64bit/$file").VersionInfo.ProductVersion
    if ($version -ne $metadata.version -or !(Split-Path $msi -Leaf).Contains("-$version-")) {
        throw "Inconsistent version in $file"
    }
}
Write-Output "PASS $version payloads match across all six files."
