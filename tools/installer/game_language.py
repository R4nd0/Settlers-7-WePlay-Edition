"""The language of the game, chosen in the launcher (docs/GAME-LANGUAGE.md).

The three editions choose their language in three ways: Ubisoft History reads the registry of Ubisoft Connect and
then Base/BBA/Language.ini, Steam History asks Steam, Gold reads Language.ini. None takes it from the command line.
A registry value would need administrator rights and change the player's own installation; another Language.ini would
change a file that every crossplay room compares. So the choice is written into the memory of the game this launcher
starts, before its first instruction: no file of the game differs, and a start without a choice writes nothing.
"""
from __future__ import annotations

import ctypes as C
from ctypes import wintypes as W
import json
import mmap
import os
from pathlib import Path
import struct
import sys
import tempfile

import compatibility as content

FORMAT = 's7-game-language-v1'
FILE = 'LocalData/game-language.json'
# Archive name -> the order in the launcher. Only these are offered (owner, 2026-12-26: no Russian). EN-US has the
# English texts and voices and two pictures of its own; it is not a language of its own here.
LANGUAGES = ('DE', 'EN', 'PL', 'FR', 'IT', 'ES', 'NL', 'CZ')
FAILED, MISSING = 'game_language_failed', 'game_language_missing'

UBISOFT = '4ef51632a8a193050ebe8ef3f3fe38a9b240b4aa57ff62a4f381bc0f539df64f'
STEAM = '8349ae6523dfb5c54feaaa61370ec65708d2cde6d1063c1c9cfbe030b2aab410'
GOLD = '76ae5c8a9f74d997a662d347803398cf39ea034e5344725c0ccb0a1ea94bf5ab'
PREFERRED = 0x400000  # image base of all three; the bytes below hold no address except Gold's two pointers


def validate(value):
    if value != '' and value not in LANGUAGES:
        raise ValueError('request_invalid')
    return value


def load(root):
    """'' = as before. An unreadable or unknown record is '' too: a language never stops a start."""
    try:
        path = content.plain(Path(root) / FILE)
        if not path.is_file() or path.stat().st_size > 1024:
            return ''
        value = json.loads(path.read_bytes())
        if not isinstance(value, dict) or set(value) != {'format', 'language'} or value['format'] != FORMAT:
            return ''
        return validate(value['language'])
    except (OSError, ValueError, TypeError):
        return ''


def save(root, language):
    language = validate(language)
    path = content.plain(content.plain(root) / FILE)
    if not language:
        path.unlink(missing_ok=True)
        return language
    path.parent.mkdir(exist_ok=True)
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(dir=path.parent, prefix='language-', suffix='.tmp', delete=False) as output:
            temporary = Path(output.name)
            output.write(json.dumps({'format': FORMAT, 'language': language}).encode('ascii'))
        os.replace(temporary, path)
    finally:
        if temporary is not None:
            temporary.unlink(missing_ok=True)
    return language


def _archives(root):
    """The folder with the language archives: Gold has it below Data."""
    root = Path(root)
    gold = root / 'Data/Base/BBA'
    return content.plain(gold if gold.is_dir() else root / 'Base/BBA')


def _members(path):
    lan = str(Path(__file__).resolve().parent.parent / 'lan')  # beside the installer tools, also in the package
    if lan not in sys.path:
        sys.path.append(lan)
    from bba import Archive
    with content.plain(path).open('rb') as file, mmap.mmap(file.fileno(), 0, access=mmap.ACCESS_READ) as mapped:
        archive = Archive(mapped, copy=False)
        names = tuple(name.casefold() for name in archive.entries)
        del archive
        return names


def offered(root, *, members=_members):
    """[{'code', 'voices'}]: the allowed languages of this copy with an archive of their own and their texts.

    The texts of all languages lie in Shr.bba (Text/<code>/InGame), the voices (Spoken/*.mp3) in Lng<code>.bba."""
    folder = _archives(root)
    try:
        texts = set(members(folder / 'Shr.bba'))
    except (OSError, ValueError):
        return []
    result = []
    for code in LANGUAGES:
        archive = folder / f'Lng{code}.bba'
        if not archive.is_file() or f'text/{code}/ingame/translationtext.xml'.casefold() not in texts:
            continue
        try:
            names = members(archive)
        except (OSError, ValueError):
            continue
        result.append(dict(code=code, voices=any(name.startswith('spoken/') and name.endswith('.mp3') for name in names)))
    return result


def present(root, language):
    """The quick check before a start; the list above was made from the contents."""
    try:
        return (_archives(root) / f'Lng{language}.bba').is_file()
    except (OSError, ValueError):
        return False


def _data(language, page):
    """(bytes of the page, address of the text, of a key no Language.ini has, of the engine's string object)."""
    text = language.encode('ascii') + b'\0'
    raw = struct.pack('<4I', page + 16, len(text), len(language), 0) + text.ljust(16, b'\0') + b'WePlayNoKey\0'
    return raw, page + 16, page + 32, page


def patches(edition, language, page, image=PREFERRED):
    """[(address, expected bytes, new bytes)] for the game with this SHA-256.

    Ubisoft: "if the registry has a language keep it, else take Default of Language.ini" becomes "take this text".
    Steam: the language handed in by the Steam part is replaced by this text where the ini has been read.
    Gold: Default is looked up under a name that does not exist, with this text as the answer for that case."""
    _, text, key, string = _data(language, page)
    at = lambda address: address - PREFERRED + image
    dword = lambda value: struct.pack('<I', value)
    if edition == UBISOFT:
        return [(at(0x51e11f), bytes.fromhex('84c0750eff75a4ff759c'),
                 b'\x6a' + bytes([len(language)]) + b'\x68' + dword(text) + b'\x90' * 3)]
    if edition == STEAM:
        return [(at(0x51d672), bytes.fromhex('c745c000000000'), b'\xc7\x45\x18' + dword(string))]
    if edition == GOLD:
        return [(at(0x538ea6), b'\xba' + dword(at(0xf1878a)), b'\xba' + dword(text)),
                (at(0x538ec6), b'\xb8' + dword(at(0xf2a728)), b'\xb8' + dword(key))]
    raise ValueError(FAILED)


def _write(owned, language):
    """The main thread of this launcher's own child waits before its first instruction; its code is decoded."""
    owned.owned()
    if not owned.native_initialized:
        raise ValueError(FAILED)
    api, k, process = owned.api, owned.api.k, owned._handle

    def read(address, size):
        data, count = C.create_string_buffer(size), C.c_size_t()
        api.check(k.ReadProcessMemory(process, address, data, size, C.byref(count)))
        if count.value != size:
            raise RuntimeError(FAILED)
        return data.raw

    def write(address, value):
        data, count = C.create_string_buffer(value, len(value)), C.c_size_t()
        api.check(k.WriteProcessMemory(process, address, data, len(value), C.byref(count)))
        if count.value != len(value):
            raise RuntimeError(FAILED)

    peb, returned = C.c_size_t(), W.ULONG()
    if (api.nt.NtQueryInformationProcess(process, 26, C.byref(peb), C.sizeof(peb), C.byref(returned))
            or not peb.value):
        raise RuntimeError(FAILED)
    image = struct.unpack('<I', read(peb.value + 8, 4))[0]
    page = api.check(k.VirtualAllocEx(process, None, 4096, 0x3000, 4))
    if page > 0xfffff000:
        raise RuntimeError(FAILED)
    changes = patches(owned.expected, language, page, image)
    if any(read(address, len(before)) != before for address, before, _ in changes):
        raise ValueError(FAILED)
    write(page, _data(language, page)[0])
    for address, before, after in changes:
        previous, ignored = W.DWORD(), W.DWORD()
        api.check(k.VirtualProtectEx(process, address, len(after), 0x40, C.byref(previous)))
        try:
            write(address, after)
        finally:
            api.check(k.VirtualProtectEx(process, address, len(after), previous.value, C.byref(ignored)))
        api.check(k.FlushInstructionCache(process, address, len(after)))


def chain(root, previous):
    """The startup step with the chosen language in front, or the step itself when nothing was chosen."""
    language = load(root)
    if not language:
        return previous

    def initialized(owned):
        owned.game_language, owned.game_language_problem = language, ''
        try:
            if not present(root, language):
                raise ValueError(MISSING)
            _write(owned, language)
        except (OSError, RuntimeError, ValueError) as error:
            # The game then starts in the language it would have had anyway.
            owned.game_language, owned.game_language_problem = '', MISSING if str(error) == MISSING else FAILED
        if previous is not None:
            previous(owned)
    return initialized
