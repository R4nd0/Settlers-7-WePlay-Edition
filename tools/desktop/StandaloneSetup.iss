{ Portable discovery is structural; the existing hash-checked package performs
  the full preflight before any launcher file is replaced. }
const
#ifdef InstallerTest
  PortableRegistry = 'Software\WePlay Community\StandaloneInstallerPrivateTest';
#else
  PortableRegistry = 'Software\WePlay Community\Settlers7WePlay';
#endif
var
  PortableNotice: TNewStaticText;
  PortableBrowseButton: TNewButton;
  PreparedPortable: String;
  PreparingBar: TNewProgressBar;

function PortableApp(const Folder: String): String;
var Candidate: String;
begin
  Result := '';
  if Folder = '' then exit;
  Candidate := RemoveBackslashUnlessRoot(ExpandFileName(Folder));
  if FileExists(AddBackslash(Candidate) + 'standalone.json') then
    Result := AddBackslash(Candidate) + 'App'
  else if (CompareText(ExtractFileName(Candidate), 'App') = 0) and
          FileExists(AddBackslash(ExtractFileDir(Candidate)) + 'standalone.json') then
    Result := Candidate;
end;

function ExplicitDirectory: Boolean;
var I: Integer;
begin
  Result := False;
  for I := 1 to ParamCount do
    if CompareText(Copy(ParamStr(I), 1, 5), '/DIR=') = 0 then begin
      Result := True;
      exit;
    end;
end;

function ShortcutPortable(const Filename: String): String;
var Shell, Link: Variant;
begin
  Result := '';
  if not FileExists(Filename) then exit;
  try
    Shell := CreateOleObject('WScript.Shell');
    Link := Shell.CreateShortcut(Filename);
    if CompareText(ExtractFileName(Link.TargetPath), 'S7Launcher.exe') = 0 then
      Result := PortableApp(ExtractFileDir(Link.TargetPath));
  except
    Log('Standalone shortcut could not be inspected.');
  end;
end;

function DiscoverPortable: String;
var Stored: String;
begin
  Result := PortableApp(ExpandConstant('{src}'));
  if Result <> '' then exit;
  Result := PortableApp(ExtractFileDir(ExpandConstant('{src}')));
  if Result <> '' then exit;
  if RegQueryStringValue(HKCU, PortableRegistry, 'LastStandaloneApp', Stored) then
    Result := PortableApp(Stored);
  if Result <> '' then exit;
  Result := ShortcutPortable(ExpandConstant('{userdesktop}\Settlers 7 WePlay Edition.lnk'));
  if Result <> '' then exit;
  Result := ShortcutPortable(ExpandConstant('{userprograms}\Settlers 7 WePlay Edition.lnk'));
end;

procedure UpdatePortableNotice(Sender: TObject);
var App: String;
begin
  App := PortableApp(WizardForm.DirEdit.Text);
  if App = '' then
    PortableNotice.Caption := CustomMessage('SetupFacts')
  else
    PortableNotice.Caption := CustomMessage('PortableFound') + #13#10 + App;
end;

procedure BrowsePortable(Sender: TObject);
var Folder, App: String;
begin
  Folder := WizardForm.DirEdit.Text;
  if BrowseForFolder(CustomMessage('PortableHint'), Folder, False) then begin
    App := PortableApp(Folder);
    if App <> '' then begin
      WizardForm.DirEdit.Text := App;
      UpdatePortableNotice(nil);
    end
    else SuppressibleMsgBox(CustomMessage('PortableHint'), mbError, MB_OK, IDOK);
  end;
end;

{ Unpacking takes minutes on a slow drive; the page must not look frozen. }
procedure ShowPreparing(const Text: String);
begin
  ShowUpdateStatus(Text);
  if WizardSilent then exit;
  WizardForm.PreparingLabel.Caption := Text;
  WizardForm.PreparingLabel.Visible := True;
  if PreparingBar = nil then begin
    PreparingBar := TNewProgressBar.Create(WizardForm);
    PreparingBar.Parent := WizardForm.PreparingPage;
    PreparingBar.SetBounds(WizardForm.PreparingLabel.Left,
      WizardForm.PreparingLabel.Top + ScaleY(60), WizardForm.PreparingLabel.Width, ScaleY(18));
  end;
  PreparingBar.Style := npbstMarquee;
  PreparingBar.Visible := True;
  WizardForm.Refresh;
end;

procedure InitializeWizard;
var App: String;
begin
  PortableNotice := TNewStaticText.Create(WizardForm);
  PortableNotice.Parent := WizardForm.SelectDirPage;
  PortableNotice.SetBounds(WizardForm.DirEdit.Left,
    WizardForm.DirEdit.Top + WizardForm.DirEdit.Height + ScaleY(14),
    WizardForm.SelectDirPage.ClientWidth - WizardForm.DirEdit.Left, ScaleY(64));
  PortableNotice.AutoSize := False;
  PortableNotice.WordWrap := True;
  { Few players have a portable copy: a small button below what everybody reads. }
  PortableBrowseButton := TNewButton.Create(WizardForm);
  PortableBrowseButton.Parent := WizardForm.SelectDirPage;
  PortableBrowseButton.SetBounds(WizardForm.DirEdit.Left,
    PortableNotice.Top + PortableNotice.Height + ScaleY(6), ScaleX(260), WizardForm.DirBrowseButton.Height);
  PortableBrowseButton.Caption := CustomMessage('PortableBrowse');
  PortableBrowseButton.OnClick := @BrowsePortable;
  { A signed updater's explicit /DIR always wins over discovery. }
  if not ExplicitDirectory then begin
    App := DiscoverPortable;
    if App <> '' then WizardForm.DirEdit.Text := App;
  end;
  UpdatePortableNotice(nil);
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  if CurPageID = wpSelectDir then UpdatePortableNotice(nil);
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var App: String;
begin
  Result := True;
  if CurPageID = wpSelectDir then begin
    App := PortableApp(WizardForm.DirEdit.Text);
    if App <> '' then WizardForm.DirEdit.Text := App;
  end;
end;

{ Windows keeps one entry per user for WePlay. A portable copy must not take it
  away from a normal installation; it keeps the entry only if it already has it. }
function RegistersInWindows: Boolean;
var Registered: String;
begin
  Result := PortableApp(WizardDirValue) = '';
  if not Result and RegQueryStringValue(HKCU,
      'Software\Microsoft\Windows\CurrentVersion\Uninstall\{B66B3FA3-165A-4B0E-ACAA-771C64367317}_is1',
      'Inno Setup: App Path', Registered) then
    Result := CompareText(RemoveBackslashUnlessRoot(Registered),
      RemoveBackslashUnlessRoot(WizardDirValue)) = 0;
end;

{ Uninstalling a portable copy removes the game copy and the package but leaves
  standalone.json, which names a copy that no longer exists. The record of the
  retained saves proves that uninstall; an incomplete export has none. }
function ReleaseUninstalledPortable(App: String): Boolean;
var Descriptor: String;
begin
  Descriptor := AddBackslash(ExtractFileDir(App)) + 'standalone.json';
  Result := (not DirExists(AddBackslash(App) + 'Package')) and
    (not FileExists(AddBackslash(App) + 'State\installation.json')) and
    FileExists(AddBackslash(App) + 'State\retained-profile.json') and
    PlainPackagePath(Descriptor) and
    RenameFile(Descriptor, Descriptor + '.uninstalled-' + GetDateTimeString('yyyymmddhhnnss', #0, #0));
end;

function PrepareFiles: String;
var App, Root, Python, Helper: String;
    ResultCode, I: Integer;
    Output: TExecOutput;
    Started: Boolean;
begin
  Result := '';
  ShowUpdateStatus(CustomMessage('UpdateStatusStarting'));
  App := PortableApp(WizardDirValue);
  if App <> '' then WizardForm.DirEdit.Text := App;
  if not RecoverPackageUpgrade(WizardDirValue) then begin
    Result := CustomMessage('PackageFailed'); exit;
  end;
  if App <> '' then
    if ReleaseUninstalledPortable(App) then App := '';
  if App = '' then begin
    if not PreparePackageUpgrade(WizardDirValue) then Result := CustomMessage('PackageFailed');
    ShowPreparing(CustomMessage('UpdateStatusPackage'));
    if Result = '' then
      try
        if not ExtractVerifiedPackage then Result := CustomMessage('PackageFailed');
      except Result := CustomMessage('PackageFailed'); end;
    exit;
  end;
  if App = PreparedPortable then begin
    if not PreparePackageUpgrade(WizardDirValue) then Result := CustomMessage('PackageFailed');
    ShowPreparing(CustomMessage('UpdateStatusPackage'));
    if Result = '' then
      try
        if not ExtractVerifiedPackage then Result := CustomMessage('PackageFailed');
      except Result := CustomMessage('PackageFailed'); end;
    exit;
  end;
  Root := ExtractFileDir(App);
  Python := AddBackslash(App) + 'Package\Runtime\python\python.exe';
  if not FileExists(Python) then begin
    Result := CustomMessage('PortableFailed');
    exit;
  end;
  ShowPreparing(CustomMessage('PortableChecking'));
  ShowUpdateStatus(CustomMessage('UpdateStatusCopy'));
  ExtractTemporaryFile('WePlay-Standalone-Preflight.py');
  Helper := ExpandConstant('{tmp}\WePlay-Standalone-Preflight.py');
  Started := False;
  try
    Started := ExecAndCaptureOutput(Python,
      '-I -B "' + Helper + '" --root "' + AddBackslash(Root) + '." --check-only',
      Root, SW_HIDE, ewWaitUntilTerminated, ResultCode, Output);
    for I := 0 to GetArrayLength(Output.StdOut) - 1 do Log(Output.StdOut[I]);
    for I := 0 to GetArrayLength(Output.StdErr) - 1 do Log(Output.StdErr[I]);
  except
    Log('Standalone preflight could not be started.');
  end;
  if not Started then Result := CustomMessage('PortableFailed')
  else if ResultCode = 3 then Result := CustomMessage('PortableBusy')
  else if (ResultCode <> 0) or Output.Error then Result := CustomMessage('PortableFailed')
  else begin
    PreparedPortable := App;
    Log('Existing standalone binding prepared before launcher replacement.');
  end;
  if (Result = '') and not PreparePackageUpgrade(WizardDirValue) then
    Result := CustomMessage('PackageFailed');
  if Result = '' then ShowPreparing(CustomMessage('UpdateStatusPackage'));
  if Result = '' then
    try
      if not ExtractVerifiedPackage then Result := CustomMessage('PackageFailed');
    except Result := CustomMessage('PackageFailed'); end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := PrepareFiles;
  if PreparingBar <> nil then PreparingBar.Visible := False;
end;

function IsPortableTarget: Boolean;
begin
  Result := PortableApp(ExpandConstant('{app}')) <> '';
end;

function StandaloneRoot(Param: String): String;
begin
  Result := ExtractFileDir(ExpandConstant('{app}'));
end;

procedure CurStepChanged(CurStep: TSetupStep);
var App: String;
begin
  if CurStep = ssInstall then
    try PublishPackageOnce;
    except
      Log('Package publication aborted before normal file installation: ' + GetExceptionMessage);
      Abort;
    end;
  if CurStep = ssPostInstall then begin
    CompletePackageUpgrade;
  end;
  if CurStep = ssDone then begin
    ShowUpdateStatus(CustomMessage('UpdateStatusDone'));
    App := PortableApp(ExpandConstant('{app}'));
    if App <> '' then
      RegWriteStringValue(HKCU, PortableRegistry, 'LastStandaloneApp', App);
  end;
end;
