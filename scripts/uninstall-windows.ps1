<#
.SYNOPSIS
    Removes Multistream Sync from OBS Studio.

.DESCRIPTION
    Deletes %ProgramData%\obs-studio\plugins\multistream-sync. With
    -RemoveSettings it also deletes the plugin's own preferences in
    %APPDATA%\obs-studio\plugin_config\multistream-sync.

    OBS Studio, its profiles and Aitum Multistream (including its outputs and
    stream keys) are not touched. Asks for administrator rights if needed and
    keeps the window open at the end. Close OBS first.

.PARAMETER RemoveSettings
    Also delete the plugin's saved preferences.

.PARAMETER NoPause
    Do not wait for Enter before the window closes.

.EXAMPLE
    .\uninstall-windows.ps1 -RemoveSettings
#>
[CmdletBinding(SupportsShouldProcess = $true)]
param(
    [switch] $RemoveSettings,
    [switch] $NoPause,
    # Internal: the user's own settings folder, passed on when elevating so
    # the right profile's settings are removed.
    [string] $SettingsRoot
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

try {
    if (-not $SettingsRoot) { $SettingsRoot = $env:APPDATA }

    $principal = New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
    if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
        Write-Host 'Administrator rights are needed to remove files from C:\ProgramData\obs-studio\plugins.'
        Write-Host 'Windows will now ask for permission...'
        $argList = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`"", '-SettingsRoot', "`"$SettingsRoot`"")
        if ($RemoveSettings) { $argList += '-RemoveSettings' }
        try {
            Start-Process -FilePath 'powershell.exe' -Verb RunAs -ArgumentList $argList | Out-Null
            Write-Host 'Removal continues in the new administrator window.'
        } catch {
            throw 'Administrator permission was not granted, so nothing was removed.'
        }
        return
    }

    if (Get-Process -Name obs64 -ErrorAction SilentlyContinue) {
        throw 'OBS Studio is running. Close OBS and run this script again.'
    }

    $target = Join-Path $env:ProgramData "obs-studio\plugins\$PluginName"
    if (Test-Path -LiteralPath $target) {
        if ($PSCmdlet.ShouldProcess($target, 'Remove plugin folder')) {
            Remove-Item -LiteralPath $target -Recurse -Force
            Write-Host "Removed $target" -ForegroundColor Green
        }
    } else {
        Write-Host "Not installed at $target"
    }

    if ($RemoveSettings) {
        $settings = Join-Path $SettingsRoot "obs-studio\plugin_config\$PluginName"
        if (Test-Path -LiteralPath $settings) {
            if ($PSCmdlet.ShouldProcess($settings, 'Remove plugin settings')) {
                Remove-Item -LiteralPath $settings -Recurse -Force
                Write-Host "Removed $settings" -ForegroundColor Green
            }
        }
    }

    Write-Host 'Done. OBS Studio and Aitum Multistream are unchanged.'
} catch {
    Write-Host ''
    Write-Host "Removal failed: $($_.Exception.Message)" -ForegroundColor Red
    Wait-ForEnter
    exit 1
}

Wait-ForEnter
