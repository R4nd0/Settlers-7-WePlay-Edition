"""The game's language: what is offered, what is saved, and what is written into the started game."""
import ast
import json
import struct
import sys
import tempfile
import types
import unittest
from pathlib import Path
from unittest.mock import patch

ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT/'tools/installer'),str(ROOT/'tools/lan')]
import crossplay_content
import game_language as language


def copy(folder,codes=('CZ','DE','EN','EN-US','FR','PL','RU'),base='Base/BBA'):
    folder=Path(folder)/base;folder.mkdir(parents=True)
    for name in ('Shr',*('Lng'+code for code in codes)):(folder/(name+'.bba')).write_bytes(b'x')
    return folder


def members(texts=('CZ','DE','EN','FR','PL','RU'),voices=('DE','EN','PL','RU')):
    def read(path):
        code=path.stem[3:]
        if path.stem=='Shr':return tuple(f'text/{code.lower()}/ingame/translationtext.xml' for code in texts)
        return ('textures/logo.png',*(('spoken/a.mp3',) if code in voices else ()))
    return read


class GameLanguageTests(unittest.TestCase):
    def setUp(self):
        self.folder=tempfile.TemporaryDirectory();self.addCleanup(self.folder.cleanup);self.root=Path(self.folder.name).resolve()

    def test_only_allowed_languages_of_this_copy(self):
        copy(self.root)
        rows=language.offered(self.root,members=members())
        self.assertEqual([(row['code'],row['voices']) for row in rows],[('DE',True),('EN',True),('PL',True),('FR',False),('CZ',False)])
        self.assertNotIn('CZ',[row['code'] for row in language.offered(self.root,members=members(texts=('DE','EN')))])
        self.assertEqual(language.offered(self.root),[])  # unreadable archives

    def test_gold_folder(self):
        copy(self.root,('DE','PL'),'Data/Base/BBA')
        self.assertEqual([row['code'] for row in language.offered(self.root,members=members())],['DE','PL'])
        self.assertTrue(language.present(self.root,'PL'));self.assertFalse(language.present(self.root,'FR'))

    def test_saved_choice(self):
        self.assertEqual(language.load(self.root),'')
        language.save(self.root,'PL');self.assertEqual(language.load(self.root),'PL')
        self.assertEqual([path.name for path in (self.root/'LocalData').iterdir()],['game-language.json'])
        for wrong in ('RU','EN-US','pl',None,1):
            with self.assertRaises(ValueError):language.save(self.root,wrong)
        self.assertEqual(language.load(self.root),'PL')
        language.save(self.root,'');self.assertFalse((self.root/language.FILE).exists())
        for raw in (b'',b'{',b'[]',b'{"format":"s7-game-language-v1","language":"RU"}',b'{"format":"s7-game-language-v1","language":["PL"]}'):
            (self.root/language.FILE).write_bytes(raw);self.assertEqual(language.load(self.root),'')

    def test_without_a_choice_the_start_is_the_same(self):
        step=object()
        self.assertIs(language.chain(self.root,step),step);self.assertIsNone(language.chain(self.root,None))

    def test_a_problem_never_stops_the_start(self):
        copy(self.root);language.save(self.root,'PL');called=[]
        with patch.object(language,'_write') as write:
            game=types.SimpleNamespace();language.chain(self.root,called.append)(game)
            write.assert_called_once_with(game,'PL');self.assertEqual((game.game_language,game.game_language_problem),('PL',''))
            for error in (OSError(5),RuntimeError('x'),ValueError(language.FAILED)):
                write.side_effect=error;game=types.SimpleNamespace();language.chain(self.root,called.append)(game)
                self.assertEqual((game.game_language,game.game_language_problem),('',language.FAILED))
            write.reset_mock(side_effect=True);(self.root/'Base/BBA/LngPL.bba').unlink()
            game=types.SimpleNamespace();language.chain(self.root,called.append)(game)
            write.assert_not_called();self.assertEqual(game.game_language_problem,language.MISSING)
        self.assertEqual(len(called),5)

    def test_patches_keep_their_length_and_move_with_the_image(self):
        page=0x7000000
        raw,text,key,string=language._data('PL',page)
        self.assertEqual(struct.unpack_from('<4I',raw),(text,3,2,0));self.assertEqual(string,page)
        self.assertEqual(raw[text-page:text-page+3],b'PL\0');self.assertEqual(raw[key-page:],b'WePlayNoKey\0')
        for edition,count in ((language.UBISOFT,1),(language.STEAM,1),(language.GOLD,2)):
            here=language.patches(edition,'PL',page);moved=language.patches(edition,'PL',page,0x500000)
            self.assertEqual(len(here),count)
            for (address,before,after),(other,_,_) in zip(here,moved):
                self.assertEqual(len(before),len(after));self.assertNotEqual(before,after);self.assertEqual(other-address,0x100000)
        self.assertEqual(language.patches(language.GOLD,'PL',page,0x500000)[0][1],bytes.fromhex('ba8a870101'))
        with self.assertRaises(ValueError):language.patches('0'*64,'PL',page)

    def child(self,edition,content):
        """A started game as the step sees it, with a memory of its own."""
        memory=dict(content);log=[]
        def read(process,address,buffer,size,count):
            for start,value in memory.items():
                if start<=address and address+size<=start+len(value):
                    buffer.raw=value[address-start:address-start+size];count._obj.value=size;return 1
            return 0
        def write(process,address,buffer,size,count):
            log.append((address,buffer.raw[:size]));count._obj.value=size;return 1
        def check(value):
            if not value:raise OSError(5)
            return value
        def protect(process,address,size,new,old):old._obj.value=0x20;return 1
        def query(process,kind,out,size,returned):out._obj.value=0x1000;return 0
        k=types.SimpleNamespace(ReadProcessMemory=read,WriteProcessMemory=write,VirtualAllocEx=lambda *a:0x7000000,
                                VirtualProtectEx=protect,FlushInstructionCache=lambda *a:1)
        api=types.SimpleNamespace(k=k,check=check,nt=types.SimpleNamespace(NtQueryInformationProcess=query))
        return types.SimpleNamespace(api=api,_handle=1,native_initialized=True,expected=edition,owned=lambda:None),log

    def test_writes_only_over_the_expected_bytes(self):
        for edition in (language.UBISOFT,language.STEAM,language.GOLD):
            changes=language.patches(edition,'FR',0x7000000)
            memory={0x1008:struct.pack('<I',0x400000),**{address:before for address,before,_ in changes}}
            game,log=self.child(edition,memory);language._write(game,'FR')
            self.assertEqual(log[1:],[(address,after) for address,_,after in changes])
            for address,before,_ in changes:
                game,log=self.child(edition,{**memory,address:b'\x90'*len(before)})
                with self.assertRaises(ValueError):language._write(game,'FR')
                self.assertEqual(log,[])

    def test_no_file_that_a_room_compares_changes(self):
        """The room catalog covers Base (Gold: Data). The choice lies beside it and nothing below it is written."""
        copy(self.root)
        files=lambda:{path:path.read_bytes() for path in (self.root/'Base').rglob('*') if path.is_file()}
        before=files();language.save(self.root,'PL');self.assertEqual(files(),before)
        for scope in crossplay_content.GAME_SCOPE.values():self.assertFalse(language.FILE.startswith(scope+'/'))

    def test_every_start_goes_through_the_step(self):
        import platform_standalone
        self.assertIn('game_language.py',platform_standalone.TOOLS)
        tree=ast.parse((ROOT/'tools/installer/platform_standalone.py').read_text('utf-8'))
        launch=next(node for node in tree.body if isinstance(node,ast.FunctionDef) and node.name=='launch')
        self.assertIn('game_language.chain(root, on_initialized)',ast.unparse(launch))

    def test_russian_is_not_offered(self):
        self.assertEqual(language.LANGUAGES,('DE','EN','PL','FR','IT','ES','NL','CZ'))


if __name__=='__main__':unittest.main()
