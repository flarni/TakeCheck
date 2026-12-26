# Windows x64, PowerShell 7.4+. Use an isolated directory for all build dependencies.
[CmdletBinding()]
param([string]$Sdk = "$PSScriptRoot/../.sdk",[switch]$WithInstaller,[switch]$WithOBS33)
$ErrorActionPreference = 'Stop'
New-Item $Sdk -ItemType Directory -Force | Out-Null
$Sdk = (Resolve-Path $Sdk).Path
function Expand-Verified([string]$Name,[string]$Url,[string]$Sha256) {
    $archive = "$Sdk/$Name.zip"
    if (!(Test-Path $archive)) {
        curl.exe --fail --silent --show-error --location --retry 3 $Url -o "$archive.part"
        if ($LASTEXITCODE) { throw "Failed to fetch $Name" }
        Move-Item -LiteralPath "$archive.part" -Destination $archive
    }
    if ((Get-FileHash $archive -Algorithm SHA256).Hash -ne $Sha256) { throw "Invalid checksum for $Name" }
    $folder = "$Sdk/$Name"
    if (!(Test-Path "$folder/.verified-$Sha256")) {
        New-Item $folder -ItemType Directory -Force | Out-Null
        tar.exe -xf $archive -C $folder
        if ($LASTEXITCODE) { throw "Failed to extract $Name" }
        New-Item "$folder/.verified-$Sha256" -ItemType File -Force | Out-Null
    }
    Write-Output "Verified $Name"
}

$revision = 'ba2f32bdf791005443988a4955e963663e16b1ed'
if (!(Test-Path "$Sdk/obs-source/.git")) {
    git clone --quiet --depth 1 --branch 32.2.2 https://github.com/obsproject/obs-studio.git "$Sdk/obs-source"
    if ($LASTEXITCODE) { throw 'Failed to fetch OBS Studio headers' }
}
if ((git -C "$Sdk/obs-source" rev-parse HEAD) -ne $revision) { throw 'Unexpected OBS source revision' }
$deps = 'https://github.com/obsproject/obs-deps/releases/download/2026-07-15'
$obs = 'https://github.com/obsproject/obs-studio/releases/download'
Expand-Verified 'deps' "$deps/windows-deps-2026-07-15-x64.zip" '6F90E9598FA10CFF5AD23CDCFAE49B87868C07BF896B02CD464582B4CE2F2BA9'
Expand-Verified 'qt' "$deps/windows-deps-qt6-2026-07-15-x64.zip" '7C7F985711D80467BDC1795B6592275A27D5B0E5A2C7A61DB1F2C1D08D6A5579'
Expand-Verified 'obs32.2.2' "$obs/32.2.2/OBS-Studio-32.2.2-Windows-x64.zip" '4D6E40E3AB155F56B30DE517380566A206D74B63CDF5AD49AA596924768F97E1'
if ($WithInstaller) {
    Expand-Verified 'wix' 'https://github.com/wixtoolset/wix3/releases/download/wix3141rtm/wix314-binaries.zip' '6AC824E1642D6F7277D0ED7EA09411A508F6116BA6FAE0AA5F2C7DAA2FF43D31'
}
if ($WithOBS33) {
    Expand-Verified 'obs33.0.3' "$obs/33.0.3/OBS-Studio-33.0.3-Windows-x64.zip" '18A68C325ADBDA6F6082D5281021A8D1E35A6432842800618E8690B71925C107'
}
