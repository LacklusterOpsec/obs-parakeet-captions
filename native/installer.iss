; Parakeet Captions Inno Setup installer script.
; Build with native\build-installer.ps1, which passes AppVersion and Variant.
;
; This installer only writes beneath the OBS installation directory ({app}):
;   {app}\obs-plugins\64bit\obs-parakeet-captions.dll
;   {app}\data\obs-plugins\obs-parakeet-captions\...
;   {app}\obs-parakeet-captions\... (licences and notices)
;
; User data under %APPDATA%\obs-studio\plugin_config\obs-parakeet-captions
; (models, speakers.json, settings) is never touched by install or uninstall.

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef Variant
  #define Variant "cuda13.5"
#endif

[Setup]
AppId={{7E4B0F52-3C9A-4D6B-B1E8-5A2C9D7F6E41}
AppName=Parakeet Captions
AppVersion={#AppVersion}
AppVerName=Parakeet Captions {#AppVersion} ({#Variant})
AppPublisher=LacklusterOpsec
AppPublisherURL=https://github.com/LacklusterOpsec/obs-parakeet-captions
AppSupportURL=https://github.com/LacklusterOpsec/obs-parakeet-captions/issues
AppUpdatesURL=https://github.com/LacklusterOpsec/obs-parakeet-captions/releases
VersionInfoVersion={#AppVersion}
VersionInfoProductName=Parakeet Captions
VersionInfoProductVersion={#AppVersion}
VersionInfoDescription=Parakeet Captions {#AppVersion} Setup ({#Variant})
VersionInfoCompany=LacklusterOpsec
DefaultDirName={code:GetOBSDir}
UsePreviousAppDir=no
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableWelcomePage=no
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=commandline
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
OutputDir=..\dist\installers
OutputBaseFilename=obs-parakeet-captions-{#AppVersion}-{#Variant}-setup
Compression=lzma2/max
SolidCompression=yes
LZMAUseSeparateProcess=yes
WizardStyle=modern
CloseApplications=yes
CloseApplicationsFilter=*.exe,*.dll
RestartApplications=no
SetupLogging=yes
UninstallDisplayIcon={app}\bin\64bit\obs64.exe
LicenseFile=..\LICENSE

[InstallDelete]
; Remove this plugin's previous installed payload so switching runtime variants
; cannot leave stale backend DLLs behind. Never touches %APPDATA%.
Type: filesandordirs; Name: "{app}\data\obs-plugins\obs-parakeet-captions"
Type: filesandordirs; Name: "{app}\obs-parakeet-captions"

[Files]
Source: "..\dist\obs-parakeet-captions-{#Variant}\obs-parakeet-captions\obs-plugins\64bit\obs-parakeet-captions.dll"; DestDir: "{app}\obs-plugins\64bit"; Flags: ignoreversion
Source: "..\dist\obs-parakeet-captions-{#Variant}\obs-parakeet-captions\data\obs-plugins\obs-parakeet-captions\*"; DestDir: "{app}\data\obs-plugins\obs-parakeet-captions"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "..\dist\obs-parakeet-captions-{#Variant}\obs-parakeet-captions\LICENSE"; DestDir: "{app}\obs-parakeet-captions"; Flags: ignoreversion
Source: "..\dist\obs-parakeet-captions-{#Variant}\obs-parakeet-captions\THIRD_PARTY_NOTICES.md"; DestDir: "{app}\obs-parakeet-captions"; Flags: ignoreversion
Source: "..\dist\obs-parakeet-captions-{#Variant}\obs-parakeet-captions\licenses\*"; DestDir: "{app}\obs-parakeet-captions\licenses"; Flags: ignoreversion recursesubdirs createallsubdirs

[UninstallDelete]
; Only remove this plugin's installed payload under the OBS directory. User
; models, speakers.json and saved settings in %APPDATA% are preserved.
Type: filesandordirs; Name: "{app}\data\obs-plugins\obs-parakeet-captions"
Type: filesandordirs; Name: "{app}\obs-parakeet-captions"

[Code]
function IsOBSRunning: Boolean;
var
  ResultCode: Integer;
begin
  Result := False;
  if Exec(ExpandConstant('{cmd}'), '/C tasklist /FI "IMAGENAME eq obs64.exe" /NH | find /I "obs64.exe" >NUL', '', SW_HIDE, ewWaitUntilTerminated, ResultCode) then
    Result := (ResultCode = 0);
end;

function GetOBSDir(Param: string): string;
var
  Dir, Icon: string;
  P: Integer;
begin
  Dir := '';
  if RegQueryStringValue(HKLM, 'SOFTWARE\OBS Studio', '', Dir) and
     FileExists(AddBackslash(Dir) + 'bin\64bit\obs64.exe') then
  begin
    Result := Dir;
    Exit;
  end;

  Dir := '';
  if RegQueryStringValue(HKLM, 'SOFTWARE\WOW6432Node\OBS Studio', '', Dir) and
     FileExists(AddBackslash(Dir) + 'bin\64bit\obs64.exe') then
  begin
    Result := Dir;
    Exit;
  end;

  Icon := '';
  if not RegQueryStringValue(HKLM, 'SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\OBS Studio', 'DisplayIcon', Icon) then
    RegQueryStringValue(HKLM, 'SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall\OBS Studio', 'DisplayIcon', Icon);
  if Icon <> '' then
  begin
    if Copy(Icon, 1, 1) = '"' then
      Delete(Icon, 1, 1);
    P := Pos(',', Icon);
    if P > 0 then
      Icon := Copy(Icon, 1, P - 1);
    if Copy(Icon, 1, 1) = '"' then
      Delete(Icon, 1, 1);
    P := Pos('\bin\64bit\obs64.exe', Icon);
    if P > 0 then
    begin
      Dir := Copy(Icon, 1, P - 1);
      if FileExists(AddBackslash(Dir) + 'bin\64bit\obs64.exe') then
      begin
        Result := Dir;
        Exit;
      end;
    end;
  end;

  Result := ExpandConstant('{autopf}\obs-studio');
end;

function InitializeSetup: Boolean;
begin
  Result := True;
  if IsOBSRunning then
  begin
    SuppressibleMsgBox('OBS Studio is running.' + #13#10#13#10 +
      'Close OBS Studio, then run this installer again. The installer will not close OBS for you.',
      mbError, MB_OK, IDOK);
    Result := False;
  end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  ObsDir: string;
begin
  Result := '';
  ObsDir := WizardDirValue;
  if not FileExists(AddBackslash(ObsDir) + 'bin\64bit\obs64.exe') then
  begin
    Result := 'OBS Studio was not found in:' + #13#10 + ObsDir + #13#10#13#10 +
      'Install OBS Studio first, or pass the correct OBS folder with /DIR="...".';
    Exit;
  end;
  if IsOBSRunning then
  begin
    Result := 'OBS Studio is running. Close OBS Studio and run this installer again.';
    Exit;
  end;
end;
