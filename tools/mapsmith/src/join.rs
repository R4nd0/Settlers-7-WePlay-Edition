//! Puts two maps of the same size together along a line that follows cliffs and avoids buildings.
//!
//! The line is found like a cheapest path: it costs little where both maps are blocked or empty and much
//! at camps, starts and roads. Heights, ground colours and materials change over gradually across it.
use crate::{check, dxt, map, map::Map, mirror, objects::Object, objects::CAMPS, objects::STREETS, places, roads, sectors::Sector, terrain, Axis, Res};
use std::collections::{BTreeMap, BTreeSet};

#[derive(Clone, Copy)]
pub struct Seam {
    pub axis: Axis,
    /// cell on the axis around which the line runs, and how far it may leave it
    pub at: usize,
    pub reach: usize,
    /// the second map is the first one turned by 180 degrees, so the line has to be its own image
    pub half_turn: bool,
}

/// Half the width in cells over which heights and colours change over.
const HEIGHT_BAND: f32 = 22.0;
const COLOUR_BAND: f32 = 5.0;

fn smooth(t: f32) -> f32 {
    let t = t.clamp(0.0, 1.0);
    t * t * (3.0 - 2.0 * t)
}

/// Position of the line for every value of the other coordinate.
fn line(a: &Map, b: &Map, seam: &Seam) -> Vec<f32> {
    let (n, side) = (a.n, a.n + 1);
    let width = 2 * seam.reach + 1;
    let vertex = |along: usize, across: usize| if seam.axis == Axis::X { across * side + along } else { along * side + across };
    let mut costs = vec![0.0f32; side * width];
    for across in 0..side {
        for i in 0..width {
            let v = vertex((seam.at + i).saturating_sub(seam.reach).min(n), across);
            let (x, y) = ((v % side).min(n - 1), (v / side).min(n - 1));
            let mut cost = 0.6 + (a.terrain.heights[v] - b.terrain.heights[v]).abs() / 400.0;
            for m in [a, b] {
                let s = m.sectors.grid[v] as usize;
                cost += if s == 0 || m.blocking[y * n + x] > 0 { 0.0 } else { 0.7 };
                cost += if (1..=8).contains(&m.sectors.list[s].player) { 5.0 } else { 0.0 };
                cost += if m.terrain.heights[v] < m.terrain.water_height(v) { 1.0 } else { 0.0 };
            }
            costs[across * width + i] = cost;
        }
    }
    for m in [a, b] {
        for (kind, list) in m.objects.kinds.iter().enumerate() {
            let (r, extra) = match kind {
                CAMPS => (22i32, 60.0),
                0 | 3..=6 => (9, 30.0),
                7 | 8 | 10 | 16 | 17 => (5, 12.0),
                STREETS => (2, 2.0),
                _ => continue,
            };
            for o in list {
                let p = [(o.x / 100.0).round() as i32, (o.y / 100.0).round() as i32];
                let (along, across) = (p[seam.axis as usize] - seam.at as i32 + seam.reach as i32, p[1 - seam.axis as usize]);
                for c in (across - r).max(0)..=(across + r).min(n as i32) {
                    for i in (along - r).max(0)..=(along + r).min(width as i32 - 1) {
                        costs[c as usize * width + i as usize] += extra;
                    }
                }
            }
        }
    }
    // cheapest line from the last row to the first; with a half turn only half of it is free
    let rows = if seam.half_turn { n / 2 + 1 } else { side };
    let mut sum = costs.clone();
    let mut from = vec![0i32; side * width];
    if seam.half_turn {
        (0..width).filter(|&i| i != seam.reach).for_each(|i| sum[(rows - 1) * width + i] = f32::MAX / 4.0);
    }
    for r in (0..rows - 1).rev() {
        for i in 0..width {
            let next = |d: i32| {
                let j = i as i32 + d;
                (0..width as i32).contains(&j).then(|| (sum[(r + 1) * width + j as usize] + 0.35 * d.abs() as f32, d))
            };
            let best = [0, -1, 1].into_iter().filter_map(next).min_by(|a, b| a.0.total_cmp(&b.0)).unwrap();
            sum[r * width + i] = costs[r * width + i] + best.0;
            from[r * width + i] = best.1;
        }
    }
    let mut i = (0..width).min_by(|&a, &b| sum[a].total_cmp(&sum[b])).unwrap() as i32;
    let mut out = vec![0.0; side];
    for r in 0..rows {
        out[r] = seam.at as f32 + i as f32 - seam.reach as f32;
        i += from[r * width + i as usize];
    }
    if seam.half_turn {
        (rows..side).for_each(|r| out[r] = n as f32 - out[n - r]);
    }
    out
}

/// Which water level of the joined map each level of both maps becomes.
fn water(a: &Map, b: &Map, on_a: &[bool]) -> Res<([f32; 4], [[u8; 4]; 2])> {
    let mut seen = [[0usize; 4]; 2];
    for (v, &first) in on_a.iter().enumerate() {
        let t = if first { &a.terrain } else { &b.terrain };
        let level = t.water[v][3] as usize;
        if level < 4 && t.heights[v] < t.water_levels[level] {
            seen[!first as usize][level] += 1;
        }
    }
    let mut table: Vec<f32> = vec![if seen[0][0] == 0 && seen[1][0] > 0 { b.terrain.water_levels[0] } else { a.terrain.water_levels[0] }];
    for (t, seen) in [&a.terrain, &b.terrain].into_iter().zip(seen) {
        for (level, _) in t.water_levels.into_iter().zip(seen).filter(|s| s.1 > 40) {
            if table.iter().all(|l| (l - level).abs() > 25.0) {
                table.push(level);
            }
        }
    }
    if table.len() > 4 {
        return Err(format!("the maps have water at {} heights, a map has room for 4", table.len()));
    }
    table.resize(4, table.iter().copied().fold(f32::MAX, f32::min).min(100.0));
    let place = |level: f32| {
        // a level nobody sees must not become a flood
        let (i, _) = table.iter().enumerate().min_by(|a, b| {
            let far = |l: f32| if l > level + 25.0 { 1e6 + l } else { level - l };
            far(*a.1).total_cmp(&far(*b.1))
        }).unwrap();
        i as u8
    };
    Ok((table.clone().try_into().unwrap(), [a.terrain.water_levels.map(place), b.terrain.water_levels.map(place)]))
}

/// One table of ground materials for both maps, and the new number of each material of the second.
fn materials(a: &Map, b: &Map, on_a: &[bool]) -> Res<(Vec<(String, u32)>, Vec<u8>)> {
    let (n, side) = (a.n, a.n + 1);
    let p = terrain::index_side(n);
    let mut used = [[false; 256]; 2];
    for y in 0..n {
        for x in 0..n {
            for v in [y * side + x, y * side + x + 1, (y + 1) * side + x, (y + 1) * side + x + 1] {
                let m = if on_a[v] { a } else { b };
                m.terrain.materials[y * p + x].iter().for_each(|&i| used[!on_a[v] as usize][i as usize] = true);
            }
        }
    }
    let mut table = a.materials.clone();
    let mut new = vec![0u8; 256];
    let mut free: Vec<usize> = (1..table.len()).filter(|&i| !used[0][i]).rev().collect();
    let mut taken: BTreeSet<usize> = BTreeSet::new();
    let wanted = || b.materials.iter().enumerate().filter(|m| used[1][m.0]);
    for (i, m) in wanted() {
        if let Some(at) = a.materials.iter().position(|o| o.0.eq_ignore_ascii_case(&m.0)) {
            new[i] = at as u8;
            taken.insert(at);
        }
    }
    free.retain(|i| !taken.contains(i));
    for (i, m) in wanted() {
        if !a.materials.iter().any(|o| o.0.eq_ignore_ascii_case(&m.0)) {
            let at = free.pop().ok_or("the ground materials of both maps do not fit into one table")?;
            table[at] = m.clone();
            new[i] = at as u8;
        }
    }
    Ok((table, new))
}

/// New castle slot for every old one, 0 where the castle was cut away.
type Slots = [usize; 9];

fn party(old: i32, slots: &Slots) -> i32 {
    match old {
        1..=8 if slots[old as usize] == 0 => places::NEUTRAL,
        1..=8 => slots[old as usize] as i32,
        _ => old,
    }
}

fn reslot(o: &mut Object, slots: &Slots) {
    o.party = party(o.party as i32, slots) as u8;
    if let Some((head, slot)) = o.script.rsplit_once("Player").and_then(|(h, s)| Some((h, s.parse::<usize>().ok()?))) {
        o.script = match slots.get(slot).copied().unwrap_or(0) {
            0 => String::new(),
            new => format!("{head}Player{new}"),
        };
    }
}

pub fn join(a: &Map, b: &Map, seam: Seam) -> Res<Map> {
    let (n, side) = (a.n, a.n + 1);
    if b.n != n || a.castles.len().max(b.castles.len()) > 8 {
        return Err("the parts have different sizes".into());
    }
    let mut b = b.clone();
    let path = line(a, &b, &seam);
    let depth = |x: f32, y: f32| {
        let p = [x, y];
        let across = p[1 - seam.axis as usize].clamp(0.0, n as f32);
        let i = (across as usize).min(n - 1);
        p[seam.axis as usize] - (path[i] + (path[i + 1] - path[i]) * (across - i as f32))
    };
    // the second map is lifted or lowered so that open ground meets at the same height
    let mut steps: Vec<f32> = (0..side * side)
        .filter(|v| depth((v % side) as f32, (v / side) as f32).abs() < 3.0 && a.sectors.grid[*v] > 0 && b.sectors.grid[*v] > 0)
        .map(|v| a.terrain.heights[v] - b.terrain.heights[v])
        .collect();
    steps.sort_by(f32::total_cmp);
    if !seam.half_turn && a.terrain.ocean + b.terrain.ocean < 2 {
        b.lift(steps.get(steps.len() / 2).copied().unwrap_or(0.0).round());
    } else if a.terrain.ocean + b.terrain.ocean == 2 {
        b.lift(a.terrain.water_levels[0] - b.terrain.water_levels[0]);
    }
    let on_a: Vec<bool> = (0..side * side).map(|v| depth((v % side) as f32, (v / side) as f32) < 0.0).collect();
    let mut out = a.clone();

    // ground
    let (levels, slots) = water(a, &b, &on_a)?;
    out.terrain.ocean |= b.terrain.ocean;
    out.terrain.water_levels = levels;
    for v in 0..side * side {
        let d = depth((v % side) as f32, (v / side) as f32);
        let h = a.terrain.heights[v] + (b.terrain.heights[v] - a.terrain.heights[v]) * smooth((d / HEIGHT_BAND + 1.0) / 2.0);
        out.terrain.heights[v] = h;
        let wet = |t: &terrain::Terrain| d.abs() < HEIGHT_BAND && h < t.water_height(v) && t.heights[v] < t.water_height(v);
        let first = if on_a[v] { !wet(&b.terrain) || wet(&a.terrain) } else { wet(&a.terrain) && !wet(&b.terrain) };
        let (t, map) = if first { (&a.terrain, slots[0]) } else { (&b.terrain, slots[1]) };
        let mut w = t.water[v];
        w[3] = map.get(w[3] as usize).copied().unwrap_or(w[3]);
        out.terrain.water[v] = w;
    }
    let p = terrain::index_side(n);
    let (table, new) = materials(a, &b, &on_a)?;
    out.materials = table;
    let mut other = b.terrain.clone();
    let mut mixed: BTreeMap<(usize, usize), [bool; 4]> = BTreeMap::new();
    for y in 0..n {
        for x in 0..n {
            // corners in the order of the materials: low x/high y, high/high, high/low, low/low
            let corners = [(y + 1) * side + x, (y + 1) * side + x + 1, y * side + x + 1, y * side + x].map(|v| !on_a[v]);
            if corners == [false; 4] {
                continue;
            }
            let of_b = b.terrain.materials[y * p + x];
            let cell = &mut out.terrain.materials[y * p + x];
            (0..4).filter(|&k| corners[k]).for_each(|k| cell[k] = new[of_b[k] as usize]);
            mixed.insert((x, y), corners);
        }
    }
    for ((ours, unit, weights), (theirs, ..)) in out.terrain.textures().into_iter().zip(other.textures()) {
        for y in 0..n / unit {
            for x in 0..n / unit {
                let (block, second) = (ours.get(x, y), theirs.get(x, y));
                if weights {
                    let new = match mixed.get(&(x, y)) {
                        None => continue,
                        Some([true, true, true, true]) => second,
                        Some(corners) => {
                            let (a, b) = (dxt::decode(&block), dxt::decode(&second));
                            let four = |[r, g, b]: [u8; 3]| [b as i32, g as i32, r as i32, (255 - r as i32 - g as i32 - b as i32).max(0)];
                            dxt::encode(&std::array::from_fn(|i| {
                                let (a, b) = (four(a[i]), four(b[i]));
                                let w: [i32; 4] = std::array::from_fn(|k| if corners[k] { b[k] } else { a[k] });
                                let sum = w.iter().sum::<i32>();
                                if sum == 0 { [0, 0, 0] } else { [w[2], w[1], w[0]].map(|v| v * 255 / sum) }
                            }))
                        }
                    };
                    ours.set(x, y, new);
                    continue;
                }
                let d = depth((x as f32 + 0.5) * unit as f32, (y as f32 + 0.5) * unit as f32);
                if d < -COLOUR_BAND - unit as f32 {
                    continue;
                }
                if d > COLOUR_BAND + unit as f32 {
                    ours.set(x, y, second);
                    continue;
                }
                let (a, b) = (dxt::decode(&block), dxt::decode(&second));
                ours.set(x, y, dxt::encode(&std::array::from_fn(|i| {
                    let at = |c: usize, k: usize| (c as f32 + (k as f32 + 0.5) / 4.0) * unit as f32;
                    let w = smooth((depth(at(x, i % 4), at(y, i / 4)) / COLOUR_BAND + 1.0) / 2.0);
                    std::array::from_fn(|c| (a[i][c] as f32 + (b[i][c] as f32 - a[i][c] as f32) * w).round() as i32)
                })));
            }
        }
    }
    for y in 0..n {
        for x in 0..n {
            if depth(x as f32 + 0.5, y as f32 + 0.5) >= 0.0 {
                out.blocking[y * n + x] = b.blocking[y * n + x];
            }
        }
    }
    out.minimap.join(&b.minimap, n, |x, y| smooth((depth(x, y) / COLOUR_BAND + 1.0) / 2.0));
    out.clutter.retain(|x, y| depth(x, y) < 0.0);
    b.clutter.retain(|x, y| depth(x, y) >= 0.0);
    out.clutter.add(&b.clutter)?;
    out.mountains.retain(|x, y| depth(x, y) < 0.0);
    b.mountains.retain(|x, y| depth(x, y) >= 0.0);
    out.mountains.add(&b.mountains);
    out.clouds.retain(|x, y| depth(x, y) < 0.0);
    b.clouds.retain(|x, y| depth(x, y) >= 0.0);
    out.clouds.add(&b.clouds);
    out.settings = models(&a.settings, &b.settings)?;

    // sectors and what stands in them; the second map counts on after the first
    let base = a.sectors.list.len();
    if base + b.sectors.list.len() > 256 {
        return Err("the parts have too many sectors".into());
    }
    for (v, first) in on_a.iter().enumerate() {
        let s = b.sectors.grid[v];
        if !first {
            out.sectors.grid[v] = if s > 0 { s + base as u8 } else { 0 };
        }
    }
    let world = |x: f32, y: f32| depth(x / 100.0, y / 100.0);
    let mut slots: [Slots; 2] = [[0; 9]; 2];
    out.castles.clear();
    for (i, m) in [a, &b].into_iter().enumerate() {
        for (k, &(x, y)) in m.castles.iter().enumerate().filter(|c| m.sectors.at_world(c.1 .0, c.1 .1) > 0) {
            if (world(x, y) < 0.0) == (i == 0) {
                out.castles.push((x, y));
                slots[i][k + 1] = out.castles.len();
            }
        }
    }
    if out.castles.len() > 8 {
        return Err(format!("{} castles in both parts", out.castles.len()));
    }
    for (kind, list) in out.objects.kinds.iter_mut().enumerate() {
        list.retain(|o| world(o.x, o.y) < 0.0 && o.end.is_none_or(|e| world(e.0, e.1) < 0.0));
        let more = b.objects.kinds[kind].iter().filter(|o| world(o.x, o.y) >= 0.0 && o.end.is_none_or(|e| world(e.0, e.1) >= 0.0));
        list.iter_mut().for_each(|o| reslot(o, &slots[0]));
        list.extend(more.cloned().map(|mut o| {
            reslot(&mut o, &slots[1]);
            o
        }));
    }
    roads::settle_borders(&mut out);

    // new numbers without gaps
    let areas = out.sectors.areas();
    let mut ids = BTreeMap::new();
    let mut list = vec![Sector { colour: String::new(), active: false, neighbours: vec![], player: 0 }];
    for old in (1..256).filter(|&s| areas[s] > 0) {
        let mut sector = if old < base { a.sectors.list[old].clone() } else { b.sectors.list[old - base].clone() };
        sector.player = party(sector.player, &slots[(old >= base) as usize]);
        ids.insert(old, list.len());
        list.push(sector);
    }
    while list.len() < 64 {
        list.push(Sector { colour: String::new(), active: false, neighbours: vec![], player: 0 });
    }
    out.sectors.list = list;
    out.sectors.grid.iter_mut().filter(|s| **s > 0).for_each(|s| *s = ids[&(*s as usize)] as u8);
    out.config = config(a, &b, &ids, &slots, base, out.castles.len())?;
    out.info = mirror::players_info(a, &out.castles)?;
    out.sectors.rebuild();
    Ok(out)
}

/// Roads across the line of a joined map, between neighbours from both sides.
pub fn link(map: &mut Map, a: &Map, images: &roads::Images) -> Res<Vec<(usize, usize)>> {
    // a sector came from the first map if its camp did
    let first: BTreeSet<usize> = map
        .objects
        .camps()
        .iter()
        .filter(|c| a.objects.camps().iter().any(|o| (o.x, o.y) == (c.x, c.y)))
        .map(|c| map.sectors.at_world(c.x, c.y))
        .collect();
    let pairs: Vec<_> = map
        .sectors
        .contacts()
        .into_iter()
        .filter(|&((s, t), length)| s > 0 && t > 0 && length > 10 && first.contains(&s) && !first.contains(&t))
        .map(|p| p.0)
        .collect();
    roads::join(map, &pairs, images, 260.0)
}

fn models(a: &str, b: &str) -> Res<String> {
    let list = map::tag(a, "UsedModels").ok_or("MapDataSettings.xml: no UsedModels")?;
    let mut names = map::tags(list, "Model");
    for name in map::tags(map::tag(b, "UsedModels").unwrap_or(""), "Model") {
        if !names.contains(&name) {
            names.push(name);
        }
    }
    let new: String = names.iter().map(|n| format!("   <Model>{n}</Model>\r\n")).collect();
    let mut out = a.replacen(list, &format!("\r\n{new}  "), 1);
    // the camera may go as far as the more generous map allows
    if let (Some(x), Some(y)) = (map::tag(a, "ClampCameraBorder"), map::tag(b, "ClampCameraBorder")) {
        let number = |t: &str| t.trim().parse::<f32>().unwrap_or(0.0);
        if number(y) > number(x) {
            out = out.replacen(&format!("<ClampCameraBorder>{x}<"), &format!("<ClampCameraBorder>{y}<"), 1);
        }
    }
    Ok(out)
}

/// Victory points and garrisons of both maps with the new sector numbers.
fn config(a: &Map, b: &Map, ids: &BTreeMap<usize, usize>, slots: &[Slots; 2], base: usize, castles: usize) -> Res<String> {
    let mut points = String::from("\r\n");
    let mut garrisons = String::from("\r\n");
    for (m, add) in [(a, 0), (b, base)] {
        let section = |name: &str| map::tag(&m.config, name).ok_or(format!("MapConfigData.xml: no {name}"));
        for p in map::tags(section("VictoryPointList")?, "VictoryPoint") {
            let town = map::tag(p, "ProfileName") == Some("TownSector");
            let mut p = p.to_string();
            if town {
                let old: usize = map::tag(&p, "Value").and_then(|v| v.trim().parse().ok()).ok_or("town without a sector")?;
                let Some(id) = ids.get(&(old + add)) else { continue };
                p = map::set(&map::set(&p, "InstanceIdentifier", &format!("Town{id}"))?, "Value", &id.to_string())?;
            } else if add > 0 {
                continue;
            }
            points += &format!("  <VictoryPoint>{p}</VictoryPoint>\r\n");
        }
        for g in map::tags(section("SectorInfoList")?, "SectorInfo") {
            let int = |name| map::tag(g, name).and_then(|v| v.trim().parse::<usize>().ok()).ok_or(format!("garrison without {name}"));
            let Some(id) = ids.get(&(int("SectorID")? + add)) else { continue };
            let old = int("AssignedCastleSlot")?;
            let slot = slots[(add > 0) as usize].get(old).copied().unwrap_or(0);
            let mut text = map::set(&map::set(g, "SectorID", &id.to_string())?, "AssignedCastleSlot", &slot.to_string())?;
            if old > 0 && slot == 0 {
                text = map::set(&text, "GeneralProfile", "InvisibleGeneral")?;
            }
            garrisons += &format!("  <SectorInfo>{text}</SectorInfo>\r\n");
        }
    }
    let section = |name: &str| map::tag(&a.config, name).unwrap();
    let new = a.config.replacen(section("VictoryPointList"), &(points + " "), 1).replacen(section("SectorInfoList"), &(garrisons + " "), 1);
    mirror::player_profiles(&new, castles)
}

impl Map {
    /// Moves the ground, its water and the scenery up or down.
    pub fn lift(&mut self, by: f32) {
        self.terrain.heights.iter_mut().for_each(|h| *h += by);
        self.terrain.water_levels.iter_mut().for_each(|h| *h += by);
        for w in &mut self.terrain.water {
            let own = f32::from_le_bytes([w[4], w[5], w[6], w[7]]) + by;
            w[4..].copy_from_slice(&own.to_le_bytes());
        }
        self.mountains.lift(by);
        self.clouds.lift(by);
    }

    pub fn towns(&self) -> Vec<usize> {
        check::towns(&self.config)
    }
}
