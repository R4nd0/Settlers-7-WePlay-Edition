//! Roads: which sectors they join, new roads along easy ground, and the ground below them.
use crate::{num, land, map::Map, objects::Object, objects::CAMPS, objects::STREETS, Res};
use std::{
    cmp::Reverse,
    collections::{BTreeMap, BTreeSet, BinaryHeap, HashMap},
};

type Point = (f32, f32);
type Key = (u32, u32);

/// Half the width of the freed ground in cells, and of the slope beside it.
const WIDTH: f32 = 2.5;
const SHOULDER: f32 = 7.0;
/// Steepest new road, as height over length. The shipped ones reach 0.44 in one of twenty pieces.
const STEEP: f32 = 0.28;

fn key(p: Point) -> Key {
    (p.0.to_bits(), p.1.to_bits())
}

fn point(k: Key) -> Point {
    (f32::from_bits(k.0), f32::from_bits(k.1))
}

fn root(parent: &mut [usize], mut a: usize) -> usize {
    while parent[a] != a {
        parent[a] = parent[parent[a]];
        a = parent[a];
    }
    a
}

/// Network number of every road node.
fn networks<'a>(roads: impl IntoIterator<Item = &'a Object>) -> HashMap<Key, usize> {
    let mut ids: HashMap<Key, usize> = HashMap::new();
    let mut parent: Vec<usize> = Vec::new();
    for s in roads {
        let [a, b] = [(s.x, s.y), s.end.unwrap()].map(|p| {
            *ids.entry(key(p)).or_insert_with(|| {
                parent.push(parent.len());
                parent.len() - 1
            })
        });
        let (a, b) = (root(&mut parent, a), root(&mut parent, b));
        parent[a] = b;
    }
    ids.into_iter().map(|(k, i)| (k, root(&mut parent, i))).collect()
}

/// Number of separate road networks in the sectors. Roads outside are scenery.
pub fn count(map: &Map) -> usize {
    let inside = |k: &Key| map.sectors.at_world(f32::from_bits(k.0), f32::from_bits(k.1)) > 0;
    networks(&map.objects.kinds[STREETS]).into_iter().filter(|n| inside(&n.0)).map(|n| n.1).collect::<BTreeSet<_>>().len()
}

/// Number of separate road networks in one sector, without the ways through other sectors.
pub fn count_in(map: &Map, sector: usize) -> usize {
    networks_in(map, sector).into_values().collect::<BTreeSet<_>>().len()
}

fn networks_in(map: &Map, sector: usize) -> HashMap<Key, usize> {
    let inside = |p: Point| map.sectors.at_world(p.0, p.1) == sector;
    networks(map.objects.kinds[STREETS].iter().filter(|s| inside((s.x, s.y)) && inside(s.end.unwrap())))
}

/// Joins the separate networks of one sector: carriers do not walk through foreign land.
pub fn join_inside(map: &mut Map, sector: usize) -> Res<()> {
    join_nets(map, sector, networks_in)
}

/// Joins pieces of road that nothing leads to: an army does not reach a camp on such a piece.
pub fn join_pieces(map: &mut Map) -> Res<()> {
    let at = |map: &Map, sector: usize| -> HashMap<Key, usize> {
        let inside = |k: Key| map.sectors.at_world(point(k).0, point(k).1) == sector;
        networks(&map.objects.kinds[STREETS]).into_iter().filter(|n| inside(n.0)).collect()
    };
    let used: Vec<usize> = (1..map.sectors.list.len()).filter(|&s| map.sectors.list[s].active).collect();
    used.into_iter().try_for_each(|sector| join_nets(map, sector, at))
}

fn join_nets(map: &mut Map, sector: usize, find: impl Fn(&Map, usize) -> HashMap<Key, usize>) -> Res<()> {
    let mut last = usize::MAX;
    loop {
        let nets = find(map, sector);
        let count = nets.values().collect::<BTreeSet<_>>().len();
        if count < 2 {
            return Ok(());
        }
        if count >= last {
            return Err(format!("sector {sector}: {count} pieces of road do not come together"));
        }
        last = count;
        let first = nets.iter().min_by_key(|n| *n.0).map(|n| *n.1);
        let found = way(map, [sector; 2], nets.keys().map(|&k| point(k)), |p| Some(nets.get(&key(p)).copied() == first));
        let (_, points) = found.ok_or(format!("sector {sector}: no way between its roads"))?;
        build(map, &simplify(&points))?;
    }
}

/// Sectors that no road joins to the first start.
pub fn cut_off(map: &Map) -> Vec<usize> {
    let from = map.castles.first().map_or(0, |c| map.sectors.at_world(c.0, c.1));
    let steps = steps(&joined(map), from);
    (1..map.sectors.list.len()).filter(|&s| map.sectors.list[s].active && steps[s] == usize::MAX).collect()
}

/// Pairs of sectors that a piece of road joins, lower number first.
pub fn joined(map: &Map) -> BTreeSet<(usize, usize)> {
    let mut out = BTreeSet::new();
    for s in &map.objects.kinds[STREETS] {
        let (x, y) = s.end.unwrap();
        // a long piece may cross a corner of a third sector
        let steps = (num::length(x - s.x, y - s.y) / 200.0).ceil().max(1.0) as usize;
        let at = |i: usize| map.sectors.at_world(s.x + (x - s.x) * i as f32 / steps as f32, s.y + (y - s.y) * i as f32 / steps as f32);
        for i in 0..steps {
            let (a, b) = (at(i), at(i + 1));
            if a != b && a != 0 && b != 0 {
                out.insert((a.min(b), a.max(b)));
            }
        }
    }
    out
}

/// Steps from one sector to every other along the roads.
pub fn steps(links: &BTreeSet<(usize, usize)>, from: usize) -> [usize; 256] {
    let mut out = [usize::MAX; 256];
    out[from] = 0;
    let mut edge = vec![from];
    while !edge.is_empty() {
        let mut next = Vec::new();
        for &s in &edge {
            for &(a, b) in links.iter().filter(|l| l.0 == s || l.1 == s) {
                let t = if a == s { b } else { a };
                if out[t] == usize::MAX {
                    out[t] = out[s] + 1;
                    next.push(t);
                }
            }
        }
        edge = next;
    }
    out
}

pub fn water_height(map: &Map, v: usize) -> f32 {
    map.terrain.water_height(v)
}

/// The easiest way from the roads of one sector to those of another, over the land of both, with its cost.
fn route(map: &Map, a: usize, b: usize) -> Option<(f32, Vec<Point>)> {
    let nets = networks(&map.objects.kinds[STREETS]);
    way(map, [a, b], nets.keys().map(|&k| point(k)), |p| match map.sectors.at_world(p.0, p.1) {
        s if s == a => Some(true),
        s if s == b => Some(false),
        _ => None,
    })
}

/// The easiest way over the land of these sectors from the nodes that `side_of` calls true to those it calls false.
fn way(map: &Map, land: [usize; 2], nodes: impl Iterator<Item = Point>, side_of: impl Fn(Point) -> Option<bool>) -> Option<(f32, Vec<Point>)> {
    let side = map.n + 1;
    let mut goals: BTreeMap<usize, Point> = BTreeMap::new();
    let mut best: HashMap<usize, (f32, usize)> = HashMap::new();
    let mut starts: HashMap<usize, Point> = HashMap::new();
    let mut open = BinaryHeap::new();
    let vertex = |p: Point| ((p.1 / 100.0).round() as usize).min(map.n) * side + ((p.0 / 100.0).round() as usize).min(map.n);
    let mut points: Vec<Point> = nodes.collect();
    points.sort_by(|p, q| p.0.total_cmp(&q.0).then(p.1.total_cmp(&q.1)));
    for p in points {
        let v = vertex(p);
        match side_of(p) {
            Some(true) => {
                starts.insert(v, p);
                best.insert(v, (0.0, v));
                open.push(Reverse((0u64, v)));
            }
            Some(false) => {
                goals.insert(v, p);
            }
            None => {}
        }
    }
    let mut obstacles: BTreeSet<usize> = BTreeSet::new();
    for (kind, list) in map.objects.kinds.iter().enumerate().filter(|k| (2..=8).contains(&k.0) || k.0 == 16) {
        let r = if kind == CAMPS { 7 } else { 3 };
        for o in list.iter().filter(|o| land.contains(&map.sectors.at_world(o.x, o.y))) {
            let (x, y) = ((o.x / 100.0) as i32, (o.y / 100.0) as i32);
            for v in (-r..=r).flat_map(|dy| (-r..=r).map(move |dx| (x + dx, y + dy))) {
                if (0..=map.n as i32).contains(&v.0) && (0..=map.n as i32).contains(&v.1) {
                    obstacles.insert(v.1 as usize * side + v.0 as usize);
                }
            }
        }
    }
    let heights = &map.terrain.heights;
    while let Some(Reverse((_, v))) = open.pop() {
        let (cost, _) = best[&v];
        if goals.contains_key(&v) {
            let mut way = vec![v];
            while best[way.last().unwrap()].1 != *way.last().unwrap() {
                way.push(best[way.last().unwrap()].1);
            }
            way.reverse();
            let mut points: Vec<Point> = way.iter().map(|v| ((v % side) as f32 * 100.0, (v / side) as f32 * 100.0)).collect();
            // both nodes in one cell
            if points.len() == 1 {
                points.push(points[0]);
            }
            points[0] = starts[&way[0]];
            *points.last_mut().unwrap() = goals[&v];
            return Some((cost, points));
        }
        let (x, y) = ((v % side) as i32, (v / side) as i32);
        for (dx, dy) in [(-1, 0), (1, 0), (0, -1), (0, 1), (-1, -1), (1, -1), (-1, 1), (1, 1)] {
            let (nx, ny) = (x + dx, y + dy);
            if !(0..map.n as i32).contains(&nx) || !(0..map.n as i32).contains(&ny) {
                continue;
            }
            let w = ny as usize * side + nx as usize;
            if !land.contains(&(map.sectors.grid[w] as usize)) {
                continue;
            }
            let long = if dx != 0 && dy != 0 { 1.4 } else { 1.0 };
            let blocked = map.blocking[ny as usize * map.n + nx as usize] as f32;
            let wet = (heights[w] < water_height(map, w)) as u8 as f32;
            let slope = (heights[w] - heights[v]).abs() / 100.0 / long;
            let step = long * (1.0 + 7.0 * blocked + 12.0 * wet + 4.0 * slope + 25.0 * obstacles.contains(&w) as u8 as f32);
            if best.get(&w).is_none_or(|b| cost + step < b.0) {
                best.insert(w, (cost + step, v));
                open.push(Reverse((((cost + step) * 1000.0) as u64, w)));
            }
        }
    }
    None
}

/// Leaves out points that lie nearly on the line between their neighbours, and cuts long pieces.
fn simplify(points: &[Point]) -> Vec<Point> {
    fn split(points: &[Point], out: &mut Vec<Point>) {
        let (a, b) = (points[0], *points.last().unwrap());
        let far = points.iter().enumerate().map(|(i, &p)| (off_line(p, a, b), i)).max_by(|a, b| a.0.total_cmp(&b.0)).unwrap();
        if far.0 > 220.0 {
            split(&points[..=far.1], out);
            split(&points[far.1..], out);
        } else {
            let pieces = (num::length(b.0 - a.0, b.1 - a.1) / 1200.0).ceil().max(1.0) as usize;
            out.extend((0..pieces).map(|i| {
                let t = i as f32 / pieces as f32;
                (a.0 + (b.0 - a.0) * t, a.1 + (b.1 - a.1) * t)
            }));
        }
    }
    let mut out = Vec::new();
    split(points, &mut out);
    out.push(*points.last().unwrap());
    out
}

/// Distance of a point from the piece between two others.
pub fn off_line(p: Point, a: Point, b: Point) -> f32 {
    let (way, to) = ((b.0 - a.0, b.1 - a.1), (p.0 - a.0, p.1 - a.1));
    let t = ((to.0 * way.0 + to.1 * way.1) / (way.0 * way.0 + way.1 * way.1).max(1.0)).clamp(0.0, 1.0);
    num::length(to.0 - way.0 * t, to.1 - way.1 * t)
}

/// Builds a road through these points: frees and evens the ground, clears what stands there, adds the pieces.
pub fn build(map: &mut Map, points: &[Point]) -> Res<()> {
    if points.len() < 2 {
        return Err("a road needs two points".into());
    }
    let model = map.objects.kinds[STREETS].first().cloned().ok_or("the map has no road to copy")?;
    // heights along the way, two samples per cell, no steeper than allowed; both ends stay as they are
    let mut line: Vec<(Point, f32)> = Vec::new();
    for pair in points.windows(2) {
        let count = (num::length(pair[1].0 - pair[0].0, pair[1].1 - pair[0].1) / 50.0).ceil().max(1.0) as usize;
        for i in 0..count {
            let t = i as f32 / count as f32;
            let p = (pair[0].0 + (pair[1].0 - pair[0].0) * t, pair[0].1 + (pair[1].1 - pair[0].1) * t);
            line.push((p, map.height(p.0, p.1)));
        }
    }
    let end = *points.last().unwrap();
    line.push((end, map.height(end.0, end.1)));
    let side = map.n + 1;
    let vertex = |p: Point| (p.1 / 100.0).round() as usize * side + (p.0 / 100.0).round() as usize;
    for (p, h) in &mut line {
        *h = h.max(water_height(map, vertex(*p)) + 80.0);
    }
    let last = line.len() - 1;
    let step = |line: &[(Point, f32)], i: usize| num::length(line[i].0 .0 - line[i - 1].0 .0, line[i].0 .1 - line[i - 1].0 .1) * STEEP;
    for _ in 0..40 {
        let old: Vec<f32> = line.iter().map(|l| l.1).collect();
        for i in 1..last {
            line[i].1 = (old[i - 1] + 2.0 * old[i] + old[i + 1]) / 4.0;
        }
    }
    let total: f32 = (1..=last).map(|i| step(&line, i)).sum();
    if (line[last].1 - line[0].1).abs() <= total {
        for i in 1..last {
            let s = step(&line, i);
            line[i].1 = line[i].1.clamp(line[i - 1].1 - s, line[i - 1].1 + s);
        }
        for i in (1..last).rev() {
            let s = step(&line, i + 1);
            line[i].1 = line[i].1.clamp(line[i + 1].1 - s, line[i + 1].1 + s);
        }
    }
    // the nearest sample decides the height
    let reach = WIDTH + SHOULDER;
    let mut near: HashMap<usize, (f32, f32)> = HashMap::new();
    for &((px, py), h) in &line {
        let (cx, cy) = (px / 100.0, py / 100.0);
        let range = |c: f32| (c - reach).ceil().max(0.0) as usize..=((c + reach).floor().max(0.0) as usize).min(map.n);
        for y in range(cy) {
            for x in range(cx) {
                let d = num::length(x as f32 - cx, y as f32 - cy);
                let e = near.entry(y * side + x).or_insert((f32::MAX, 0.0));
                if d < e.0 {
                    *e = (d, h);
                }
            }
        }
    }
    for (&v, &(d, h)) in &near {
        let t = ((reach - d) / SHOULDER).clamp(0.0, 1.0);
        let old = &mut map.terrain.heights[v];
        *old += (h - *old) * t * t * (3.0 - 2.0 * t);
        let (x, y) = (v % side, v / side);
        if d <= WIDTH + 0.5 && x < map.n && y < map.n {
            map.blocking[y * map.n + x] = 0;
        }
    }
    for (kind, room) in [(9, 220.0), (11, 260.0), (12, 200.0), (13, 260.0), (14, 520.0)] {
        map.objects.kinds[kind].retain(|o| points.windows(2).all(|p| off_line((o.x, o.y), p[0], p[1]) > room));
    }
    map.clutter.retain(|x, y| points.windows(2).all(|p| off_line((x * 100.0, y * 100.0), p[0], p[1]) > 130.0));
    for p in points.windows(2) {
        map.objects.kinds[STREETS].push(Object { x: p[0].0, y: p[0].1, end: Some(p[1]), ..model.clone() });
    }
    Ok(())
}

/// Symmetry of a map: which axes are reversed for each image of a place, without the place itself.
pub type Images = Vec<[bool; 2]>;

pub fn image_of(p: Point, flip: [bool; 2], size: f32) -> Point {
    (if flip[0] { size - p.0 } else { p.0 }, if flip[1] { size - p.1 } else { p.1 })
}

/// Joins pairs of neighbouring sectors by roads, together with their images. Ways that cost more than
/// `limit` are only built where two networks would stay apart. Returns the pairs that got a road.
pub fn join(map: &mut Map, pairs: &[(usize, usize)], images: &Images, limit: f32) -> Res<Vec<(usize, usize)>> {
    let size = map.size();
    let mut ways: Vec<(f32, (usize, usize), Vec<Point>)> =
        pairs.iter().filter_map(|&(a, b)| route(map, a, b).map(|(cost, way)| (cost, (a, b), simplify(&way)))).collect();
    ways.sort_by(|a, b| a.0.total_cmp(&b.0).then(a.1.cmp(&b.1)));
    let mut done = Vec::new();
    let mut seen = BTreeSet::new();
    for (cost, pair, way) in ways {
        let nets = networks(&map.objects.kinds[STREETS]);
        let apart = nets.get(&key(way[0])) != nets.get(&key(*way.last().unwrap()));
        if seen.contains(&pair) || (cost > limit && !apart) {
            continue;
        }
        for flip in std::iter::once([false; 2]).chain(images.iter().copied()) {
            let way: Vec<Point> = way.iter().map(|&p| image_of(p, flip, size)).collect();
            let [a, b] = [way[0], *way.last().unwrap()].map(|p| map.sectors.at_world(p.0, p.1));
            if seen.insert((a.min(b), a.max(b))) {
                build(map, &way)?;
                done.push((a.min(b), a.max(b)));
            }
        }
    }
    Ok(done)
}

/// Joins what the roads leave apart: neighbours in different networks, cheapest way first.
pub fn complete(map: &mut Map, images: &Images) -> Res<Vec<(usize, usize)>> {
    let contacts = map.sectors.contacts();
    let mut done = Vec::new();
    for _ in 0..8 {
        let nets = networks(&map.objects.kinds[STREETS]);
        let mut of: BTreeMap<usize, BTreeSet<usize>> = BTreeMap::new();
        for (k, net) in nets {
            of.entry(map.sectors.at_world(f32::from_bits(k.0), f32::from_bits(k.1))).or_default().insert(net);
        }
        let apart = |a: usize, b: usize| match (of.get(&a), of.get(&b)) {
            (Some(x), Some(y)) => x.is_disjoint(y),
            _ => false,
        };
        let pairs: Vec<_> = contacts.iter().filter(|c| c.0 .0 > 0 && c.0 .0 < c.0 .1 && *c.1 > 8 && apart(c.0 .0, c.0 .1)).map(|c| *c.0).collect();
        if pairs.is_empty() {
            break;
        }
        let new = join(map, &pairs, images, 0.0)?;
        if new.is_empty() {
            break;
        }
        done.extend(new);
    }
    Ok(done)
}

/// Land that belongs to a sector but not to the piece with its camp goes to the neighbours.
pub fn settle_borders(map: &mut Map) -> usize {
    let side = map.n + 1;
    let camps: BTreeMap<usize, usize> = map
        .objects
        .camps()
        .iter()
        .map(|c| (map.sectors.at_world(c.x, c.y), (c.y / 100.0).round() as usize * side + (c.x / 100.0).round() as usize))
        .collect();
    let (grid, moved) = land::share_out(side, &map.sectors.grid, |_| true, |s, cells| camps.get(&s).is_some_and(|v| cells.contains(v)));
    map.sectors.grid = grid;
    moved
}
