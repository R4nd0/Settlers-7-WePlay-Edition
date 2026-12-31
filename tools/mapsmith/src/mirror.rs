//! Builds a fair map: keeps one half of a map and fills the other with its mirror image.
//!
//! Every sector whose camp lies clearly inside the kept half exists twice afterwards. A sector whose
//! camp stands near the axis stays one sector across it. Land that loses its camp joins the
//! neighbour with the longest common border.
use crate::{
    check, land, map, map::Map, objects::Object, objects::CAMPS, objects::STREETS, place::image, sectors::Sector, Axis, Res,
};
use serde_json::{json, Value};
use std::collections::{BTreeMap, BTreeSet, HashSet};

/// Cells between a camp and the axis below which the camp stays single.
const CAMP_ROOM: f32 = 14.0;
const NEUTRAL: i32 = 13;

#[derive(Clone, Copy)]
pub struct Cut {
    pub axis: Axis,
    pub keep_low: bool,
}

#[derive(Clone, Copy, PartialEq, Debug)]
enum Fate {
    Twice,
    Centre,
    Lost,
}

pub struct Plan {
    cut: Cut,
    /// old sector -> (new sector, sector of the image), equal for a sector on the axis
    ids: BTreeMap<usize, (usize, usize)>,
    /// new sector of every vertex
    grid: Vec<u8>,
    /// old castle slot -> new slot; the image gets that number plus `castles`
    slots: BTreeMap<usize, usize>,
    pub castles: usize,
    pub absorbed: usize,
    pub towns: Vec<usize>,
}

impl Cut {
    /// Distance to the axis in cells, positive inside the kept half.
    fn depth(&self, n: usize, x: f32, y: f32) -> f32 {
        let along = [x, y][self.axis as usize] / 100.0 - n as f32 / 2.0;
        if self.keep_low { -along } else { along }
    }
}

/// What becomes of every sector, the new owners of the kept half, and how much land changed hands.
fn share(m: &Map, cut: Cut) -> ([Fate; 256], Vec<u8>, usize) {
    let (n, side) = (m.n, m.n + 1);
    let mut camps = BTreeMap::new();
    let mut fate = [Fate::Lost; 256];
    for c in m.objects.camps() {
        let (s, d) = (m.sectors.at_world(c.x, c.y), cut.depth(n, c.x, c.y));
        fate[s] = if d > CAMP_ROOM { Fate::Twice } else if d >= -CAMP_ROOM { Fate::Centre } else { Fate::Lost };
        camps.insert(s, c);
    }
    let depth = |v: usize| cut.depth(n, (v % side) as f32 * 100.0, (v / side) as f32 * 100.0);
    let has_camp = |s: usize, cells: &[usize]| {
        let v = |w: f32| (w / 100.0).round() as usize;
        camps.get(&s).is_some_and(|c| cells.contains(&(v(c.y) * side + v(c.x))))
    };
    // a piece cut off from its camp is given away
    let keeps = |s: usize, cells: &[usize]| {
        let cut_open = cells.iter().any(|&v| depth(v) == 0.0);
        match fate[s] {
            Fate::Twice => has_camp(s, cells) || !cut_open,
            Fate::Centre => cut_open,
            Fate::Lost => false,
        }
    };
    let (land, absorbed) = land::share_out(side, &m.sectors.grid, |v| depth(v) >= 0.0, keeps);
    (fate, land, absorbed)
}

/// Takes away the sectors that a cut would remove. Before a map is cut along both axes this keeps the
/// numbers of sectors and castles small.
pub fn trim(m: &mut Map, cut: Cut) {
    let (fate, land, _) = share(m, cut);
    let sectors = m.sectors.clone();
    m.objects.kinds[CAMPS].retain(|c| fate[sectors.at_world(c.x, c.y)] != Fate::Lost);
    for (s, new) in m.sectors.grid.iter_mut().zip(land) {
        *s = if new > 0 { new } else if fate[*s as usize] == Fate::Centre { *s } else { 0 };
    }
}

pub fn plan(m: &Map, cut: Cut) -> Res<Plan> {
    let (n, side) = (m.n, m.n + 1);
    let (fate, land, absorbed) = share(m, cut);
    let kept: BTreeSet<usize> = land.iter().filter(|&&s| s > 0).map(|&s| s as usize).collect();
    let mut ids = BTreeMap::new();
    let mut next = 1;
    for &s in &kept {
        ids.insert(s, (next, next));
        next += 1;
    }
    for &s in kept.iter().filter(|&&s| fate[s] == Fate::Twice) {
        ids.get_mut(&s).unwrap().1 = next;
        next += 1;
    }
    if next > 64 {
        return Err(format!("{} sectors, the game allows 63", next - 1));
    }
    let mut grid = vec![0; side * side];
    for (v, &s) in land.iter().enumerate().filter(|l| *l.1 > 0) {
        let (own, image) = ids[&(s as usize)];
        let (x, y) = (v % side, v / side);
        grid[if cut.axis == Axis::X { y * side + n - x } else { (n - y) * side + x }] = image as u8;
        grid[v] = own as u8;
    }

    let mut slots = BTreeMap::new();
    for (i, &(x, y)) in m.castles.iter().enumerate() {
        let s = m.sectors.at_world(x, y);
        if !kept.contains(&s) {
            continue;
        }
        if fate[s] != Fate::Twice {
            return Err(format!("castle {} stands on the axis", i + 1));
        }
        slots.insert(i + 1, slots.len() + 1);
    }
    let castles = slots.len();
    if castles == 0 || castles > 4 {
        return Err(format!("{castles} castles in the kept half"));
    }
    let towns = check::towns(&m.config)
        .iter()
        .filter_map(|s| ids.get(s))
        .flat_map(|&(a, b)| if a == b { vec![a] } else { vec![a, b] })
        .collect();
    Ok(Plan { cut, ids, grid, slots, castles, absorbed, towns })
}

impl Plan {
    /// Facts for choosing between cuts. Lower scores are better.
    pub fn summary(&self, m: &Map) -> Value {
        let centre = self.ids.values().filter(|i| i.0 == i.1).count();
        let land = self.grid.iter().filter(|&&s| s > 0).count();
        json!({
            "axis": format!("{:?}", self.cut.axis).to_lowercase(),
            "keep": if self.cut.keep_low { "low" } else { "high" },
            "players": self.castles * 2,
            "sectors": self.ids.len() * 2 - centre,
            "shared_sectors": centre,
            "land": land as f32 / (m.n * m.n) as f32,
            "absorbed": 2.0 * self.absorbed as f32 / land as f32,
            "towns": self.towns.len(),
        })
    }

    fn slot(&self, party: usize, image: bool) -> usize {
        self.slots.get(&party).map_or(0, |s| if image { s + self.castles } else { *s })
    }

    /// Party of a sector or object after the change. 1 to 8 are castles, the rest is neutral.
    fn party(&self, old: i32, image: bool) -> i32 {
        match old {
            1..=8 => match self.slot(old as usize, image) {
                0 => NEUTRAL,
                s => s as i32,
            },
            _ => old,
        }
    }

    pub fn build(&self, m: &Map) -> Res<Map> {
        let Cut { axis, keep_low } = self.cut;
        let (n, size) = (m.n, m.size());
        let mut out = m.clone();
        out.terrain.mirror(axis, keep_low);
        out.terrain.round_axis(axis);
        out.clutter.mirror(axis, keep_low);
        out.mountains.mirror(axis, keep_low, size);
        out.clouds.mirror(axis, keep_low, size);
        out.minimap.mirror(axis, keep_low);
        for (to, from) in axis.pairs(n, keep_low) {
            out.blocking[to.1 * n + to.0] = m.blocking[from.1 * n + from.0];
        }
        out.sectors.grid = self.grid.clone();
        out.sectors.list = vec![Sector { colour: String::new(), active: false, neighbours: vec![], player: 0 }; 64];
        for (&old, &(own, image)) in &self.ids {
            let party = m.sectors.list[old].player;
            out.sectors.list[image].player = self.party(party, true);
            // a castle's second starting sector on the axis would favour one side
            out.sectors.list[own].player = if own == image { shared_party(party) } else { self.party(party, false) };
        }
        out.sectors.rebuild();
        self.place_objects(m, &mut out);

        let flip = |(x, y): (f32, f32)| if axis == Axis::X { (size - x, y) } else { (x, size - y) };
        let kept: Vec<_> = self.slots.keys().map(|&s| m.castles[s - 1]).collect();
        out.castles = kept.iter().copied().chain(kept.iter().map(|&c| flip(c))).collect();
        out.info = players_info(m, &out.castles)?;
        out.config = self.config(m)?;
        Ok(out)
    }

    fn place_objects(&self, m: &Map, out: &mut Map) {
        let (axis, size) = (self.cut.axis, m.size());
        let mirror = |o: &Object| {
            let mut image = image(o, axis, size);
            image.party = self.party(o.party as i32, true) as u8;
            image.script = self.script(&o.script, true);
            image
        };
        let names: HashSet<&str> = m.objects.kinds.iter().flatten().map(|o| o.name.as_str()).collect();
        for (kind, list) in m.objects.kinds.iter().enumerate() {
            let mut new = Vec::with_capacity(list.len());
            for o in list {
                let depth = self.cut.depth(m.n, o.x, o.y);
                let mut own = o.clone();
                own.party = self.party(o.party as i32, false) as u8;
                own.script = self.script(&o.script, false);
                if kind == STREETS {
                    let (x, y) = o.end.unwrap();
                    let far = self.cut.depth(m.n, x, y);
                    if depth >= 0.0 && far >= 0.0 {
                        new.push(mirror(o));
                        new.push(own);
                    } else if depth >= 0.0 || far >= 0.0 {
                        // a road across the axis runs straight to its own image
                        if depth < 0.0 {
                            (own.x, own.y) = (x, y);
                        }
                        let image = mirror(&own);
                        own.end = Some((image.x, image.y));
                        new.push(own);
                    }
                    continue;
                }
                let sector = m.sectors.at_world(o.x, o.y);
                let shared = self.ids.get(&sector).is_some_and(|i| i.0 == i.1);
                if kind == CAMPS {
                    if shared {
                        let mut camp = if depth < 0.0 { mirror(o) } else { own };
                        camp.party = shared_party(o.party as i32) as u8;
                        new.push(camp);
                    } else if depth > 0.0 {
                        new.push(mirror(o));
                        new.push(own);
                    }
                } else if depth > room(kind) {
                    let mut image = mirror(o);
                    if !names.contains(image.name.as_str()) {
                        image.name = o.name.clone();
                    }
                    new.push(image);
                    new.push(own);
                } else if depth >= 0.0 {
                    new.push(own);
                }
            }
            out.objects.kinds[kind] = new;
        }
        // roads that crossed the axis from the same crossing would lie on top of each other
        let mut seen = HashSet::new();
        out.objects.kinds[STREETS].retain(|s| {
            let e = s.end.unwrap();
            let (a, b) = ((s.x.to_bits(), s.y.to_bits()), (e.0.to_bits(), e.1.to_bits()));
            a != b && seen.insert((a.min(b), a.max(b)))
        });
    }

    /// Script names carry the castle slot: StartStoreHousePlayer1, EcoBldgDoodad3CryptPlayer1.
    fn script(&self, name: &str, image: bool) -> String {
        match name.rsplit_once("Player").and_then(|(head, slot)| Some((head, slot.parse().ok()?))) {
            Some((head, slot)) => match self.slot(slot, image) {
                0 => String::new(),
                s => format!("{head}Player{s}"),
            },
            None => name.to_string(),
        }
    }

    fn config(&self, m: &Map) -> Res<String> {
        let section = |name: &str| map::tag(&m.config, name).ok_or(format!("MapConfigData.xml: no {name}"));
        let element = |name: &str, body: &str| format!("  <{name}>{body}</{name}>\r\n");
        let set = |text: &str, name: &str, value: String| map::set(text, name, &value);

        let (points, garrisons) = (section("VictoryPointList")?, section("SectorInfoList")?);
        let mut new_points = String::from("\r\n");
        for p in map::tags(points, "VictoryPoint") {
            if map::tag(p, "ProfileName") != Some("TownSector") {
                new_points += &element("VictoryPoint", p);
                continue;
            }
            let old: usize = map::tag(p, "Value").and_then(|v| v.trim().parse().ok()).ok_or("town without a sector")?;
            let Some(&(own, image)) = self.ids.get(&old) else { continue };
            for id in [own, image].into_iter().take(1 + (own != image) as usize) {
                let named = set(p, "InstanceIdentifier", format!("Town{id}"))?;
                new_points += &element("VictoryPoint", &set(&named, "Value", id.to_string())?);
            }
        }
        let mut new_garrisons = String::from("\r\n");
        for g in map::tags(garrisons, "SectorInfo") {
            let int = |name| map::tag(g, name).and_then(|v| v.trim().parse::<usize>().ok()).ok_or(format!("garrison without {name}"));
            let Some(&(own, image)) = self.ids.get(&int("SectorID")?) else { continue };
            for (id, is_image) in [(own, false), (image, true)].into_iter().take(1 + (own != image) as usize) {
                let old = int("AssignedCastleSlot")?;
                let slot = if own == image { 0 } else { self.slot(old, is_image) };
                let mut text = set(&set(g, "SectorID", id.to_string())?, "AssignedCastleSlot", slot.to_string())?;
                if old > 0 && slot == 0 {
                    text = set(&text, "GeneralProfile", "InvisibleGeneral".into())?;
                }
                new_garrisons += &element("SectorInfo", &text);
            }
        }
        let config = m.config.replacen(points, &(new_points + " "), 1).replacen(garrisons, &(new_garrisons + " "), 1);
        player_profiles(&config, 2 * self.castles)
    }
}

/// Info.xml with these castles, the first one for the player.
pub fn players_info(m: &Map, castles: &[(f32, f32)]) -> Res<String> {
    let list = map::tag(&m.info, "CampOwners").ok_or("Info.xml: no CampOwners")?;
    let mut players = String::from("\r\n");
    let profiles: Vec<&str> =
        map::tags(list, "Player").iter().filter_map(|p| map::tag(p, "AIProfile")).filter(|p| *p != "0").collect();
    for (i, (x, y)) in castles.iter().enumerate() {
        let (profile, kind) = if i == 0 { ("0", "Player") } else { (profiles.get((i - 1) % profiles.len().max(1)).copied().unwrap_or("2"), "AI") };
        players += &format!("   <Player>\r\n    <BlockVersion name=\"Player\" version=\"1\"/>\r\n    <PlayerId>{}</PlayerId>\r\n    <CastlePos>\r\n     <BlockVersion name=\"CastlePos\" version=\"1\"/>\r\n     <X>{x}</X>\r\n     <Y>{y}</Y>\r\n    </CastlePos>\r\n    <AIProfile>{profile}</AIProfile>\r\n    <PlayerType>{kind}</PlayerType>\r\n   </Player>\r\n", i + 1);
    }
    Ok(m.info.replacen(list, &(players + "  "), 1))
}

/// MapConfigData.xml with computer players for the slots from 2 on.
pub fn player_profiles(config: &str, players: usize) -> Res<String> {
    let old = map::tag(config, "AIProfiles").ok_or("MapConfigData.xml: no AIProfiles")?;
    let names: Vec<&str> = map::tags(old, "Profile").iter().filter_map(|p| map::tag(p, "ProfileName")).collect();
    let mut new = String::from("\r\n");
    for i in 2..=players {
        let name = names.get((i - 2) % names.len().max(1)).copied().unwrap_or("Profile2");
        new += &format!("   <Profile>\r\n    <BlockVersion name=\"Profile\" version=\"1\"/>\r\n    <ProfileName>{name}</ProfileName>\r\n    <CastleSlot>{i}</CastleSlot>\r\n    <Team>{i}</Team>\r\n   </Profile>\r\n");
    }
    Ok(config.replacen(&format!("<AIProfiles>{old}<"), &format!("<AIProfiles>{new}  <"), 1))
}

fn shared_party(party: i32) -> i32 {
    if (1..=8).contains(&party) { NEUTRAL } else { party }
}

/// Room in cells that an object of this kind needs next to its own image.
fn room(kind: usize) -> f32 {
    match kind {
        0 | 3..=6 => 6.0, // bridges and buildings
        7 | 8 | 10 => 2.0,
        16 => 1.0,
        _ => 0.5,
    }
}

/// Left and right parts of gates change places.
pub fn other_hand(name: &str) -> String {
    if name.contains("Left") {
        name.replace("Left", "Right")
    } else {
        name.replace("Right", "Left")
    }
}
