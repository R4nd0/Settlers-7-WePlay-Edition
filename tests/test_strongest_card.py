import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT), str(ROOT / 'tools/installer'), str(ROOT / 'tools/lan'), str(Path(__file__).parent)]
import gold_graphics as gold
import graphics_choice as choice
import graphics_profile as graphics
import platform_standalone
import strongest_card as strongest
import test_graphics_profile as fixtures

NAME, UUID = strongest.FILTERS


def card(name, kind='discrete', memory=16, uuid=1, api=(1, 4)):
    return dict(name=name, kind=kind, memory=memory << 30, uuid=f'{uuid:032x}', api=list(api))


RX = card('AMD Radeon RX 9070 XT')
CHIP = card('AMD Radeon(TM) Graphics', 'integrated', 64, 2)


def passes(card, environment):
    """DXVK 3.1.1's own test (dxvk_device_filter.cpp)."""
    return environment.get(NAME, '') in card['name'] and environment.get(UUID, '') in card['uuid']


class Pick(unittest.TestCase):
    def test_discrete_before_integrated_then_memory_in_any_order(self):
        small = card('NVIDIA GeForce GTX 1050', memory=2, uuid=3)
        for found in ([RX, CHIP, small], [CHIP, small, RX], [small, RX, CHIP]):
            self.assertEqual(strongest.pick(found), RX)
        self.assertEqual(strongest.filters([CHIP, small]), {NAME: small['name']})

    def test_nothing_to_choose_leaves_dxvk_alone(self):
        for found in ([], [RX], [CHIP], [card('Old A', api=(1, 2)), card('Old B', api=(1, 2), uuid=2)]):
            self.assertEqual(strongest.filters(found), {})

    def test_a_card_too_old_for_the_variant_is_not_forced(self):
        old = card('NVIDIA GeForce GTX 780', api=(1, 2))
        self.assertEqual(strongest.pick([old, CHIP]), CHIP)
        self.assertEqual(strongest.pick([old, CHIP], 'gplasync'), CHIP)
        self.assertEqual(strongest.pick([old, CHIP], 'async'), old)

    def test_the_filter_leaves_exactly_the_picked_card(self):
        plain, twin = card('AMD Radeon RX 9070', memory=24, uuid=3), card(RX['name'], uuid=4)
        for found in ([RX, CHIP], [CHIP, RX], [RX, twin], [plain, RX], [RX, plain, CHIP]):
            environment = strongest.filters(found)
            self.assertEqual([c for c in found if passes(c, environment)], [strongest.pick(found)])
        self.assertNotIn(UUID, strongest.filters([RX, CHIP]))
        self.assertEqual(strongest.filters([RX, twin])[UUID], RX['uuid'])
        self.assertEqual(strongest.filters([card('Same', uuid=0), card('Same', uuid=0)]), {NAME: 'Same'})

    def test_a_named_card_stays_and_is_not_even_looked_up(self):
        with patch.object(strongest, 'cards', side_effect=AssertionError):
            for name in (NAME, NAME.lower(), UUID):
                self.assertEqual(strongest.automatic({name: 'x'}), {name: 'x'})


class Cards(unittest.TestCase):
    def answer(self, cards, code=0):
        return SimpleNamespace(returncode=code, stdout=json.dumps(dict(format=strongest.FORMAT, cards=cards)).encode())

    def test_child_answer_is_checked(self):
        with patch.object(subprocess, 'run', return_value=self.answer([RX, CHIP])) as run:
            self.assertEqual(strongest.cards(), [RX, CHIP])
        self.assertIn('timeout', run.call_args.kwargs)

    def test_every_failure_means_no_cards(self):
        bad = [self.answer([RX], 1), self.answer([dict(RX, name='a\nb')]), self.answer([dict(RX, kind='cpu')]),
               self.answer([dict(RX, memory='1')]), self.answer([dict(RX, uuid='xyz')]), self.answer('x'), self.answer([3]),
               self.answer([RX] * 17), SimpleNamespace(returncode=0, stdout=b''), SimpleNamespace(returncode=0, stdout=b'[]'),
               SimpleNamespace(returncode=0, stdout=b'\xff')]
        for result in bad:
            with patch.object(subprocess, 'run', return_value=result):
                self.assertEqual(strongest.cards(), [])
        for error in (OSError('x'), subprocess.TimeoutExpired('x', 15)):
            with patch.object(subprocess, 'run', side_effect=error):
                self.assertEqual(strongest.cards(), [])

    def test_this_pc_answers_without_an_exception(self):
        self.assertIsInstance(strongest.cards(), list)


class Launch(unittest.TestCase):
    """What the game's DXVK gets, per edition and variant."""
    snapshot = fixtures.GraphicsProfileTests.snapshot
    install = fixtures.GraphicsProfileTests.install
    state_dir = fixtures.GraphicsProfileTests.state_dir

    def setUp(self):
        fixtures.GraphicsProfileTests.setUp(self)
        self.install()
        cards = patch.object(strongest, 'cards', return_value=[RX, CHIP])
        self.cards = cards.start()
        self.addCleanup(cards.stop)

    def save(self, name):
        path = self.root / choice.CHOICE_FILE
        path.parent.mkdir(exist_ok=True)
        path.write_bytes(graphics.encoded(dict(format=choice.FORMAT, choice=name)))

    def test_ubisoft_and_steam_automatic_in_every_dxvk_variant(self):
        for renderer in ('dxvk', *graphics.ASYNC_RENDERERS):
            environment = choice.saved_launch_environment(self.root, {'PATH': 'x', NAME: 'stale'}, renderer=renderer)
            self.assertEqual(environment[NAME], RX['name'], renderer)

    def test_windows_direct3d_gets_no_filter(self):
        for renderer in ('native', 'on12'):
            self.assertNotIn(NAME, choice.saved_launch_environment(self.root, {}, renderer=renderer))
        self.cards.assert_not_called()

    def test_explicit_choice_stays(self):
        self.save(CHIP['name'])
        self.assertEqual(choice.saved_launch_environment(self.root, {})[NAME], CHIP['name'])
        self.assertNotIn(NAME, choice.saved_launch_environment(self.root, {}, renderer='async'))
        self.cards.assert_not_called()

    def test_one_card_or_none_starts_as_before(self):
        for found in ([], [RX]):
            self.cards.return_value = found
            self.assertNotIn(NAME, choice.saved_launch_environment(self.root, {}))

    def test_dialog_start_with_automatic(self):
        answer = SimpleNamespace(returncode=0, stdout=graphics.encoded(dict(format=choice.FORMAT, choice=None)), stderr=b'')
        with patch.object(subprocess, 'run', return_value=answer), \
                patch.object(choice.display, 'enumerate_displays', return_value=[]):
            self.assertEqual(choice.choose_launch_environment(self.root, {})[NAME], RX['name'])

    def gold(self, name=None, renderer='dxvk'):
        import quality_settings
        selected = dict(format=choice.FORMAT, choice=name)
        with patch.object(gold, 'checked_root', return_value=self.root), patch.object(choice, '_load_choice', return_value=selected), \
                patch.object(quality_settings, 'prepare'):
            environment = gold.launch_environment(self.root, {NAME: 'stale'}, renderer=renderer)
            options = gold.launch_options(self.root) if renderer == 'dxvk' else None
        exe = self.root / 'Settlers7R.exe'
        exe.with_name('dxvk.conf').touch()
        return platform_standalone.launch_environment(dict(edition='gold'), exe, environment, graphics_options=options)

    def test_gold(self):
        for renderer in ('dxvk', *graphics.ASYNC_RENDERERS):
            self.assertEqual(self.gold(renderer=renderer)[NAME], RX['name'], renderer)
        self.assertNotIn(NAME, self.gold(renderer='native'))
        self.assertEqual(self.gold(CHIP['name'])[NAME], CHIP['name'])
        twin = card(RX['name'], uuid=4)
        self.cards.return_value = [RX, twin]
        environment = self.gold()
        self.assertEqual([c for c in (RX, twin) if passes(c, environment)], [RX])
        self.cards.return_value = []
        self.assertNotIn(NAME, self.gold())


class Bench(unittest.TestCase):
    def test_same_choice_and_the_used_card_from_dxvks_log(self):
        from tools.remaster import bench_session as bench
        with tempfile.TemporaryDirectory() as folder, patch.object(strongest, 'cards', return_value=[RX, CHIP]):
            folder = Path(folder)
            self.assertIsNone(bench.used_card(folder))
            self.assertEqual(bench.dxvk_card(folder, folder), {NAME: RX['name'], 'DXVK_LOG_PATH': str(folder)})
            (folder / 'LocalData').mkdir()
            (folder / choice.CHOICE_FILE).write_bytes(graphics.encoded(dict(format=choice.FORMAT, choice=CHIP['name'])))
            self.assertEqual(bench.dxvk_card(folder, folder)[NAME], CHIP['name'])
            (folder / 'Settlers7R_d3d9.log').write_text(
                'info:  Found device: AMD Radeon RX 9070 XT (AMD proprietary driver 2.0.424)\n'
                'info:  Found device: AMD Radeon(TM) Graphics (AMD proprietary driver 2.0.353)\n'
                'info:  Creating device:\ninfo:  AMD Radeon(TM) Graphics:\ninfo:    Driver   : x\n')
            self.assertEqual(bench.used_card(folder), dict(found=[RX['name'], CHIP['name']], used=CHIP['name']))


if __name__ == '__main__':
    unittest.main()
