"""Every launcher text is shown somewhere, and every {@label} in a text names an existing one."""
import json
import re
import unittest
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
DESKTOP=ROOT/'tools/desktop'
# Keys the code puts together: the prefix, and what may follow it (None: any name found in the sources).
BUILT={'phase_':None,'online_':None,'lobbyEvent_':None,'settingsRecoveryField_':None,
       'on12_uses_':None,'on12_missing_':None,'on12_refused_':None,'on12_frame_generation_':{'dlss','ml','31','none'},
       'remasterPart_':None}
# Sent by Windows or by an older installed backend, not by the current sources.
KEPT={'permissionFailed'}


def program():
    """The launcher without its self-tests: a text used only there is a dead text."""
    parts=[]
    for path in DESKTOP.glob('*.cs'):
        if path.name.endswith('Tests.cs'):continue
        text=path.read_text(encoding='utf-8-sig')
        if path.name=='Program.cs':text=text[:text.index('internal static int SelfTest(')]
        parts.append(text)
    return '\n'.join(parts)


class LauncherTextTests(unittest.TestCase):
    def setUp(self):
        self.texts={name:json.loads((DESKTOP/f'Strings.{name}.json').read_text(encoding='utf-8')) for name in ('de','en')}

    def test_every_text_is_used(self):
        source=program()
        backend='\n'.join(path.read_text(encoding='utf-8-sig') for path in (ROOT/'tools').rglob('*.py'))
        quoted=set(re.findall(r'"([A-Za-z][A-Za-z0-9_]*)"',source))
        sent=set(re.findall(r'[\'"]([A-Za-z][A-Za-z0-9_]*)[\'"]',backend))
        labels={key for texts in self.texts.values() for text in texts.values() for key in re.findall(r'\{@(\w+)\}',text)}
        def used(key):
            if key in quoted or key in labels or key in KEPT:return True
            if '_' in key and key in sent:return True
            return any(key.startswith(prefix) and (key[len(prefix):] in names if names else key[len(prefix):] in sent or key[len(prefix):] in quoted)
                       for prefix,names in BUILT.items())
        self.assertEqual([key for key in self.texts['en'] if not used(key)],[])

    def test_named_labels_exist_and_name_no_further_label(self):
        for language,texts in self.texts.items():
            for key,text in texts.items():
                for label in re.findall(r'\{@(\w+)\}',text):
                    self.assertIn(label,texts,f'{language}: {key}')
                    self.assertNotIn('{@',texts[label],f'{language}: {key}')

    def test_both_languages_take_the_same_values(self):
        for key,text in self.texts['en'].items():
            self.assertEqual(sorted(re.findall(r'\{\d\}',text)),sorted(re.findall(r'\{\d\}',self.texts['de'][key])),key)


if __name__=='__main__':unittest.main()
