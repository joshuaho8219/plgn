<#
.SYNOPSIS
    Installs Multistream Sync into OBS Studio 33's plugin folder.

.DESCRIPTION
    Copies the "multistream-sync" folder from the portable ZIP to
        %ProgramData%\obs-studio\plugins\multistream-sync\
    which is the location OBS Studio 32/33 loads third-party plugins from
    (multistream-sync.dll directly inside it, resources in .\data).

    What this script does NOT do: it does not change OBS settings, edit the
    registry, create services or scheduled tasks, download anything, or touch
    Aitum Multistream.

    Requires an elevated PowerShell (ProgramData\obs-studio\plugins is
    writable by administrators only). Close OBS first.

.PARAMETER Zip
    Path to multistream-sync-<version>-windows-x64.zip.

.PARAMETER Sha256
    Optional expected SHA-256 of the ZIP (from SHA256SUMS.txt). If given, the
    installation is aborted when it does not match.

.EXAMPLE
    .\scripts\install-windows.ps1 -Zip .\multistream-sync-1.0.0-windows-x64.zip -Sha256 <hash>
#>
[CmdletBinding(SupportsShouldProcess = $true)]
param(
    [Parameter(Mandatory = $true)] [string] $Zip,
    [string] $Sha256
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 3.0
$PluginName = 'multistream-sync'

$principal = New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    throw 'Please run this script from an elevated PowerShell ("Run as administrator").'
}
if (Get-Process -Name obs64 -ErrorAction SilentlyContinue) {
    throw 'OBS Studio is running. Close it and run the script again.'
}

$Zip = (Resolve-Path $Zip).Path
if ($Sha256) {
    $actual = (Get-FileHash -Algorithm SHA256 -Path $Zip).Hash
    if ($actual -ine $Sha256.Trim()) {
        throw "SHA-256 mismatch. Expected $Sha256, got $($actual.ToLowerInvariant()). Not installing."
    }
    Write-Host 'SHA-256 verified.'
}

$staging = Join-Path ([IO.Path]::GetTempPath()) ("$PluginName-" + [Guid]::NewGuid().ToString('N'))
try {
    Expand-Archive -Path $Zip -DestinationPath $staging
    $source = Join-Path $staging $PluginName
    if (-not (Test-Path (Join-Path $source "$PluginName.dll"))) {
        throw "The ZIP does not contain $PluginName\$PluginName.dll."
    }

    $pluginsRoot = Join-Path $env:ProgramData 'obs-studio\plugins'
    $target = Join-Path $pluginsRoot $PluginName
    if ($PSCmdlet.ShouldProcess($target, 'Install Multistream Sync')) {
        New-Item -ItemType Directory -Force -Path $pluginsRoot | Out-Null
        if (Test-Path $target) { Remove-Item -Recurse -Force $target }
        Copy-Item -Recurse -Path $source -Destination $target
        Write-Host "Installed to $target"
    }

    $legacy = Join-Path $pluginsRoot "$PluginName\bin"
    if (Test-Path $legacy) {
        Write-Warning "A legacy layout folder exists at $legacy. It is not used by this version and can be removed."
    }
}
finally {
    if (Test-Path $staging) { Remove-Item -Recurse -Force $staging }
}

Write-Host 'Start OBS, then open Docks -> Multistream Sync to choose outputs.'
