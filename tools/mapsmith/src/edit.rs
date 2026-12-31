//! Changes by hand, given as JSON in a recipe. Places are in cells, heights and object sizes in world units.
//!
//! An edit applies to a place and to all its images in the symmetry of the map; `"once": true` keeps it to
//! one place. An edit that finds nothing to change is reported as lost and does not stop the build.
use crate::{num, dxt, map, map::Map, objects::Object, objects::CAMPS, objects::STREETS, place, place::AXES, places, roads, roads::Images, settle, terrain, Res};
use serde_json::Value;

type Point = (f32, f32);

const TREES: [usize; 2] = [9, 13];
const DECORATION: [usize; 5] = [9, 11, 12, 13, 14];

fn point(v: &Value) -> Res<Point> {
    match v.as_array().map(|a| a.iter().map(Value::as_f64).collect::<Vec<_>>()).as_deref() {
        Some([Some(x), Some(y)]) => Ok((*x as f32, *y as f32)),
        _ => Err(format!("{v} is not a place [x, y]")),
    }
}

fn number(edit: &Value, name: &str, default: f32) -> f32 {
    edit[name].as_f64().map_or(default, |v| v as f32)
}

/// Simple repeatable noise from 0 to 1 for a cell.
pub fn noise(x: i32, y: i32, salt: u32) -> f32 {
    let mut h = (x as u32).wrapping_mul(0x9E37_79B1) ^ (y as u32).wrapping_mul(0x85EB_CA77) ^ salt.wrapping_mul(0xC2B2_AE3D);
    h = (h ^ (h >> 15)).wrapping_mul(0x2C1B_3C6D);
    h = (h ^ (h >> 12)).wrapping_mul(0x297A_2D39);
    ((h ^ (h >> 15)) & 0xFFFF) as f32 / 65535.0
}

/// Corner points around a place: index and share of the way to the rim, 0 in the middle.
fn disc(map: &Map, (cx, cy): Point, radius: f32) -> Vec<(usize, f32)> {
    let side = map.n as i32 + 1;
    let r = radius.ceil() as i32;
    let mut out = Vec::new();
    for y in (cy as i32 - r).max(0)..=(cy as i32 + r).min(side - 1) {
        for x in (cx as i32 - r).max(0)..=(cx as i32 + r).min(side - 1) {
            let d = num::length(x as f32 - cx, y as f32 - cy) / radius;
            if d <= 1.0 {
                out.push(((y * side + x) as usize, d));
            }
        }
    }
    out
}

fn fall(d: f32, core: f32) -> f32 {
    let t = ((1.0 - d) / (1.0 - core).max(0.01)).clamp(0.0, 1.0);
    t * t * (3.0 - 2.0 * t)
}

fn near(o: &Object, at: Point, radius: f32) -> bool {
    num::length(o.x / 100.0 - at.0, o.y / 100.0 - at.1) <= radius
}

/// List and position of the nearest object whose name starts so.
fn find(map: &Map, name: &str, at: Point, radius: f32) -> Option<(usize, usize)> {
    let all = map.objects.kinds.iter().enumerate().flat_map(|(k, l)| l.iter().enumerate().map(move |(i, o)| (k, i, o)));
    all.filter(|(k, _, o)| *k != STREETS && o.name.starts_with(name) && near(o, at, radius))
        .min_by(|a, b| {
            let far = |o: &Object| num::length(o.x / 100.0 - at.0, o.y / 100.0 - at.1);
            far(a.2).total_cmp(&far(b.2))
        })
        .map(|(k, i, _)| (k, i))
}

/// An object of this name to copy, from this map or one of the maps it was made of.
fn model<'a>(map: &'a Map, library: &'a [&Map], name: &str) -> Res<(usize, Object)> {
    std::iter::once(map)
        .chain(library.iter().copied())
        .flat_map(|m| m.objects.kinds.iter().enumerate())
        .filter(|(k, _)| *k != STREETS && *k != CAMPS)
        .find_map(|(k, l)| l.iter().find(|o| o.name == name).map(|o| (k, o.clone())))
        .ok_or(format!("no {name} in the maps to copy from"))
}

fn flipped(o: &Object, flip: [bool; 2], size: f32) -> Object {
    AXES.iter().zip(flip).filter(|f| f.1).fold(o.clone(), |o, (&axis, _)| place::image(&o, axis, size))
}

fn sector_at(map: &Map, p: Point) -> Res<usize> {
    match map.sectors.at_world(p.0 * 100.0, p.1 * 100.0) {
        0 => Err(format!("no sector at {:.0}, {:.0}", p.0, p.1)),
        s => Ok(s),
    }
}

/// Mean ground colour of the cells that consist of one material.
fn colour_of(map: &Map, material: u8) -> Option<[i32; 3]> {
    let p = terrain::index_side(map.n);
    let picture = &map.terrain.diffuse[2];
    let mut sum = [0u64; 4];
    for y in (0..map.n).step_by(2) {
        for x in (0..map.n).step_by(2) {
            if map.terrain.materials[y * p + x] == [material; 4] && map.sectors.at(x, y) > 0 {
                let c = dxt::decode(&picture.get(x / 4, y / 4))[y % 4 * 4 + x % 4];
                (0..3).for_each(|i| sum[i] += c[i] as u64);
                sum[3] += 1;
            }
        }
    }
    (sum[3] > 20).then(|| [0, 1, 2].map(|i| (sum[i] / sum[3]) as i32))
}

fn paint(map: &mut Map, at: Point, radius: f32, material: u8, colour: Option<[i32; 3]>) {
    let (n, side, p) = (map.n, map.n + 1, terrain::index_side(map.n));
    let inside = |x: usize, y: usize| {
        let d = num::length(x as f32 - at.0, y as f32 - at.1);
        d <= radius * (0.75 + 0.25 * noise(x as i32 / 2, y as i32 / 2, 7))
    };
    let cells: std::collections::BTreeSet<(usize, usize)> =
        disc(map, at, radius + 1.0).into_iter().map(|(v, _)| ((v % side).min(n - 1), (v / side).min(n - 1))).collect();
    for &(x, y) in &cells {
        let corners = [(x, y + 1), (x + 1, y + 1), (x + 1, y), (x, y)];
        (0..4).filter(|&k| inside(corners[k].0, corners[k].1)).for_each(|k| map.terrain.materials[y * p + x][k] = material);
    }
    let Some(colour) = colour else { return };
    for (level, unit, weights) in map.terrain.textures() {
        if weights {
            continue;
        }
        let blocks: std::collections::BTreeSet<(usize, usize)> = cells.iter().map(|c| (c.0 / unit, c.1 / unit)).collect();
        for (x, y) in blocks {
            let old = dxt::decode(&level.get(x, y));
            let place = |c: usize, k: usize| (c as f32 + (k as f32 + 0.5) / 4.0) * unit as f32;
            level.set(x, y, dxt::encode(&std::array::from_fn(|i| {
                let d = num::length(place(x, i % 4) - at.0, place(y, i / 4) - at.1) / radius;
                // some of the old light and shade stays
                let w = 0.8 * fall(d, 0.6);
                std::array::from_fn(|c| (old[i][c] as f32 + (colour[c] as f32 - old[i][c] as f32) * w).round() as i32)
            })));
        }
    }
}

/// Applies one edit at one place. `flip` tells which image of the place this is.
fn apply(map: &mut Map, library: &[&Map], edit: &Value, flip: [bool; 2]) -> Res<()> {
    let size = map.size();
    let cells = map.n as f32;
    let here = |v: &Value| point(v).map(|p| roads::image_of(p, flip, cells));
    let radius = number(edit, "radius", 6.0);
    let text = |name: &str| edit[name].as_str();
    let nothing = |what: &str| format!("no {what} there");

    if let Some(points) = edit["road"].as_array() {
        let mut way: Vec<Point> = points.iter().map(here).collect::<Res<_>>()?;
        // both ends join the network if a node is near
        let nodes: Vec<Point> = map.objects.kinds[STREETS].iter().flat_map(|s| [(s.x, s.y), s.end.unwrap()]).collect();
        for p in &mut way {
            *p = (p.0 * 100.0, p.1 * 100.0);
        }
        let last = way.len().saturating_sub(1);
        for i in [0, last] {
            let far = |q: &Point| num::length(q.0 - way[i].0, q.1 - way[i].1);
            if let Some(q) = nodes.iter().copied().filter(|q| far(q) < 400.0).min_by(|a, b| far(a).total_cmp(&far(b))) {
                way[i] = q;
            }
        }
        return roads::build(map, &way);
    }
    if let Some(pair) = edit["link"].as_array() {
        let [a, b] = [&pair[0], &pair[1]].map(|p| here(p).and_then(|p| sector_at(map, p)));
        let (a, b) = (a?, b?);
        let done = roads::join(map, &[(a.min(b), a.max(b))], &vec![], f32::MAX)?;
        return if done.is_empty() { Err("no way between the two sectors".into()) } else { Ok(()) };
    }
    if let Some(points) = edit["points"].as_u64() {
        map.config = map::set(&map.config, "NeededVictoryPoints", &points.to_string())?;
        return Ok(());
    }

    let at = here(&edit["at"])?;
    if let Some(by) = edit["raise"].as_f64() {
        for (v, d) in disc(map, at, radius) {
            map.terrain.heights[v] += by as f32 * fall(d, 0.0);
        }
    } else if edit["flatten"].as_bool() == Some(true) {
        let height = number(edit, "height", map.height(at.0 * 100.0, at.1 * 100.0));
        for (v, d) in disc(map, at, radius) {
            let h = &mut map.terrain.heights[v];
            *h += (height - *h) * fall(d, 0.7);
        }
    } else if let Some(times) = edit["smooth"].as_u64() {
        let side = map.n + 1;
        let points = disc(map, at, radius);
        for _ in 0..times.min(50) {
            let old = map.terrain.heights.clone();
            for &(v, d) in points.iter().filter(|p| p.0 % side > 0 && p.0 % side < map.n && p.0 >= side && p.0 < side * map.n) {
                let mean = (old[v - 1] + old[v + 1] + old[v - side] + old[v + side]) / 4.0;
                map.terrain.heights[v] += (mean - old[v]) * fall(d, 0.7);
            }
        }
    } else if let Some(name) = text("paint") {
        let i = map.materials.iter().position(|m| m.0.eq_ignore_ascii_case(name)).ok_or(format!("the map has no ground material {name}"))?;
        let given = edit["colour"].as_array().map(|c| std::array::from_fn(|i| c.get(i).and_then(Value::as_i64).unwrap_or(0) as i32));
        let colour = given.or_else(|| colour_of(map, i as u8));
        paint(map, at, radius, i as u8, colour);
    } else if let Some(blocked) = edit["block"].as_bool() {
        let (n, side) = (map.n, map.n + 1);
        for (v, _) in disc(map, at, radius).into_iter().filter(|p| p.0 % side < n && p.0 / side < n) {
            map.blocking[v / side * n + v % side] = blocked as u8;
        }
    } else if edit["clear"].as_bool() == Some(true) {
        let mut gone = 0;
        for kind in DECORATION {
            let old = map.objects.kinds[kind].len();
            map.objects.kinds[kind].retain(|o| !near(o, at, radius));
            gone += old - map.objects.kinds[kind].len();
        }
        map.clutter.retain(|x, y| num::length(x - at.0, y - at.1) > radius);
        if gone == 0 {
            return Err(nothing("decoration"));
        }
    } else if edit["unroad"].as_bool() == Some(true) {
        let old = map.objects.kinds[STREETS].len();
        map.objects.kinds[STREETS].retain(|s| {
            let e = s.end.unwrap();
            num::length((s.x + e.0) / 200.0 - at.0, (s.y + e.1) / 200.0 - at.1) > radius
        });
        if map.objects.kinds[STREETS].len() == old {
            return Err(nothing("road"));
        }
    } else if let Some(name) = text("remove") {
        let (k, i) = find(map, name, at, radius).ok_or(nothing(name))?;
        if k == CAMPS {
            return Err("a sector needs its camp".into());
        }
        map.objects.kinds[k].remove(i);
    } else if let Some(name) = text("move") {
        let (k, i) = find(map, name, at, radius).ok_or(nothing(name))?;
        let to = here(&edit["to"])?;
        let turn = number(edit, "turn", 0.0) * if flip[0] != flip[1] { -1.0 } else { 1.0 };
        let new = (to.0 * 100.0, to.1 * 100.0);
        if k == CAMPS && map.sectors.at_world(new.0, new.1) != map.sectors.at_world(map.objects.kinds[k][i].x, map.objects.kinds[k][i].y) {
            return Err("a camp stays in its sector".into());
        }
        let o = &mut map.objects.kinds[k][i];
        (o.x, o.y) = new;
        o.rotation = (o.rotation + turn).rem_euclid(360.0);
    } else if let Some(name) = text("amount") {
        let amount = edit["of"].as_u64().ok_or("amount needs \"of\", a number")? as u32;
        let mut found = 0;
        for o in map.objects.kinds.iter_mut().skip(7).flatten().filter(|o| o.name.starts_with(name) && near(o, at, radius)) {
            o.set_amount(amount);
            found += 1;
        }
        if found == 0 {
            return Err(nothing(name));
        }
    } else if let Some(name) = text("add") {
        let (k, mut o) = model(map, library, name)?;
        let home = roads::image_of(at, flip, cells);
        (o.x, o.y, o.rotation) = (home.0 * 100.0, home.1 * 100.0, number(edit, "rotation", o.rotation));
        o.script = String::new();
        if let Some(amount) = edit["amount"].as_u64() {
            o.set_amount(amount as u32);
        }
        let mut o = flipped(&o, flip, size);
        o.name = name.to_string();
        if o.party > 0 {
            o.party = map.sectors.list[sector_at(map, at)?].player as u8;
        }
        map.objects.kinds[k].push(o);
    } else if let Some(to) = edit.get("to").filter(|_| edit["copy"].as_bool() == Some(true)) {
        let to = here(to)?;
        let by = ((to.0 - at.0) * 100.0, (to.1 - at.1) * 100.0);
        let mut found = 0;
        for kind in (0..map.objects.kinds.len()).filter(|k| ![STREETS, CAMPS].contains(k)) {
            let new: Vec<Object> = map.objects.kinds[kind]
                .iter()
                .filter(|o| near(o, at, radius))
                .map(|o| Object { x: o.x + by.0, y: o.y + by.1, script: String::new(), ..o.clone() })
                .collect();
            found += new.len();
            map.objects.kinds[kind].extend(new);
        }
        if found == 0 {
            return Err(nothing("object"));
        }
    } else if let Some(count) = edit["trees"].as_u64() {
        // more of the trees that stand around, on free ground away from roads
        let home = roads::image_of(at, flip, cells);
        let around = |o: &&Object| near(o, at, radius * 3.0 + 20.0) && o.name.starts_with("T_");
        let mut kinds: Vec<(usize, Object)> = TREES.iter().flat_map(|&k| map.objects.kinds[k].iter().filter(around).map(move |o| (k, o.clone()))).collect();
        kinds.sort_by(|a, b| (a.0, &a.1.name).cmp(&(b.0, &b.1.name)));
        kinds.dedup_by(|a, b| (a.0, &a.1.name) == (b.0, &b.1.name));
        if kinds.is_empty() {
            return Err(nothing("tree to copy"));
        }
        let only = text("kind");
        kinds.retain(|(_, o)| only.is_none_or(|name| o.name.starts_with(name)));
        for i in 0..count as i32 * 4 {
            let r = radius * noise(i, 0, home.0 as u32).sqrt();
            let (sin, cos) = num::sin_cos(noise(i, 1, home.1 as u32) * 360.0);
            let p = roads::image_of((home.0 + r * cos, home.1 + r * sin), flip, cells);
            let (x, y) = (p.0 as usize, p.1 as usize);
            let taken = map.objects.kinds.iter().enumerate().any(|(k, l)| (k == STREETS || k < 9 || k == 16) && l.iter().any(|o| match o.end {
                Some(e) => roads::off_line((p.0 * 100.0, p.1 * 100.0), (o.x, o.y), e) < 300.0,
                None => near(o, p, 7.0),
            }));
            if i % 4 != 0 || x >= map.n || y >= map.n || map.blocking[y * map.n + x] > 0 || taken || kinds.is_empty() {
                continue;
            }
            let (k, model) = &kinds[(noise(i, 2, 3) * (kinds.len() as f32 - 0.01)) as usize];
            let o = Object { x: p.0 * 100.0, y: p.1 * 100.0, rotation: (noise(i, 3, 5) * 360.0).floor(), ..model.clone() };
            map.objects.kinds[*k].push(o);
        }
    } else if edit["give"].as_bool() == Some(true) {
        // land within the radius goes to the sector at "to"; camps stay where they are
        let to = sector_at(map, here(&edit["to"])?)?;
        for (v, _) in disc(map, at, radius) {
            if map.sectors.grid[v] > 0 {
                map.sectors.grid[v] = to as u8;
            }
        }
        roads::settle_borders(map);
        map.sectors.rebuild();
        if map.objects.camps().iter().map(|c| map.sectors.at_world(c.x, c.y)).collect::<std::collections::BTreeSet<_>>().len() < map.objects.camps().len() {
            return Err("two camps would stand in one sector".into());
        }
    } else if let Some(into) = edit.get("merge") {
        let (from, to) = (sector_at(map, at)?, sector_at(map, here(into)?)?);
        merge(map, from, to)?;
    } else if let Some(units) = edit["garrison"].as_object() {
        let sector = sector_at(map, at)?;
        let list: String = units.iter().map(|(k, v)| format!("\r\n    <Unit>\r\n     <UnitGroup>{k}</UnitGroup>\r\n     <NumberOfUnits>{v}</NumberOfUnits>\r\n    </Unit>")).collect();
        let entries = map::tags(map::tag(&map.config, "SectorInfoList").unwrap_or(""), "SectorInfo");
        let old = entries.into_iter().find(|e| map::tag(e, "SectorID").and_then(|v| v.trim().parse().ok()) == Some(sector)).ok_or(nothing("garrison"))?;
        let new = map::set(old, "Units", &format!("{list}\r\n   "))?;
        map.config = map.config.replacen(old, &new, 1);
    } else if let Some(wanted) = edit["town"].as_bool() {
        places::town(map, sector_at(map, at)?, wanted)?;
    } else if let Some(like) = edit.get("like") {
        let (sector, model) = (sector_at(map, at)?, sector_at(map, here(like)?)?);
        places::become_like(map, sector, model)?;
    } else if edit["neutral"].as_bool() == Some(true) {
        let sector = sector_at(map, at)?;
        places::become_like(map, sector, places::plain_neighbour(map, sector)?)?;
    } else if edit["start"].as_bool() == Some(true) {
        settle::settle(map, sector_at(map, at)?)?;
    } else {
        return Err("unknown edit".into());
    }
    Ok(())
}

/// Makes two neighbouring sectors one. The camp of the first one goes.
fn merge(map: &mut Map, from: usize, to: usize) -> Res<()> {
    let player = map.sectors.list[from].player;
    if from == to || (1..=8).contains(&player) || !map.sectors.neighbour_sets()[from].contains(&to) {
        return Err(format!("sector {from} cannot join sector {to}"));
    }
    places::town(map, from, false)?;
    let sectors = &map.sectors;
    map.objects.kinds[CAMPS].retain(|c| sectors.at_world(c.x, c.y) != from);
    for (kind, list) in map.objects.kinds.iter_mut().enumerate() {
        if kind == 16 {
            // the village walls around the old camp
            list.retain(|o| sectors.at_world(o.x, o.y) != from || !o.name.starts_with("F_Village"));
        }
        for o in list.iter_mut().filter(|o| o.party > 0 && sectors.at_world(o.x, o.y) == from) {
            o.party = sectors.list[to].player as u8;
        }
    }
    map.sectors.grid.iter_mut().filter(|s| **s as usize == from).for_each(|s| *s = to as u8);
    let list = map::tag(&map.config, "SectorInfoList").ok_or("MapConfigData.xml: no SectorInfoList")?;
    if let Some(old) = map::tags(list, "SectorInfo").into_iter().find(|e| map::tag(e, "SectorID").and_then(|v| v.trim().parse().ok()) == Some(from)) {
        map.config = map.config.replacen(&format!("<SectorInfo>{old}</SectorInfo>"), "", 1);
    }
    map.sectors.list[from].player = 0;
    map.sectors.rebuild();
    Ok(())
}

/// Applies the edits in order, each at all images of its place. Returns the ones that were lost.
pub fn all(map: &mut Map, library: &[&Map], edits: &[Value], images: &Images) -> Vec<Value> {
    let mut lost = Vec::new();
    for edit in edits {
        let once = edit["once"].as_bool() == Some(true) || edit.get("points").is_some();
        let flips = std::iter::once([false; 2]).chain(images.iter().copied().filter(|_| !once));
        let (mut done, mut sectors): (Vec<Point>, Vec<usize>) = Default::default();
        for flip in flips {
            // a place on the axis is its own image
            let first = ["at", "road", "link"].iter().find_map(|k| edit.get(*k)).map(|v| if v[0].is_array() { &v[0] } else { v });
            if let Some(p) = first.and_then(|v| point(v).ok()).map(|p| roads::image_of(p, flip, map.n as f32)) {
                if done.iter().any(|q| num::length(p.0 - q.0, p.1 - q.1) < 1.0) {
                    continue;
                }
                done.push(p);
                // a sector on the axis too
                let whole = ["garrison", "town", "like", "neutral", "start", "merge"].iter().any(|k| edit.get(*k).is_some());
                if let Some(s) = sector_at(map, p).ok().filter(|_| whole) {
                    if sectors.contains(&s) {
                        continue;
                    }
                    sectors.push(s);
                }
            }
            if let Err(e) = apply(map, library, edit, flip) {
                lost.push(serde_json::json!({ "edit": edit, "image": flip, "why": e }));
            }
            // after a merge the place belongs to the other sector
            sectors.extend(done.last().and_then(|&p| sector_at(map, p).ok()));
        }
    }
    lost
}
