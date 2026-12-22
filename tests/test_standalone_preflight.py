"""CLI exit categories using synthetic paths; never binds a game or launches UI."""
from contextlib import redirect_stdout
import hashlib
import io
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import Mock,patch

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools/installer'))
import standalone


class PreflightExitTests(unittest.TestCase):
    def call(self,error=None,check=True):
        with tempfile.TemporaryDirectory() as name:
            argv=['standalone.py','--root',name]+(['--check-only'] if check else [])
            desktop=Mock();desktop.app=Path(name)/'App';desktop.game.return_value=Path(name)/'owned'
            output=io.StringIO()
            with patch.object(sys,'argv',argv),patch.object(standalone,'bind',return_value=desktop,side_effect=error), \
                    patch.object(standalone,'modules') as modules,patch.object(standalone.subprocess,'call') as launch, \
                    patch.object(standalone,'listed_copy_matches',return_value=True) as listed, \
                    redirect_stdout(output):
                code=standalone.main()
            launch.assert_not_called()
            modules.return_value.listed=listed
            return code,output.getvalue(),desktop,modules

    def test_parallel_preflight_has_distinct_busy_exit_and_retains_readable_detail(self):
        code,text,*_=self.call(RuntimeError('operation_busy'))
        self.assertEqual(code,standalone.PREFLIGHT_BUSY)
        self.assertIn('operation_busy',text)

    def test_integrity_failure_is_not_reported_as_busy(self):
        code,text,*_=self.call(ValueError('corrupt fixture'))
        self.assertEqual(code,2)
        self.assertNotEqual(code,standalone.PREFLIGHT_BUSY)

    def test_general_launcher_failure_keeps_existing_exit_contract(self):
        code,*_=self.call(RuntimeError('operation_busy'),check=False)
        self.assertEqual(code,2)

    def test_success_requires_verification_without_starting_launcher(self):
        code,text,desktop,modules=self.call()
        self.assertEqual(code,0)
        desktop.package_id.assert_called_once_with(full=True)
        # Owner decision 2026-12-07: the file list, not a 7 GB re-hash.
        modules.return_value.listed.assert_called_once_with(modules.return_value,desktop.game.return_value)
        modules.return_value.content.verify.assert_not_called()
        self.assertIn('gueltig',text)


class LockedFileListTests(unittest.TestCase):
    """compatibility.json readable by administrators only, as launchers up to rc4.18-dev.24 left it."""
    def setUp(self):
        temporary=tempfile.TemporaryDirectory();self.addCleanup(temporary.cleanup)
        self.game=Path(temporary.name)/'copy'
        for name in ('Base/Bin/Settlers7R.exe','Server/service','Launcher/start'):
            path=self.game/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(b'x')
        digest=hashlib.sha256(b'x').hexdigest()
        self.record={'format':'fixture','owner':'me','files':{name:digest for name in
            ('base/bin/settlers7r.exe','server/service','launcher/start','runtime/python.exe','compatibility.json')}}
        self.backend=Mock(spec=['content','FORMAT']);self.backend.FORMAT='fixture'
        self.backend.content.ROOTS=('Base','Server','Launcher')
        self.backend.content.load.side_effect=PermissionError(13,'Permission denied')
        self.desktop=Mock();self.desktop.owner='me';self.desktop.game.return_value=self.game
        self.desktop.read.side_effect=lambda path:self.record if path==self.game/'desktop-files.json' else None

    def check(self):
        with redirect_stdout(io.StringIO()):standalone.check_game_preflight(self.backend,self.desktop)

    def test_the_launchers_own_list_stands_in(self):
        self.check()
        self.desktop.package_id.assert_called_once_with(full=True)

    def test_a_missing_or_extra_game_file_is_still_refused(self):
        (self.game/'Base/foreign.dll').write_bytes(b'x')
        with self.assertRaises(ValueError):self.check()
        (self.game/'Base/foreign.dll').unlink();(self.game/'Server/service').unlink()
        with self.assertRaises(ValueError):self.check()

    def test_a_foreign_or_damaged_list_is_refused(self):
        for change in ({'owner':'other'},{'format':'other'},{'files':{'base/bin/settlers7r.exe':'short'}},{'files':None}):
            with self.subTest(change=change):
                good=self.record;self.record={**good,**change}
                with self.assertRaises(ValueError):self.check()
                self.record=good


if __name__=='__main__':unittest.main()
