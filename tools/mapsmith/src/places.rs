//! What a sector is: neutral camp, monastery, victory point town. And which monasteries teach what.
use crate::{num, check, map, map::Map, objects::CAMPS, roads, settle, Res};
use std::collections::BTreeMap;

pub const MONASTERY: i32 = 11;
pub const NEUTRAL: i32 = 13;
const SUBJECTS: [(&str, &str); 4] =
    [("Science", "MonasteryScience"), ("Agriculture", "MonasteryAgriculture"), ("Handcraft", "MonasteryHandcraft"), ("Occult", "MonasteryOccultic")];

fn camp(map: &Map, sector: usize) -> Res<usize> {
    map.objects.camps().iter().position(|c| map.sectors.at_world(c.x, c.y) == sector).ok_or(format!("sector {sector} has no camp"))
}

/// Garrison entry of a sector in MapConfigData.xml.
fn garrison(map: &Map, sector: usize) -> Option<&str> {
    let list = map::tag(&map.config, "SectorInfoList")?;
    map::tags(list, "SectorInfo").into_iter().find(|g| map::tag(g, "SectorID").and_then(|v| v.trim().parse().ok()) == Some(sector))
}

/// Gives a sector the party, camp building and garrison of another one; its camp keeps place and direction.
pub fn become_like(map: &mut Map, sector: usize, model: usize) -> Res<()> {
    let (at, like) = (camp(map, sector)?, camp(map, model)?);
    let mut new = map.objects.kinds[CAMPS][like].clone();
    let old = &map.objects.kinds[CAMPS][at];
    (new.x, new.y, new.rotation) = (old.x, old.y, old.rotation);
    let (old_party, party) = (old.party, new.party);
    map.objects.kinds[CAMPS][at] = new;
    for o in map.objects.kinds.iter_mut().flatten().filter(|o| o.party > 0 && o.party == old_party) {
        if map.sectors.grid[(o.y / 100.0).round() as usize * (map.n + 1) + (o.x / 100.0).round() as usize] as usize == sector {
            o.party = party;
        }
    }
    map.sectors.list[sector].player = map.sectors.list[model].player;
    let Some(entry) = garrison(map, model) else {
        // the model lives without one
        if let Some(old) = garrison(map, sector) {
            map.config = map.config.replacen(&format!("<SectorInfo>{old}</SectorInfo>"), "", 1);
        }
        return Ok(());
    };
    let entry = map::set(entry, "SectorID", &sector.to_string())?;
    map.config = match garrison(map, sector) {
        Some(old) => map.config.replacen(&format!("<SectorInfo>{old}</SectorInfo>"), &format!("<SectorInfo>{entry}</SectorInfo>"), 1),
        None => map.config.replacen("</SectorInfoList>", &format!(" <SectorInfo>{entry}</SectorInfo>\r\n </SectorInfoList>"), 1),
    };
    Ok(())
}

/// The neutral sector with an ordinary garrison whose camp is nearest.
pub fn plain_neighbour(map: &Map, sector: usize) -> Res<usize> {
    let here = &map.objects.camps()[camp(map, sector)?];
    let towns = map.towns();
    let camps = map.objects.camps().iter().map(|c| (map.sectors.at_world(c.x, c.y), c));
    camps
        .filter(|(s, c)| *s != sector && map.sectors.list[*s].player == NEUTRAL && !towns.contains(s) && c.name.starts_with("Camp"))
        .min_by(|a, b| num::length(a.1.x - here.x, a.1.y - here.y).total_cmp(&num::length(b.1.x - here.x, b.1.y - here.y)))
        .map(|c| c.0)
        .ok_or("the map has no neutral camp to copy".into())
}

/// Sets or removes the victory point for holding a sector.
pub fn town(map: &mut Map, sector: usize, wanted: bool) -> Res<()> {
    let list = map::tag(&map.config, "VictoryPointList").ok_or("MapConfigData.xml: no VictoryPointList")?.to_string();
    let points = map::tags(&list, "VictoryPoint");
    let of = |p: &&str| map::tag(p, "ProfileName") == Some("TownSector") && map::tag(p, "Value").and_then(|v| v.trim().parse().ok()) == Some(sector);
    if points.iter().any(|p| of(p)) == wanted {
        return Ok(());
    }
    let mut text: String = points.iter().filter(|p| !of(p)).map(|p| format!("  <VictoryPoint>{p}</VictoryPoint>\r\n")).collect();
    if wanted {
        text += &format!("  <VictoryPoint>\r\n   <BlockVersion name=\"VictoryPoint\" version=\"1\"/>\r\n   <ProfileName>TownSector</ProfileName>\r\n   <InstanceIdentifier>Town{sector}</InstanceIdentifier>\r\n   <DisplayText></DisplayText>\r\n   <Description></Description>\r\n   <Value>{sector}</Value>\r\n  </VictoryPoint>\r\n");
    }
    map.config = map.config.replacen(&list, &format!("\r\n{text} "), 1);
    Ok(())
}

/// Gives the subjects of Global.lua to the monasteries that lie fairest for all starts. Monasteries
/// left over would teach nothing, so they become neutral sectors.
/// `teams` holds the starts that play together by number; the way of each team as a whole counts most.
pub fn assign(map: &mut Map, teams: &[Vec<usize>]) -> Res<()> {
    let wanted = check::monasteries(&map.global);
    let all: Vec<usize> = (1..map.sectors.list.len()).filter(|&s| map.sectors.list[s].active && map.sectors.list[s].player == MONASTERY).collect();
    if all.len() < wanted.len() {
        return Err(format!("{} monasteries, Global.lua needs {}", all.len(), wanted.len()));
    }
    let links = roads::joined(map);
    let starts = starts(map);
    let far: Vec<Vec<usize>> = starts.iter().map(|&s| roads::steps(&links, s)).map(|d| all.iter().map(|&m| d[m].min(30)).collect()).collect();
    let mut best: Option<(usize, u64)> = None;
    for set in (0u64..1 << all.len()).filter(|s| s.count_ones() as usize == wanted.len()) {
        let chosen = || (0..all.len()).filter(move |i| set >> i & 1 == 1);
        let sums: Vec<usize> = far.iter().map(|d| chosen().map(|i| d[i]).sum()).collect();
        let nearest: Vec<usize> = far.iter().map(|d| chosen().map(|i| d[i]).min().unwrap_or(0)).collect();
        let spread = |v: &[usize]| v.iter().max().unwrap_or(&0) - v.iter().min().unwrap_or(&0);
        let team = |v: &[usize]| spread(&teams.iter().map(|t| t.iter().filter_map(|&s| v.get(s.wrapping_sub(1))).sum()).collect::<Vec<usize>>());
        let cost = 1000 * team(&sums) + 1000 * team(&nearest) + 100 * spread(&nearest) + 40 * spread(&sums) + sums.iter().sum::<usize>();
        if best.is_none_or(|b| cost < b.0) {
            best = Some((cost, set));
        }
    }
    let set = best.ok_or("no monasteries")?.1;
    let mut chosen: Vec<usize> = (0..all.len()).filter(|i| set >> i & 1 == 1).map(|i| all[i]).collect();
    // a building keeps its subject where possible
    let building = |name: &str| SUBJECTS.iter().find(|s| name.starts_with(s.0)).map(|s| s.1).unwrap_or(SUBJECTS[0].1).to_string();
    let mut pairs = vec![None; wanted.len()];
    for (pair, (name, _)) in pairs.iter_mut().zip(&wanted) {
        let house = building(name);
        if let Some(i) = chosen.iter().position(|&s| camp(map, s).is_ok_and(|c| map.objects.camps()[c].name == house)) {
            *pair = Some(chosen.remove(i));
        }
    }
    for (pair, (name, old)) in pairs.into_iter().zip(&wanted) {
        let sector = pair.unwrap_or_else(|| chosen.remove(0));
        let at = camp(map, sector)?;
        if map.objects.kinds[CAMPS][at].name.starts_with("Monastery") {
            map.objects.kinds[CAMPS][at].name = building(name);
        }
        // "#" keeps a number that was already changed from being changed again
        map.global = map.global.replacen(&format!("GetCampOfSector({old})"), &format!("GetCampOfSector(#{sector})"), 1);
    }
    map.global = map.global.replace("(#", "(");
    let teaching: Vec<usize> = check::monasteries(&map.global).into_iter().map(|m| m.1).collect();
    for s in all.into_iter().filter(|s| !teaching.contains(s)) {
        become_like(map, s, plain_neighbour(map, s)?)?;
    }
    Ok(())
}

/// Every start gets one road network of its own, and every sector a road that leads to it.
pub fn join_starts(map: &mut Map) -> Res<()> {
    starts(map).into_iter().try_for_each(|sector| roads::join_inside(map, sector))?;
    roads::join_pieces(map)
}

/// Every start begins with the same houses: what some start lacks goes everywhere.
pub fn equal_houses(map: &mut Map) {
    let starts = starts(map);
    let counted = |map: &Map, o: &crate::objects::Object| {
        o.script.is_empty().then(|| starts.iter().position(|&s| s == map.sectors.at_world(o.x, o.y)).filter(|&i| o.party as usize == i + 1)).flatten()
    };
    for kind in settle::HOUSES {
        let mut have: BTreeMap<String, Vec<usize>> = BTreeMap::new();
        for o in &map.objects.kinds[kind] {
            if let Some(i) = counted(map, o) {
                have.entry(o.name.clone()).or_insert(vec![0; starts.len()])[i] += 1;
            }
        }
        let mut kept: BTreeMap<(String, usize), usize> = BTreeMap::new();
        let stay: Vec<bool> = map.objects.kinds[kind]
            .iter()
            .map(|o| {
                let Some(i) = counted(map, o) else { return true };
                let used = kept.entry((o.name.clone(), i)).or_default();
                *used += 1;
                *used <= have[&o.name].iter().copied().min().unwrap_or(0)
            })
            .collect();
        let mut stay = stay.into_iter();
        map.objects.kinds[kind].retain(|_| stay.next().unwrap());
    }
}

/// Sector of every castle, in the order of the slots.
pub fn starts(map: &Map) -> Vec<usize> {
    map.castles.iter().map(|c| map.sectors.at_world(c.0, c.1)).collect()
}
