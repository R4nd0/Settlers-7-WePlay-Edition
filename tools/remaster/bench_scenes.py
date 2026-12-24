"""Fixed scenes of the evidence bench, chosen by looking at captured images (docs/REMASTER-BENCH.md).

A pose is camera position x, y, z and look-at point x, y, z in map units. The
path runs in a straight line from start to end, one equal step per game frame.
All scenes use one save and one paused turn: a second world in the same start
costs time, and the third one fails with today's scene host.
"floors" is the largest scatter of image differences between identical runs, with reserve.
"live" also records the view while the simulation runs on from that turn, so
it has to be the last scene.
"""
SAVE = dict(save=69, turn=56440)  # Forest Realm, large town of player 1, developed AI towns
FRAMES = 120


def floors(average, mean, changed, structure):
    return {'average_diff': average, **{f'{view}_{key}': value for view in ('still', 'path')
            for key, value in (('diff_mean', mean), ('diff_changed_pct', changed), ('dissimilarity', structure))}}


SCENES = {
    'town': dict(SAVE, title='Town', floors=floors(.7, 1.8, 4, .03), frames=FRAMES,
                 start=(66000, 85500, 7200, 66000, 90500, 4000), end=(63872, 86743, 6400, 62500, 90500, 4000)),
    'forest': dict(SAVE, title='Forest', floors=floors(2.5, 7, 22, .17), frames=FRAMES,
                   start=(75577, 58941, 6865, 73000, 62000, 4465), end=(73077, 60441, 6692, 70500, 63500, 4000)),
    'water': dict(SAVE, title='Water', floors=floors(1.4, 4.5, 15, .14), frames=FRAMES,
                  start=(45773, 81268, 7000, 44000, 87000, 3500), end=(48692, 82620, 7287, 47500, 88500, 4287)),
    'far': dict(SAVE, title='Far zoom', floors=floors(.4, 2, 2.5, .008), frames=FRAMES,
                start=(60000, 40000, 36000, 60000, 85000, 4000), end=(66000, 46000, 34000, 66000, 88000, 4000)),
    'units': dict(SAVE, title='Settlers, near', floors=floors(.35, 1.2, 2.5, .012), frames=FRAMES, live=True,
                  start=(129355, 83559, 5100, 127900, 82500, 4000), end=(128655, 83966, 4900, 127200, 83300, 4000)),
}
