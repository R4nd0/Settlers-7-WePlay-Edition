"""The incoming Setup shows a status window only when the launcher's update helper runs it."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
import uuid


ROOT = Path(__file__).resolve().parents[1]
COMPILER = ROOT/'work/build-tools/InnoSetup7/ISCC.exe'


@unittest.skipUnless(os.name == 'nt' and COMPILER.is_file(), 'local Inno Setup compiler')
class UpdateStatusWindowTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temporary = tempfile.TemporaryDirectory(prefix='inno-update-status-', dir=ROOT/'work')
        cls.addClassCleanup(temporary.cleanup)
        cls.root = Path(temporary.name)
        payload = cls.root/'payload.txt'
        payload.write_text('small authored fixture', encoding='ascii')
        script = cls.root/'Fixture.iss'
        script.write_text(f'''[Setup]
AppId=WePlay-Update-Status-{uuid.uuid4().hex}
AppName=WePlay update status fixture
AppVersion=1.0
DefaultDirName={cls.root/'App'}
OutputDir={cls.root}
OutputBaseFilename=Setup
PrivilegesRequired=lowest
Uninstallable=no
CreateUninstallRegKey=no
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableReadyPage=yes
DisableFinishedPage=yes
[Files]
Source: "{payload}"; DestDir: "{{app}}"
[CustomMessages]
UpdateStatusTitle=Update
UpdateStatusHint=Hint
UpdateStatusStarting=Starting
UpdateStatusFiles=Files
UpdateStatusDone=Done
[Code]
#include "{ROOT/'tools/desktop/UpdateProgress.iss'}"
function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  ShowUpdateStatus(CustomMessage('UpdateStatusStarting'));
  if UpdateStatusForm <> nil then Log('fixture: status window shown')
  else Log('fixture: status window suppressed');
end;
procedure CurInstallProgressChanged(CurProgress, MaxProgress: Integer);
begin
  ShowUpdateFileProgress(CurProgress, MaxProgress);
end;
''', encoding='utf-8')
        compiled = subprocess.run([str(COMPILER), '/Q', str(script)], capture_output=True, timeout=60)
        if compiled.returncode:
            raise AssertionError(compiled.stdout.decode(errors='replace')+compiled.stderr.decode(errors='replace'))

    def run_setup(self, folder, *switches):
        folder.mkdir(parents=True, exist_ok=True)
        setup = folder/'Setup.exe'
        shutil.copyfile(self.root/'Setup.exe', setup)
        log = folder/'setup.log'
        result = subprocess.run([str(setup), *switches, '/SUPPRESSMSGBOXES', '/NORESTART',
                                 '/DIR='+str(folder/'Installed'), '/LOG='+str(log)], capture_output=True, timeout=60)
        self.assertEqual(result.returncode, 0)
        return log.read_text(encoding='utf-8', errors='replace')

    def test_launcher_update_job_shows_status_window(self):
        job = self.root/'App/State/Updates'/uuid.uuid4().hex
        self.assertIn('fixture: status window shown', self.run_setup(job, '/VERYSILENT'))

    def test_scripted_very_silent_install_stays_silent(self):
        self.assertIn('fixture: status window suppressed', self.run_setup(self.root/'Elsewhere', '/VERYSILENT'))

    def test_silent_update_uses_the_normal_wizard_instead(self):
        job = self.root/'App/State/Updates'/uuid.uuid4().hex
        self.assertIn('fixture: status window suppressed', self.run_setup(job, '/SILENT'))


if __name__ == '__main__':
    unittest.main()
