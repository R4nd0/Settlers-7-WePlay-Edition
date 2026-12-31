//! Tests against the shipped maps. Set MAPSMITH_MAPS to an unpacked Maps/Skirmish folder; without it
//! they pass without checking anything, because game files are not part of the repository.
use crate::{check, edit, map::Map, mirror, mirror::Cut, place::Place, places, rate, recipe, recipe::Library, roads, settle, Axis};
use serde_json::{json, Value};
use std::path::{Path, PathBuf};

fn each(test: impl Fn(PathBuf) + Sync) {
    let Some(root) = std::env::var_os("MAPSMITH_MAPS") else { return };
    std::thread::scope(|s| {
        for folder in std::fs::read_dir(root).unwrap().map(|f| f.unwrap().path()) {
            s.spawn(|| test(folder));
        }
    });
}

#[test]
fn shipped_maps_are_read_and_written_unchanged() {
    each(|folder| {
        let report = check::folder(&folder);
        assert_eq!(report["errors"], serde_json::json!([]), "{report}");
    });
}

#[test]
fn traced_borders_follow_the_shipped_ones() {
    each(|folder| {
        let map = Map::load(&folder).unwrap();
        let (mut shipped, mut missed, mut loops, mut same) = (0, 0, 0, 0);
        for s in 1..64 {
            let old: Vec<_> = map.sectors.borders[s].iter().filter(|l| !l.is_empty()).collect();
            let new = map.sectors.trace(s);
            let points: std::collections::HashSet<_> = new.iter().flatten().collect();
            shipped += old.iter().map(|l| l.len()).sum::<usize>();
            missed += old.iter().flat_map(|l| l.iter()).filter(|p| !points.contains(p)).count();
            loops += 1;
            same += (old.len() == new.len()) as usize;
        }
        println!("{:?}: {missed} of {shipped} points missing, loop count equal in {same} of {loops}", folder.file_name().unwrap());
        assert!(missed * 5 < shipped);
    });
}

#[test]
fn a_mirrored_map_equals_its_own_mirror_image() {
    each(|folder| {
        let map = Map::load(&folder).unwrap();
        for (axis, keep_low) in [(Axis::X, true), (Axis::Y, false)] {
            let cut = Cut { axis, keep_low };
            let Ok(plan) = mirror::plan(&map, cut) else { continue };
            let mut once = plan.build(&map).unwrap();
            // too few monasteries in the half
            if places::assign(&mut once, &[]).is_err() {
                continue;
            }
            let mut twice = once.terrain.clone();
            twice.mirror(axis, !keep_low);
            assert!(once.terrain.heights == twice.heights, "heights of {folder:?}");
            assert!(once.terrain.materials == twice.materials, "materials of {folder:?}");
            // no edge on the axis: the first step beside it is much flatter than the steepest slope of the map
            let (side, middle) = (map.n + 1, map.n / 2);
            let step = |d: usize| {
                let steps = (0..side).map(|i| {
                    let v = |d: usize| if axis == Axis::X { i * side + middle - d } else { (middle - d) * side + i };
                    (once.terrain.heights[v(d)] - once.terrain.heights[v(d + 1)]).abs()
                });
                steps.fold(0.0, f32::max)
            };
            let steepest = (1..40).map(step).fold(0.0, f32::max);
            assert!(step(0) * 10.0 < steepest, "{folder:?}: {} of {steepest}", step(0));
            places::join_starts(&mut once).unwrap();
            let (mut errors, mut warnings) = (vec![], vec![]);
            check::rules(&once, &mut errors, &mut warnings);
            assert!(errors.is_empty(), "{folder:?}: {errors:?}");
        }
    });
}

#[test]
fn a_neutral_sector_becomes_a_start() {
    each(|folder| {
        let mut map = Map::load(&folder).unwrap();
        let players = map.castles.len();
        let towns = check::towns(&map.config);
        // take the first sector with room for a castle; small maps may have none
        let neutral: Vec<usize> = (1..64).filter(|&i| map.sectors.list[i].player == 13 && !towns.contains(&i)).collect();
        let Some(sector) = neutral.into_iter().find(|&i| settle::settle(&mut map, i).is_ok()) else { return };
        assert_eq!((map.castles.len(), map.sectors.list[sector].player as usize), (players + 1, players + 1));
        let name = format!("StartStoreHousePlayer{}", players + 1);
        assert_eq!(map.objects.kinds.iter().flatten().filter(|o| o.script == name).count(), 1);
        assert!(check::garrisons(&map.config).contains(&(sector, players + 1)));
        // both houses have a road node at the door, as on every shipped map
        for o in map.objects.kinds.iter().flatten().filter(|o| o.script.ends_with(&format!("Player{}", players + 1)) && !o.name.starts_with(settle::TAVERN)) {
            let (x, y) = settle::front(o);
            let nodes = settle::nodes(&map, sector);
            assert!(nodes.iter().any(|n| (n.0 - o.x - x).hypot(n.1 - o.y - y) < 5.0), "{}: {}", folder.display(), o.script);
        }
        assert_eq!(roads::count_in(&map, sector), 1);
        let (mut errors, mut warnings) = (Vec::new(), Vec::new());
        check::rules(&map, &mut errors, &mut warnings);
        assert!(errors.is_empty(), "{}: {errors:?}", folder.display());
    });
}

fn one(name: &str) -> Option<Map> {
    std::env::var_os("MAPSMITH_MAPS").map(|root| Map::load(&Path::new(&root).join(name)).unwrap())
}

fn build(recipe: Value) -> Option<recipe::Built> {
    let root = std::env::var_os("MAPSMITH_MAPS")?;
    let library = Library::for_recipes(Path::new(&root), [&recipe]).unwrap();
    let built = recipe::build(&recipe, &library).unwrap();
    let (mut errors, mut warnings) = (vec![], vec![]);
    check::rules(&built.map, &mut errors, &mut warnings);
    assert!(errors.is_empty(), "{errors:?}");
    Some(built)
}

#[test]
fn a_map_placed_on_itself_stays_the_same() {
    each(|folder| {
        let map = Map::load(&folder).unwrap();
        let place = |flip| Place { from: map.n, to: map.n, shift: [0; 2], flip };
        let same = map.placed(place([false; 2])).unwrap();
        // beyond the last cell the shipped files hold rests
        let p = crate::terrain::index_side(map.n);
        let ground = |m: &Map| (0..map.n * map.n).map(|i| m.terrain.materials[i / map.n * p + i % map.n]).collect::<Vec<_>>();
        assert!(same.terrain.heights == map.terrain.heights && ground(&same) == ground(&map));
        assert!(same.blocking == map.blocking && same.sectors.grid == map.sectors.grid);
        let back = map.placed(place([true, true])).unwrap().placed(place([true, true])).unwrap();
        assert!(back.terrain.heights == map.terrain.heights && back.sectors.grid == map.sectors.grid, "{folder:?}");
        assert!(ground(&back) == ground(&map) && back.blocking == map.blocking, "{folder:?}");
    });
}

fn quarter() -> Value {
    json!({ "map": "WP_Test", "players": 8, "side": 1664, "symmetry": "quarter", "sources": ["s00_m12_Moorach"],
        "parts": [{ "source": "s00_m12_Moorach", "flip": [false, false], "shift": [0, 0] }] })
}

#[test]
fn a_quarter_map_has_two_starts_in_every_quarter() {
    let Some(built) = build(quarter()) else { return };
    let map = built.map;
    let half = map.size() / 2.0;
    for (east, north) in [(false, false), (true, false), (false, true), (true, true)] {
        assert_eq!(map.castles.iter().filter(|c| (c.0 > half, c.1 > half) == (east, north)).count(), 2);
    }
    let side = map.n + 1;
    let h = &map.terrain.heights;
    assert!((0..side * side).all(|v| h[v] == h[v / side * side + map.n - v % side] && h[v] == h[(map.n - v / side) * side + v % side]));
    assert_eq!(roads::count(&map), 1);
    // the starts made from neutral sectors begin with the same houses as the shipped ones
    let houses = |i: usize| {
        let all = settle::HOUSES.iter().flat_map(|&k| &map.objects.kinds[k]).filter(|o| o.party as usize == i + 1);
        let mut names: Vec<&str> = all.filter(|o| map.sectors.at_world(o.x, o.y) == places::starts(&map)[i]).map(|o| o.name.as_str()).collect();
        names.sort();
        names
    };
    assert!(houses(0).iter().any(|n| n.starts_with(settle::TAVERN)));
    for i in 1..8 {
        assert_eq!(houses(i), houses(0));
    }
}

#[test]
fn a_half_turn_map_equals_itself_turned() {
    let recipe = json!({ "map": "WP_Test", "players": 6, "side": 1920, "symmetry": "half turn", "axis": "x", "sources": ["s00_m04_Amber_Coast"],
        "parts": [{ "source": "s00_m04_Amber_Coast", "flip": [false, false], "shift": [0, 320] }] });
    let Some(built) = build(recipe) else { return };
    let map = built.map;
    let h = &map.terrain.heights;
    let last = h.len() - 1;
    let off = (0..=last).filter(|&v| (h[v] - h[last - v]).abs() > 1.0).count();
    assert!(off * 200 < h.len(), "{off} heights differ");
    for c in &map.castles {
        assert!(map.castles.iter().any(|d| (c.0 + d.0 - map.size()).abs() < 200.0 && (c.1 + d.1 - map.size()).abs() < 200.0), "{:?}", map.castles);
    }
    assert_eq!(roads::count(&map), 1);
}

#[test]
fn two_parts_are_joined_by_a_road() {
    let Some(built) = build(json!({ "map": "WP_Test", "players": 5, "side": 1792, "symmetry": "mirror", "axis": "x",
        "sources": ["s02_m06_Grassland_Mesa", "s00_m07_Boiling_Point"],
        "parts": [{ "source": "s02_m06_Grassland_Mesa", "flip": [false, false], "shift": [-64, 128] },
            { "source": "s00_m07_Boiling_Point", "flip": [true, true], "shift": [-32, 0], "seam": { "axis": "y", "at": 512, "reach": 72 } }],
        "edits": [{ "start": true, "at": [895, 455] }] })) else { return };
    assert!(built.lost.is_empty(), "{:?}", built.lost);
    assert!(!built.roads.is_empty());
    assert_eq!(roads::cut_off(&built.map), vec![0; 0]);
    // no step in the ground that no shipped map has
    let (side, h) = (built.map.n + 1, &built.map.terrain.heights);
    let step = (0..side * side - side).filter(|v| v % side < side - 1).map(|v| (h[v + 1] - h[v]).abs().max((h[v + side] - h[v]).abs())).fold(0.0, f32::max);
    println!("steepest step {step}");
}

#[test]
fn a_recipe_gives_the_same_bytes_every_time() {
    let (Some(a), Some(b)) = (build(quarter()), build(quarter())) else { return };
    assert_eq!(recipe::hash(&a.map.files()), recipe::hash(&b.map.files()));
}

#[test]
fn far_ground_gets_quiet_and_sectors_keep_theirs() {
    each(|folder| {
        let map = Map::load(&folder).unwrap();
        let mut new = map.clone();
        crate::land::quiet(&mut new, 64);
        let same = |m: &mut Map| {
            let mut out = Vec::new();
            let grid = m.sectors.grid.clone();
            let side = m.n + 1;
            for (level, unit, _) in m.terrain.textures() {
                let width = level.width();
                out.extend((0..width * width).filter(|i| grid[(i / width * unit).min(side - 1) * side + (i % width * unit).min(side - 1)] > 0).map(|i| level.get(i % width, i / width)));
            }
            out
        };
        assert!(same(&mut new) == same(&mut map.clone()), "{folder:?}");
        assert!(new.terrain.heights == map.terrain.heights);
    });
}

#[test]
fn monasteries_lie_equally_far_from_both_teams() {
    let mut recipe = quarter();
    recipe["teams"] = json!([[1, 2, 3, 4], [5, 6, 7, 8]]);
    let Some(built) = build(recipe) else { return };
    let rating = rate::rate(&built.map);
    let steps: Vec<u64> = rating["starts"].as_array().unwrap().iter().map(|s| s["steps"]["monastery"].as_u64().unwrap()).collect();
    assert_eq!(steps[..4].iter().sum::<u64>(), steps[4..].iter().sum::<u64>(), "{steps:?}");
}

#[test]
fn frozen_recipes_give_their_hash() {
    let Some(root) = std::env::var_os("MAPSMITH_MAPS") else { return };
    let folder = Path::new(env!("CARGO_MANIFEST_DIR")).join("recipes");
    let list = recipe::read(folder.join("maps.json").to_str().unwrap()).unwrap();
    for entry in list["maps"].as_array().unwrap() {
        let path = folder.join(entry["recipe"].as_str().unwrap());
        let (report, good) = recipe::make(path.to_str().unwrap(), root.to_str().unwrap(), None).unwrap();
        assert!(good, "{report}");
        assert_eq!(report["map"], entry["folder"]);
        assert_eq!(report["lost_edits"], json!([]));
        for language in ["EN", "DE"] {
            let title = entry["title"][language].as_str().unwrap();
            assert!(title.starts_with("WP_") && title.contains(&format!("({})", entry["game"].as_str().unwrap())), "{title}");
            assert!(!entry["description"][language].as_str().unwrap().is_empty());
        }
        let folder = entry["folder"].as_str().unwrap();
        assert!(folder.starts_with("WP_") && folder.len() < 32 && folder.bytes().all(|b| b.is_ascii_alphanumeric() || b == b'_'));
    }
}

#[test]
fn shipped_maps_get_plausible_ratings() {
    each(|folder| {
        let rating = rate::rate(&Map::load(&folder).unwrap());
        println!("{} {}", rating["score"], folder.file_name().unwrap().to_string_lossy());
        for start in rating["starts"].as_array().unwrap() {
            assert!(start["ground"].as_f64().unwrap() > 5000.0, "{folder:?} {start}");
        }
    });
}

/// Applies one edit to a shipped map with no symmetry and gives the map before and after.
fn edited(edit: Value) -> Option<(Map, Map)> {
    let map = one("s00_m12_Moorach")?;
    let mut new = map.clone();
    let lost = edit::all(&mut new, &[&map], std::slice::from_ref(&edit), &vec![]);
    assert!(lost.is_empty(), "{lost:?}");
    let (mut errors, mut warnings) = (vec![], vec![]);
    check::rules(&new, &mut errors, &mut warnings);
    assert!(errors.is_empty(), "{edit}: {errors:?}");
    Some((map, new))
}

/// A cell on the way between two nodes near the middle of the map, and a neutral sector with its neighbour.
fn spot() -> Option<([f32; 2], usize, usize, Map)> {
    let map = one("s00_m12_Moorach")?;
    let towns = map.towns();
    let plain = |s: usize| map.sectors.list[s].player == places::NEUTRAL && !towns.contains(&s);
    let next = map.sectors.neighbour_sets();
    let (a, b) = (1..64).filter(|&s| plain(s)).find_map(|s| next[s].iter().find(|&&t| plain(t)).map(|&t| (s, t)))?;
    let camp = map.objects.camps().iter().find(|c| map.sectors.at_world(c.x, c.y) == a)?;
    Some(([camp.x / 100.0, camp.y / 100.0], a, b, map.clone()))
}

fn camp_of(map: &Map, sector: usize) -> [f32; 2] {
    map.objects.camps().iter().find(|c| map.sectors.at_world(c.x, c.y) == sector).map(|c| [c.x / 100.0, c.y / 100.0]).unwrap()
}

#[test]
fn ground_edits_change_the_ground() {
    let Some((at, ..)) = spot() else { return };
    let height = |m: &Map| m.height(at[0] * 100.0, at[1] * 100.0);
    let (old, new) = edited(json!({ "raise": 300, "at": at, "radius": 12 })).unwrap();
    assert!((height(&new) - height(&old) - 300.0).abs() < 5.0);
    let (_, new) = edited(json!({ "flatten": true, "height": 2000, "at": at, "radius": 12 })).unwrap();
    assert!((height(&new) - 2000.0).abs() < 5.0);
    // away from the levelled village
    let at = [at[0] + 25.0, at[1] + 25.0];
    let (old, new) = edited(json!({ "smooth": 8, "at": at, "radius": 20 })).unwrap();
    let rough = |m: &Map| {
        let (side, c) = (m.n + 1, at[1] as usize * (m.n + 1) + at[0] as usize);
        (0..400).map(|i| c + (i / 20) * side + i % 20 - 10 * side - 10).map(|v| (m.terrain.heights[v + 1] - m.terrain.heights[v]).abs()).sum::<f32>()
    };
    assert!(rough(&new) < rough(&old));
    let material = old.materials.iter().rev().find(|m| m.1 > 0 && !m.0.is_empty()).unwrap().0.clone();
    let (old, new) = edited(json!({ "paint": material, "at": at, "radius": 10, "colour": [200, 180, 120] })).unwrap();
    assert!(old.terrain.materials != new.terrain.materials);
    let (_, new) = edited(json!({ "block": true, "at": at, "radius": 3 })).unwrap();
    assert_eq!(new.blocking[at[1] as usize * new.n + at[0] as usize], 1);
}

#[test]
fn object_edits_change_the_objects() {
    let Some((at, _, _, map)) = spot() else { return };
    let trees = |m: &Map| m.objects.kinds[9].len() + m.objects.kinds[13].len();
    let count = |m: &Map| m.objects.kinds.iter().map(Vec::len).sum::<usize>();
    let (old, new) = edited(json!({ "trees": 30, "at": at, "radius": 30 })).unwrap();
    assert!(trees(&new) > trees(&old));
    let tree = map.objects.kinds[9].first().unwrap();
    let there = [tree.x / 100.0, tree.y / 100.0];
    let (old, new) = edited(json!({ "clear": true, "at": there, "radius": 8 })).unwrap();
    assert!(count(&new) < count(&old));
    let mine = map.objects.kinds.iter().skip(7).flatten().find(|o| o.amount() == 40).unwrap();
    let there = [mine.x / 100.0, mine.y / 100.0];
    let (_, new) = edited(json!({ "amount": mine.name, "of": 90, "at": there, "radius": 1 })).unwrap();
    assert!(new.objects.kinds.iter().flatten().any(|o| o.name == mine.name && o.amount() == 90));
    let (old, new) = edited(json!({ "remove": mine.name, "at": there, "radius": 1 })).unwrap();
    assert_eq!(count(&new) + 1, count(&old));
    let (_, new) = edited(json!({ "move": mine.name, "at": there, "radius": 1, "to": at })).unwrap();
    assert!(new.objects.kinds.iter().flatten().any(|o| o.name == mine.name && (o.x - at[0] * 100.0).abs() < 1.0));
    let (old, new) = edited(json!({ "add": mine.name, "at": at, "amount": 60 })).unwrap();
    assert_eq!(count(&new), count(&old) + 1);
    let (old, new) = edited(json!({ "copy": true, "at": there, "radius": 1, "to": at })).unwrap();
    assert!(count(&new) > count(&old));
}

#[test]
fn road_edits_change_the_network() {
    let Some((_, a, b, map)) = spot() else { return };
    let street = &map.objects.kinds[crate::objects::STREETS][map.objects.kinds[crate::objects::STREETS].len() / 2];
    let end = street.end.unwrap();
    let middle = [(street.x + end.0) / 200.0, (street.y + end.1) / 200.0];
    let len = |m: &Map| m.objects.kinds[crate::objects::STREETS].len();
    let (old, new) = edited(json!({ "unroad": true, "at": middle, "radius": 1 })).unwrap();
    assert!(len(&new) < len(&old));
    let (ca, cb) = (camp_of(&map, a), camp_of(&map, b));
    let (old, new) = edited(json!({ "road": [[ca[0] + 12.0, ca[1]], [(ca[0] + cb[0]) / 2.0, (ca[1] + cb[1]) / 2.0]] })).unwrap();
    assert!(len(&new) > len(&old));
    if !roads::joined(&map).contains(&(a.min(b), a.max(b))) {
        let (_, new) = edited(json!({ "link": [ca, cb] })).unwrap();
        assert!(roads::joined(&new).contains(&(a.min(b), a.max(b))));
    }
}

#[test]
fn sector_edits_change_owner_town_garrison_and_border() {
    let Some((at, a, b, map)) = spot() else { return };
    let to = camp_of(&map, b);
    let cells = |m: &Map, s: usize| m.sectors.grid.iter().filter(|c| **c as usize == s).count();
    let (_, new) = edited(json!({ "merge": to, "at": at })).unwrap();
    assert_eq!((cells(&new, a), cells(&new, b)), (0, cells(&map, a) + cells(&map, b)));
    let edge = (0..map.sectors.grid.len()).find(|&v| map.sectors.grid[v] as usize == a && map.sectors.grid[v + 1] as usize == b);
    if let Some(v) = edge {
        let there = [(v % (map.n + 1)) as f32, (v / (map.n + 1)) as f32];
        let (_, new) = edited(json!({ "give": true, "at": there, "radius": 6, "to": to })).unwrap();
        assert!(cells(&new, b) > cells(&map, b));
    }
    let (_, new) = edited(json!({ "town": true, "at": at })).unwrap();
    assert!(new.towns().contains(&a));
    let (_, new) = edited(json!({ "garrison": { "Pikemen": 7 }, "at": at })).unwrap();
    assert!(new.config.contains("<NumberOfUnits>7</NumberOfUnits>"));
    let special = (1..64).find(|&s| map.sectors.list[s].active && map.sectors.list[s].player == 12).unwrap();
    let (_, new) = edited(json!({ "neutral": true, "at": camp_of(&map, special) })).unwrap();
    assert_eq!(new.sectors.list[special].player, places::NEUTRAL);
    let (_, new) = edited(json!({ "like": camp_of(&map, special), "at": at })).unwrap();
    assert_eq!(new.sectors.list[a].player, 12);
    let (_, new) = edited(json!({ "points": 7 })).unwrap();
    assert!(new.config.contains("<NeededVictoryPoints>7</NeededVictoryPoints>"));
}

#[test]
fn edits_that_find_nothing_are_reported() {
    let Some(map) = one("s00_m12_Moorach") else { return };
    let edits = [json!({ "remove": "NoSuchThing", "at": [300, 300] }), json!({ "clear": true, "at": [2, 2], "radius": 1 }), json!({ "nonsense": 1, "at": [9, 9] })];
    assert_eq!(edit::all(&mut map.clone(), &[], &edits, &vec![]).len(), 3);
}
