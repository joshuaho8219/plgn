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
VersionInfoVersion={#AppVersion}
VersionInfoDescription=Multistream Sync for OBS Studio Setup

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Messages]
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

[Code]
function IsObsRunning(): Boolean;
var
  Locator, Service, Procs: Variant;
begin
  Result := False;
  try
    Locator := CreateOleObject('WbemScripting.SWbemLocator');
    Service := Locator.ConnectServer('.', 'root\CIMV2');
    Procs := Service.ExecQuery('SELECT ProcessId FROM Win32_Process WHERE Name = ''obs64.exe''');
    Result := Procs.Count > 0;
  except
    { If WMI is unavailable, do not block: files are replaced on next OBS start anyway. }
    Result := False;
  end;
end;

function WaitForObsClosed(const Action: String): Boolean;
begin
  Result := True;
  while IsObsRunning() do
  begin
    if SuppressibleMsgBox('OBS Studio is running. Please close OBS, then click OK to ' + Action + '.' + #13#10#13#10 +
                          'Click Cancel to exit.', mbInformation, MB_OKCANCEL, IDCANCEL) = IDCANCEL then
    begin
      Result := False;
      Exit;
    end;
  end;
end;

function InitializeSetup(): Boolean;
begin
  Result := WaitForObsClosed('continue installing');
end;

function InitializeUninstall(): Boolean;
begin
  Result := WaitForObsClosed('continue removing Multistream Sync');
end;
