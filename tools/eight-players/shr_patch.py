"""Shr.bba for up to eight players: two more player colours, and the texts of the new maps and filters."""
import hashlib
import json
from pathlib import Path
import sys
from xml.sax.saxutils import quoteattr

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / 'lan'))
from bba import Archive

COLOURS = (('Orange', 255, 128, 0), ('White', 255, 255, 255))
COLOUR_FILE = 'Config/PlayerColors.xml'
KEYMAP = 'Text/Keymap.xml'


def colours(raw):
    text = raw.decode('utf-8')
    names = [line.strip()[6:-7] for line in text.splitlines() if line.strip().startswith('<Name>')]
    if names != ['Grey', 'Red', 'Yellow', 'Green', 'Blue', 'Cyan', 'Magenta']:
        raise ValueError('PlayerColors.xml does not hold the seven original colours')
    end = '\r\n' if '\r\n' in text else '\n'
    items = ''.join(end.join((
        '  <NamedItem>', '   <BlockVersion name="NamedItem" version="1"/>', f'   <Name>{name}</Name>', '   <Item>',
        '    <BlockVersion name="Item" version="1"/>', '    <Alpha>255</Alpha>', f'    <Red>{r}</Red>',
        f'    <Green>{g}</Green>', f'    <Blue>{b}</Blue>', '   </Item>', '  </NamedItem>', '')) for name, r, g, b in COLOURS)
    at = text.rindex('</NamedItems>')
    return (text[:at] + items + ' ' + text[at:]).encode('utf-8')


def add_texts(raw, texts):
    """texts: {id: shown text}. New ids only; the file is UTF-8 with one <string> per id."""
    end = raw.rindex(b'</root>')
    lines = b''
    for key, shown in texts.items():
        if b'<string id=' + quoteattr(key).encode('utf-8') + b' ' in raw:
            raise ValueError(f'text exists already: {key}')
        if ']]>' in shown:
            raise ValueError(f'text cannot be stored: {key}')
        lines += (f'<string id={quoteattr(key)} MD5Hash="{hashlib.md5(key.encode()).hexdigest().upper()}" mod="20261231000000" '
                  f'WorkInProgress="" CharacterGroup="" LipSync="" ThroneRoom="" Comments="" Categories=""><![CDATA[{shown}]]></string>\r\n').encode('utf-8')
    return raw[:end] + lines + raw[end:]


def load_texts():
    return json.loads((HERE / 'texts.json').read_text(encoding='utf-8'))


def build(raw, texts=None):
    texts = load_texts() if texts is None else texts
    archive = Archive(raw)
    changes = {COLOUR_FILE: colours(archive.read(COLOUR_FILE)),
               KEYMAP: add_texts(archive.read(KEYMAP), {key: key for key in texts})}
    for name in archive.entries:
        parts = name.split('/')
        if len(parts) == 4 and parts[0] == 'Text' and parts[2:] == ['InGame', 'TranslationText.xml']:
            changes[name] = add_texts(archive.read(name), {key: shown.get(parts[1], shown['EN']) for key, shown in texts.items()})
    return archive.replace(changes)
