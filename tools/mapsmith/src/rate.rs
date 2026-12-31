//! How fair and how usable a map is, in numbers per start.
use crate::{check, map::Map, places, roads};
use serde_json::{json, Value};
use std::collections::BTreeSet;

/// Deposits by kind: a part of the name, and the share by which starts may differ from the mean.
const DEPOSITS: [(&str, &str); 7] =
    [("coal", "CoalMine"), ("iron", "IronMine"), ("gold", "GoldMine"), ("stone", "Stone"), ("fish", "FishingGround"), ("game", "HuntingGround"), ("wood", "")];
const RESOURCE_TREES: usize = 9;
/// Largest difference in height within a cell that still counts as building ground.
const LEVEL: f32 = 110.0;

struct Start {
    sector: usize,
    steps: [usize; 256],
    ground: f32,
    deposits: [f32; 7],
    enemy: usize,
    post: usize,
    monastery: usize,
    town: usize,
    /// sectors that this start reaches before all others; shared ones count in part
    reach: f32,
}

/// Cells of every sector that are free, dry and nearly level.
pub fn free_ground(map: &Map) -> [usize; 256] {
    let side = map.n + 1;
    let h = &map.terrain.heights;
    let mut out = [0; 256];
    for y in 0..map.n {
        for x in 0..map.n {
            let v = y * side + x;
            let corners = [h[v], h[v + 1], h[v + side], h[v + side + 1]];
            let (low, high) = corners.iter().fold((f32::MAX, f32::MIN), |(l, t), &c| (l.min(c), t.max(c)));
            if map.blocking[y * map.n + x] == 0 && high - low < LEVEL && low > map.terrain.water_height(v) {
                out[map.sectors.grid[v] as usize] += 1;
            }
        }
    }
    out
}

fn measure(map: &Map) -> Vec<Start> {
    let links = roads::joined(map);
    let sectors = places::starts(map);
    let free = free_ground(map);
    let all: Vec<[usize; 256]> = sectors.iter().map(|&s| roads::steps(&links, s)).collect();
    let teaching: Vec<usize> = check::monasteries(&map.global).into_iter().map(|m| m.1).collect();
    let towns = map.towns();
    let used: Vec<usize> = (1..map.sectors.list.len()).filter(|&s| map.sectors.list[s].active).collect();
    let posts: Vec<usize> = used.iter().copied().filter(|&s| map.sectors.list[s].player == 12).collect();
    let mut stock = vec![[0.0f32; 7]; 256];
    for (kind, list) in map.objects.kinds.iter().enumerate() {
        for o in list {
            let s = map.sectors.at_world(o.x, o.y);
            if kind == RESOURCE_TREES {
                stock[s][6] += 1.0;
            } else if (7..=17).contains(&kind) {
                if let Some(i) = DEPOSITS[..6].iter().position(|d| o.name.contains(d.1)) {
                    stock[s][i] += o.amount().max(1) as f32;
                }
            }
        }
    }
    let nearest = |steps: &[usize; 256], of: &[usize]| of.iter().map(|&s| steps[s]).min().unwrap_or(usize::MAX);
    sectors
        .iter()
        .enumerate()
        .map(|(i, &sector)| {
            let steps = all[i];
            let within = |d: usize| used.iter().copied().filter(move |&s| steps[s] <= d);
            let others: Vec<usize> = sectors.iter().enumerate().filter(|o| o.0 != i).map(|o| *o.1).collect();
            Start {
                sector,
                steps,
                ground: within(1).map(|s| free[s] as f32).sum(),
                deposits: std::array::from_fn(|k| within(2).map(|s| stock[s][k]).sum()),
                enemy: nearest(&steps, &others),
                post: nearest(&steps, &posts),
                monastery: nearest(&steps, &teaching),
                town: if towns.is_empty() { 0 } else { nearest(&steps, &towns) },
                reach: used
                    .iter()
                    .map(|&s| {
                        let least = all.iter().map(|a| a[s]).min().unwrap();
                        let ties = all.iter().filter(|a| a[s] == least).count();
                        if least < usize::MAX && steps[s] == least { 1.0 / ties as f32 } else { 0.0 }
                    })
                    .sum(),
            }
        })
        .collect()
}

/// Rating of a map: numbers per start, what breaks a rule, and a score in which lower is better.
pub fn rate(map: &Map) -> Value {
    let starts = measure(map);
    let free = free_ground(map);
    let count = starts.len().max(1) as f32;
    let mut problems = Vec::new();
    let mut score = 0.0f32;
    let mean = |f: &dyn Fn(&Start) -> f32| starts.iter().map(f).sum::<f32>() / count;
    let mut far = |name: &str, limit: f32, weight: f32, f: &dyn Fn(&Start) -> f32, problems: &mut Vec<String>| {
        let mean = mean(f);
        let mut worst = 0.0f32;
        for (i, s) in starts.iter().enumerate() {
            let off = if mean > 0.0 { f(s) / mean - 1.0 } else { 0.0 };
            worst = worst.max(off.abs());
            if off.abs() > limit {
                problems.push(format!("start {}: {name} {:+.0} % from the mean", i + 1, off * 100.0));
            }
        }
        score += weight * (worst - limit).max(0.0) * 10.0 + weight * worst;
    };
    far("level ground", 0.15, 2.0, &|s| s.ground, &mut problems);
    // the start sector alone carries the first quarter of a match; the shipped maps have 11,000 cells and more
    far("own level ground", 0.2, 3.0, &|s| free[s.sector] as f32, &mut problems);
    far("sectors in reach", 0.2, 2.0, &|s| s.reach, &mut problems);
    for (k, (name, _)) in DEPOSITS.iter().enumerate() {
        far(name, 0.2, if ["game", "fish", "wood"].contains(name) { 0.3 } else { 0.7 }, &|s| s.deposits[k], &mut problems);
    }
    for (i, s) in starts.iter().enumerate() {
        for (k, (name, _)) in DEPOSITS.iter().enumerate().filter(|d| !["fish", "game"].contains(&d.1 .0)) {
            if s.deposits[k] == 0.0 {
                problems.push(format!("start {}: no {name} within two steps", i + 1));
                score += 3.0;
            }
        }
        if free[s.sector] < 11_000 {
            problems.push(format!("start {}: only {} level cells in its own sector", i + 1, free[s.sector]));
            score += 5.0;
        }
        if s.enemy < 2 {
            problems.push(format!("start {}: another start is its neighbour", i + 1));
            score += 10.0;
        }
        if s.reach < 4.0 {
            problems.push(format!("start {}: only {:.1} sectors in reach", i + 1, s.reach));
            score += 4.0;
        }
    }
    let mut spread = |name: &str, f: &dyn Fn(&Start) -> usize| {
        let values: BTreeSet<usize> = starts.iter().map(f).collect();
        let (low, high) = (*values.first().unwrap_or(&0), *values.last().unwrap_or(&0));
        if high == usize::MAX {
            problems.push(format!("not every start reaches a {name}"));
            score += 20.0;
        } else if high - low > 1 {
            problems.push(format!("steps to the nearest {name}: {low} to {high}"));
            score += 2.0 * (high - low - 1) as f32;
        }
    };
    spread("start", &|s| s.enemy);
    spread("trading post", &|s| s.post);
    spread("monastery", &|s| s.monastery);
    spread("town", &|s| s.town);
    let rows: Vec<Value> = starts
        .iter()
        .enumerate()
        .map(|(i, s)| {
            let deposits: serde_json::Map<String, Value> = DEPOSITS.iter().zip(s.deposits).map(|(d, v)| (d.0.to_string(), json!(v))).collect();
            // the mines by name and place, for edits
            let mines: Vec<Value> = map.objects.kinds[7..].iter().flatten().filter(|o| o.name.contains("Mine") && o.party <= 13).filter_map(|o| {
                let steps = s.steps[map.sectors.at_world(o.x, o.y)];
                (steps <= 2).then(|| json!([o.name, (o.x / 100.0).round(), (o.y / 100.0).round(), o.amount(), steps]))
            }).collect();
            json!({ "start": i + 1, "sector": s.sector, "ground": s.ground, "own_ground": free[s.sector], "reach": (s.reach * 10.0).round() / 10.0, "deposits": deposits, "mines": mines,
                "steps": { "start": s.enemy, "post": s.post, "monastery": s.monastery, "town": s.town },
                "to_starts": starts.iter().map(|o| s.steps[o.sector].min(99)).collect::<Vec<_>>() })
        })
        .collect();
    // steps of every start to the places that count, to judge their choice
    let places: Vec<Value> = map
        .objects
        .camps()
        .iter()
        .map(|c| (map.sectors.at_world(c.x, c.y), c))
        .filter(|(s, _)| map.sectors.list[*s].active)
        .map(|(s, c)| {
            json!([s, map.sectors.list[s].player, free[s], c.name, (c.x / 100.0).round(), (c.y / 100.0).round(),
                starts.iter().map(|o| o.steps[s].min(99)).collect::<Vec<_>>()])
        })
        .collect();
    json!({ "score": (score * 100.0).round() / 100.0, "problems": problems, "starts": rows, "places": places })
}
