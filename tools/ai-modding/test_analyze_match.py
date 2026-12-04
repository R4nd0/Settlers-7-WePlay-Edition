"""The match analysis reads synthetic observer output without game data."""
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import analyze_match as analysis

SCORES = """setup-start
setup-ready
start,0,10,6,0,0,0,0,0
progress,1000,10,6,0,1,0,0,0
progress,2000,10,6,1,2,0,0,0
end,2500,10,6,6,2,1,0,1
"""

TELEMETRY = """player,0,1,3,Kingfredo
player,0,2,4,Field Marshal Ludowig
player,0,3,5,Princess Zoe
player,0,4,6,King Balderus
goods,0,1,Beer,0,0,0,0,1
goods,500,1,Beer,4,6,0,0,1
goods,1000,1,Beer,2,2,8,1,2
goods,1500,1,Beer,5,7,8,0,2
goods,2000,1,Beer,3,1,9,0,3
goods,0,2,Plank,10,0,0,0,1
goods,1000,2,Plank,14,20,0,0,1
goods,2000,2,Plank,18,45,0,0,1
tech,0,Slot1,Ornamentation,Available,0
tech,500,Slot1,Ornamentation,Researched,3
tech,1200,Slot1,Ornamentation,Assigned,3
tech,600,Slot2,Geology,Researched,4
tech,1400,Slot2,Geology,Assigned,4
tech,1500,Slot3,"Victory, Point",Assigned,3
trade,0,T1,Harbour,0
trade,800,T1,Harbour,3
trade,1800,T1,Harbour,4
expedition,0,1,-1
expedition,700,1,5
expedition,800,1,-1
expedition,1700,2,5
military,0,1,0,0,1,0,1
military,1000,1,12,6,1,1,2
military,2000,1,4,2,1,1,2
units,1000,1,Pikeman,6,6
units,2000,1,Pikeman,2,7
military,1000,2,20,10,2,1,1
territory,0,1,1
territory,1000,1,3
territory,2000,1,2
territory,0,2,1
territory,2000,2,2
sector,0,10,3,-1
sector,0,11,0,-1
sector,0,12,4,-1
sector,500,11,3,0
sector,1000,12,3,4
sector,1800,12,4,3
defence,500,1,0,0,4
defence,1000,1,1,1,3
defence,1500,1,2,1,2
defence,500,2,0,0,3
defence,1000,2,0,0,2
defence,1500,2,1,0,2
civil,500,1,0,0,0,0,0,0,0,0
civil,1000,1,1,0,2,0,0,0,0,0
civil,2000,1,1,1,1,0,0,3,0,0
workshops,500,1,Coinage,0
workshops,1500,1,Coinage,2
vp,700,11,Most trade posts,3
vp,1800,11,Most trade posts,3;4
vp,900,12,Victory Point technology,4
"""


class AnalyzeMatchTests(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.case = Path(self.directory.name) / 'case-01'
        self.case.mkdir()
        (self.case / analysis.SCORE_FILE).write_text(SCORES, encoding='ascii')
        (self.case / analysis.TELEMETRY_FILE).write_text(TELEMETRY, encoding='utf-8')

    def tearDown(self):
        self.directory.cleanup()

    def summary(self):
        return analysis.summarize(*analysis.load_case(self.case), None, 1000)

    def test_research_order_and_start(self):
        teams = self.summary()['teams']
        kingfredo = [(tech['technology'], tech['turn'], tech['started']) for tech in teams[1]['research']]
        self.assertEqual(kingfredo, [('Ornamentation', 1200, 500), ('Victory, Point', 1500, None)])
        self.assertEqual([tech['technology'] for tech in teams[2]['research']], ['Geology'])

    def test_trade_gains_losses_and_expeditions(self):
        teams = self.summary()['teams']
        self.assertEqual([(e['turn'], e['change']) for e in teams[1]['trade_events']],
                         [(800, 'gained'), (1800, 'lost')])
        self.assertEqual(teams[2]['trade_posts_held'], 1)
        self.assertEqual(teams[1]['trade_posts_held'], 0)
        self.assertEqual((teams[1]['expeditions'], teams[2]['expeditions']), (1, 1))

    def test_round_production_and_running_total(self):
        economy = self.summary()['teams']
        beer = economy[1]['economy']['Beer']
        # Rounds end at 1000 (8 produced) and 2000 (9 produced); 1 more in the running round.
        self.assertEqual(beer['produced'], 18)
        self.assertEqual(beer['per_1000_turns'], 9.0)
        self.assertEqual(beer['stock'], {1000: 2, 2000: 3})
        self.assertEqual(beer['lost'], 1)
        plank = economy[2]['economy']['Plank']
        self.assertEqual(plank['produced'], 45)

    def test_military_strength_and_units(self):
        army = self.summary()['teams'][1]['military']
        self.assertEqual((army['peak_strength'], army['peak_turn'], army['final_strength']), (12, 1000, 4))
        self.assertEqual((army['final_generals'], army['final_strongholds'], army['final_camps']), (1, 1, 2))
        self.assertEqual(army['units']['Pikeman'], {'current': 2, 'peak': 6, 'trained': 7, 'gone': 5})
        self.assertEqual(army['strength'], {1000: 12, 2000: 4})
        self.assertIsNone(self.summary()['teams'][3]['military'])

    def test_territory_and_sector_changes(self):
        teams = self.summary()['teams']
        land = teams[1]['territory']
        self.assertEqual((land['final_sectors'], land['peak_sectors'], land['peak_turn']), (2, 3, 1000))
        self.assertEqual([(e['turn'], e['change'], e.get('from') or e.get('to')) for e in land['events']],
                         [(500, 'gained', 'neutral'), (1000, 'gained', 'Field Marshal Ludowig'),
                          (1800, 'lost', 'Field Marshal Ludowig')])
        self.assertEqual([(e['turn'], e['change']) for e in teams[2]['territory']['events']],
                         [(1000, 'lost'), (1800, 'gained')])

    def test_fortification_timing_against_threat(self):
        teams = self.summary()['teams']
        early, timely = teams[1]['defence'], teams[2]['defence']
        self.assertEqual((early['first_fortification_turn'], early['enemy_steps_at_first_fortification']), (1000, 3))
        self.assertTrue(early['early'])
        self.assertEqual(early['first_threat_turn'], 1500)
        self.assertEqual((timely['first_fortification_turn'], timely['early']), (1500, False))
        self.assertEqual(timely['first_threat_turn'], 1000)

    def test_church_branch_office_clerics_and_merchants(self):
        clergy = self.summary()['teams'][1]['civil']
        self.assertEqual((clergy['first_churches_turn'], clergy['first_branch_offices_turn']), (1000, 2000))
        self.assertEqual((clergy['first_novices_turn'], clergy['peak_novices']), (1000, 2))
        self.assertEqual((clergy['first_merchants_turn'], clergy['peak_merchants']), (2000, 3))
        self.assertEqual(clergy['clerics'], {1000: 2, 2000: 1})
        self.assertEqual(clergy['merchants'], {1000: 0, 2000: 3})

    def test_scores_and_winner(self):
        summary = self.summary()
        self.assertEqual(summary['winner_team'], 1)
        self.assertEqual(summary['teams'][1]['final_points'], 6)
        self.assertEqual(summary['teams'][1]['first_point_turn'], 2000)
        self.assertEqual(summary['teams'][2]['first_point_turn'], 1000)

    def test_report_and_comparison(self):
        output = Path(self.directory.name) / 'report.md'
        analysis.main([str(self.case), str(self.case), '--output', str(output), '--goods', 'all'])
        report = output.read_text(encoding='utf-8')
        self.assertIn('Winner: Kingfredo.', report)
        self.assertIn('Research order: Ornamentation (1200, started 500), Victory, Point (1500).', report)
        self.assertIn('## Comparison', report)
        self.assertIn('1000 gained sector 12 from Field Marshal Ludowig', report)
        self.assertIn('Military: weighted strength peak 12 at turn 1000', report)
        self.assertIn('Church first at turn 1000, branch office first at turn 2000', report)
        self.assertIn('Workshops over time: Coinage 500: 0, 1500: 2.', report)
        self.assertIn('Victory points held at the end: Most trade posts (since 1800).', report)

    def test_missing_telemetry_still_reports_scores(self):
        (self.case / analysis.TELEMETRY_FILE).unlink()
        summary = self.summary()
        self.assertEqual(summary['teams'][1]['name'], 'Team 1')
        self.assertEqual(summary['teams'][1]['final_points'], 6)


if __name__ == '__main__':
    unittest.main()
