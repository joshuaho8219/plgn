<#
.SYNOPSIS
    Removes Multistream Sync from OBS Studio.

.DESCRIPTION
    Deletes %ProgramData%\obs-studio\plugins\multistream-sync. With
    -RemoveSettings it also deletes the plugin's own preferences in
    %APPDATA%\obs-studio\plugin_config\multistream-sync.

    OBS Studio, its profiles and Aitum Multistream (including its outputs and
    stream keys) are not touched. Requires an elevated PowerShell. Close OBS
    first.

.EXAMPLE
    .\scripts\uninstall-windows.ps1 -RemoveSettings
#>
[CmdletBinding(SupportsShouldProcess = $true)]
param(
    [switch] $RemoveSettings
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

$target = Join-Path $env:ProgramData "obs-studio\plugins\$PluginName"
if (Test-Path $target) {
    if ($PSCmdlet.ShouldProcess($target, 'Remove plugin folder')) {
        Remove-Item -Recurse -Force $target
        Write-Host "Removed $target"
    }
} else {
    Write-Host "Not installed at $target"
}

if ($RemoveSettings) {
    $settings = Join-Path $env:APPDATA "obs-studio\plugin_config\$PluginName"
    if (Test-Path $settings) {
        if ($PSCmdlet.ShouldProcess($settings, 'Remove plugin settings')) {
            Remove-Item -Recurse -Force $settings
            Write-Host "Removed $settings"
        }
    }
}

Write-Host 'Done. OBS Studio and Aitum Multistream are unchanged.'
