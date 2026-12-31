//! Turns neutral sectors into starting sectors, for maps with more players.
//!
//! The nearest shipped start is the pattern: its castle, its storehouse and its construction yard are
//! copied. The castle keeps the pattern's position to the road that leads to the old camp, the ground
//! below the buildings becomes level, and whatever stood there is removed.
use crate::{check, map, map::Map, mirror, objects::Object, objects::CAMPS, objects::STREETS, Res};

const CONSTRUCTION: usize = 5;
const STOREHOUSES: usize = 4;
const NEUTRAL: i32 = 13;
/// Radius in cells of the level ground, and of the slope around it.
const CASTLE_GROUND: f32 = 14.0;
const HOUSE_GROUND: f32 = 5.0;
const SLOPE: f32 = 5.0;

type Point = (f32, f32);

fn from((x, y): Point, (a, b): Point) -> Point {
    (x - a, y - b)
}

fn length((x, y): Point) -> f32 {
    x.hypot(y)
}

fn angle((x, y): Point) -> f32 {
    y.atan2(x).to_degrees()
}

fn rotate((x, y): Point, degrees: f32) -> Point {
    let (s, c) = degrees.to_radians().sin_cos();
    (x * c - y * s, x * s + y * c)
}

/// The end of a road in this sector that lies nearest to the camp, relative to it.
fn road_end(m: &Map, sector: usize, camp: Point) -> Res<Point> {
    m.objects.kinds[STREETS]
        .iter()
        .flat_map(|s| [(s.x, s.y), s.end.unwrap()])
        .filter(|&(x, y)| m.sectors.at_world(x, y) == sector)
        .map(|p| from(p, camp))
        .min_by(|a, b| length(*a).total_cmp(&length(*b)))
        .ok_or(format!("sector {sector} has no road"))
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

    let (door, end) = (road_end(m, home, centre)?, road_end(m, sector, old)?);
    let turn = angle(end) - angle((-door.0, -door.1)) + 180.0;
    let place = {
        let back = rotate(door, turn);
        (old.0 + end.0 - back.0, old.1 + end.1 - back.1)
    };
    let put = |o: &mut Object| {
        let p = rotate(from((o.x, o.y), centre), turn);
        (o.x, o.y) = (place.0 + p.0, place.1 + p.1);
        o.rotation = (o.rotation + turn).rem_euclid(360.0);
        o.party = slot as u8;
        o.script = o.script.replace(&format!("Player{model}"), &format!("Player{slot}"));
    };
    put(&mut castle);
    let mut houses = houses;
    houses.iter_mut().for_each(|(_, h)| put(h));
    for p in houses.iter().map(|(_, h)| (h.x, h.y)).chain([place]) {
        if m.sectors.at_world(p.0, p.1) != sector {
            return Err(format!("sector {sector}: no room for the start at {:.0}, {:.0}", p.0, p.1));
        }
    }

    let grounds: Vec<(Point, f32)> =
        houses.iter().map(|(_, h)| ((h.x, h.y), HOUSE_GROUND)).chain([(place, CASTLE_GROUND)]).collect();
    level(m, &grounds, (old.0 + end.0, old.1 + end.1));
    for (kind, list) in m.objects.kinds.iter_mut().enumerate() {
        if kind != STREETS && kind != CAMPS {
            list.retain(|o| grounds.iter().all(|&(p, r)| length(from((o.x, o.y), p)) > r * 100.0));
        }
    }
    m.objects.kinds[CAMPS][camp] = castle;
    for (kind, house) in houses {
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

/// Levels the ground to the height of the road, with a slope around it, and frees it for buildings.
fn level(m: &mut Map, grounds: &[(Point, f32)], road: Point) {
    let n = m.n;
    let v = |w: f32| (w / 100.0).round().clamp(0.0, n as f32) as usize;
    let height = m.terrain.heights[v(road.1) * (n + 1) + v(road.0)];
    for y in 0..=n {
        for x in 0..=n {
            let weight = |&(p, r): &(Point, f32)| 1.0 - (length(from((x as f32, y as f32), (p.0 / 100.0, p.1 / 100.0))) - r).max(0.0) / SLOPE;
            let w = grounds.iter().map(weight).fold(0.0, f32::max);
            if w > 0.0 {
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
