//! mapsmith reads, checks and builds Settlers 7 map folders. Every command prints one JSON object.
mod check;
mod dxt;
mod edit;
mod join;
mod land;
mod layout;
mod map;
mod mirror;
mod num;
mod objects;
mod picture;
mod place;
mod places;
mod rate;
mod recipe;
mod render;
mod roads;
mod scenery;
mod sectors;
mod settle;
mod terrain;
#[cfg(test)]
mod tests;

use map::Map;
use mirror::Cut;
use serde_json::{json, Value};
use std::{path::Path, process::ExitCode};

pub type Res<T> = Result<T, String>;

/// Direction that is reversed: X swaps low and high x, Y swaps low and high y.
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Axis {
    X = 0,
    Y = 1,
}

type Place = (usize, usize);

impl Axis {
    /// (place to write, place to read) for a grid of side*side, to fill one half from the other.
    pub fn pairs(self, side: usize, keep_low: bool) -> impl Iterator<Item = (Place, Place)> {
        (0..side / 2).flat_map(move |a| {
            (0..side).map(move |b| {
                let (low, high) = (a, side - 1 - a);
                let (to, from) = if keep_low { (high, low) } else { (low, high) };
                match self {
                    Axis::X => ((to, b), (from, b)),
                    Axis::Y => ((b, to), (b, from)),
                }
            })
        })
    }
}

const USAGE: &str = "mapsmith inspect <map>
mapsmith objects <map> <sector>                      everything that stands in a sector
mapsmith check <map>...
mapsmith render <map> <out.png>
mapsmith survey <map>...                             mirror cuts that work, best first
mapsmith mirror <map> <new map> <x|y> <low|high>     keep one half, mirror it into the other
mapsmith settle <map> <new map> <sector>...          make neutral sectors to starts of further players
mapsmith rate <map>...                               fairness and use of every start
mapsmith build <recipe> <maps folder> [<new map>]    build a recipe; without a target only check and rate
mapsmith freeze <recipe> <maps folder>               write the hash of the result into the recipe
mapsmith layout <maps folder> <players> <seed> <count>   find layouts from parameters, best first, as recipes
mapsmith view <map> <out.png> <layer> [<x> <y> <cells>]   cut-out with a grid: ground, height, slope, blocked, owner, deposits, plan";

fn load_all(folders: &[&str]) -> Res<Vec<Map>> {
    std::thread::scope(|s| {
        let tasks: Vec<_> = folders.iter().map(|f| s.spawn(move || Map::load(Path::new(f)))).collect();
        tasks.into_iter().map(|t| t.join().unwrap()).collect()
    })
}

fn survey(folders: &[&str]) -> Res<Value> {
    let mut cuts = Vec::new();
    for (folder, map) in folders.iter().zip(load_all(folders)?) {
        for (axis, keep_low) in [(Axis::X, true), (Axis::X, false), (Axis::Y, true), (Axis::Y, false)] {
            let mut entry = match mirror::plan(&map, Cut { axis, keep_low }) {
                Ok(plan) => plan.summary(&map),
                Err(e) => json!({ "axis": format!("{axis:?}").to_lowercase(), "keep": if keep_low { "low" } else { "high" }, "impossible": e }),
            };
            entry["map"] = json!(folder);
            cuts.push(entry);
        }
    }
    cuts.sort_by(|a, b| {
        let score = |c: &Value| c["absorbed"].as_f64().unwrap_or(9.0);
        score(a).total_cmp(&score(b))
    });
    Ok(json!({ "cuts": cuts }))
}

fn mirror_map(folder: &str, target: &str, axis: &str, keep: &str) -> Res<(Value, bool)> {
    let cut = Cut {
        axis: match axis { "x" => Axis::X, "y" => Axis::Y, _ => return Err("the axis is x or y".into()) },
        keep_low: match keep { "low" => true, "high" => false, _ => return Err("keep low or high".into()) },
    };
    let map = Map::load(Path::new(folder))?;
    let plan = mirror::plan(&map, cut)?;
    let mut new = plan.build(&map)?;
    places::assign(&mut new, &[])?;
    new.save(Path::new(target))?;
    let report = check::folder(Path::new(target));
    let good = report["errors"].as_array().is_some_and(|e| e.is_empty());
    Ok((json!({ "written": target, "plan": plan.summary(&map), "check": report }), good))
}

fn run(args: &[String]) -> Res<(Value, bool)> {
    let words: Vec<&str> = args.iter().map(String::as_str).collect();
    match words[..] {
        ["inspect", folder] => Ok((check::inspect(&Map::load(Path::new(folder))?), true)),
        ["objects", folder, sector] => {
            let sector = sector.parse().map_err(|_| "the sector is a number")?;
            Ok((check::objects(&Map::load(Path::new(folder))?, sector), true))
        }
        ["check", ref folders @ ..] if !folders.is_empty() => {
            let mut good = true;
            let results: Vec<Value> = std::thread::scope(|s| {
                let tasks: Vec<_> = folders.iter().map(|f| s.spawn(move || check::folder(Path::new(f)))).collect();
                tasks.into_iter().map(|t| t.join().unwrap()).collect()
            });
            for r in &results {
                good &= r["errors"].as_array().is_some_and(|e| e.is_empty());
            }
            Ok((json!({ "ok": good, "maps": results }), good))
        }
        ["render", folder, out] => {
            let map = Map::load(Path::new(folder))?;
            render::overview(&map, 1024, Path::new(out))?;
            Ok((json!({ "written": out }), true))
        }
        ["survey", ref folders @ ..] if !folders.is_empty() => Ok((survey(folders)?, true)),
        ["mirror", folder, target, axis, keep] => mirror_map(folder, target, axis, keep),
        ["settle", folder, target, ref sectors @ ..] if !sectors.is_empty() => {
            let mut map = Map::load(Path::new(folder))?;
            for sector in sectors {
                settle::settle(&mut map, sector.parse().map_err(|_| "a sector is a number")?)?;
            }
            map.save(Path::new(target))?;
            let report = check::folder(Path::new(target));
            let good = report["errors"].as_array().is_some_and(|e| e.is_empty());
            Ok((json!({ "written": target, "players": map.castles.len(), "check": report }), good))
        }
        ["rate", ref folders @ ..] if !folders.is_empty() => {
            let rated = folders.iter().zip(load_all(folders)?).map(|(f, m)| json!({ "map": f, "rating": rate::rate(&m) }));
            Ok((json!({ "maps": rated.collect::<Vec<_>>() }), true))
        }
        ["build", recipe, maps] => recipe::make(recipe, maps, None),
        ["build", recipe, maps, target] => recipe::make(recipe, maps, Some(Path::new(target))),
        ["freeze", path, maps] => {
            let mut text = recipe::read(path)?;
            text["sha256"] = Value::Null;
            let library = recipe::Library::for_recipes(Path::new(maps), [&text])?;
            let hash = recipe::hash(&recipe::build(&text, &library)?.map.files());
            text["sha256"] = json!(hash);
            std::fs::write(path, recipe::pretty(&text)).map_err(|e| format!("{path}: {e}"))?;
            Ok((json!({ "recipe": path, "sha256": hash }), true))
        }
        ["layout", maps, players, seed, count] => {
            let int = |t: &str| t.parse::<u64>().map_err(|_| "players, seed and count are numbers".to_string());
            Ok((layout::find(Path::new(maps), int(players)? as usize, int(seed)?, int(count)?)?, true))
        }
        ["view", folder, out, layer, ref area @ ..] if area.is_empty() || area.len() == 3 => {
            let map = Map::load(Path::new(folder))?;
            let area: Vec<f32> = area.iter().map(|a| a.parse().map_err(|_| "x, y and size are cells".to_string())).collect::<Res<_>>()?;
            let area = if area.is_empty() { [0.0, 0.0, map.n as f32] } else { [area[0], area[1], area[2]] };
            render::view(&map, layer, area, Path::new(out))?;
            Ok((json!({ "written": out }), true))
        }
        _ => Err(USAGE.into()),
    }
}

fn main() -> ExitCode {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let (value, good) = run(&args).unwrap_or_else(|e| (json!({ "error": e }), false));
    println!("{}", serde_json::to_string_pretty(&value).unwrap());
    if good { ExitCode::SUCCESS } else { ExitCode::FAILURE }
}
