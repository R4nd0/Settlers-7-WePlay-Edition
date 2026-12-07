{ The launcher's update helper starts Setup with /VERYSILENT from
  App\State\Updates\<job>\Setup.exe. Older helpers cannot be changed, so the
  incoming Setup shows its own small, non-interactive status window in exactly
  that case. Manual and scripted silent installs stay silent. }
var
  UpdateStatusChecked: Boolean;
  UpdateStatusWanted: Boolean;
  UpdateStatusForm: TSetupForm;
  UpdateStatusLabel: TNewStaticText;
  UpdateStatusHint: TNewStaticText;
  UpdateStatusBar: TNewProgressBar;

function LauncherUpdateRun: Boolean;
var I: Integer; Job, Updates, State: String; VerySilent: Boolean;
begin
  if not UpdateStatusChecked then begin
    UpdateStatusChecked := True;
    VerySilent := False;
    for I := 1 to ParamCount do
      if CompareText(ParamStr(I), '/VERYSILENT') = 0 then VerySilent := True;
    Job := RemoveBackslashUnlessRoot(ExpandConstant('{src}'));
    Updates := ExtractFileDir(Job);
    State := ExtractFileDir(Updates);
    UpdateStatusWanted := VerySilent and (Length(ExtractFileName(Job)) = 32) and
      (CompareText(ExtractFileName(Updates), 'Updates') = 0) and
      (CompareText(ExtractFileName(State), 'State') = 0);
  end;
  Result := UpdateStatusWanted;
end;

procedure ShowUpdateStatus(const Text: String);
begin
  if not LauncherUpdateRun then exit;
  try
    if UpdateStatusForm = nil then begin
      UpdateStatusForm := CreateCustomForm(ScaleX(460), ScaleY(118), False, True);
      UpdateStatusForm.Caption := CustomMessage('UpdateStatusTitle');
      UpdateStatusForm.BorderIcons := [];
      UpdateStatusForm.Position := poScreenCenter;
      UpdateStatusLabel := TNewStaticText.Create(UpdateStatusForm);
      UpdateStatusLabel.Parent := UpdateStatusForm;
      UpdateStatusLabel.AutoSize := False;
      UpdateStatusLabel.WordWrap := True;
      UpdateStatusLabel.SetBounds(ScaleX(16), ScaleY(14), UpdateStatusForm.ClientWidth - ScaleX(32), ScaleY(34));
      UpdateStatusBar := TNewProgressBar.Create(UpdateStatusForm);
      UpdateStatusBar.Parent := UpdateStatusForm;
      UpdateStatusBar.SetBounds(ScaleX(16), ScaleY(52), UpdateStatusForm.ClientWidth - ScaleX(32), ScaleY(18));
      UpdateStatusHint := TNewStaticText.Create(UpdateStatusForm);
      UpdateStatusHint.Parent := UpdateStatusForm;
      UpdateStatusHint.AutoSize := False;
      UpdateStatusHint.WordWrap := True;
      UpdateStatusHint.SetBounds(ScaleX(16), ScaleY(78), UpdateStatusForm.ClientWidth - ScaleX(32), ScaleY(32));
      UpdateStatusHint.Caption := CustomMessage('UpdateStatusHint');
      UpdateStatusForm.Show;
    end;
    UpdateStatusLabel.Caption := Text;
    UpdateStatusBar.Style := npbstMarquee;
    UpdateStatusForm.BringToFront;
    UpdateStatusForm.Refresh;
  except
    { Progress is advisory and must never fail an update. }
    Log('Update status window unavailable: ' + GetExceptionMessage);
  end;
end;

procedure ShowUpdateFileProgress(CurProgress, MaxProgress: Integer);
begin
  if (UpdateStatusForm = nil) or (MaxProgress <= 0) then exit;
  try
    if UpdateStatusBar.Style <> npbstNormal then begin
      UpdateStatusLabel.Caption := CustomMessage('UpdateStatusFiles');
      UpdateStatusBar.Style := npbstNormal;
      UpdateStatusBar.Min := 0;
    end;
    UpdateStatusBar.Max := MaxProgress;
    UpdateStatusBar.Position := CurProgress;
    UpdateStatusForm.Refresh;
  except
    Log('Update status window unavailable: ' + GetExceptionMessage);
  end;
end;
