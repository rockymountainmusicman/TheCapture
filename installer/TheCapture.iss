; Inno Setup script, built by the CI workflow (see .github/workflows/build.yml)
[Setup]
AppId={{5C2E8B17-3F94-4D61-A0B8-7E19C46D2F53}
AppName=TheCapture
AppVersion=0.1.2
AppPublisher=uFx
DefaultDirName={autopf}\TheCapture
DisableProgramGroupPage=yes
SourceDir=..
OutputDir=installer\Output
OutputBaseFilename=TheCapture-Setup
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
PrivilegesRequired=admin

[Types]
Name: "full"; Description: "Full installation"
Name: "custom"; Description: "Custom installation"; Flags: iscustom

[Components]
Name: "vst3"; Description: "VST3 plugin"; Types: full custom; Flags: fixed
Name: "standalone"; Description: "Standalone application"; Types: full

[Files]
Source: "dist\VST3\TheCapture.vst3\*"; DestDir: "{commoncf64}\VST3\TheCapture.vst3"; Flags: recursesubdirs createallsubdirs ignoreversion; Components: vst3
Source: "dist\Standalone\TheCapture.exe"; DestDir: "{app}"; Flags: ignoreversion skipifsourcedoesntexist; Components: standalone

[Icons]
Name: "{autoprograms}\TheCapture"; Filename: "{app}\TheCapture.exe"; Components: standalone
