"""Isolated build-fixture regressions for setup provenance and publication."""
import hashlib
import importlib.util
import json
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools/installer'))
import compatibility

spec = importlib.util.spec_from_file_location('setup_artifact_audit', ROOT/'tools/desktop/build_rc2.py')
build = importlib.util.module_from_spec(spec)
spec.loader.exec_module(build)


class SetupArtifactTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix='setup-artifacts-',dir=ROOT/'work')
        self.addCleanup(temporary.cleanup)
        self.root=Path(temporary.name)
        self.app=self.root/'App';self.output=self.root/'output';self.output.mkdir()
        for folder in ('Payload','Runtime','Tools/installer'):
            (self.app/'Package'/folder).mkdir(parents=True)
        self.tool=self.app/'Package/Tools/installer/portable_lock.py'
        self.tool.write_bytes(b'# previous fixture tool\n')
        self.manifest={'format':'s7-patch-package-v1',
            'files':compatibility.inventory(self.app/'Package',('Payload','Runtime','Tools'))}
        self.release={'format':'s7-desktop-release-v1','version':build.RELEASE_TAG,
                      'update_sequence':build.UPDATE_SEQUENCE,'update_channel':build.UPDATE_CHANNEL,'source_commit':'1'*40,'source_tree_dirty':False,
                      'package_id':compatibility.fingerprint(self.manifest['files'])}
        # refresh_stage reads the package manifest file itself before it asks the installer for it.
        (self.app/'Package/package.json').write_text(json.dumps(self.manifest),encoding='utf-8')
        self.metadata=self.app/'desktop-release.json'
        self.metadata.write_text(json.dumps(self.release),encoding='utf-8')
        self.patch=patch.object(build.install,'package_manifest',return_value=self.manifest)
        self.patch.start();self.addCleanup(self.patch.stop)

    def compile_fixture(self,arguments,**_options):
        output=Path(next(arg.removeprefix('/DOutput=') for arg in arguments if arg.startswith('/DOutput=')))
        (output/'Setup.exe').write_bytes(b'new authored fixture')
        return SimpleNamespace(returncode=0,stdout='',stderr='')

    def test_refreshed_stage_updates_package_identity_and_source_commit(self):
        publish=self.root/'publish';publish.mkdir()
        (publish/'S7Launcher.dll').write_bytes(b'updated launcher fixture')
        with (patch.object(build,'copy_documents'),
              patch.object(build.subprocess,'check_output',side_effect=['2'*40+'\n',' M changed\n'])):
            build.refresh_stage(self.app,publish)
        release=json.loads(self.metadata.read_bytes())
        self.assertNotEqual(release['package_id'],self.release['package_id'])
        self.assertEqual(release['package_id'],compatibility.fingerprint(self.manifest['files']))
        self.assertEqual(release['source_commit'],'2'*40)
        self.assertTrue(release['source_tree_dirty'])

    def test_compiler_success_without_fresh_output_never_republishes_old_setup(self):
        target=self.output/'Setup.exe';target.write_bytes(b'previous installer')
        with patch.object(build.subprocess,'run',return_value=SimpleNamespace(returncode=0,stdout='',stderr='')):
            with self.assertRaisesRegex(RuntimeError,'no installer'):
                build.compile_setup(self.app,self.output,'fixture-iscc')
        self.assertEqual(target.read_bytes(),b'previous installer')
        self.assertFalse((self.output/'Setup.exe.sha256').exists())

    def test_standalone_compile_replaces_old_release_receipt_with_exact_proof(self):
        previous=self.output/'Setup.release.json';previous.write_text('{}',encoding='utf-8')
        with patch.object(build.subprocess,'run',side_effect=self.compile_fixture):
            build.compile_setup(self.app,self.output,'fixture-iscc')
        proof=json.loads(previous.read_bytes())
        data=(self.output/'Setup.exe').read_bytes()
        self.assertEqual(proof['setup_sha256'],hashlib.sha256(data).hexdigest())
        self.assertEqual(proof['setup_bytes'],len(data))
        self.assertEqual(proof['package_id'],self.release['package_id'])
        self.assertEqual({key:proof[key] for key in ('version','update_sequence','update_channel')},
                         {key:self.release[key] for key in ('version','update_sequence','update_channel')})

    def test_forgotten_module_or_other_version_never_reaches_the_compiler(self):
        compiler=Mock(side_effect=self.compile_fixture)
        self.tool.write_bytes(b'def later():\n    import crossplay_lan\n')
        with patch.object(build.subprocess,'run',compiler),self.assertRaisesRegex(ValueError,'crossplay_lan'):
            build.compile_setup(self.app,self.output,'fixture-iscc')
        self.tool.write_bytes(b'import json\n')
        self.metadata.write_text(json.dumps({**self.release,'version':'rc0.1'}),encoding='utf-8')
        with patch.object(build.subprocess,'run',compiler),self.assertRaisesRegex(ValueError,'different versions'):
            build.compile_setup(self.app,self.output,'fixture-iscc')
        compiler.assert_not_called()

    def test_tool_list_covers_every_import_of_the_shipped_tools(self):
        package=self.root/'Listed'
        for name in build.build_package.tool_names(internet=True,dxvk=True,desktop=True,game_directory=True,neo_logistics=True,
                midsummer_profile=True,native_graphics=False,platform_runtime=True):
            target=package/'Tools'/name;target.parent.mkdir(parents=True,exist_ok=True)
            target.write_bytes((ROOT/'tools'/name).read_bytes())
        missing=build.build_package.missing_modules(package)
        # These two come with the Gold bundle.
        self.assertEqual({name:files for name,files in missing.items() if name not in ('bootstrap','profile_interface')},{})

    def test_installed_version_is_written_last(self):
        script=(ROOT/'tools/desktop/Setup.iss').read_text(encoding='utf-8-sig')
        entries=[line for line in script.split('[Files]')[1].split('[Run]')[0].splitlines() if line.startswith('Source:')]
        self.assertIn('desktop-release.json"; DestDir: "{app}"',entries[-1])
        self.assertIn(r'Excludes: "Package\*,\desktop-release.json"',next(line for line in entries if r'{#Stage}\*"' in line))
        # The waiting administrator prompt would keep the EXE in use while Setup replaces it.
        program=(ROOT/'tools/desktop/Program.cs').read_text(encoding='utf-8-sig').split('private static int Main(')[1]
        self.assertLess(program.index('S7Launcher-Update-'),program.index('RelaunchElevated(args)'))
        self.assertLess(program.index('S7Launcher-Update-'),program.index('FolderAccess.Confirm'))

    def test_stale_package_metadata_blocks_compiler_before_producing_setup(self):
        self.manifest['files']={'tools/installer/portable_lock.py':'0'*64}
        compiler=Mock(side_effect=self.compile_fixture)
        with patch.object(build.subprocess,'run',compiler):
            with self.assertRaisesRegex(ValueError,'package identity'):
                build.compile_setup(self.app,self.output,'fixture-iscc')
        compiler.assert_not_called()
        self.assertFalse((self.output/'Setup.exe').exists())

    def test_installer_output_must_stay_outside_application_stage(self):
        output=self.app/'nested output';output.mkdir()
        compiler=Mock(side_effect=self.compile_fixture)
        with patch.object(build.subprocess,'run',compiler):
            with self.assertRaisesRegex(ValueError,'outside the application stage'):
                build.compile_setup(self.app,output,'fixture-iscc')
        compiler.assert_not_called()
        self.assertFalse((output/'Setup.exe').exists())


if __name__=='__main__':
    unittest.main()
