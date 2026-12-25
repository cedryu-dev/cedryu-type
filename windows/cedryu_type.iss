; Copyright 2026 Cedryu Type Contributors
; SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AppVersion
  #define AppVersion "0.5.0"
#endif

[Setup]
AppId={{07FBBE66-F8C5-49DD-9A5D-744E9DE2456D}
AppName=Cedryu Type
AppVersion={#AppVersion}
AppPublisher=Cedryu Type Contributors
AppPublisherURL=https://github.com/cedryu-dev/cedryu-type
AppSupportURL=https://github.com/cedryu-dev/cedryu-type/issues
AppUpdatesURL=https://github.com/cedryu-dev/cedryu-type/releases
DefaultDirName={autopf}\CedryuType
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
CloseApplications=no
RestartApplications=no
OutputDir=installer-out
OutputBaseFilename=cedryu-type-setup-x64
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
UninstallDisplayName=Cedryu Type

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
#ifdef HasZhTw
Name: "chinesetraditional"; MessagesFile: "compiler:Languages\ChineseTraditional.isl"
#endif

[Files]
Source: "dist\cedryu_core.dll"; DestDir: "{app}"; Flags: ignoreversion restartreplace uninsrestartdelete
Source: "dist\chewing-msvc.dll"; DestDir: "{app}"; Flags: ignoreversion restartreplace uninsrestartdelete
Source: "dist\chewing_data\*"; DestDir: "{app}\chewing_data"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "dist\cedryu_tsf.dll"; DestDir: "{app}"; Flags: ignoreversion regserver 64bit restartreplace uninsrestartdelete
Source: "dist\register_tsf.ps1"; DestDir: "{app}"; Flags: ignoreversion skipifsourcedoesntexist
Source: "dist\LICENSE.txt"; DestDir: "{app}"; Flags: ignoreversion skipifsourcedoesntexist
