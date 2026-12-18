; Gaaju for Windows: the installer (Inno Setup 6).
;
; Built by CMake, which passes the defines below:
;   cmake --build build-win --config Release --target installer
;
; Puts Gaaju.ofx.bundle in C:\Program Files\Common Files\OFX\Plugins, where DaVinci Resolve looks for
; OpenFX plugins, replacing any earlier version, and registers an uninstaller in Settings > Apps.

#ifndef AppVersion
  #error Pass /DAppVersion=<x.y.z>
#endif
#ifndef BundleDir
  #error Pass /DBundleDir=<path to the built Gaaju.ofx.bundle>
#endif
#ifndef SourceRoot
  #error Pass /DSourceRoot=<repository root>
#endif
#ifndef OutputDir
  #define OutputDir "."
#endif
#ifndef OutputName
  #define OutputName "Gaaju-" + AppVersion + "-windows-x64"
#endif

[Setup]
; Never change AppId: Windows uses it to recognise an upgrade of the same app.
AppId={{6D3B7F02-9C4E-4B8A-A1F5-2E7C0D9B4A61}
AppName=Gaaju
AppVersion={#AppVersion}
AppVerName=Gaaju {#AppVersion}
AppPublisher=Gaaju
AppPublisherURL=https://gaaju.ssaisreenivas.in
AppSupportURL=https://github.com/Sreenivas1323/gaaju/issues
AppUpdatesURL=https://github.com/Sreenivas1323/gaaju/releases
VersionInfoVersion={#AppVersion}
VersionInfoDescription=Gaaju installer: lens emulation for DaVinci Resolve

; The bundle's place is fixed by the OpenFX standard, so there is nothing to choose.
DefaultDirName={commoncf64}\OFX\Plugins\Gaaju.ofx.bundle
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableReadyPage=yes
UsePreviousAppDir=no
; Keep the uninstaller out of the bundle, which Resolve scans for plugins
UninstallFilesDir={commonpf64}\Gaaju
UninstallDisplayName=Gaaju {#AppVersion} (DaVinci Resolve plugin)

PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0

LicenseFile={#SourceRoot}\LICENSE
WizardStyle=modern
SetupLogging=yes
CloseApplications=no

OutputDir={#OutputDir}
OutputBaseFilename={#OutputName}
Compression=lzma2/max
SolidCompression=yes

[InstallDelete]
; Start from an empty bundle, so no file from an earlier version lingers
Type: filesandordirs; Name: "{app}"

[Files]
Source: "{#BundleDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[UninstallDelete]
Type: filesandordirs; Name: "{app}"

[Messages]
FinishedLabelNoIcons=Gaaju is installed.%n%nOpen DaVinci Resolve. Gaaju is in the Effects library, under OpenFX.
FinishedLabel=Gaaju is installed.%n%nOpen DaVinci Resolve. Gaaju is in the Effects library, under OpenFX.

[Code]
// Resolve holds the plugin open while it runs, so the files could not be replaced or removed.
function ResolveIsRunning(): Boolean;
var
  Locator, Service, Found: Variant;
begin
  Result := False;
  try
    Locator := CreateOleObject('WbemScripting.SWbemLocator');
    Service := Locator.ConnectServer('.', 'root\CIMV2');
    Found := Service.ExecQuery('SELECT ProcessId FROM Win32_Process WHERE Name = ''Resolve.exe''');
    Result := Found.Count > 0;
  except
    Result := False;   // WMI unavailable: let the file copy report any locked file instead
  end;
end;

function ResolveClosed(const Action: String): Boolean;
begin
  Result := True;
  while ResolveIsRunning() do
    if SuppressibleMsgBox('DaVinci Resolve is open. Close it, then choose Retry to ' + Action + ' Gaaju.',
                          mbInformation, MB_RETRYCANCEL, IDCANCEL) = IDCANCEL then
    begin
      Result := False;
      Exit;
    end;
end;

function InitializeSetup(): Boolean;
begin
  Result := ResolveClosed('install');
end;

function InitializeUninstall(): Boolean;
begin
  Result := ResolveClosed('remove');
end;
