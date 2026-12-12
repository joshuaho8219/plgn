; Multistream Sync - Windows installer (Inno Setup 6)
; SPDX-License-Identifier: GPL-2.0-or-later
;
; Built by CI (.github/workflows/build.yaml) or locally with:
;   ISCC.exe /DAppVersion=1.0.1 /DSourceDir=<release\RelWithDebInfo\multistream-sync>
;            /DOutputDir=<release> /DRepoRoot=<repo> installer\multistream-sync.iss
;
; What it does: copies multistream-sync.dll and its data folder to
;   %ProgramData%\obs-studio\plugins\multistream-sync\
; (the OBS Studio 32/33 plugin location), and registers an uninstaller under
; Windows Settings > Apps. That uninstall entry is the only registry change.
; No shortcuts, services, scheduled tasks, downloads or OBS/Aitum changes.

#ifndef AppVersion
  #error AppVersion must be defined (/DAppVersion=x.y.z)
#endif
#ifndef SourceDir
  #error SourceDir must be defined (folder containing multistream-sync.dll)
#endif
#ifndef OutputDir
  #define OutputDir "."
#endif
#ifndef RepoRoot
  #define RepoRoot ".."
#endif

#define PluginName "multistream-sync"

[Setup]
; Fixed AppId: upgrades replace the previous version in place.
AppId={{8E3B6C2A-5F1D-4C7E-9A3B-2D6F1E8C4B71}
AppName=Multistream Sync for OBS Studio
AppVersion={#AppVersion}
AppVerName=Multistream Sync {#AppVersion}
AppPublisher=Multistream Sync contributors
AppPublisherURL=https://github.com/joshuaho8219/plgn
AppSupportURL=https://github.com/joshuaho8219/plgn/issues
AppUpdatesURL=https://github.com/joshuaho8219/plgn/releases
DefaultDirName={commonappdata}\obs-studio\plugins\{#PluginName}
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableWelcomePage=yes
CreateUninstallRegKey=yes
UninstallDisplayName=Multistream Sync for OBS Studio
UninstallFilesDir={app}\uninstall
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
OutputDir={#OutputDir}
OutputBaseFilename={#PluginName}-{#AppVersion}-windows-x64-setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
SetupLogging=no
CloseApplications=no
RestartApplications=no
; OBS Studio creates this named mutex while it runs (frontend/utility/
; platform-windows.cpp, CheckIfAlreadyRunning). Inno Setup's built-in check
; asks the user to close OBS before installing or uninstalling. No process
; enumeration or scripting is used.
AppMutex=OBSStudioCore
VersionInfoVersion={#AppVersion}
VersionInfoCompany=Multistream Sync contributors
VersionInfoDescription=Multistream Sync for OBS Studio Setup
VersionInfoProductName=Multistream Sync for OBS Studio
VersionInfoProductVersion={#AppVersion}
VersionInfoCopyright=Copyright (C) 2026 Multistream Sync contributors. GPL-2.0-or-later.

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Messages]
SetupAppRunningError=OBS Studio is running.%n%nPlease close OBS, then click OK to continue, or Cancel to exit.
UninstallAppRunningError=OBS Studio is running.%n%nPlease close OBS, then click OK to continue, or Cancel to exit.
ReadyLabel1=Setup will install Multistream Sync, a plugin for OBS Studio 32 or newer that starts and stops Aitum Multistream outputs together with OBS's Start/Stop Streaming.
FinishedHeadingLabel=Multistream Sync is installed
FinishedLabelNoIcons=Start OBS Studio, then open Docks > Multistream Sync to choose which Aitum Multistream outputs follow your main stream.%n%nTo remove it later, use Windows Settings > Apps > Installed apps > Multistream Sync for OBS Studio.

[InstallDelete]
; Remove files of an older version (or a manual install) before copying.
Type: filesandordirs; Name: "{app}\data"
Type: files; Name: "{app}\{#PluginName}.dll"

[Files]
Source: "{#SourceDir}\{#PluginName}.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceDir}\data\*"; DestDir: "{app}\data"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#RepoRoot}\LICENSE"; DestDir: "{app}"; DestName: "LICENSE.txt"; Flags: ignoreversion

[UninstallDelete]
Type: dirifempty; Name: "{app}\data\locale"
Type: dirifempty; Name: "{app}\data"
Type: dirifempty; Name: "{app}"
