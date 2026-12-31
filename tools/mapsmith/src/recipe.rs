//! A map as one text file: which shipped maps, which part of them, which symmetry, which edits.
//!
//! The recipe holds no game data. The same recipe and the same shipped maps always give the same bytes.
use crate::{check, edit, join, join::Seam, land, map, map::Map, mirror, mirror::Cut, place::Place, places, rate, roads, roads::Images, Axis, Res};
use serde_json::{json, Value};
use sha2::{Digest, Sha256};
use std::{collections::BTreeMap, path::Path};

/// Cells around the sectors that keep the full ground picture.
const QUIET: u64 = 96;

/// The shipped maps, each read once.
pub struct Library {
    pub maps: BTreeMap<String, Map>,
}

impl Library {
    pub fn load(root: &Path, names: impl IntoIterator<Item = String>) -> Res<Library> {
        let names: std::collections::BTreeSet<String> = names.into_iter().collect();
        let maps = std::thread::scope(|s| {
            let tasks: Vec<_> = names.into_iter().map(|n| (n.clone(), s.spawn(move || Map::load(&root.join(&n)).map_err(|e| format!("{n}: {e}"))))).collect();
            tasks.into_iter().map(|(n, t)| Ok((n, t.join().unwrap()?))).collect::<Res<_>>()
        })?;
        Ok(Library { maps })
    }

    /// The maps a recipe names in "sources". Edits copy objects from all of them.
    pub fn for_recipes<'a>(root: &Path, recipes: impl IntoIterator<Item = &'a Value>) -> Res<Library> {
        let named = recipes.into_iter().flat_map(|r| r["sources"].as_array().into_iter().flatten());
        Library::load(root, named.filter_map(|s| s.as_str().map(String::from)))
    }
}

fn whole(v: &Value, what: &str) -> Res<i32> {
    v.as_i64().map(|v| v as i32).ok_or(format!("{what} is not a whole number"))
}

fn axis(v: &Value) -> Axis {
    if v.as_str() == Some("y") { Axis::Y } else { Axis::X }
}

fn part(library: &Library, p: &Value, side: usize) -> Res<Map> {
    let name = p["source"].as_str().ok_or("a part without a source")?;
    let source = library.maps.get(name).ok_or(format!("{name} is not loaded"))?;
    let flag = |i: usize| p["flip"][i].as_bool().unwrap_or(false);
    let shift = [0, 1].map(|i| p["shift"][i].as_i64().unwrap_or(0) as i32);
    source.placed(Place { from: source.n, to: side, shift, flip: [flag(0), flag(1)] })
}

pub struct Built {
    pub map: Map,
    pub lost: Vec<Value>,
    pub roads: Vec<(usize, usize)>,
}

pub fn build(recipe: &Value, library: &Library) -> Res<Built> {
    let side = whole(&recipe["side"], "side")? as usize;
    let parts = recipe["parts"].as_array().filter(|p| !p.is_empty() && p.len() <= 2).ok_or("a recipe needs one or two parts")?;
    let sources: Vec<&Map> = library.maps.values().collect();
    let edits = |name: &str| recipe[name].as_array().cloned().unwrap_or_default();
    let mut lost = Vec::new();
    let mut built = Vec::new();

    let mut map = part(library, &parts[0], side)?;
    if let Some(p) = parts.get(1) {
        let seam = Seam {
            axis: axis(&p["seam"]["axis"]),
            at: whole(&p["seam"]["at"], "seam at")? as usize,
            reach: p["seam"]["reach"].as_u64().unwrap_or(64) as usize,
            half_turn: false,
        };
        let first = map;
        map = join::join(&first, &part(library, p, side)?, seam)?;
        built = join::link(&mut map, &first, &vec![])?;
    }
    lost.extend(edit::all(&mut map, &sources, &edits("part_edits"), &vec![]));

    let cut = |axis| Cut { axis, keep_low: true };
    let mirrored = |map: &Map, axis| mirror::plan(map, cut(axis)).and_then(|p| p.build(map));
    let images: Images = match recipe["symmetry"].as_str() {
        Some("mirror") => {
            let axis = axis(&recipe["axis"]);
            map = mirrored(&map, axis)?;
            vec![[axis == Axis::X, axis == Axis::Y]]
        }
        Some("quarter") => {
            mirror::trim(&mut map, cut(Axis::Y));
            map = mirrored(&mirrored(&map, Axis::X)?, Axis::Y)?;
            vec![[true, false], [false, true], [true, true]]
        }
        Some("half turn") => {
            let turned = map.placed(Place { from: side, to: side, shift: [0; 2], flip: [true; 2] })?;
            let seam = Seam { axis: axis(&recipe["axis"]), at: side / 2, reach: recipe["reach"].as_u64().unwrap_or(48) as usize, half_turn: true };
            // the first map gives the low half
            let first = map;
            map = join::join(&first, &turned, seam)?;
            let images = vec![[true, true]];
            built.extend(join::link(&mut map, &first, &images)?);
            images
        }
        Some("none") => vec![],
        _ => return Err("symmetry is mirror, quarter, half turn or none".into()),
    };
    built.extend(roads::complete(&mut map, &images)?);
    lost.extend(edit::all(&mut map, &sources, &edits("edits"), &images));
    map.sectors.rebuild();
    places::join_starts(&mut map)?;
    let without = check::no_tavern(&map);
    if !without.is_empty() {
        return Err(format!("starts without a tavern: {without:?}"));
    }
    places::equal_houses(&mut map);
    land::quiet(&mut map, recipe["quiet"].as_u64().unwrap_or(QUIET) as usize);
    let teams: Vec<Vec<usize>> = serde_json::from_value(recipe["teams"].clone()).unwrap_or_default();
    places::assign(&mut map, &teams)?;

    let players = whole(&recipe["players"], "players")? as usize;
    if map.castles.len() != players {
        return Err(format!("{} starts for {players} players", map.castles.len()));
    }
    let sectors = map.sectors.list.iter().skip(1).filter(|s| s.active).count();
    if sectors > 63 {
        return Err(format!("{sectors} sectors, the game allows 63"));
    }
    map.config = mirror::player_profiles(&map.config, players)?;
    if let Some(points) = recipe["victory_points"].as_u64() {
        map.config = map::set(&map.config, "NeededVictoryPoints", &points.to_string())?;
    }
    map.info = mirror::players_info(&map, &map.castles)?;
    // the texts stand in the text file of the game under these names
    let name = recipe["map"].as_str().unwrap_or("");
    for (name, value) in [
        ("MapDescription", format!("{name}_MapDescription").as_str()),
        ("MapCategory", "Skirmish"),
        ("Status", "DevShow"),
        ("Size", "Large"),
    ] {
        map.info = map::set(&map.info, name, value)?;
    }
    Ok(Built { map, lost, roads: built })
}

/// One hash over names and contents of all files.
pub fn hash(files: &[(&str, Vec<u8>)]) -> String {
    let mut sum = Sha256::new();
    for (name, data) in files {
        sum.update(name.as_bytes());
        sum.update([0]);
        sum.update((data.len() as u64).to_le_bytes());
        sum.update(data);
    }
    sum.finalize().iter().map(|b| format!("{b:02x}")).collect()
}

pub fn read(path: &str) -> Res<Value> {
    let text = std::fs::read_to_string(path).map_err(|e| format!("{path}: {e}"))?;
    serde_json::from_str(&text).map_err(|e| format!("{path}: {e}"))
}

/// Builds a recipe, checks it and writes the folder. Good only if the hash is the one in the recipe.
pub fn make(path: &str, sources: &str, target: Option<&Path>) -> Res<(Value, bool)> {
    let recipe = read(path)?;
    let library = Library::for_recipes(Path::new(sources), [&recipe])?;
    let built = build(&recipe, &library)?;
    let hash = hash(&built.map.files());
    let wanted = recipe["sha256"].as_str();
    let (mut errors, mut warnings) = (Vec::new(), Vec::new());
    check::rules(&built.map, &mut errors, &mut warnings);
    match wanted {
        Some(w) if w != hash => return Err(format!("the result has the hash {hash}, the recipe wants {w}; nothing was written")),
        None => warnings.push("the recipe is not frozen: no hash to compare with".into()),
        _ => {}
    }
    if let Some(target) = target {
        built.map.save(target)?;
    }
    let good = errors.is_empty() && wanted.is_some();
    let sectors = built.map.sectors.list.iter().skip(1).filter(|s| s.active).count();
    Ok((
        json!({ "map": recipe["map"], "sha256": hash, "frozen": wanted.is_some(), "sectors": sectors, "road_networks": roads::count(&built.map), "cut_off": roads::cut_off(&built.map),
            "roads_added": built.roads, "lost_edits": built.lost, "errors": errors, "warnings": warnings, "rating": rate::rate(&built.map) }),
        good,
    ))
}

/// JSON with one edit per line, so that changes to a recipe stay readable.
pub fn pretty(recipe: &Value) -> String {
    let Some(object) = recipe.as_object() else { return recipe.to_string() };
    let rows: Vec<String> = object
        .iter()
        .filter(|(_, v)| !v.is_null())
        .map(|(k, v)| match v.as_array() {
            Some(list) if !list.is_empty() && list[0].is_object() => {
                format!("  {}: [\n{}\n  ]", json!(k), list.iter().map(|e| format!("    {e}")).collect::<Vec<_>>().join(",\n"))
            }
            _ => format!("  {}: {v}", json!(k)),
        })
        .collect();
    format!("{{\n{}\n}}\n", rows.join(",\n"))
}
