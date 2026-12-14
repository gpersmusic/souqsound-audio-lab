; SouqSound Studio installer for Windows (Inno Setup 6).
; Built by the Studio workflow: ISCC /DAppVersion=<v> /DApp=<SouqSoundStudio.exe> /DOut=<folder>

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef App
  #define App "..\..\build\SouqSoundStudio_artefacts\Release\SouqSound Studio.exe"
#endif
#ifndef Out
  #define Out "..\..\..\pkg"
#endif

[Setup]
AppId={{3F8A2C71-9B4E-4D6A-8E15-7C2B90D4A6E3}
AppName=SouqSound Studio
AppVersion={#AppVersion}
AppPublisher=SouqSound
AppPublisherURL=https://souqsoundlab.com
DefaultDirName={autopf}\SouqSound Studio
DefaultGroupName=SouqSound Studio
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=dialog
OutputDir={#Out}
OutputBaseFilename=SouqSound-Studio-Windows
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
UninstallDisplayName=SouqSound Studio
UninstallDisplayIcon={app}\SouqSound Studio.exe
ChangesAssociations=yes

[Languages]
Name: "fr"; MessagesFile: "compiler:Languages\French.isl"
Name: "en"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "{#App}"; DestDir: "{app}"; DestName: "SouqSound Studio.exe"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\SouqSound Studio"; Filename: "{app}\SouqSound Studio.exe"
Name: "{autodesktop}\SouqSound Studio"; Filename: "{app}\SouqSound Studio.exe"; Tasks: desktopicon

[Registry]
; double-click a .souqsong to open it in SouqSound Studio
Root: HKA; Subkey: "Software\Classes\.souqsong"; ValueType: string; ValueName: ""; ValueData: "SouqSoundStudio.Song"; Flags: uninsdeletevalue
Root: HKA; Subkey: "Software\Classes\SouqSoundStudio.Song"; ValueType: string; ValueName: ""; ValueData: "SouqSound Studio song"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\SouqSoundStudio.Song\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\SouqSound Studio.exe,0"
Root: HKA; Subkey: "Software\Classes\SouqSoundStudio.Song\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\SouqSound Studio.exe"" ""%1"""

[Run]
Filename: "{app}\SouqSound Studio.exe"; Description: "{cm:LaunchProgram,SouqSound Studio}"; Flags: nowait postinstall skipifsilent
