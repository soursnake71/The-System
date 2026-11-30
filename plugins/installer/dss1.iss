; Omega DSS-1 installer for Windows (Inno Setup 6). Built by .github/workflows/dss1-release.yml:
;   iscc /DBuildDir=<folder with Omega DSS-1.vst3 and Omega DSS-1.exe> /DPresets=<dss1\presets> /DAppVer=1.0.0 dss1.iss
; No ROMs are in it: the plugin and app ask for the owner's ROM zip (IC12 IC15 IC18 IC19) once, in SETUP.
#ifndef AppVer
  #define AppVer "1.0.0"
#endif
[Setup]
AppId={{6576FEC4-3308-4267-8D5C-53CC0A0A9C02}
AppName=Omega DSS-1
AppVersion={#AppVer}
AppPublisher=The Omega System
DefaultDirName={autopf}\Omega DSS-1
DefaultGroupName=Omega DSS-1
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
OutputBaseFilename=Omega-DSS1-Setup-Windows
OutputDir=.
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
UninstallDisplayName=Omega DSS-1
DisableProgramGroupPage=yes

[Types]
Name: "full"; Description: "VST3 plugin, standalone app and the presets disk"
Name: "custom"; Description: "Choose"; Flags: iscustom

[Components]
Name: "vst3"; Description: "VST3 plugin: Omega DSS-1"; Types: full custom
Name: "app"; Description: "Omega DSS-1 standalone app"; Types: full
Name: "disks"; Description: "Presets disk (OMEGA.img / OMEGA.hfe) in Documents\Omega DSS-1"; Types: full

[Tasks]
Name: "desktopicon"; Description: "Desktop shortcut for the standalone app"; Components: app

[Files]
Source: "{#BuildDir}\Omega DSS-1.vst3\*"; DestDir: "{commoncf64}\VST3\Omega DSS-1.vst3"; Flags: recursesubdirs createallsubdirs ignoreversion; Components: vst3
Source: "{#BuildDir}\Omega DSS-1.exe"; DestDir: "{app}"; Flags: ignoreversion; Components: app
Source: "{#Presets}\OMEGA.img"; DestDir: "{userdocs}\Omega DSS-1"; Flags: ignoreversion; Components: disks
Source: "{#Presets}\OMEGA.hfe"; DestDir: "{userdocs}\Omega DSS-1"; Flags: ignoreversion; Components: disks

[Icons]
Name: "{group}\Omega DSS-1"; Filename: "{app}\Omega DSS-1.exe"; Components: app
Name: "{group}\Presets disk folder"; Filename: "{userdocs}\Omega DSS-1"; Components: disks
Name: "{group}\Uninstall Omega DSS-1"; Filename: "{uninstallexe}"
Name: "{autodesktop}\Omega DSS-1"; Filename: "{app}\Omega DSS-1.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\Omega DSS-1.exe"; Description: "Open Omega DSS-1"; Flags: nowait postinstall skipifsilent; Components: app
