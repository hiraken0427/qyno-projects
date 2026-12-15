#ifndef Version
  #error Version is required
#endif
#ifndef Assets
  #error Assets is required
#endif
#define Exe Assets + "\qyc-windows-x64.exe"
#define Vsix "QYNO-" + Version + ".vsix"
#define AppKey "Software\QYNO\Setup"
[Setup]
#if Ver >= 0x07000000
SetupArchitecture=x64
#endif
AppId={{7ED11514-C8D4-40F0-8E28-FE538AB686A8}
AppName=QYNO
AppVersion={#Version}
AppPublisher=hiraken0427
DefaultDirName={userappdata}\qyc
DisableDirPage=no
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
MinVersion=10.0
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
AllowNetworkDrive=no
ChangesEnvironment=yes
ChangesAssociations=yes
UsePreviousTasks=yes
SetupMutex=QYNOSetup-7ED11514-C8D4-40F0-8E28-FE538AB686A8
UninstallDisplayName=QYNO
LicenseFile={#Assets}\LICENSE
OutputBaseFilename=QYNO-{#Version}-x64-setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "ja"; MessagesFile: "compiler:Languages\Japanese.isl"

[CustomMessages]
en.Path=Add the installation folder to my PATH
ja.Path=インストール先をユーザーの PATH に追加する
en.Link=Open .qy files in Visual Studio Code (keep existing defaults)
ja.Link=.qy ファイルを Visual Studio Code に関連付ける（設定済みの既定アプリを維持）
en.Extension=Install the QYNO extension for Visual Studio Code
ja.Extension=Visual Studio Code に QYNO 拡張機能を追加する
en.Terminal=Create a QYNO Terminal shortcut on the desktop
ja.Terminal=デスクトップに QYNO Terminal のショートカットを作成する
en.Conflict=Choose an empty local folder for QYNO. Check for pending updates and close other installers.
ja.Conflict=空のローカルフォルダーを指定してください。更新や別のセットアップが進行中の場合は完了を待ってください。
en.Unverified=The installed files could not be verified.
ja.Unverified=インストールしたファイルを確認できませんでした。
en.PathFailed=PATH was not changed. Add this folder manually if needed.
ja.PathFailed=PATH は変更していません。必要に応じて次のフォルダーを手動で追加してください。
en.CodeFailed=Install the VSIX manually from the QYNO release.
ja.CodeFailed=リリースの VSIX を使って拡張機能を手動で追加してください。
en.NoCode=Visual Studio Code was not found. File association and extension installation will be skipped.
ja.NoCode=Visual Studio Code が見つからないため、関連付けと拡張機能の追加を省略します。
en.History=Remove the saved QYNO update and rollback history? Keeping it reserves this folder.
ja.History=更新と復旧の履歴も削除しますか。残す場合は同じフォルダーへの新規導入はできません。
en.Repair=Keep the installed compiler. Use qyc --update to update it.
ja.Repair=導入済みの本体を維持します。更新には qyc --update を使用してください。
en.Exists=Another qyc.exe is already on PATH
ja.Exists=別の qyc.exe が既に PATH にあります
en.First=Put this folder first in my user PATH
ja.First=ユーザーの PATH の先頭に追加する

[Tasks]
Name: "addtopath"; Description: "{cm:Path}"
Name: "addtopath\first"; Description: "{cm:First}"; Flags: unchecked; Check: HasConflict
Name: "associate"; Description: "{cm:Link}"; Check: HasCode
Name: "vscode"; Description: "{cm:Extension}"; Check: HasCode
Name: "desktop"; Description: "{cm:Terminal}"; Flags: unchecked

[Files]
Source: "{#Exe}"; DestDir: "{app}"; DestName: "qyc.exe"; Flags: onlyifdoesntexist uninsneveruninstall; Check: Fresh
Source: "{#Assets}\manifest.json"; DestDir: "{app}"; Flags: onlyifdoesntexist uninsneveruninstall; Check: Fresh
Source: "{#Assets}\manifest.sig"; DestDir: "{app}"; Flags: onlyifdoesntexist uninsneveruninstall; Check: Fresh
Source: "{#Assets}\LICENSE"; DestDir: "{app}"; Flags: onlyifdoesntexist uninsneveruninstall; Check: Fresh
Source: "{#Assets}\libsodium-LICENSE"; DestDir: "{app}"; Flags: onlyifdoesntexist uninsneveruninstall; Check: Fresh; AfterInstall: VerifyCompiler
Source: "{#Assets}\{#Vsix}"; DestDir: "{tmp}"; Flags: deleteafterinstall; Tasks: vscode; Check: HasCode
Source: "terminal.cmd"; DestDir: "{app}"; Tasks: desktop; Flags: onlyifdoesntexist uninsneveruninstall

[Icons]
Name: "{userdesktop}\QYNO Terminal"; Filename: "{cmd}"; Parameters: "/D /K """"{app}\terminal.cmd"""""; WorkingDir: "{%USERPROFILE}"; Tasks: desktop; Check: NewShortcut

[Code]
const
  Ledger = '{#AppKey}';
  Classes = 'Software\Classes\';
  ProgId = 'QYNO.Source';
  OpenWith = 'Software\Classes\.qy\OpenWithProgids';
  CompilerHash = '{#GetSHA256OfFile(Exe)}';
  ExtensionHash = '{#GetSHA256OfFile(Assets + "\" + Vsix)}';
var
  Editor, OtherCompiler, Warnings: String;
  Repair, Purge, Started, Finished: Boolean;
  Lock: THandle;

function Attributes(Path: String): LongWord;
  external 'GetFileAttributesW@kernel32.dll stdcall';
function DriveKind(Path: String): LongWord;
  external 'GetDriveTypeW@kernel32.dll stdcall';
function OpenLock(Name: String; Access, Share, Security, Mode, Attr, Template: LongWord): THandle;
  external 'CreateFileW@kernel32.dll stdcall';
function CloseLock(H: THandle): Boolean;
  external 'CloseHandle@kernel32.dll stdcall';
function ExpandEnv(S, Dest: String; Size: LongWord): LongWord;
  external 'ExpandEnvironmentStringsW@kernel32.dll stdcall';
function EnvType(Root: HKEY; Key, Name: String; Flags: LongWord; var Kind: LongWord; Data, Size: LongWord): LongWord;
  external 'RegGetValueW@advapi32.dll stdcall';
function SetEnv(Name, Value: String): Boolean;
  external 'SetEnvironmentVariableW@kernel32.dll stdcall';

function App: String;
begin
  Result := ExpandConstant('{app}');
end;

function Saved(Name: String): String;
begin
  if not RegQueryStringValue(HKCU, Ledger, Name, Result) then Result := '';
end;

function Normal(S: String): String;
var
  Expanded: String;
  N: LongWord;
begin
  S := RemoveQuotes(Trim(S));
  N := ExpandEnv(S, '', 0);
  if (N > 0) and (N <= 32767) then begin
    SetLength(Expanded, N);
    if ExpandEnv(S, Expanded, N) = N then S := Copy(Expanded, 1, N-1);
  end;
  StringChangeEx(S, '/', '\', True);
  Result := Lowercase(RemoveBackslashUnlessRoot(S));
end;

function ReadPath(var S: String; var Kind: LongWord): Boolean;
begin
  S := '';
  Kind := 0;
  Result := not RegValueExists(HKCU, 'Environment', 'Path');
  if Result then exit;
  Result := (EnvType(HKCU, 'Environment', 'Path', $10000006, Kind, 0, 0) = 0)
    and ((Kind = 1) or (Kind = 2)) and RegQueryStringValue(HKCU, 'Environment', 'Path', S);
end;

function ChangePath(Adding: Boolean): Boolean;
var
  Old, Current, NewValue, Item, Owned: String;
  Kind, CheckKind: LongWord;
  I, Start, Found, First, Last, Attempts: Integer;
begin
  Result := False;
  Owned := Saved('Path');
  if not Adding and (Owned <> App) then begin Result := True; exit; end;
  for Attempts := 1 to 3 do begin
    if not ReadPath(Old, Kind) then exit;
    Found := 0;
    Start := 1;
    for I := 1 to Length(Old)+1 do begin
      if (I > Length(Old)) or (Old[I] = ';') then begin
        Item := Copy(Old, Start, I-Start);
        if Normal(Item) = Normal(App) then begin
          Found := Found+1;
          First := Start;
          Last := I;
        end;
        Start := I+1;
      end;
    end;
    if Adding then begin
      if Found > 0 then begin Result := True; exit; end;
      if (Old = '') and (Kind = 0) then NewValue := App
      else if WizardIsTaskSelected('addtopath\first') then NewValue := App+';'+Old
      else NewValue := Old+';'+App;
      if Length(NewValue) >= 32767 then exit;
    end else begin
      if (Found <> 1) or (Copy(Old,First,Last-First) <> Owned) then begin Result := True; exit; end;
      NewValue := Old;
      if First > 1 then First := First-1 else if Last <= Length(Old) then Last := Last+1;
      Delete(NewValue,First,Last-First);
    end;
    if not ReadPath(Current, CheckKind) then exit;
    if (Current = Old) and (CheckKind = Kind) then begin
      if not Adding and (NewValue = '') and (Saved('CreatedPath') = 'yes') then
        Result := RegDeleteValue(HKCU,'Environment','Path')
      else if Kind = 1 then Result := RegWriteStringValue(HKCU,'Environment','Path',NewValue)
      else Result := RegWriteExpandStringValue(HKCU,'Environment','Path',NewValue);
      if Result and Adding then begin
        RegWriteStringValue(HKCU,Ledger,'Path',App);
        if Kind = 0 then RegWriteStringValue(HKCU,Ledger,'CreatedPath','yes');
      end;
      exit;
    end;
  end;
end;

function HasCode: Boolean;
begin
  Result := Editor <> '';
end;

function HasConflict: Boolean;
begin
  Result := OtherCompiler <> '';
end;

function NewShortcut: Boolean;
begin
  Result := not FileExists(ExpandConstant('{userdesktop}\QYNO Terminal.lnk'));
end;

function Fresh: Boolean;
begin
  Result := not Repair;
end;

procedure DetectCode(Path: String);
begin
  Path := RemoveQuotes(Path);
  if (Editor = '') and (CompareText(ExtractFileName(Path),'Code.exe') = 0) and
     (Copy(Path,2,2) = ':\') and FileExists(Path) then Editor := Path;
end;

procedure InitializeWizard;
var
  Path: String;
begin
  Path := 'Software\Microsoft\Windows\CurrentVersion\App Paths\Code.exe';
  DetectCode(ExpandConstant('{reg:HKCU\'+Path+',|}'));
  DetectCode(ExpandConstant('{reg:HKLM\'+Path+',|}'));
  DetectCode(ExpandConstant('{localappdata}\Programs\Microsoft VS Code\Code.exe'));
  DetectCode(ExpandConstant('{commonpf}\Microsoft VS Code\Code.exe'));
  OtherCompiler := FileSearch('qyc.exe',GetEnv('PATH'));
end;

function UpdateReadyMemo(Space, NL, UserInfo, Dir, Kind, Components, GroupName, Tasks: String): String;
begin
  Result := Dir+NL+NL+Tasks+NL;
  if HasCode then Result := Result+NL+Editor else Result := Result+NL+CustomMessage('NoCode');
  if HasConflict then Result := Result+NL+CustomMessage('Exists')+': '+OtherCompiler;
  if Normal(Saved('Folder')) = Normal(App) then Result := Result+NL+CustomMessage('Repair');
end;

function IsLink(Path: String): Boolean;
var Attr: LongWord;
begin
  Attr := Attributes(Path);
  Result := (Attr <> $FFFFFFFF) and ((Attr and $400) <> 0);
end;

function SafeFolder: Boolean;
var P, Parent: String;
begin
  P := App;
  Result := False;
  if (Length(P) < 4) or (Copy(P,2,2) <> ':\') or (DriveKind(Copy(P,1,3)) <> 3)
     or (Pos(';',P) > 0) or (Pos('%',P) > 0) or (Pos('"',P) > 0) then exit;
  while Length(P) > 3 do begin
    if IsLink(P) then exit;
    Parent := ExtractFileDir(P);
    if Parent = P then exit;
    P := Parent;
  end;
  Result := True;
end;

function EmptyFolder: Boolean;
var F: TFindRec;
begin
  Result := True;
  if FindFirst(App+'\*',F) then try
    repeat
      if (F.Name <> '.') and (F.Name <> '..') then begin Result := False; exit; end;
    until not FindNext(F);
  finally
    FindClose(F);
  end;
end;

function AcquireLock: Boolean;
var State: String;
begin
  State := App+'\.qyc-update';
  Result := False;
  if not SafeFolder or IsLink(State) or IsLink(State+'\lock') or not ForceDirectories(State) then exit;
  if Lock = 0 then begin
    Lock := OpenLock(State+'\lock',$C0000000,0,0,4,$00200080,0);
    if Lock = THandle(-1) then Lock := 0;
  end;
  { The updater passes this exclusive handle to its child. A completed update
    may leave an inactive replace.exe in the state directory. }
  Result := (Lock <> 0) and not FileExists(State+'\pending');
end;

procedure ReleaseLock;
begin
  if Lock <> 0 then begin CloseLock(Lock); Lock := 0; end;
end;

function KnownCompiler: Boolean;
var
  Hash: String;
  Proof: AnsiString;
begin
  Result := False;
  if IsLink(App+'\qyc.exe') or not FileExists(App+'\qyc.exe') then exit;
  Hash := Lowercase(GetSHA256OfFile(App+'\qyc.exe'));
  Result := (Hash = Saved('Hash'));
  if not Result and not IsLink(App+'\.qyc-update\installed') and
    LoadStringFromFile(App+'\.qyc-update\installed',Proof) then
    Result := Pos('"sha256":"'+Hash+'"',String(Copy(Proof,65,65536))) > 0;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := CustomMessage('Conflict');
  Repair := Saved('Folder') <> '';
  if Repair then begin
    if Normal(Saved('Folder')) <> Normal(App) then exit;
  end else if not SafeFolder or not EmptyFolder then exit;
  if not AcquireLock then exit;
  Started := True;
  if Repair and not KnownCompiler then exit;
  Result := '';
end;

procedure VerifyCompiler;
var
  OutText: TExecOutput;
  Status: Integer;
  Size: Int64;
begin
  if (CompareText(GetSHA256OfFile(App+'\qyc.exe'),CompilerHash) <> 0)
     or not FileSize64(App+'\qyc.exe',Size) or (Size <> {#FileSize(Exe)})
     or (CompareText(GetSHA256OfFile(App+'\manifest.json'),'{#GetSHA256OfFile(Assets + "\manifest.json")}') <> 0)
     or (CompareText(GetSHA256OfFile(App+'\manifest.sig'),'{#GetSHA256OfFile(Assets + "\manifest.sig")}') <> 0)
     or not ExecAndCaptureOutput(App+'\qyc.exe','--version',App,SW_HIDE,ewWaitUntilTerminated,Status,OutText)
     or (Status <> 0) or OutText.Error or (GetArrayLength(OutText.StdOut) < 1)
     or (OutText.StdOut[0] <> 'QYNO version {#Version} (PROTOTYPE)') then
    RaiseException(CustomMessage('Unverified'));
end;

procedure Associate;
var Cmd, Existing: String;
begin
  Cmd := '"'+Editor+'" "%1"';
  if RegKeyExists(HKCU,Classes+ProgId) then exit;
  if not RegWriteStringValue(HKCU,Classes+ProgId+'\shell\open\command','',Cmd) then exit;
  RegWriteStringValue(HKCU,Classes+ProgId,'','QYNO');
  RegWriteStringValue(HKCU,Classes+ProgId+'\DefaultIcon','','"'+Editor+'",0');
  RegWriteStringValue(HKCU,Ledger,'Command',Cmd);
  if not RegValueExists(HKCU,OpenWith,ProgId) and RegWriteStringValue(HKCU,OpenWith,ProgId,'') then
    RegWriteStringValue(HKCU,Ledger,'OpenWith','yes');
  if not RegKeyExists(HKCU,'Software\Microsoft\Windows\CurrentVersion\Explorer\FileExts\.qy\UserChoice')
    and not RegValueExists(HKCU,Classes+'.qy','')
    and not RegValueExists(HKLM,Classes+'.qy','')
    and not RegQueryStringValue(HKCR,'.qy','',Existing)
    and RegWriteStringValue(HKCU,Classes+'.qy','',ProgId) then
    RegWriteStringValue(HKCU,Ledger,'Default','yes');
end;

procedure RemoveAssociation;
var Cmd, Value: String;
begin
  Cmd := Saved('Command');
  if (Cmd = '') or not RegQueryStringValue(HKCU,Classes+ProgId+'\shell\open\command','',Value) or (Value <> Cmd) then exit;
  if (Saved('Default') = 'yes') and RegQueryStringValue(HKCU,Classes+'.qy','',Value) and (Value = ProgId) then
    RegDeleteValue(HKCU,Classes+'.qy','');
  if (Saved('OpenWith') = 'yes') and RegQueryStringValue(HKCU,OpenWith,ProgId,Value) and (Value = '') then
    RegDeleteValue(HKCU,OpenWith,ProgId);
  RegDeleteValue(HKCU,Classes+ProgId+'\shell\open\command','');
  RegDeleteKeyIfEmpty(HKCU,Classes+ProgId+'\shell\open\command');
  RegDeleteKeyIfEmpty(HKCU,Classes+ProgId+'\shell\open');
  RegDeleteKeyIfEmpty(HKCU,Classes+ProgId+'\shell');
  if RegQueryStringValue(HKCU,Classes+ProgId+'\DefaultIcon','',Value) and
    (Value = Copy(Cmd,1,Length(Cmd)-5)+',0') then RegDeleteValue(HKCU,Classes+ProgId+'\DefaultIcon','');
  RegDeleteKeyIfEmpty(HKCU,Classes+ProgId+'\DefaultIcon');
  if RegQueryStringValue(HKCU,Classes+ProgId,'',Value) and (Value = 'QYNO') then RegDeleteValue(HKCU,Classes+ProgId,'');
  RegDeleteKeyIfEmpty(HKCU,Classes+ProgId);
  RegDeleteKeyIfEmpty(HKCU,OpenWith);
  RegDeleteKeyIfEmpty(HKCU,Classes+'.qy');
end;

function CodeCLI(Args: String; var Output: TExecOutput): Boolean;
var
  Status: Integer;
  Script: String;
begin
  Script := ExtractFileDir(Editor)+'\resources\app\out\cli.js';
  Result := FileExists(Script) and
    ExecAndCaptureOutput(Editor,'"'+Script+'" '+Args,ExtractFileDir(Editor),SW_HIDE,ewWaitUntilTerminated,Status,Output)
    and (Status = 0) and not Output.Error;
end;

function HasExtension(var OK: Boolean): Boolean;
var
  Output: TExecOutput;
  I: Integer;
  Ver, Expected: Int64;
  Id, Line: String;
begin
  Id := 'hiraken0427.qyno-vscode@';
  Result := False;
  OK := CodeCLI('--list-extensions --show-versions',Output);
  if not OK then exit;
  for I := 0 to GetArrayLength(Output.StdOut)-1 do begin
    Line := Lowercase(Output.StdOut[I]);
    if Pos(Id,Line) = 1 then begin
      Delete(Line,1,Length(Id));
      OK := StrToVersion(Line,Ver) and StrToVersion('{#Version}',Expected);
      Result := OK and (ComparePackedVersion(Ver,Expected) >= 0);
      exit;
    end;
  end;
end;

function InstallExtension: Boolean;
var
  FileName, Prev: String;
  Output: TExecOutput;
  OK: Boolean;
begin
  Result := False;
  FileName := ExpandConstant('{tmp}\{#Vsix}');
  if CompareText(GetSHA256OfFile(FileName),ExtensionHash) <> 0 then exit;
  Prev := GetEnv('ELECTRON_RUN_AS_NODE');
  if not SetEnv('ELECTRON_RUN_AS_NODE','1') then exit;
  try
    Result := HasExtension(OK);
    if OK and not Result and CodeCLI('--install-extension "'+FileName+'"',Output) then
      Result := HasExtension(OK);
  finally
    SetEnv('ELECTRON_RUN_AS_NODE',Prev);
  end;
end;

procedure CurStepChanged(Step: TSetupStep);
begin
  if Step <> ssPostInstall then exit;
  Finished := True;
  if not Repair then begin
    RegWriteStringValue(HKCU,Ledger,'Folder',App);
    RegWriteStringValue(HKCU,Ledger,'Hash',Lowercase(CompilerHash));
    RegWriteStringValue(HKCU,Ledger,'Version','{#Version}');
  end;
  if WizardIsTaskSelected('addtopath') and not ChangePath(True) then
    Warnings := Warnings+CustomMessage('PathFailed')+#13#10+App+#13#10;
  if HasCode and WizardIsTaskSelected('associate') then Associate;
  if HasCode and WizardIsTaskSelected('vscode') then begin
    try
      if not InstallExtension then Warnings := Warnings+CustomMessage('CodeFailed');
    except
      Warnings := Warnings+CustomMessage('CodeFailed');
    end;
  end;
  if Warnings <> '' then begin
    Log(Warnings);
    SuppressibleMsgBox(Warnings,mbInformation,MB_OK,IDOK);
  end;
end;

procedure DeinitializeSetup;
begin
  ReleaseLock;
  if Started and not Repair and not Finished then begin
    DeleteFile(App+'\.qyc-update\lock');
    RemoveDir(App+'\.qyc-update');
    RemoveDir(App);
  end;
end;

function InitializeUninstall: Boolean;
begin
  Result := (Normal(Saved('Folder')) = Normal(App)) and AcquireLock;
  if not Result then begin
    ReleaseLock;
    SuppressibleMsgBox(CustomMessage('Conflict'),mbError,MB_OK,IDOK);
  end;
end;

procedure DeleteKnown(Name, Hash: String);
var P: String;
begin
  P := App+'\'+Name;
  if FileExists(P) and not IsLink(P) and (CompareText(GetSHA256OfFile(P),Hash) = 0) then DeleteFile(P);
end;

procedure CurUninstallStepChanged(Step: TUninstallStep);
var
  State: String;
  Names: TArrayOfString;
  I: Integer;
begin
  State := App+'\.qyc-update';
  if Step = usUninstall then begin
    if FileExists(State+'\installed') and not UninstallSilent then
      Purge := MsgBox(CustomMessage('History'),mbConfirmation,MB_YESNO or MB_DEFBUTTON2) = IDYES;
    ChangePath(False);
    RemoveAssociation;
    if KnownCompiler then DeleteFile(App+'\qyc.exe');
    DeleteKnown('manifest.json','{#GetSHA256OfFile(Assets + "\manifest.json")}');
    DeleteKnown('manifest.sig','{#GetSHA256OfFile(Assets + "\manifest.sig")}');
    DeleteKnown('LICENSE','{#GetSHA256OfFile(Assets + "\LICENSE")}');
    DeleteKnown('libsodium-LICENSE','{#GetSHA256OfFile(Assets + "\libsodium-LICENSE")}');
    DeleteKnown('terminal.cmd','{#GetSHA256OfFile(SourcePath + "terminal.cmd")}');
    if Purge then begin
      Names := ['installed','previous','previous.bin','backup','backup.bin','candidate','candidate.exe','restore.exe','replace.exe','temp','result','stable','dev'];
      for I := 0 to GetArrayLength(Names)-1 do
        if not IsLink(State+'\'+Names[I]) then DeleteFile(State+'\'+Names[I]);
    end;
    Names := ['Path','CreatedPath','Folder','Hash','Version','Command','OpenWith','Default'];
    for I := 0 to GetArrayLength(Names)-1 do RegDeleteValue(HKCU,Ledger,Names[I]);
    RegDeleteKeyIfEmpty(HKCU,Ledger);
  end;
  if Step = usPostUninstall then begin
    ReleaseLock;
    DeleteFile(State+'\lock');
    RemoveDir(State);
    RemoveDir(App);
  end;
end;

procedure DeinitializeUninstall;
begin
  ReleaseLock;
end;
