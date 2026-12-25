r"""Surfaces of small objects: which part of an atlas is which material, and our own drawn detail for them.

    python tools/remaster/props.py --output work/props [--archive <copy>/Base/BBA/Gfx.bba]

Used by the class maps of materials.py. The command writes a sheet of the drawn tiles and,
with an archive, every atlas beside its classes: private review material.

The small objects of the game share a few atlases, in which wood, rope, leather and clay
have the same brown. Colour alone cannot tell them apart, so the places are named by hand.
This file holds places only, nothing of the game. REGIONS and rule() run on the player's
PC with the standard library; tiles() needs numpy and runs when the payload is made.
"""
import argparse
import sys
from pathlib import Path

sys.path[:0] = [str(Path(__file__).resolve().parent)]

KEEP, STONE, PLASTER, BOARDS, TILE, STRAW, METAL, CANVAS, GLASS, ROPE, CLAY, WOOD, LEATHER = range(13)
NAMES = 'keep', 'stone', 'plaster', 'boards', 'tile', 'straw', 'metal', 'canvas', 'glass', 'rope', 'clay', 'wood', 'leather'
LETTER = dict(n=KEEP, d=TILE, t=STONE, b=BOARDS, s=STRAW, i=METAL, c=CANVAS, r=ROPE, k=CLAY, w=WOOD, l=LEATHER)
# A place: material letter (n = leave it), | when the grain runs along v, then left top right bottom in per cent. The first match counts.
PLACES = {
    'd_doodads': '''r|12.5 2 15.2 9.5, r|58.5 2.5 60.2 7.6, r15.7 96.5 27.2 99.7, r|16.5 91 22.5 96.5, i21.8 0 30.5 5.5, i27.3 6 32.2 12.5, i22 14.4 27.3 18,
        i7.5 12.5 12.5 17, i67 46 71 54, i3 74 9.3 78.3, i27 49.5 30 54, i33.8 60 35.6 63.3, i33 6.3 40.8 8, i33 9.7 40.8 11.2, i33 14.6 40.8 16.4, i2.5 5.8 12.3 7.3, i2.5 9.9 12.3 11.3,
        w|2.5 2.3 12.3 11.5, w|15.8 .5 27.5 19.5, w13 19.5 27 24.5, w27.5 14.8 32.7 24,
        w|33 .3 40.8 18.4, w41 0 52 3.8, c35.8 18.6 40.7 25.7, c40.8 14.8 48.3 25.7, w|48.3 12 52 28, w|52.2 .3 58.5 26, t61 .5 73 6, t87.5 0 100 10.5,
        s|73.2 .3 79.2 20.5, s65.5 6.8 71.6 10.6, w|78.8 5.3 81.3 10, w62 10.7 73 16, w58.5 17.2 73 21.2, w79 15.7 90 27.4, w|82.7 .2 85.8 15.6, i85.8 .2 87.5 15.6,
        t1.5 11.7 6.8 18.5, t.3 19.5 8 31, t34 26 42.3 33.8, t43 26.5 49.5 36.5, t35.7 34.2 42.7 45.3, s|0 32.5 19.8 46, s|20.5 32 33.5 46.8,
        c.8 47.2 19 56, w|42.9 37.4 54.1 57.8, w|35.9 45.5 43 65.3, w|43 58 51 64.5, w|33.8 40 35.4 60, w|54.3 45.8 64 64.7, w|64.7 38 66.7 65,
        w3 56.5 22 63.3, w|1 56 2.8 78.8, w|22.5 56 24 70, c10 64 22 89.5, c22 70.5 33 82, w33 66 42.3 75.5, s.5 78.5 9.8 87.5, w|27.6 85.2 36.2 99.7, c84.3 79 100 99.5''',
    'd_portelements': '''r|0 0 2 38.7, r|86.5 0 90 7.8, r|22 25.7 25.6 31, r22 33.3 26 39.8, r31.5 10 40.2 16.2, i23.3 .5 39.3 3, i40.2 .5 43 4, i44 .3 48.5 4.8, i49 .5 60.5 19,
        i82 7.5 90 15, i67.7 44.3 83.3 47.5, i77.5 65 81.8 69, i77.5 77 81.7 82.5, i81 63.5 83 82, i31.3 20.3 43.6 22, c2 .3 17 3.8, w2.2 4 17 12.3, w|17 0 18.6 13, t20 9 31 23.9,
        w|40.3 7.8 48.2 15, w|61 .3 67.5 7.6, w|62.8 8.3 67.5 32.3, w|67.8 8.5 72.2 30, s|77.6 9.3 82.1 24, w87 14.7 99.7 18.7, w|83.5 19 100 81.5, w|31.3 16.2 43.6 23.7,
        w26 24 40.3 34.3, w44.7 19.3 62.7 29.7, w5.7 32.6 22 39.2, c52 29.7 66.4 41, w|72.5 33 83 44.2, w71.5 47.5 83.3 49.6, t0 40 17 55, w17 40.5 26 54.7,
        w0 55 26.2 99.5, w|26 42 36.5 68.7, w30 38 66 48, w35 48.2 75 50.8, w48.5 50.8 83.5 60.8, w36.5 57 57 64, t38 64.2 77 99.5, t60 60 76.5 64, t77 83 90.5 100,
        w|26.8 76 36.6 99.5, w|77.5 69 81.5 77''',
    'd_tools_goods': '''r|21.7 47.8 35.7 49.8, s|18.5 17.7 35 27, s27 29.3 34.5 36.3, s|35 37.8 51.7 47.2, b|35.2 21.5 53.3 29, b|35.2 31.2 53.3 37.7, t6 24 17.5 36.5, t17.5 27.7 26.7 34.8,
        i21.7 40 34 41.4, i21.7 43 34 44.2, i21.7 46.4 34 47.7, b|21.7 40 34 47.7, c50 38.3 68.5 55.5, c41.5 82 53.5 94, c66 89 79 99.7, i36 47.5 47 49.8, i27 50.5 36.5 61, i30 68 47.5 70.6,
        w|22 50.5 26.5 62.3, b38.7 51.3 47.2 63.2, t1 56 10.5 77, t75.5 68 80.5 76.4, b50 56 60.5 62.3, b76 59.3 88.7 65, b|20 55 22 66, b|25.4 63.3 29.5 70.5, b|24 70.5 29.7 85.7,
        l48 62.5 59 73.5, l6.5 90 12 99.5, b30 71 47.5 74, b|12.5 72 20.5 83.5, b80.8 66 88.7 84, i12 83 16.7 93, b16.7 88.7 26 92.4, b12 93.5 40.5 99.6, b|85.8 87.7 91.7 96,
        i36 86 42 91, i69 54.5 74 64.7, i87 58.2 97 61.8, i66 65.2 75.7 69''',
    'c_trainingground_01': '''r|21.3 3.5 22.8 11.5, r|61.8 79.5 64.2 85.5, r|67.6 65.5 69.8 71, w|0 0 21 16, c23.5 0 35 24, c13.5 17 21.8 25.5, t0 15.3 10.3 26.7, i45 0 50 12, i52 0 65 21.9,
        w|78 3 79.7 20, w80 10.4 87 14.7, w|80 2.3 88.7 10.2, w|70 15.7 78 25, i50 22.2 65.5 25, i23.3 25 61.7 29.2, i88.3 19 99.7 37.4, t0 27 6.2 55.7, t8.7 27 18 36,
        t23.3 29.8 56.5 47.2, t78 20 81.7 38, i6.5 36.3 15.6 49, i11.5 43 23 57.5, i23 47.4 52.7 52, i73.5 25.5 78 34.3, c53 24 80 63, c26 64 49 86, c80 53 93.5 76.8,
        w|41.4 52.5 54.5 63.7, w|49.3 63.2 53.2 85.5, w|53.2 69.5 59 85.5, t80 38 100 52.8, l0 57.5 25.5 67.7, l4 70.7 25.3 92.3, c0 92.3 9.3 98, l66 86.5 99.8 99.7,
        w|60.2 65.5 67.6 72, w61.7 73 79 78.3, t70.8 79 100 86, t26 86.3 56.5 92, t9.6 92.7 39.7 99.6, t57 86 66 99.8''',
    'd_ship': '''r|31 70 34 84, r|42 70 45 84, r|53.5 70 56 84, r28 84 69 96, i6.2 32.5 10.5 38, i10.5 31 18.5 42, c1 .3 48 8, w3.5 11 94 43, w.5 45 79 65.5, w|79 40 100 75.5,
        w|1 66 14.5 100, w23 70 66.5 84, w|18 74 22.7 84, w|68 73 97 84.5, w|69.5 84.5 100 100''',
    'c_ornamentals': '''i0 0 14 13, i40.7 0 47.8 18, i0 16.5 30 47.7, i32 24 57.5 30.5, i57 29 66 47, i66 28 84.5 47.3, t14.5 0 42 17, t54.5 0 79 12, t31.5 18 69 24, t32.5 30.5 55 35.5,
        t31 36 56.5 47, t18.3 48.3 45.5 60, t0 54 19.5 71, t0 70.8 30 75''',
    'c_ornamentals_02': '''r|74 24.5 77 36.5, i77 25 98.5 98.5, i38 41 41.8 61, i4.5 56 13.5 61, i33 84.5 49 94, i36 94 63 99.5, i73 47 76 72, k50 28.5 63 69, k4.5 61.5 32 100, t0 0 60 13.5,
        t62.5 0 100 16.5, t6.5 14 29 36.5, t30 14.5 37 61, t42 14.5 49.5 52.5, t5 37 29 55.5, t53.5 15 62.8 28, t63 15 72.7 69.5, t0 8 5 100, t74 17 97 24, b|32.5 67.5 37.5 84.5,
        b|63.5 72 76.3 100, b|52.5 78 60 93.5''',
    'd_birdpark_01': '''w|36.7 0 38.5 16, t38.8 0 51.5 25, t59 0 90 18, t63 18.5 100 24, t74 23 100 33, t74.5 37 96 43, t78 43 99.5 47.3, t86.5 47.5 99.5 57, t80 47.8 86.5 61, t49.3 42 52.5 61,
        t11 92 30 100, t79.5 64 88 100, t90 82 99.7 99, k30 91 41 100''',
    'd_woodenfences': 'w0 0 56 20.5, w2 21 56 52, w|56 3 69 43.7, w|72.5 1 100 30.5',
    'd_signposts': 'r|58 1.5 60 14, w0 1.5 12.5 18.5, w|12.5 0 17.5 36, w18 1.5 29 27.5, w29.5 1.5 35 18.2, w|35.5 1 41.7 29.5, w42.3 1.5 52 25.5, w|52 .5 58 52.5, w62 21.5 73 32.5, t60.7 .5 73 11.8',
    'd_stonewalls': 't0 0 100 40, t71 38 100 50.5, t.5 78 81.5 99',
    'c_well': '''r|15.5 7 20 18, r|59.3 57 64 69.3, i29 12.7 36.5 19.6, i64.5 59 75.5 68, b|.5 7 15.5 20, t0 20.5 84.5 35.5, t0 56.5 58 69.5, t0 70.5 66 83.5, t0 84.5 84.5 98.5,
        b0 36.7 44.7 44, b0 44.5 32.5 55.7, b33 45 55.5 55.7, b56 50 66.5 55.3, b|82 69 85.5 83''',
    'd_executionerplace': '''r38 0 77.5 3.7, i12 19.7 28 30, i12 30 20 52, i62 22 78.5 74.7, w0 0 49 19.5, w|1.5 19.7 12.5 52, w20 21 61 55, w0 55 62 75, w0 75 100 99, w|78.5 5 88 19.5,
        w|78.5 24.5 88 75, w|88 0 100 75''',
    'd_bridge_base': '''i74 8.5 100 11.5, i74 47.5 100 50, i74 57.5 100 60.5, w4.5 0 49 10.8, w|49 0 74 18, w8.7 11.3 48.5 17.5, w|0 11 9.5 54, w|10 25.5 21 60, w22 18 48 98, w50 18 73 98,
        w|74 0 100 99, w|0 54.5 9 100, w|9.5 60.5 21.5 98''',
    'd_lighthousestone': 'w|67.5 5 75 34, t0 0 65 100, t80 0 100 36, d61 50 87 72, t61 36 90 50, t61 72 90 100',
    'd_lighthousewood': 'w47 0 100 23, w45.5 24 100 39, w|46 42 65 81, w45 81 100 100, w25 24 45 100, t0 0 25 100, t73 47 100 81',
    'd_statue_angle': 't0 0 100 100', 'd_statue_deamon': 't0 0 100 100', 'd_statue_gargoyle': 't0 0 100 100',
}


# Yards, stalls and tents whose pictures hold walls as well: only the places named here, the general rule for the rest.
AMONG_HOUSES = {
    's_camp_tent': '''n76 0 85 7.5, i75.5 24 80.5 35, s78.5 6.5 85.3 26, s85.3 6.5 90 18, r|92.5 8 100 58, c14 0 29 17.5, c80.5 12 92 58, c66 42 76 58, c0 21.5 37.5 63.5, c37.5 28 66.5 58,
        c0 63 41 100, c41 58 100 100''',
    's_marketplacebooth': '''n87 0 100 21, n73.5 29 82 58, n80 11 85 38, n82 28 100 68, n58 0 75 29.5, l41 0 58 12, l82 14 87.5 36.5, r|29 11 41.5 44, c82 88 100 99.5, c81.5 65 91 85.5, c73.5 74 81 93,
        c89.5 74 99.5 88, s73.5 94 82.5 100, s80 0 87 12, w0 26.5 14.5 37, w0 37 10.5 44, w19.5 44.5 33 56.5, w61 76.5 73 98, w14.5 .5 27 10, w|42.5 79.5 60 98.5''',
    's_marketplace_01': '''w|58 43 67 67.5, s71.5 11 75.5 21, c59 15 72 35, n74 0 100 31, n50 28 58.5 38, c50.3 36 75 69.5, c50 69.5 70 100, c70 73.5 89 100''',
    'g_constructionsite': '''r|33 78 38 98, r46.5 59.5 59 66, s|81 28 86 49, s73 34.5 79.5 39, c43 43.5 56 55, c60 54.5 76 70, i46 66.5 53 77, b12 11 38 26.5, b10.5 26.5 38 36.5, b13 36.5 28.5 46.5,
        b15.5 46.5 32.5 54, b|15 54 46 75, b|1 69 10.5 97, b|12.5 76 20.5 96.5, b|23 76 32 97, b|38.5 80 44.8 97, b|47 79 53 96, w|53.5 67 63.5 96.5, b|76.5 57 96 81, b|63.5 82 94 97,
        b|3.5 37 12 53, b66 39 81 50, b|40 35 48 47, n0 0 100 100''',
    'g_fabric_roof_01': '''c0 0 26 31, c27 0 57.5 27, c58 0 77.5 16.5, c78 0 89 16, c90 .5 99.5 13.5, c58 17.5 72 34, c74 27.5 97.5 52, c0 48 20 67.5, c16 53 30 66, c30.5 41 57 59, c42 26 57 42,
        c0 68 20.5 89, c6 59.5 50 98.5, c51.5 75 68 98.5, t57 50 85 66.5, d68.5 84.5 99.5 99.5, b0 32 40 52, b55.5 35 73.5 48, b|84.5 14.5 99 26, n0 0 100 100''',
    'd_villagefortification': '''i32 51.5 53 75.5, w|0 44 10.2 100, w|71 26.5 99.5 51.7, w|77 4 99 25, w|54 28 69.5 52, w10.3 52 27.5 64, w|28 52 38 62, w39 80 67.5 99, w70 80 100 99,
        w|70 52 82.5 66, w|84 60.5 99 71''',
    'c_birdpark_01': '''i36.5 0 43.5 21, i21.5 36 26 57, i26.5 38 37 57.5, i8 57 16 76, i21 57 60 73, i8.5 67 10.5 81, i8.5 33 22 56, i14 23 22 31, t43 0 100 33.5, t44 20 61 36, t0 22.5 8 59, w|0 59 8 82,
        t74 33.5 99.5 44, t77 44.5 100 80, t15 72 22 77, t22 73 38 89, t38 73 51 85.5, t0 89.5 41 100, t41 86 66.5 98.5, n0 0 100 100''',
    'd_wallsegments_palisade': 'i32 34 36 39',
}
MORE_CAMP = 'w|93.8 63 98.8 78.5, w34.5 75 43.5 80, w|34.5 80.5 40 85.5, w|43.5 69.5 46 81.5, i26 73.7 34.2 75.2, i26 77 34.2 78.3, i26 81.8 34.2 83, w|26 73.5 34.2 85.5, w70 63.5 79.3 67.7, n26 64 49 86, '  # the same camp picture among the houses
CART = '''c79 0 98.5 27, c0 23 8.5 44.5, c18.5 25 28 44.5, l92.5 64 100 88, b|0 45 27 75.5, b|8.5 14.5 18.5 44.5, b|28 21.5 42 60, b|28.5 44.5 54 61, b27 3 77 18, b54 31 78.5 61.5, b27 61.5 53.5 79.5,
    b52 70 76.5 79.5, b|27 80 49.5 100, b52.5 80 76 100'''
AGED = 's_marketplacebooth', 'd_villagefortification', 'd_wallsegments_palisade', 'd_bridge_trade', 'd_bridgemilitary'  # old boards everywhere


def parse(text, first=()):
    """[(class, left, top, right, bottom, angle)] for a class map; the last match counts. angle None: measured in the picture."""
    result = list(first)
    for item in reversed(text.split(',') if text else ()):
        item = item.strip()
        box = [float(v) / 100 for v in item[1:].lstrip('|').split()]
        kind = LETTER[item[0]]
        result.append((kind, *box, 4 if item[1] == '|' else 0 if kind in (WOOD, BOARDS, ROPE, STRAW, CANVAS) else None))
    return result


WHOLE = 0.0, 0.0, 1.0, 1.0, None
REGIONS = {f'textures/doodads/{name}_d': parse(text, [(KEEP, *WHOLE)]) for name, text in PLACES.items()}
REGIONS['textures/units/t_merchant_cart_d'] = parse(CART)
for _name, _more in ('d_bridge_base', ''), ('d_ship', ''), ('c_trainingground_01', MORE_CAMP):  # the same pictures again
    REGIONS[f'textures/buildings/{_name}_d'] = parse(_more + PLACES[_name], [(KEEP, *WHOLE)])
SCALE = {  # metres a picture is wide on its models, where material_regions.py has none
    'textures/buildings/d_bridge_base_d': 11.4, 'textures/buildings/d_ship_d': 30.2, 'textures/doodads/d_birdpark_01_d': 14.8,
}
for _name in (*AMONG_HOUSES, *AGED):  # ((from, to), ...) changes one class of the general rule into another
    REGIONS[f'textures/buildings/{_name}_d'] = parse(AMONG_HOUSES.get(_name, ''), [((BOARDS, WOOD), *WHOLE)] if _name in AGED else [])


def rule(kind, r, g, b):
    """Whether a cell of this mean colour can be the material named for its place."""
    high, low = max(r, g, b), min(r, g, b)
    if high < 10:
        return kind == METAL  # the empty ground of cut-outs
    grey = (high - low) / high
    if kind in (WOOD, BOARDS):
        return not (b > r * .95 and grey < .25 and high > 60) and not (g > r * 1.04 and grey > .3)  # iron bands; moss and leaves
    return kind in (CANVAS, METAL, STONE, TILE) or not (g > r * 1.15 and grey > .35)


def field(size, across, down, seed):
    """Periodic smooth noise with its own cell count per axis, mean 0, deviation 1."""
    import numpy as np
    def spread(a, cells, axis):
        at = np.arange(size) * cells / size
        n = at.astype(int)
        t = at - n
        t = (t * t * (3 - 2 * t)).reshape((-1, 1) if axis == 0 else (1, -1))
        return np.take(a, n % cells, axis) * (1 - t) + np.take(a, (n + 1) % cells, axis) * t
    out = spread(spread(np.random.default_rng(seed).normal(size=(down, across)), down, 0), across, 1)
    return (out - out.mean()) / out.std()


def finish(height, tone, slope=1.0, contrast=.4):
    """The common layout of the own textures: slope x, slope y, tone, height; every channel has mean .5."""
    import numpy as np
    dx, dy = (np.roll(height, -1, a) - np.roll(height, 1, a) for a in (1, 0))
    scale = slope / (3 * np.sqrt((dx ** 2 + dy ** 2).mean()) + 1e-9)
    unit = lambda v: (v - v.mean()) / (v.std() + 1e-9)
    image = np.dstack([np.tanh(-dx * scale * 1.2) / 2, np.tanh(dy * scale * 1.2) / 2, np.tanh(unit(tone) * .55) * contrast, np.tanh(unit(height) * .5) * .45])
    return np.clip(image - image.mean((0, 1)) + .5, 0, 1).astype(np.float32)


def wood(size, seed=101):
    """Weathered board, grain along u: fine and broad fibres bent round knots, and thin dry cracks."""
    import numpy as np
    rng = np.random.default_rng(seed)
    y, x = np.mgrid[:size, :size] / size
    bend, knot = .01 * field(size, 3, 4, seed + 1), np.zeros((size, size))
    for kx, ky, r in zip(rng.random(5), (np.arange(5) + rng.random(5) * .6) / 5, .012 + .012 * rng.random(5)):
        dx, dy = (x - kx + .5) % 1 - .5, (y - ky + .5) % 1 - .5
        bend += np.tanh(dy / r * 1.5) * r * .9 * np.exp(-(dx / (r * 3.4)) ** 2 - (dy / (r * 3)) ** 2)
        knot += np.exp(-((dx / (r * 1.4)) ** 2 + (dy / (r * .8)) ** 2) ** 2)
    def streak(across, down, n):
        lines = field(size, across, down, seed + n)
        at = ((y - bend) % 1) * size
        a = at.astype(int)
        t, cols = at - a, np.arange(size)[None, :]
        return lines[a % size, cols] * (1 - t) + lines[(a + 1) % size, cols] * t
    edge = lambda v: np.tanh(v * 1.8)  # painted: strokes with an edge instead of a wash
    fibre = edge(streak(3, 12, 2)) * .5 + edge(streak(5, 30, 3)) * .7 + edge(streak(8, 62, 4)) * .6
    crack = np.zeros((size, size))
    for cx, cy, half, slant in zip(rng.random(14), (np.arange(14) + rng.random(14)) / 14, .05 + .13 * rng.random(14), rng.normal(size=14) * .03):
        dx = ((x - cx + .5) % 1 - .5) / half
        dy = (y - cy - slant * half * dx - bend * .6 + .5) % 1 - .5
        crack = np.maximum(crack, np.clip(1 - np.abs(dy) * size / 3, 0, 1) * np.clip(1 - dx * dx, 0, 1))
    return finish(fibre * .3 - crack * 1.6 - knot * .3, fibre * .8 + field(size, 3, 3, seed + 7) * .3 - crack * 2.6 - knot * 1.4, .9, .42)


def canvas(size, seed=131):
    """Tent cloth: a visible coarse weave, uneven threads, soft creases and stains."""
    import numpy as np
    y, x = np.mgrid[:size, :size] / size
    n = 44  # threads of 4.5 cm: finer ones would never reach a pixel
    a, b = np.sin(np.pi * n * (x + .004 * field(size, 6, 6, seed))), np.sin(np.pi * n * (y + .004 * field(size, 6, 6, seed + 1)))
    over = a * b > 0
    weave = np.where(over, np.abs(a), np.abs(b)) ** .7
    thread = np.where(over, field(size, 5, n * 2, seed + 2), field(size, n * 2, 5, seed + 3))
    crease = 1 - np.abs(np.tanh(field(size, 4, 3, seed + 4) * 2.2))
    return finish(weave * .5 + crease * .5 + thread * .08, weave * 1.1 + thread * .7 + field(size, 4, 4, seed + 5) * .6 - crease * .8, .8, .38)


def rope(size, seed=151):
    """Loose hemp hairs along u. The strands themselves are painted in the atlases, some twisted left, some right."""
    import numpy as np
    y = np.mgrid[:size, :size][0] / size
    def hairs(count, n):
        sway = .012 * field(size, 6, 7, seed + n) + .006 * field(size, 13, 9, seed + n + 1)
        at = ((y + sway) % 1 * size).astype(int) % size
        return np.tanh(field(size, 12, count, seed + n + 2)[at, np.arange(size)[None, :]] * 1.6)
    hair = np.maximum(hairs(46, 1), hairs(60, 11)) + hairs(90, 21) * .6
    return finish(hair, hair + field(size, 9, 9, seed + 4) * .4, 1, .42)


def clay(size, seed=211):
    """Fired clay: smooth, with turning marks, pores and worn spots."""
    import numpy as np
    turn = field(size, 2, 20, seed) * .5 + field(size, 3, 47, seed + 1) * .25
    worn = field(size, 6, 6, seed + 2) * .6 + field(size, 15, 15, seed + 3) * .35
    from materials import facets
    pore = np.clip(1 - facets(size, 34, seed + 4)[1] / .12, 0, 1) * np.clip(field(size, 9, 9, seed + 5) - .6, 0, 1)
    return finish(turn * .3 + worn * .2 - pore * .9, turn * .5 + worn - pore * 1.8, .5, .3)


def leather(size, seed=231):
    """Hides: a pebbled face in soft folds, lighter where it is worn."""
    import numpy as np
    from materials import facets
    pebble, fine = (np.clip(facets(size, cells, seed + cells)[1] / .4, 0, 1) ** .5 for cells in (26, 47))
    fold = np.exp(-(field(size, 4, 3, seed + 1) + field(size, 9, 7, seed + 2) * .5) ** 2 * 1.5)
    grain = pebble * .6 + fine * .4
    return finish(grain * .5 - fold * .5, grain * .8 - fold * .6 + field(size, 6, 6, seed + 3) * .16, .7, .32)


def tiles(size=448):
    """{class: (size x size x 4 in 0..1, metres along u)}: slope x, slope y, tone, height; repeating on all sides."""
    return {CANVAS: (canvas(size), 2.0), ROPE: (rope(size), 2.0), CLAY: (clay(size), 2.0), WOOD: (wood(size), 2.0), LEATHER: (leather(size), 2.0)}


def paint(base, picture, cells=256):
    """Classes over the picture of an atlas, for the eye."""
    from PIL import Image
    colours = {KEEP: (0, 0, 0), TILE: (255, 60, 40), STONE: (120, 220, 140), BOARDS: (255, 130, 0), STRAW: (255, 230, 0), METAL: (60, 120, 255), CANVAS: (255, 255, 255), ROPE: (255, 0, 220), CLAY: (255, 60, 40), WOOD: (150, 80, 20), LEATHER: (0, 220, 230)}
    small, shown = picture.resize((cells, cells), Image.BOX), Image.new('RGB', (cells, cells))
    for y in range(cells):
        for x in range(cells):
            u, v = (x + .5) / cells, (y + .5) / cells
            kind, angle = next(((k, a) for k, left, top, right, bottom, a in reversed(REGIONS[base]) if not isinstance(k, tuple) and left <= u < right and top <= v < bottom), (KEEP, None))
            if kind and rule(kind, *small.getpixel((x, y))):
                shown.putpixel((x, y), tuple(int(c * (.6 if angle == 4 and y % 4 < 2 else 1)) for c in colours[kind]))
    return Image.blend(picture, shown.resize(picture.size, Image.NEAREST), .5)


def main(argv=None):
    import numpy as np
    from PIL import Image
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--archive', type=Path)
    args = parser.parse_args(argv)
    args.output.mkdir(parents=True, exist_ok=True)
    ground = {WOOD: (.45, .32, .2), CANVAS: (.7, .62, .46), ROPE: (.6, .46, .28), LEATHER: (.6, .42, .3), CLAY: (.62, .36, .22)}
    made = tiles()
    sheet = Image.new('RGB', (3 * 448, 2 * 448))
    for n, (kind, (tile, _)) in enumerate(made.items()):
        t = tile - .5
        light = 1 + (t[..., 0] * -.6 + t[..., 1] * .7) * .9 + t[..., 2] * .9 + t[..., 3] * .3
        sheet.paste(Image.fromarray((np.clip(np.array(ground[kind]) * light[..., None], 0, 1) * 255).astype(np.uint8)), (n % 3 * 448, n // 3 * 448))
    sheet.save(args.output / 'tiles.png')
    if args.archive:
        sys.path[:0] = [str(Path(__file__).resolve().parents[1] / 'lan')]
        import assets_formats as formats
        import assets_inventory as inventory
        source, best = inventory.Source(args.archive), {}
        try:
            for name in source.names('.dds'):
                base = formats.family(name)[0]
                if base in REGIONS:
                    data = source.read(name)
                    best[base] = max(best.get(base, (0, b'')), (formats.dds(data)['width'], data))
        finally:
            source.close()
        for base, (_, data) in best.items():
            picture = inventory.picture(data).convert('RGB').resize((1024, 1024), Image.BICUBIC)
            both = Image.new('RGB', (2048, 1024))
            both.paste(picture, (0, 0))
            both.paste(paint(base, picture), (1024, 0))
            both.save(args.output / (base[9:].replace('/', '-') + '.jpg'), quality=88)
        print('atlases', len(best), 'of', len(REGIONS))


if __name__ == '__main__':
    main()
