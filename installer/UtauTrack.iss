; iscc /DAppVersion=1.0.0 /DBundleDir=... /DEngineDir=... installer\UtauTrack.iss
; For this user only, so no administrator is needed. REAPER looks in this VST3 folder by itself.
#define AppName "UTAU Track"
[Setup]
AppId={{8D1E6C37-52B4-4D0F-9A63-1C7F0B5E92A4}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=SFTune
VersionInfoVersion={#AppVersion}
DefaultDirName={localappdata}\UtauTrack
DisableProgramGroupPage=yes
DisableDirPage=yes
OutputDir=..\dist
OutputBaseFilename=UtauTrack-Setup
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=lowest
; The DAW stays open: files in use are moved aside (below), and the engine has a folder for each version.
CloseApplications=no
RestartApplications=no
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
UninstallDisplayName={#AppName}

[Languages]
Name: "japanese"; MessagesFile: "compiler:Languages\Japanese.isl"
Name: "english";  MessagesFile: "compiler:Default.isl"

[Files]
Source: "{#EngineDir}\*"; DestDir: "{app}\engine\{#AppVersion}"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#BundleDir}\{#AppName}.vst3\*"; DestDir: "{localappdata}\Programs\Common\VST3\{#AppName}.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs

[UninstallDelete]
Type: filesandordirs; Name: "{localappdata}\Programs\Common\VST3\{#AppName}.vst3"
Type: filesandordirs; Name: "{localappdata}\UtauTrack\data\Cache"
Type: filesandordirs; Name: "{localappdata}\UTAU Track\cores"

[Code]
function MakeWay(FileName: String): Boolean;
begin
  Result := not FileExists(FileName) or DeleteFile(FileName)
            or RenameFile(FileName, FileName + '.old-' + GetDateTimeString('yyyymmddhhnnss', #0, #0));
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Dir: String;
  FindRec: TFindRec;
  Done: Boolean;
begin
  Result := '';
  Dir := ExpandConstant('{localappdata}') + '\Programs\Common\VST3\UTAU Track.vst3\Contents\x86_64-win';
  if FindFirst(Dir + '\*.old-*', FindRec) then
  try
    repeat DeleteFile(Dir + '\' + FindRec.Name); until not FindNext(FindRec);
  finally
    FindClose(FindRec);
  end;
  Done := MakeWay(Dir + '\UTAU Track.vst3');
  if FindFirst(Dir + '\core-*.dll', FindRec) then
  try
    repeat Done := MakeWay(Dir + '\' + FindRec.Name) and Done; until not FindNext(FindRec);
  finally
    FindClose(FindRec);
  end;
  if not Done then Result := 'UTAU Track is in use and could not be replaced. Please close the DAW and try again.';
end;
