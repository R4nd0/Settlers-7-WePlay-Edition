#ifndef Stage
  #error Stage must point to the prepared desktop application
#endif
#ifndef Output
  #error Output must point to an existing output directory
#endif
#define WePlayDisplayVersion "rc4.23-dev.1"

[Setup]
#ifdef InstallerTest
AppId=WePlay-Standalone-Installer-Private-Test
Uninstallable=no
#else
AppId={{B66B3FA3-165A-4B0E-ACAA-771C64367317}
#endif
AppName=Settlers 7: WePlay Edition
AppVersion={#WePlayDisplayVersion}
VersionInfoVersion=2.0.0.91
#ifdef InstallerTest
AppVerName=WePlay Installer TEST - {#WePlayDisplayVersion}
#else
AppVerName=Settlers 7: WePlay Edition {#WePlayDisplayVersion}
#endif
AppPublisher=WePlay Community
AppPublisherURL=https://github.com/R4nd0/Settlers-7-WePlay-Edition
DefaultDirName={localappdata}\Settlers7WePlay
DefaultGroupName=Settlers 7 WePlay Edition
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
MinVersion=10.0.19045
OutputDir={#Output}
OutputBaseFilename=Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
DisableWelcomePage=yes
DisableDirPage=no
AppendDefaultDirName=no
DisableProgramGroupPage=yes
DisableReadyPage=yes
DisableFinishedPage=yes
ShowLanguageDialog=no
UsePreviousAppDir=yes
AppMutex=S7Launcher-Install
SetupMutex=Local\S7Launcher-Setup
CloseApplications=no
RestartApplications=no
UninstallDisplayIcon={app}\S7Launcher.exe
SetupLogging=yes
CreateUninstallRegKey=RegistersInWindows
SetupIconFile=..\..\assets\branding\weplay.ico

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "german"; MessagesFile: "compiler:Languages\German.isl"

[Files]
Source: "check_package.py"; DestName: "WePlay-Package-Check.py"; Flags: dontcopy
Source: "{#Stage}\Package\package.json"; DestName: "WePlay-New-Package.json"; Flags: dontcopy
Source: "{#Stage}\Package\Tools\installer\standalone.py"; DestName: "WePlay-Standalone-Preflight.py"; Flags: dontcopy
; PrepareToInstall extracts and verifies this same entry before any installed
; file is written. Normal copying retains Inno rollback/uninstall registration.
Source: "{#Stage}\Package\*"; DestDir: "{app}\Package"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Stage}\*"; DestDir: "{app}"; Excludes: "Package\*,\desktop-release.json"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Stage}\Package\Tools\installer\standalone.py"; DestDir: "{code:StandaloneRoot}"; DestName: "standalone.py"; Check: IsPortableTarget; Flags: ignoreversion
; Last of all: this file is the installed version. After an interrupted Setup the
; launcher must still offer the update instead of calling itself up to date.
Source: "{#Stage}\desktop-release.json"; DestDir: "{app}"; Flags: ignoreversion

[Run]
Filename: "{app}\S7Launcher.exe"; Parameters: "--setup"; Flags: nowait skipifsilent runasoriginaluser

[CustomMessages]
english.UninstallBusy=The managed game files could not be removed safely. Close the game and launcher, then try again. Saved games have been kept.
german.UninstallBusy=Die verwalteten Spieldateien konnten nicht sicher entfernt werden. Beende Spiel und Launcher und versuche es erneut. Spielstände bleiben erhalten.
english.SetupFacts=The launcher opens afterwards, and Windows asks for administrator rights. The launcher then creates its own game copy, which needs about 7 GB of free space. Your original game is not changed.
german.SetupFacts=Danach öffnet sich der Launcher, und Windows fragt nach Administratorrechten. Der Launcher legt dann eine eigene Spielkopie an; dafür sind etwa 7 GB freier Speicherplatz nötig. Dein Originalspiel wird nicht verändert.
english.PortableBrowse=Select existing standalone copy...
german.PortableBrowse=Vorhandene Standalone-Kopie auswählen...
english.PortableHint=To update a portable copy, choose its outer folder (with standalone.json) or its App folder. The existing game and saves are retained; no original installation is needed.
german.PortableHint=Zum Aktualisieren einer portablen Kopie ihren äußeren Ordner (mit standalone.json) oder den App-Ordner auswählen. Spielkopie und Spielstände bleiben erhalten; eine Originalinstallation ist nicht nötig.
english.PortableFound=Existing standalone copy detected. Its launcher will be updated here:
german.PortableFound=Vorhandene Standalone-Kopie erkannt. Ihr Launcher wird hier aktualisiert:
english.PortableChecking=Checking the existing standalone copy before updating its launcher...
german.PortableChecking=Vorhandene Standalone-Kopie wird vor dem Launcher-Update geprüft...
english.PortableFailed=The existing standalone copy could not be prepared. Close WePlay and S7, and make sure the complete export was extracted. No launcher files have been replaced.
german.PortableFailed=Die vorhandene Standalone-Kopie konnte nicht vorbereitet werden. WePlay und S7 schließen und prüfen, ob der vollständige Export entpackt wurde. Es wurden keine Launcher-Dateien ersetzt.
english.PortableBusy=This standalone copy is currently being updated or used by another WePlay operation. Wait for it to finish, then retry. No launcher files have been replaced.
german.PortableBusy=Diese Standalone-Kopie wird gerade aktualisiert oder von einem anderen WePlay-Vorgang verwendet. Den Vorgang beenden lassen und dann erneut versuchen. Es wurden keine Launcher-Dateien ersetzt.
english.PackageFailed=The new package could not be verified or published safely. The previous package and game data have been kept. Retry Setup; retained staging files will not be mixed into the active package.
german.PackageFailed=Das neue Paket konnte nicht sicher geprüft oder übernommen werden. Das bisherige Paket und die Spieldaten bleiben erhalten. Setup erneut ausführen; zurückbehaltene Dateien werden nicht mit dem aktiven Paket vermischt.
english.PackageHelperBlocked=An antivirus program has removed or blocked the WePlay file weplay_network_policy.exe, so Setup cannot continue. The previous package and game data have been kept. Look at the history of your antivirus program and report the detection to the WePlay project. Leave the protection switched on.
german.PackageHelperBlocked=Ein Virenscanner hat die WePlay-Datei weplay_network_policy.exe entfernt oder blockiert. Setup kann deshalb nicht fortfahren. Das bisherige Paket und die Spieldaten bleiben erhalten. Sieh im Verlauf deines Virenscanners nach und melde den Fund dem WePlay-Projekt. Lass den Schutz eingeschaltet.
english.PackageBusy=The existing package is still in use. Close WePlay, then retry Setup. The new package has not replaced it.
german.PackageBusy=Das bisherige Paket wird noch verwendet. WePlay schließen und Setup erneut versuchen. Das neue Paket hat es nicht ersetzt.
english.UpdateStatusTitle=Settlers 7: WePlay Edition - Update
german.UpdateStatusTitle=Settlers 7: WePlay Edition - Update
english.UpdateStatusHint=WePlay restarts automatically when the update is installed. Please do not switch off the PC.
german.UpdateStatusHint=WePlay startet nach der Installation automatisch neu. Bitte den PC nicht ausschalten.
english.UpdateStatusStarting=Installing the WePlay update...
german.UpdateStatusStarting=Das WePlay-Update wird installiert ...
english.UpdateStatusCopy=Checking the standalone game copy (about 7 GB). On a hard disk this can take one to two minutes...
german.UpdateStatusCopy=Die Standalone-Spielkopie wird geprüft (etwa 7 GB). Auf einer Festplatte kann das ein bis zwei Minuten dauern ...
english.UpdateStatusPackage=Unpacking and verifying the new WePlay package...
german.UpdateStatusPackage=Das neue WePlay-Paket wird entpackt und geprüft ...
english.UpdateStatusFiles=Installing the new files...
german.UpdateStatusFiles=Die neuen Dateien werden installiert ...
english.UpdateStatusDone=Update installed. WePlay is starting...
german.UpdateStatusDone=Update installiert. WePlay wird gestartet ...

[Code]
#include "UpdateProgress.iss"
#include "PackageSetup.iss"
#include "StandaloneSetup.iss"

procedure CurInstallProgressChanged(CurProgress, MaxProgress: Integer);
begin
  ShowUpdateFileProgress(CurProgress, MaxProgress);
end;

{ Only now has the player confirmed. The launcher removes the game copy in its
  own window and says where the saves are. If that fails, Abort keeps the program
  files and the entry in Windows, so the uninstall can be started again. }
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var ResultCode, Show: Integer; Parameters: String;
begin
  if CurUninstallStep <> usUninstall then exit;
  Parameters := '--uninstall'; Show := SW_SHOWNORMAL;
  if UninstallSilent then begin Parameters := '--uninstall --quiet'; Show := SW_HIDE; end;
  if not Exec(ExpandConstant('{app}\S7Launcher.exe'), Parameters,
      ExpandConstant('{app}'), Show, ewWaitUntilTerminated, ResultCode) then ResultCode := -1;
  if ResultCode = 0 then exit;
  Log('Game copy not removed: ' + IntToStr(ResultCode));
  { Code 2: the launcher's window has already said why. }
  if UninstallSilent or (ResultCode <> 2) then
    SuppressibleMsgBox(CustomMessage('UninstallBusy'), mbError, MB_OK, IDOK);
  Abort;
end;
