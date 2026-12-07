; Sequential Tom installer for Windows (Inno Setup 6). Built by .github/workflows/tom-release.yml:
;   iscc /DBuildDir=<folder with Sequential Tom.vst3 and Sequential Tom.exe> /DAppVer=1.0.0 tom.iss
; No sounds are installed: the TOM plays only the cartridges and samples you import.
#ifndef AppVer
  #define AppVer "1.0.0"
#endif
[Setup]
AppId={{E423F41C-53A0-48A6-9E0B-F5CBAC38A041}
AppName=Sequential Tom
AppVersion={#AppVer}
AppPublisher=The Omega System
DefaultDirName={autopf}\Sequential Tom
DefaultGroupName=Sequential Tom
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
OutputBaseFilename=Sequential-Tom-Setup-Windows
OutputDir=.
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
UninstallDisplayName=Sequential Tom
DisableProgramGroupPage=yes

[Types]
Name: "full"; Description: "VST3 plugin and the standalone app"
Name: "custom"; Description: "Choose"; Flags: iscustom

[Components]
Name: "vst3"; Description: "Sequential Tom VST3 instrument (into Common Files\VST3)"; Types: full custom
Name: "app"; Description: "Sequential Tom standalone app"; Types: full

[Tasks]
Name: "desktopicon"; Description: "Desktop shortcut for the standalone app"; Components: app

[Files]
Source: "{#BuildDir}\Sequential Tom.vst3\*"; DestDir: "{commoncf64}\VST3\Sequential Tom.vst3"; Flags: recursesubdirs createallsubdirs ignoreversion; Components: vst3
Source: "{#BuildDir}\Sequential Tom.exe"; DestDir: "{app}"; Flags: ignoreversion; Components: app

[InstallDelete]
; the plugin was called Omega TOM before: remove the old copy so the DAW doesn't list it twice
Type: filesandordirs; Name: "{commoncf64}\VST3\Omega TOM.vst3"
Type: files; Name: "{app}\Omega TOM.exe"
Type: filesandordirs; Name: "{autoprograms}\Omega TOM"
Type: files; Name: "{autodesktop}\Omega TOM.lnk"

[Icons]
Name: "{group}\Sequential Tom"; Filename: "{app}\Sequential Tom.exe"; Components: app
Name: "{group}\Uninstall Sequential Tom"; Filename: "{uninstallexe}"
Name: "{autodesktop}\Sequential Tom"; Filename: "{app}\Sequential Tom.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\Sequential Tom.exe"; Description: "Open Sequential Tom"; Flags: nowait postinstall skipifsilent; Components: app
