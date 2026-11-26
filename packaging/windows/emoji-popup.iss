; Per-user installer: no admin rights needed. Build: iscc /DAppVersion=1.0.0 /DSourceDir=<deployed folder> emoji-popup.iss
#ifndef AppVersion
  #define AppVersion "1.0.0"
#endif
#ifndef SourceDir
  #define SourceDir "..\..\dist\windows"
#endif

[Setup]
AppId={{0631DA0B-EEA5-4153-ADBF-EA21F72D38F1}
AppName=Emoji Popup
AppVersion={#AppVersion}
AppPublisher=Samarth Nayyar
AppPublisherURL=https://github.com/samarthdesigns/emoji-popup
DefaultDirName={localappdata}\Programs\Emoji Popup
DefaultGroupName=Emoji Popup
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
OutputBaseFilename=EmojiPopup-{#AppVersion}-windows-setup
OutputDir=..\..\dist
SetupIconFile=..\emoji-popup.ico
UninstallDisplayIcon={app}\EmojiPopup.exe
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
CloseApplications=force

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: recursesubdirs ignoreversion

[Icons]
Name: "{userprograms}\Emoji Popup"; Filename: "{app}\EmojiPopup.exe"; Parameters: "--settings"

[Registry]
; The app adds itself to "start at login"; remove that entry on uninstall.
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: none; ValueName: "EmojiPopup"; Flags: uninsdeletevalue

[Run]
Filename: "{app}\EmojiPopup.exe"; Description: "Start Emoji Popup"; Flags: nowait postinstall

[UninstallRun]
Filename: "{sys}\taskkill.exe"; Parameters: "/im EmojiPopup.exe /f"; Flags: runhidden; RunOnceId: "StopApp"
