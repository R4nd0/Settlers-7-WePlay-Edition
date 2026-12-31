//! Facts about a map, and the rules that every shipped map keeps.
use crate::{num, map, map::Map, objects::KINDS, objects::STREETS, places, roads, settle, Res};
use serde_json::{json, Value};
use std::{collections::BTreeMap, path::Path};

/// Sector IDs handed to Quest.GetCampOfSector in Global.lua, in the order of the file.
pub fn monasteries(global: &str) -> Vec<(String, usize)> {
    global
        .lines()
        .filter_map(|l| {
            let (left, right) = l.split_once("Quest.GetCampOfSector(")?;
            let name = left.trim().trim_start_matches("local ").split(['=', ' ']).next()?.to_string();
            Some((name, right.split(')').next()?.trim().parse().ok()?))
        })
        .collect()
}

/// (sector, castle slot) of SectorInfoList in MapConfigData.xml.
pub fn garrisons(config: &str) -> Vec<(usize, usize)> {
    let list = map::tag(config, "SectorInfoList").unwrap_or("");
    let int = |t: &str, name: &str| map::tag(t, name).and_then(|v| v.trim().parse().ok());
    map::tags(list, "SectorInfo").iter().filter_map(|s| Some((int(s, "SectorID")?, int(s, "AssignedCastleSlot")?))).collect()
}

/// Victory points that name a sector.
pub fn towns(config: &str) -> Vec<usize> {
    map::tags(config, "VictoryPoint")
        .iter()
        .filter(|v| map::tag(v, "ProfileName") == Some("TownSector"))
        .filter_map(|v| map::tag(v, "Value")?.trim().parse().ok())
        .collect()
}

pub fn inspect(map: &Map) -> Value {
    let areas = map.sectors.areas();
    let garrisons: BTreeMap<_, _> = garrisons(&map.config).into_iter().collect();
    let monasteries = monasteries(&map.global);
    let towns = towns(&map.config);
    // deposits by name, everything else by kind
    let deposits = ["Mines", "Piles", "ResourceFields", "ResourceSpawns", "ConsumerBuildings"];
    let mut objects: BTreeMap<usize, BTreeMap<&str, usize>> = BTreeMap::new();
    for (kind, list) in KINDS.iter().zip(&map.objects.kinds) {
        for o in list {
            let what = if deposits.contains(kind) { o.name.as_str() } else { kind };
            *objects.entry(map.sectors.at_world(o.x, o.y)).or_default().entry(what).or_default() += 1;
        }
    }
    let mut ground = BTreeMap::new(); // sector -> lowest and highest vertex, blocked cells
    for y in 0..map.n {
        for x in 0..map.n {
            let h = map.terrain.heights[y * (map.n + 1) + x];
            let e = ground.entry(map.sectors.at(x, y)).or_insert((h, h, 0));
            *e = (e.0.min(h), e.1.max(h), e.2 + map.blocking[y * map.n + x] as usize);
        }
    }
    let camps: BTreeMap<usize, &crate::objects::Object> =
        map.objects.camps().iter().map(|c| (map.sectors.at_world(c.x, c.y), c)).collect();
    let sectors: Vec<Value> = (1..64)
        .filter(|&i| areas[i] > 0)
        .map(|i| {
            json!({
                "id": i,
                "cells": areas[i],
                "blocked": ground.get(&i).map(|g| g.2),
                "heights": ground.get(&i).map(|g| [g.0, g.1]),
                "party": map.sectors.list[i].player,
                "castle": garrisons.get(&i).filter(|&&s| s > 0),
                "town": towns.contains(&i),
                "monastery": monasteries.iter().find(|m| m.1 == i).map(|m| &m.0),
                "camp": camps.get(&i).map(|c| json!({ "name": c.name, "x": c.x, "y": c.y })),
                "neighbours": map.sectors.list[i].neighbours,
                "objects": objects.get(&i),
            })
        })
        .collect();
    json!({ "side": map.n, "castles": map.castles, "road_networks": roads::count(map), "sectors": sectors })
}

fn round_trip(folder: &Path, map: &Map) -> Res<()> {
    let same = |name: &str, ours: Vec<u8>| -> Res<()> {
        let file = map::read(folder, name)?;
        match file.iter().zip(&ours).position(|(a, b)| a != b) {
            None if file.len() == ours.len() => Ok(()),
            at => Err(format!("{name} changes when written again (at {at:?}, {} and {} bytes)", file.len(), ours.len())),
        }
    };
    same("TerrainData.bin.gz", map.terrain.write())?;
    same("MapData.bin.gz", map.objects.write())?;
    same("Clutter.bin.gz", map.clutter.write())?;
    same("Mountains.bin.gz", map.mountains.write())?;
    same("Clouds.bin.gz", map.clouds.write())?;
    same("SectorData.xml", map.sectors.write().into_bytes())
}

pub fn objects(map: &Map, sector: usize) -> Value {
    let mut list = Vec::new();
    for (kind, objects) in KINDS.iter().zip(&map.objects.kinds) {
        for o in objects.iter().filter(|o| map.sectors.at_world(o.x, o.y) == sector) {
            list.push(json!({
                "kind": kind, "name": o.name, "x": o.x, "y": o.y, "rotation": o.rotation, "end": o.end, "party": o.party, "script": o.script,
            }));
        }
    }
    json!({ "sector": sector, "objects": list })
}

pub fn folder(folder: &Path) -> Value {
    let name = folder.file_name().map(|n| n.to_string_lossy().into_owned());
    let map = match Map::load(folder) {
        Ok(map) => map,
        Err(e) => return json!({ "map": name, "errors": [e] }),
    };
    let (mut errors, mut warnings) = (Vec::new(), Vec::new());
    if let Err(e) = round_trip(folder, &map) {
        errors.push(e);
    }
    rules(&map, &mut errors, &mut warnings);
    json!({ "map": name, "side": map.n, "road_networks": roads::count(&map), "errors": errors, "warnings": warnings })
}

/// Starts without the tavern that the first start has. Soldiers are hired there.
pub fn no_tavern(map: &Map) -> Vec<usize> {
    let starts = places::starts(map);
    let of = |i: usize, s: usize| {
        let houses = settle::HOUSES.iter().flat_map(|&k| &map.objects.kinds[k]);
        houses.filter(|o| o.name.starts_with(settle::TAVERN)).any(|o| o.party as usize == i + 1 && map.sectors.at_world(o.x, o.y) == s)
    };
    if starts.is_empty() || !of(0, starts[0]) {
        return vec![];
    }
    starts.iter().enumerate().filter(|&(i, &s)| !of(i, s)).map(|(i, _)| i + 1).collect()
}

pub fn rules(map: &Map, errors: &mut Vec<String>, warnings: &mut Vec<String>) {
    let sectors = &map.sectors;
    let areas = sectors.areas();
    let used = |i: usize| i > 0 && areas[i] > 0;
    if areas[64..].iter().any(|&a| a > 0) {
        errors.push("a vertex names a sector above 63".into());
    }
    let mut camps = [0; 256];
    map.objects.camps().iter().for_each(|c| camps[sectors.at_world(c.x, c.y)] += 1);
    let sets = sectors.neighbour_sets();
    for i in 1..64 {
        if sectors.list[i].active != used(i) {
            warnings.push(format!("sector {i}: active flag and area disagree"));
        }
        if used(i) && camps[i] != 1 {
            errors.push(format!("sector {i} has {} camps", camps[i]));
        }
        let listed: std::collections::BTreeSet<usize> = sectors.list[i].neighbours.iter().copied().collect();
        if listed != sets[i] {
            warnings.push(format!("sector {i}: neighbours {listed:?} listed, {:?} on the grid", sets[i]));
        }
        if used(i) && sectors.borders[i].iter().all(|l| l.is_empty()) {
            errors.push(format!("sector {i} has no border line"));
        }
    }
    // a slot may start with several sectors; its castle stands in one of them
    let mut starts: Vec<Vec<usize>> = vec![Vec::new(); map.castles.len() + 1];
    for (sector, slot) in garrisons(&map.config) {
        if !used(sector) {
            errors.push(format!("MapConfigData.xml: garrison in missing sector {sector}"));
        }
        match starts.get_mut(slot) {
            Some(list) => list.push(sector),
            None => errors.push(format!("castle slot {slot} has no castle in Info.xml")),
        }
    }
    for (i, &(x, y)) in map.castles.iter().enumerate() {
        let sector = sectors.at_world(x, y);
        if !starts[i + 1].contains(&sector) {
            errors.push(format!("castle {} stands in sector {sector}, its slot starts in {:?}", i + 1, starts[i + 1]));
        }
    }
    // a house away from the roads is not connected, and its owner cannot build anything
    for o in map.objects.kinds.iter().flatten().filter(|o| o.script.starts_with("StartStoreHouse") || o.script.starts_with("StartConstruction")) {
        let ends = map.objects.kinds[STREETS].iter().flat_map(|s| [(s.x, s.y), s.end.unwrap()]);
        let road = ends.map(|(x, y)| num::length(x - o.x, y - o.y)).fold(f32::MAX, f32::min);
        if road > 700.0 {
            errors.push(format!("{} stands {road:.0} away from the next road node, 700 are allowed", o.script));
        }
    }
    for camp in map.objects.camps() {
        let party = sectors.list[sectors.at_world(camp.x, camp.y)].player;
        if party != camp.party as i32 {
            warnings.push(format!("camp at {:.0}, {:.0} belongs to {}, its sector to {party}", camp.x, camp.y, camp.party));
        }
    }
    for (what, list) in [
        ("town victory point", towns(&map.config)),
        ("monastery", monasteries(&map.global).into_iter().map(|m| m.1).collect()),
    ] {
        for i in list.into_iter().filter(|&i| i > 63 || !used(i)) {
            errors.push(format!("{what} in missing sector {i}"));
        }
    }
    errors.extend(no_tavern(map).into_iter().map(|i| format!("start {i} has no tavern")));
    for (i, s) in places::starts(map).into_iter().enumerate() {
        match roads::count_in(map, s) {
            1 => {}
            n => errors.push(format!("start {}: {n} separate road networks in its sector", i + 1)),
        }
    }
    let size = map.size();
    for (kind, list) in KINDS.iter().zip(&map.objects.kinds) {
        let out = list.iter().filter(|o| !(0.0..=size).contains(&o.x) || !(0.0..=size).contains(&o.y)).count();
        if out > 0 {
            warnings.push(format!("{out} {kind} outside the map"));
        }
    }
}
