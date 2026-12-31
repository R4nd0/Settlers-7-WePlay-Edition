//! Finds layouts from parameters: number of players and a seed. The result is a recipe.
//!
//! A layout is a part of one or two shipped maps and a symmetry. Counting camps in the part tells
//! quickly whether players and sectors can fit; only layouts that pass are built and rated.
use crate::{map::Map, num, places, rate, recipe, recipe::Library, roads, Res};
use serde_json::{json, Value};
use std::{collections::BTreeSet, path::Path};

/// Not the same file in all editions of the game.
const DIFFERENT: [&str; 2] = ["Battle_of_Tanholm", "Throne_of_Tandria"];
/// Cells next to an axis in which a camp stays single, as in the mirror.
const AXIS_ROOM: f32 = 14.0;
/// Cells between a camp and the edge of the map.
const EDGE: f32 = 170.0;
/// Shipped maps a seed may use. Few, so that seeds differ.
const CHOICE: usize = 7;
/// Fast guesses and full builds per seed.
const GUESSES: usize = 20000;
const BUILDS: usize = 12;

struct Random(u64);

impl Random {
    fn next(&mut self) -> u64 {
        self.0 = self.0.wrapping_add(0x9E37_79B9_7F4A_7C15);
        let mut z = self.0;
        z = (z ^ (z >> 30)).wrapping_mul(0xBF58_476D_1CE4_E5B9);
        z = (z ^ (z >> 27)).wrapping_mul(0x94D0_49BB_1331_11EB);
        z ^ (z >> 31)
    }
    fn below(&mut self, n: usize) -> usize {
        (self.next() % n.max(1) as u64) as usize
    }
    fn flag(&mut self) -> bool {
        self.next() & 1 == 1
    }
}

struct Camp {
    at: [f32; 2],
    castle: bool,
    party: i32,
    /// neutral, no town, and with enough free ground for a start
    fit: bool,
}

struct Source {
    name: String,
    n: f32,
    camps: Vec<Camp>,
}

fn study(name: &str, map: &Map) -> Source {
    let free = rate::free_ground(map);
    let (starts, towns) = (places::starts(map), map.towns());
    let mut blocked = [0usize; 256];
    for y in 0..map.n {
        for x in 0..map.n {
            blocked[map.sectors.at(x, y)] += map.blocking[y * map.n + x] as usize;
        }
    }
    let camps = map.objects.camps().iter().map(|c| {
        let sector = map.sectors.at_world(c.x, c.y);
        let party = map.sectors.list[sector].player;
        // on a sector with hardly any blocked cells the computer player never built
        let fit = party == places::NEUTRAL && !towns.contains(&sector) && free[sector] > 6000 && blocked[sector] > 300;
        Camp { at: [c.x / 100.0, c.y / 100.0], castle: starts.contains(&sector), party, fit }
    });
    Source { name: name.to_string(), n: map.n as f32, camps: camps.collect() }
}

struct Targets {
    sectors: (usize, usize),
    side: (usize, usize),
}

fn targets(players: usize) -> Res<Targets> {
    match players {
        4 => Ok(Targets { sectors: (36, 48), side: (1024, 1536) }),
        5 => Ok(Targets { sectors: (46, 57), side: (1152, 1792) }),
        6 => Ok(Targets { sectors: (50, 62), side: (1280, 1920) }),
        8 => Ok(Targets { sectors: (54, 63), side: (1408, 2048) }),
        _ => Err("layouts are made for 4, 5, 6 or 8 players".into()),
    }
}

/// Sectors, starts in the part, and monasteries a layout would have. None if a start stands on an axis.
fn count(camps: &[(&Camp, [f32; 2])], half: f32, symmetry: &str) -> Option<(usize, usize, usize)> {
    let (mut sectors, mut starts, mut teaching) = (0, 0, 0);
    for (c, at) in camps {
        let depth = [half - at[0], if symmetry == "quarter" { half - at[1] } else { f32::MAX }];
        let room = if symmetry == "half turn" { 0.0 } else { AXIS_ROOM };
        if depth.iter().any(|d| *d < -room) {
            continue;
        }
        let on = depth.iter().filter(|d| **d <= room).count();
        if c.castle && on > 0 {
            return None;
        }
        let many = (if symmetry == "quarter" { 4 } else { 2 }) >> on;
        sectors += many;
        starts += c.castle as usize;
        teaching += if c.party == places::MONASTERY { many } else { 0 };
    }
    Some((sectors, starts, teaching))
}

/// One guess: a recipe that could fit, or nothing.
fn guess(random: &mut Random, sources: &[&Source], players: usize, targets: &Targets) -> Option<Value> {
    let symmetry = match players {
        8 => ["quarter", "quarter", "quarter", "mirror", "half turn"][random.below(5)],
        4 => ["quarter", "mirror", "half turn"][random.below(3)],
        5 => "mirror",
        _ => ["mirror", "half turn"][random.below(2)],
    };
    let steps = (targets.side.1 - targets.side.0) / 128 + 1;
    let side = targets.side.0 + 128 * random.below(steps);
    let half = side as f32 / 2.0;
    let mut pick = |second: bool| {
        let s = sources[random.below(sources.len())];
        let flip = [random.flag(), random.flag()];
        let spare = side as i32 - s.n as i32;
        // the outer edges of the source stay near the edges of the part; a half lies in the middle of the other direction
        let slide = 32 * (random.below(8) as i32 - 4);
        let mut shift = [slide, if symmetry == "quarter" { 32 * (random.below(8) as i32 - 4) } else { spare / 2 / 4 * 4 }];
        if second {
            // the second part lies towards the far axis, its content may start anywhere
            shift[1] = (half as i32 - s.n as i32 / 2 + 64 * (random.below(9) as i32 - 4)) / 4 * 4;
        }
        (s, flip, shift)
    };
    let first = pick(false);
    let second = pick(true);
    let second = (random.below(3) == 0).then_some(second);
    let at = (half as usize / 2 + 32 * random.below(7)) as f32 - 96.0;
    let place = |(s, flip, shift): (&Source, [bool; 2], [i32; 2]), c: &Camp| {
        [0, 1].map(|i| (if flip[i] { s.n - c.at[i] } else { c.at[i] }) + shift[i] as f32)
    };
    let mut camps: Vec<(&Camp, [f32; 2])> = first.0.camps.iter().map(|c| (c, place(first, c))).collect();
    if let Some(second) = second {
        if second.0.name == first.0.name {
            return None;
        }
        camps.retain(|c| c.1[1] < at);
        camps.extend(second.0.camps.iter().map(|c| (c, place(second, c))).filter(|c| c.1[1] >= at));
        if camps.iter().any(|(c, p)| c.castle && (p[1] - at).abs() < 90.0 && p[0] < half) {
            return None;
        }
    }
    if camps.iter().any(|c| c.1.iter().any(|v| *v < EDGE)) {
        return None;
    }
    let (sectors, starts, teaching) = count(&camps, half, symmetry)?;
    let wanted = if symmetry == "quarter" { players / 4 } else { players / 2 };
    if !(targets.sectors.0..=targets.sectors.1).contains(&sectors) || teaching < 3 || starts > wanted || starts + 1 < wanted || starts == 0 {
        return None;
    }
    let mut recipe = json!({ "map": "", "players": players, "side": side, "symmetry": symmetry });
    if symmetry != "quarter" {
        recipe["axis"] = json!("x");
    }
    let part = |p: (&Source, [bool; 2], [i32; 2])| json!({ "source": p.0.name, "flip": p.1, "shift": p.2 });
    recipe["parts"] = json!([part(first)]);
    if players % 2 == 0 {
        // the starts of the kept part come first
        recipe["teams"] = json!([(1..=players / 2).collect::<Vec<_>>(), (players / 2 + 1..=players).collect::<Vec<_>>()]);
    }
    recipe["sources"] = json!([first.0.name]);
    if let Some(second) = second {
        recipe["sources"] = json!([first.0.name, second.0.name]);
        let mut p = part(second);
        p["seam"] = json!({ "axis": "y", "at": at as usize, "reach": 72 });
        recipe["parts"].as_array_mut().unwrap().push(p);
    }
    let castles: Vec<[f32; 2]> = camps.iter().filter(|c| c.0.castle).map(|c| c.1).collect();
    let mut fit = |axis: bool| {
        let open = |p: &[f32; 2]| {
            let depth = [half - p[0], if symmetry == "quarter" { half - p[1] } else { f32::MAX }];
            let inside = if axis { depth[0].abs() <= AXIS_ROOM } else { depth.iter().all(|d| *d > 70.0) };
            inside && castles.iter().all(|q| num::length(p[0] - q[0], p[1] - q[1]) > 260.0)
        };
        let all: Vec<[f32; 2]> = camps.iter().filter(|c| c.0.fit && open(&c.1)).map(|c| c.1).collect();
        (!all.is_empty()).then(|| all[random.below(all.len())])
    };
    if starts < wanted {
        recipe["part_edits"] = json!([{ "start": true, "at": fit(false)?.map(f32::round) }]);
    }
    if players == 5 {
        recipe["edits"] = json!([{ "start": true, "at": fit(true)?.map(f32::round) }]);
    }
    Some(recipe)
}

/// What the numbers per start do not tell: ways between the halves, roads that hang on nothing.
fn whole(map: &Map, players: usize) -> (f32, usize) {
    let links = roads::joined(map);
    let half = map.size() / 2.0;
    let side: std::collections::BTreeMap<usize, i32> = map
        .objects
        .camps()
        .iter()
        .map(|c| (map.sectors.at_world(c.x, c.y), if (c.x - half).abs() < 1400.0 { 0 } else if c.x < half { -1 } else { 1 }))
        .collect();
    let of = |s: usize| side.get(&s).copied().unwrap_or(0);
    // a shared sector counts as one way, however many roads lead to it
    let mut ways: BTreeSet<(usize, usize)> = links.iter().copied().filter(|l| of(l.0) * of(l.1) < 0).collect();
    ways.extend(side.iter().filter(|s| *s.1 == 0 && links.iter().any(|l| l.0 == *s.0 || l.1 == *s.0)).map(|s| (*s.0, *s.0)));
    let mut score = [60.0, 8.0, 2.0].get(ways.len()).copied().unwrap_or(0.0);
    score += 6.0 * roads::cut_off(map).len().min(8) as f32;
    if places::starts(map).iter().collect::<BTreeSet<_>>().len() != players {
        score += 100.0;
    }
    (score, ways.len())
}

fn rated(recipe: &Value, library: &Library) -> Res<(f64, Value)> {
    let built = recipe::build(recipe, library)?;
    let (mut errors, mut warnings) = (Vec::new(), Vec::new());
    crate::check::rules(&built.map, &mut errors, &mut warnings);
    if !errors.is_empty() || !built.lost.is_empty() {
        return Err(format!("{errors:?} {:?}", built.lost));
    }
    let mut rating = rate::rate(&built.map);
    let (extra, ways) = whole(&built.map, recipe["players"].as_u64().unwrap_or(0) as usize);
    let score = rating["score"].as_f64().unwrap_or(1e6) + extra as f64;
    rating["ways_between_halves"] = json!(ways);
    rating["sectors"] = json!(built.map.sectors.list.iter().skip(1).filter(|s| s.active).count());
    Ok((score, rating))
}

struct Kit {
    library: Library,
    sources: Vec<Source>,
}

type Found = Result<(f64, Value, Value), String>;

impl Kit {
    fn load(maps: &Path) -> Res<Kit> {
        let folders = std::fs::read_dir(maps).map_err(|e| format!("{}: {e}", maps.display()))?;
        let mut names: Vec<String> = folders.filter_map(|f| f.ok()?.file_name().into_string().ok()).collect();
        names.retain(|n| n.starts_with('s') && !DIFFERENT.iter().any(|d| n.contains(d)));
        names.sort();
        let library = Library::load(maps, names)?;
        let sources = library.maps.iter().map(|(name, map)| study(name, map)).collect();
        Ok(Kit { library, sources })
    }

    /// The best of several layouts for this seed: score, recipe, rating.
    fn find(&self, players: usize, seed: u64) -> Found {
        let targets = targets(players)?;
        let mut random = Random(seed.wrapping_mul(0x2545_F491_4F6C_DD1D) ^ players as u64);
        let mut best: Option<(f64, Value, Value)> = None;
        let mut choice: Vec<&Source> = self.sources.iter().collect();
        while choice.len() > CHOICE {
            choice.swap_remove(random.below(choice.len()));
        }
        let mut builds = 0;
        let mut why = "nothing fits".to_string();
        for round in 0..2 * GUESSES {
            if round == GUESSES {
                // nothing fits together: all maps are open
                if best.is_some() {
                    break;
                }
                choice = self.sources.iter().collect();
            }
            let Some(mut recipe) = guess(&mut random, &choice, players, &targets) else { continue };
            recipe["seed"] = json!(seed);
            let result = rated(&recipe, &self.library);
            if let Err(e) = &result {
                why = e.clone();
            }
            if let Ok((score, rating)) = result {
                if best.as_ref().is_none_or(|b| score < b.0) {
                    best = Some((score, recipe, rating));
                }
                builds += 1;
                if builds == BUILDS {
                    break;
                }
            }
        }
        best.ok_or(format!("seed {seed} gives no layout for {players} players, last reason: {why}"))
    }
}

/// Layouts for a run of seeds, best first.
pub fn find(maps: &Path, players: usize, first: u64, count: u64) -> Res<Value> {
    let kit = Kit::load(maps)?;
    let next = std::sync::atomic::AtomicU64::new(first);
    let workers = std::thread::available_parallelism().map_or(4, |n| n.get()).min(10);
    let mut found: Vec<Found> = std::thread::scope(|s| {
        let work = || {
            let mut out = Vec::new();
            loop {
                let seed = next.fetch_add(1, std::sync::atomic::Ordering::Relaxed);
                if seed >= first + count {
                    return out;
                }
                out.push(kit.find(players, seed));
            }
        };
        let tasks: Vec<_> = (0..workers).map(|_| s.spawn(work)).collect();
        tasks.into_iter().flat_map(|t| t.join().unwrap()).collect()
    });
    let key = |r: &Found| r.as_ref().map_or((1e9, u64::MAX), |r| (r.0, r.1["seed"].as_u64().unwrap()));
    found.sort_by(|a, b| key(a).partial_cmp(&key(b)).unwrap());
    let list = found.into_iter().map(|r| match r {
        Ok((score, recipe, rating)) => json!({ "score": (score * 100.0).round() / 100.0, "recipe": recipe, "rating": rating }),
        Err(e) => json!({ "failed": e }),
    });
    Ok(json!({ "players": players, "layouts": list.collect::<Vec<_>>() }))
}
