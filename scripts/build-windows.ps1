<#
.SYNOPSIS
    Builds Multistream Sync for Windows x64 and produces the portable ZIP and
    SHA-256 checksums in .\release.

.DESCRIPTION
    Uses the CMake presets from the official obs-plugintemplate. On the first
    configure, CMake downloads the pinned, hash-verified build dependencies
    listed in buildspec.json (OBS Studio 33.0.3 sources, obs-deps and Qt6
    from github.com/obsproject) into .deps. Nothing is installed system-wide
    and OBS is not touched.

    Requirements:
      - Windows 10/11 x64
      - Visual Studio 2022 with "Desktop development with C++" and the
        Windows 10/11 SDK 10.0.22621 or newer
      - CMake 3.28 or newer on PATH (Visual Studio's bundled CMake works from
        a "Developer PowerShell for VS 2022")
      - Git (optional)

.PARAMETER Configuration
    RelWithDebInfo (default), Release or Debug.

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File .\scripts\build-windows.ps1
#>
[CmdletBinding()]
param(
    [ValidateSet('RelWithDebInfo', 'Release', 'Debug')]
    [string] $Configuration = 'RelWithDebInfo'
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 3.0

$ProjectRoot = Resolve-Path (Join-Path $PSScriptRoot '..')
Push-Location $ProjectRoot
try {
    if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) {
        throw 'cmake was not found on PATH. Install CMake 3.28+ or use "Developer PowerShell for VS 2022".'
    }

    $spec = Get-Content -Raw -Path buildspec.json | ConvertFrom-Json
    $name = $spec.name
    $version = $spec.version
    $installDir = Join-Path $ProjectRoot "release\$Configuration"
    $zipPath = Join-Path $ProjectRoot "release\$name-$version-windows-x64.zip"

    Write-Host "==> Configuring $name $version ($Configuration)"
    cmake --preset windows-x64
    if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed.' }

    Write-Host '==> Building'
    cmake --build --preset windows-x64 --config $Configuration --parallel
    if ($LASTEXITCODE -ne 0) { throw 'Build failed.' }

    Write-Host '==> Installing into release folder'
    if (Test-Path $installDir) { Remove-Item -Recurse -Force $installDir }
    cmake --install build_x64 --prefix $installDir --config $Configuration
    if ($LASTEXITCODE -ne 0) { throw 'Install step failed.' }

    $dll = Join-Path $installDir "$name\$name.dll"
    if (-not (Test-Path $dll)) { throw "Expected $dll was not produced." }

    Write-Host '==> Creating portable ZIP'
    if (Test-Path $zipPath) { Remove-Item -Force $zipPath }
    Compress-Archive -Path (Join-Path $installDir $name) -DestinationPath $zipPath -CompressionLevel Optimal

    Write-Host '==> SHA-256 checksums'
    $sums = foreach ($f in @($dll, $zipPath)) {
        $h = (Get-FileHash -Algorithm SHA256 -Path $f).Hash.ToLowerInvariant()
        "$h  $(Split-Path -Leaf $f)"
    }
    $sumsPath = Join-Path $ProjectRoot 'release\SHA256SUMS.txt'
    $sums | Set-Content -Encoding ascii -Path $sumsPath
    $sums | ForEach-Object { Write-Host "    $_" }

    Write-Host ''
    Write-Host "Done. Portable ZIP: $zipPath"
    Write-Host "Install with:       .\scripts\install-windows.ps1 -Zip `"$zipPath`""
}
finally {
    Pop-Location
}
