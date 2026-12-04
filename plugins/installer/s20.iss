; The S20 installer for Windows (Inno Setup 6). Built by .github/workflows/s20-release.yml:
;   iscc /DBuildDir=<folder with "The S20.vst3" and "The S20.exe"> /DAppVer=1.0.0 s20.iss
; (not Ver or Src: Ver is the preprocessor's own version number and overriding it breaks its built-ins)
#ifndef AppVer
  #define AppVer "1.0.0"
#endif
[Setup]
AppId={{FF7D5747-059D-4493-9C33-67F87F0F6677}
AppName=The S20
AppVersion={#AppVer}
AppPublisher=The Omega System
DefaultDirName={autopf}\The S20
DefaultGroupName=The S20
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
OutputBaseFilename=The-S20-Setup-Windows
OutputDir=.
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
UninstallDisplayName=The S20
DisableProgramGroupPage=yes

[Types]
Name: "full"; Description: "Plugin and the standalone app"
Name: "custom"; Description: "Choose"; Flags: iscustom

[Components]
Name: "vst3"; Description: "The S20 VST3 instrument"; Types: full custom
Name: "app"; Description: "The S20 standalone app"; Types: full

[Tasks]
Name: "desktopicon"; Description: "Desktop shortcut for the standalone app"; Components: app

[Files]
Source: "{#BuildDir}\The S20.vst3\*"; DestDir: "{commoncf64}\VST3\The S20.vst3"; Flags: recursesubdirs createallsubdirs ignoreversion; Components: vst3
Source: "{#BuildDir}\The S20.exe"; DestDir: "{app}"; Flags: ignoreversion; Components: app

[Icons]
Name: "{group}\The S20"; Filename: "{app}\The S20.exe"; Components: app
Name: "{group}\Uninstall The S20"; Filename: "{uninstallexe}"
Name: "{autodesktop}\The S20"; Filename: "{app}\The S20.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\The S20.exe"; Description: "Open The S20"; Flags: nowait postinstall skipifsilent; Components: app
