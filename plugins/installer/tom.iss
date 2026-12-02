; Omega TOM installer for Windows (Inno Setup 6). Built by .github/workflows/tom-release.yml:
;   iscc /DBuildDir=<folder with Omega TOM.vst3 and Omega TOM.exe> /DAppVer=1.0.0 tom.iss
; No sounds are installed: the TOM plays only the cartridges and samples you import.
#ifndef AppVer
  #define AppVer "1.0.0"
#endif
[Setup]
AppId={{E423F41C-53A0-48A6-9E0B-F5CBAC38A041}
AppName=Omega TOM
AppVersion={#AppVer}
AppPublisher=The Omega System
DefaultDirName={autopf}\Omega TOM
DefaultGroupName=Omega TOM
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
OutputBaseFilename=Omega-TOM-Setup-Windows
OutputDir=.
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
UninstallDisplayName=Omega TOM
DisableProgramGroupPage=yes

[Types]
Name: "full"; Description: "VST3 plugin and the standalone app"
Name: "custom"; Description: "Choose"; Flags: iscustom

[Components]
Name: "vst3"; Description: "Omega TOM VST3 instrument (into Common Files\VST3)"; Types: full custom
Name: "app"; Description: "Omega TOM standalone app"; Types: full

[Tasks]
Name: "desktopicon"; Description: "Desktop shortcut for the standalone app"; Components: app

[Files]
Source: "{#BuildDir}\Omega TOM.vst3\*"; DestDir: "{commoncf64}\VST3\Omega TOM.vst3"; Flags: recursesubdirs createallsubdirs ignoreversion; Components: vst3
Source: "{#BuildDir}\Omega TOM.exe"; DestDir: "{app}"; Flags: ignoreversion; Components: app

[Icons]
Name: "{group}\Omega TOM"; Filename: "{app}\Omega TOM.exe"; Components: app
Name: "{group}\Uninstall Omega TOM"; Filename: "{uninstallexe}"
Name: "{autodesktop}\Omega TOM"; Filename: "{app}\Omega TOM.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\Omega TOM.exe"; Description: "Open Omega TOM"; Flags: nowait postinstall skipifsilent; Components: app
