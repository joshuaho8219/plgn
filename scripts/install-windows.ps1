<#
.SYNOPSIS
    Installs Multistream Sync into OBS Studio's plugin folder (OBS 32/33).

.DESCRIPTION
    Copies the "multistream-sync" folder from the portable ZIP to
        %ProgramData%\obs-studio\plugins\multistream-sync\
    which is the location OBS Studio 32/33 loads third-party plugins from
    (multistream-sync.dll directly inside it, resources in .\data).

    Easiest use: put this script and multistream-sync-<version>-windows-x64.zip
    in the same folder (for example Downloads), right-click the script and
    choose "Run with PowerShell". It asks for administrator rights (the
    plugin folder is writable by administrators only) and keeps the window
    open at the end so you can read the result.

    What this script does NOT do: it does not change OBS settings, edit the
    registry, create services or scheduled tasks, download anything, or touch
    Aitum Multistream. Close OBS first.

.PARAMETER Zip
    Path to multistream-sync-<version>-windows-x64.zip. Optional: if omitted,
    the newest matching ZIP next to this script, in the current folder or in
    your Downloads folder is used.

.PARAMETER Sha256
    Optional expected SHA-256 of the ZIP (from SHA256SUMS.txt or the release
    page). If given, the installation is aborted when it does not match.

.PARAMETER NoPause
    Do not wait for Enter before the window closes.

.EXAMPLE
    .\install-windows.ps1
.EXAMPLE
    .\install-windows.ps1 -Zip .\multistream-sync-<version>-windows-x64.zip -Sha256 <hash>
#>
[CmdletBinding(SupportsShouldProcess = $true)]
param(
    [string] $Zip,
    [string] $Sha256,
    [switch] $NoPause
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 3.0
$PluginName = 'multistream-sync'

function Wait-ForEnter {
    if (-not $NoPause) {
        Write-Host ''
        [void](Read-Host 'Press Enter to close this window')
    }
}

function Find-PluginZip {
    $folders = @()
    if ($PSScriptRoot) { $folders += $PSScriptRoot }
    $folders += (Get-Location).Path
    if ($env:USERPROFILE) { $folders += (Join-Path $env:USERPROFILE 'Downloads') }
    foreach ($folder in ($folders | Select-Object -Unique)) {
        if (-not (Test-Path -LiteralPath $folder)) { continue }
        $found = Get-ChildItem -LiteralPath $folder -Filter "$PluginName-*-windows-x64.zip" -File -ErrorAction SilentlyContinue |
            Where-Object { $_.Name -notlike '*-pdb.zip' } |
            Sort-Object LastWriteTime -Descending |
            Select-Object -First 1
        if ($found) { return $found.FullName }
    }
    return $null
}

try {
    # Resolve the ZIP before elevating: the elevated window starts in another folder.
    if ($Zip) {
        $Zip = (Resolve-Path -LiteralPath $Zip).Path
    } else {
        $Zip = Find-PluginZip
        if (-not $Zip) {
            throw "Could not find $PluginName-<version>-windows-x64.zip. Put it in the same folder as this script (or in Downloads), or pass -Zip <path>."
        }
    }
    Write-Host "Using $Zip"

    $principal = New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
    if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
        Write-Host 'Administrator rights are needed to write to C:\ProgramData\obs-studio\plugins.'
        Write-Host 'Windows will now ask for permission...'
        $argList = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`"", '-Zip', "`"$Zip`"")
        if ($Sha256) { $argList += @('-Sha256', $Sha256.Trim()) }
        try {
            Start-Process -FilePath 'powershell.exe' -Verb RunAs -ArgumentList $argList | Out-Null
            Write-Host 'The installation continues in the new administrator window.'
        } catch {
            throw 'Administrator permission was not granted, so nothing was installed.'
        }
        return
    }

    if (Get-Process -Name obs64 -ErrorAction SilentlyContinue) {
        throw 'OBS Studio is running. Close OBS and run this script again.'
    }

    if ($Sha256) {
        $actual = (Get-FileHash -Algorithm SHA256 -LiteralPath $Zip).Hash
        if ($actual -ine $Sha256.Trim()) {
            throw "SHA-256 mismatch. Expected $Sha256, got $($actual.ToLowerInvariant()). Not installing."
        }
        Write-Host 'SHA-256 verified.'
    }

    $staging = Join-Path ([IO.Path]::GetTempPath()) ("$PluginName-" + [Guid]::NewGuid().ToString('N'))
    try {
        Expand-Archive -LiteralPath $Zip -DestinationPath $staging
        $source = Join-Path $staging $PluginName
        if (-not (Test-Path -LiteralPath (Join-Path $source "$PluginName.dll"))) {
            throw "The ZIP does not contain $PluginName\$PluginName.dll. Use the $PluginName-<version>-windows-x64.zip file from the release page."
        }

        $pluginsRoot = Join-Path $env:ProgramData 'obs-studio\plugins'
        $target = Join-Path $pluginsRoot $PluginName
        if ($PSCmdlet.ShouldProcess($target, 'Install Multistream Sync')) {
            New-Item -ItemType Directory -Force -Path $pluginsRoot | Out-Null
            if (Test-Path -LiteralPath $target) { Remove-Item -LiteralPath $target -Recurse -Force }
            Copy-Item -LiteralPath $source -Destination $target -Recurse
            Write-Host ''
            Write-Host "Installed to $target" -ForegroundColor Green
        }
    } finally {
        if (Test-Path -LiteralPath $staging) { Remove-Item -LiteralPath $staging -Recurse -Force }
    }

    Write-Host 'Start OBS, then open Docks -> Multistream Sync to choose outputs.'
} catch {
    Write-Host ''
    Write-Host "Installation failed: $($_.Exception.Message)" -ForegroundColor Red
    Wait-ForEnter
    exit 1
}

Wait-ForEnter
