//! Tests against the shipped maps. Set MAPSMITH_MAPS to an unpacked Maps/Skirmish folder; without it
//! they pass without checking anything, because game files are not part of the repository.
use crate::{check, map::Map, mirror, mirror::Cut, settle, Axis};
use std::path::PathBuf;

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
            let once = plan.build(&map).unwrap();
            let mut twice = once.terrain.clone();
            twice.mirror(axis, !keep_low);
            assert!(once.terrain.heights == twice.heights, "heights of {folder:?}");
            assert!(once.terrain.materials == twice.materials, "materials of {folder:?}");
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
        for o in map.objects.kinds.iter().flatten().filter(|o| o.script.ends_with(&format!("Player{}", players + 1))) {
            let (x, y) = settle::front(o);
            let nodes = settle::nodes(&map, sector);
            assert!(nodes.iter().any(|n| (n.0 - o.x - x).hypot(n.1 - o.y - y) < 5.0), "{}: {}", folder.display(), o.script);
        }
        let (mut errors, mut warnings) = (Vec::new(), Vec::new());
        check::rules(&map, &mut errors, &mut warnings);
        assert!(errors.is_empty(), "{}: {errors:?}", folder.display());
    });
}
