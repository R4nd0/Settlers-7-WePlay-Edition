//! Turns neutral sectors into starting sectors, for maps with more players.
//!
//! The nearest shipped start is the pattern: its castle, its storehouse and its construction yard are
//! copied, and its other houses as far as there is room. Every building faces a node of the road network, as on the shipped maps: a
//! building away from the roads is not connected and its owner cannot do anything. The ground below the
//! buildings becomes level, and whatever stood there is removed.
use crate::{check, map, map::Map, mirror, num, objects::Object, objects::CAMPS, objects::STREETS, roads, Res};

const CONSTRUCTION: usize = 5;
const STOREHOUSES: usize = 4;
const NEUTRAL: i32 = 13;
/// Lists with the houses that a player may own when a match begins.
pub const HOUSES: [usize; 3] = [3, STOREHOUSES, 6];
pub const TAVERN: &str = "EcoBldgTavern";
/// Radius in cells of the level ground, and of the slope around it.
const CASTLE_GROUND: f32 = 14.0;
const HOUSE_GROUND: f32 = 5.0;
const SLOPE: f32 = 5.0;
/// Least distance of a house from the castle and from the other house.
const CASTLE_GAP: f32 = 2300.0;
const HOUSE_GAP: f32 = 1400.0;
/// Distance of a house from the road node at its door: 406 to 659 on the shipped maps.
const DOOR: f32 = 540.0;

type Point = (f32, f32);

fn from((x, y): Point, (a, b): Point) -> Point {
    (x - a, y - b)
}

fn length((x, y): Point) -> f32 {
    num::length(x, y)
}

fn angle((x, y): Point) -> f32 {
    num::angle(x, y)
}

fn rotate((x, y): Point, degrees: f32) -> Point {
    let (s, c) = num::sin_cos(degrees);
    (x * c - y * s, x * s + y * c)
}

/// The ends of all roads in this sector: the nodes that buildings connect to.
pub fn nodes(m: &Map, sector: usize) -> Vec<Point> {
    let ends = m.objects.kinds[STREETS].iter().flat_map(|s| [(s.x, s.y), s.end.unwrap()]);
    ends.filter(|&(x, y)| m.sectors.at_world(x, y) == sector).collect()
}

/// The node of a sector that lies nearest to a castle, relative to it.
fn door(m: &Map, sector: usize, building: Point) -> Res<Point> {
    let near = nodes(m, sector).into_iter().map(|p| from(p, building));
    near.min_by(|a, b| length(*a).total_cmp(&length(*b))).ok_or(format!("sector {sector} has no road"))
}

/// Where the door of a house leads to, relative to the house.
pub fn front(house: &Object) -> Point {
    rotate((0.0, -DOOR), -house.rotation)
}

/// Moves a building so that its door, given relative to it, meets the node, turned by some degrees.
/// The game counts rotations clockwise.
fn put(o: &mut Object, door: Point, node: Point, turn: f32) {
    let back = rotate(door, turn);
    (o.x, o.y) = from(node, back);
    o.rotation = (o.rotation - turn).rem_euclid(360.0);
}

/// Distance of a point from a road.
fn road_distance(p: Point, street: &Object) -> f32 {
    let (a, b) = ((street.x, street.y), street.end.unwrap());
    let (way, to) = (from(b, a), from(p, a));
    let t = ((to.0 * way.0 + to.1 * way.1) / (way.0 * way.0 + way.1 * way.1).max(1.0)).clamp(0.0, 1.0);
    length((to.0 - way.0 * t, to.1 - way.1 * t))
}

/// The best place for a house: at a node of the sector, off all roads, on ground that is nearly level,
/// not far from the castle.
fn site(m: &Map, sector: usize, house: &Object, door: Point, castle: Point, others: &[Point]) -> Option<Object> {
    let streets = &m.objects.kinds[STREETS];
    let mut best: Option<(f32, Object)> = None;
    for node in nodes(m, sector) {
        for step in 0..24 {
            let mut o = house.clone();
            put(&mut o, door, node, step as f32 * 15.0);
            let p = (o.x, o.y);
            let away = length(from(p, castle));
            if away < CASTLE_GAP || others.iter().any(|&h| length(from(p, h)) < HOUSE_GAP) {
                continue;
            }
            let around = (0..16).map(|i| rotate((HOUSE_GROUND * 100.0 + 200.0, 0.0), i as f32 * 22.5)).chain([(0.0, 0.0)]);
            let around: Vec<Point> = around.map(|q| (p.0 + q.0, p.1 + q.1)).collect();
            if around.iter().any(|q| m.sectors.at_world(q.0, q.1) != sector) {
                continue;
            }
            if streets.iter().any(|s| road_distance(p, s) < length(door) * 0.9) {
                continue;
            }
            let heights = around.iter().map(|&q| height(m, q));
            let (low, high) = heights.fold((f32::MAX, f32::MIN), |(l, h), v| (l.min(v), h.max(v)));
            let score = (high - low) * 4.0 + away;
            if best.as_ref().is_none_or(|b| score < b.0) {
                best = Some((score, o));
            }
        }
    }
    best.map(|b| b.1)
}

fn height(m: &Map, p: Point) -> f32 {
    let v = |w: f32| (w / 100.0).round().clamp(0.0, m.n as f32) as usize;
    m.terrain.heights[v(p.1) * (m.n + 1) + v(p.0)]
}

fn camp_of(m: &Map, sector: usize) -> Res<usize> {
    let mut camps = m.objects.camps().iter();
    camps.position(|c| m.sectors.at_world(c.x, c.y) == sector).ok_or(format!("sector {sector} has no camp"))
}

pub fn settle(m: &mut Map, sector: usize) -> Res<()> {
    let slot = m.castles.len() + 1;
    if m.sectors.list.get(sector).is_none_or(|s| s.player != NEUTRAL) || check::towns(&m.config).contains(&sector) {
        return Err(format!("sector {sector} is not a plain neutral sector"));
    }
    roads::join_inside(m, sector)?;
    let camp = camp_of(m, sector)?;
    let old = &m.objects.camps()[camp];
    let old = (old.x, old.y);

    // the nearest start with both buildings
    let pattern = |kind: usize, slot: usize| {
        let end = format!("Player{slot}");
        m.objects.kinds[kind].iter().find(|o| o.party as usize == slot && o.script.ends_with(&end)).cloned()
    };
    let (_, model, houses) = (1..slot)
        .filter_map(|s| Some((length(from(m.castles[s - 1], old)), s, [(STOREHOUSES, pattern(STOREHOUSES, s)?), (CONSTRUCTION, pattern(CONSTRUCTION, s)?)])))
        .min_by(|a, b| a.0.total_cmp(&b.0))
        .ok_or("no start with a storehouse and a construction yard")?;
    let centre = m.castles[model - 1];
    let home = m.sectors.at_world(centre.0, centre.1);
    let mut castle = m.objects.camps()[camp_of(m, home)?].clone();

    let (gate, end) = (door(m, home, centre)?, door(m, sector, old)?);
    let node = (old.0 + end.0, old.1 + end.1);
    put(&mut castle, gate, node, angle(end) - angle(gate));
    let place = (castle.x, castle.y);
    if m.sectors.at_world(place.0, place.1) != sector {
        return Err(format!("sector {sector}: no room for the castle at {:.0}, {:.0}", place.0, place.1));
    }
    let mut taken = Vec::new();
    let mut built = Vec::new();
    for (kind, house) in houses {
        let entrance = front(&house);
        let house = site(m, sector, &house, entrance, place, &taken).ok_or(format!("sector {sector}: no room for a {}", house.name))?;
        taken.push((house.x, house.y));
        built.push((kind, house));
    }
    // Then the other houses of the pattern, the tavern first: without it a player gets no soldiers.
    let ends = nodes(m, home);
    let mut others: Vec<(usize, Object)> = HOUSES
        .iter()
        .flat_map(|&k| m.objects.kinds[k].iter().map(move |o| (k, o)))
        .filter(|(_, o)| o.party as usize == model && (o.script.is_empty() || o.name.starts_with(TAVERN)) && m.sectors.at_world(o.x, o.y) == home)
        .map(|(k, o)| (k, o.clone()))
        .collect();
    others.sort_by_key(|(_, o)| !o.name.starts_with(TAVERN));
    for (kind, house) in others {
        let far = ends.iter().map(|&e| length(from(e, (house.x, house.y)))).fold(f32::MAX, f32::min);
        let entrance = rotate((0.0, -far.clamp(400.0, 800.0)), -house.rotation);
        match site(m, sector, &house, entrance, place, &taken) {
            Some(house) => {
                taken.push((house.x, house.y));
                built.push((kind, house));
            }
            None if house.name.starts_with(TAVERN) => return Err(format!("sector {sector}: no room for a tavern")),
            None => {}
        }
    }
    for o in built.iter_mut().map(|(_, h)| h).chain([&mut castle]) {
        o.party = slot as u8;
        o.script = o.script.replace(&format!("Player{model}"), &format!("Player{slot}"));
    }

    // the ground of a building is as high as the road at its door
    let mut grounds = vec![(place, CASTLE_GROUND, height(m, node))];
    for (_, h) in &built {
        let entrance = front(h);
        grounds.push(((h.x, h.y), HOUSE_GROUND, height(m, (h.x + entrance.0, h.y + entrance.1))));
    }
    level(m, &grounds);
    for (kind, list) in m.objects.kinds.iter_mut().enumerate() {
        if kind != STREETS && kind != CAMPS {
            list.retain(|o| grounds.iter().all(|&(p, r, _)| length(from((o.x, o.y), p)) > r * 100.0));
        }
    }
    m.objects.kinds[CAMPS][camp] = castle;
    for (kind, house) in built {
        m.objects.kinds[kind].push(house);
    }
    for o in m.objects.kinds.iter_mut().flatten() {
        if o.party as i32 == NEUTRAL && m.sectors.at_world(o.x, o.y) == sector {
            o.party = slot as u8;
        }
    }
    m.sectors.list[sector].player = slot as i32;
    m.castles.push(place);
    m.info = mirror::players_info(m, &m.castles)?;
    m.config = garrison(&mirror::player_profiles(&m.config, slot)?, home, sector, slot)?;
    Ok(())
}

/// Levels round grounds to their height, with a slope around them, and frees them for buildings.
fn level(m: &mut Map, grounds: &[(Point, f32, f32)]) {
    let n = m.n;
    for y in 0..=n {
        for x in 0..=n {
            let weight = |p: Point, r: f32| 1.0 - (length(from((x as f32, y as f32), (p.0 / 100.0, p.1 / 100.0))) - r).max(0.0) / SLOPE;
            let near = grounds.iter().map(|&(p, r, h)| (weight(p, r), h)).max_by(|a, b| a.0.total_cmp(&b.0));
            if let Some((w, height)) = near.filter(|g| g.0 > 0.0) {
                let h = &mut m.terrain.heights[y * (n + 1) + x];
                *h += (height - *h) * w;
                if w >= 1.0 && x < n && y < n {
                    m.blocking[y * n + x] = 0;
                }
            }
        }
    }
}

/// The sector gets the garrison of the pattern, under its own slot.
fn garrison(config: &str, home: usize, sector: usize, slot: usize) -> Res<String> {
    let list = map::tag(config, "SectorInfoList").ok_or("MapConfigData.xml: no SectorInfoList")?;
    let entries = map::tags(list, "SectorInfo");
    let id = |e: &str| map::tag(e, "SectorID").and_then(|v| v.trim().parse::<usize>().ok());
    let model = entries.iter().find(|e| id(e) == Some(home)).ok_or("the pattern has no garrison")?;
    let slot_text = map::tag(model, "AssignedCastleSlot").ok_or("garrison without a slot")?;
    let own = model
        .replacen(&format!("<SectorID>{home}<"), &format!("<SectorID>{sector}<"), 1)
        .replacen(&format!("<AssignedCastleSlot>{slot_text}<"), &format!("<AssignedCastleSlot>{slot}<"), 1);
    let kept = entries.iter().filter(|e| id(e) != Some(sector)).copied().chain([own.as_str()]);
    let text: String = kept.map(|e| format!("  <SectorInfo>{e}</SectorInfo>\r\n")).collect();
    Ok(config.replacen(list, &format!("\r\n{text} "), 1))
}
