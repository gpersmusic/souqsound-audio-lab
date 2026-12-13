; SouqSound Plugins installer for Windows (Inno Setup 6).
; Built by the Plugins workflow: ISCC /DAppVersion=<v> /DDist=<folder with the .vst3> /DOut=<folder>
; The user picks the plugins and the VST3 folder (default: C:\Program Files\Common Files\VST3).

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef Dist
  #define Dist "..\..\..\dist"
#endif
#ifndef Out
  #define Out "..\..\..\pkg"
#endif

[Setup]
AppId={{6B1C9E2A-5D47-4F0B-9C3E-50F1A7D2B8C4}
AppName=SouqSound Plugins
AppVersion={#AppVersion}
AppPublisher=SouqSound
AppPublisherURL=https://souqsoundlab.com
DefaultDirName={commoncf64}\VST3
DirExistsWarning=no
DisableDirPage=no
DisableProgramGroupPage=yes
UsePreviousAppDir=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=dialog
OutputDir={#Out}
OutputBaseFilename=SouqSound-Plugins-Windows
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
UninstallDisplayName=SouqSound Plugins
UninstallFilesDir={autopf}\SouqSound\Uninstall
InfoAfterFile=after-install.txt

[Languages]
Name: "fr"; MessagesFile: "compiler:Languages\French.isl"
Name: "en"; MessagesFile: "compiler:Default.isl"

[CustomMessages]
fr.DirLabel=Dossier VST3 de ton DAW (celui que ton logiciel analyse) :
en.DirLabel=VST3 folder of your DAW (the one it scans):
fr.FullInstallation=Installation complète (les 4 plugins)
en.FullInstallation=Full installation (all 4 plugins)
fr.CustomInstallation=Installation personnalisée
en.CustomInstallation=Custom installation

[Types]
Name: "full"; Description: "{cm:FullInstallation}"
Name: "custom"; Description: "{cm:CustomInstallation}"; Flags: iscustom

[Components]
Name: "master"; Description: "SouqSound Master"; Types: full
Name: "mixdoctor"; Description: "SouqSound Mix Doctor"; Types: full
Name: "room"; Description: "SouqSound Room"; Types: full
Name: "vocalstyles"; Description: "SouqSound Vocal Styles"; Types: full
Name: "keys"; Description: "SouqSound Keys (instrument)"; Types: full
Name: "beats"; Description: "SouqSound Beats (instrument)"; Types: full
Name: "strings"; Description: "SouqSound Strings (instrument)"; Types: full
Name: "chop"; Description: "SouqSound Chop (instrument)"; Types: full
Name: "synth"; Description: "SouqSound Synth (instrument)"; Types: full
Name: "pads"; Description: "SouqSound Pads (instrument)"; Types: full

[Files]
Source: "{#Dist}\SouqSound Master.vst3\*"; DestDir: "{app}\SouqSound Master.vst3"; Components: master; Flags: recursesubdirs createallsubdirs ignoreversion
Source: "{#Dist}\SouqSound Mix Doctor.vst3\*"; DestDir: "{app}\SouqSound Mix Doctor.vst3"; Components: mixdoctor; Flags: recursesubdirs createallsubdirs ignoreversion
Source: "{#Dist}\SouqSound Room.vst3\*"; DestDir: "{app}\SouqSound Room.vst3"; Components: room; Flags: recursesubdirs createallsubdirs ignoreversion
Source: "{#Dist}\SouqSound Vocal Styles.vst3\*"; DestDir: "{app}\SouqSound Vocal Styles.vst3"; Components: vocalstyles; Flags: recursesubdirs createallsubdirs ignoreversion
Source: "{#Dist}\SouqSound Keys.vst3\*"; DestDir: "{app}\SouqSound Keys.vst3"; Components: keys; Flags: recursesubdirs createallsubdirs ignoreversion
Source: "{#Dist}\SouqSound Beats.vst3\*"; DestDir: "{app}\SouqSound Beats.vst3"; Components: beats; Flags: recursesubdirs createallsubdirs ignoreversion
Source: "{#Dist}\SouqSound Strings.vst3\*"; DestDir: "{app}\SouqSound Strings.vst3"; Components: strings; Flags: recursesubdirs createallsubdirs ignoreversion
Source: "{#Dist}\SouqSound Chop.vst3\*"; DestDir: "{app}\SouqSound Chop.vst3"; Components: chop; Flags: recursesubdirs createallsubdirs ignoreversion
Source: "{#Dist}\SouqSound Synth.vst3\*"; DestDir: "{app}\SouqSound Synth.vst3"; Components: synth; Flags: recursesubdirs createallsubdirs ignoreversion
Source: "{#Dist}\SouqSound Pads.vst3\*"; DestDir: "{app}\SouqSound Pads.vst3"; Components: pads; Flags: recursesubdirs createallsubdirs ignoreversion

[Code]
procedure InitializeWizard;
begin
  WizardForm.SelectDirLabel.Caption := CustomMessage('DirLabel');
end;
