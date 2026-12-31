//! MapData.bin.gz, version 3: 18 collections of map objects.
//!
//! Name, position, rotation, script name and owner of a record are understood. The rest is kept
//! byte for byte. The count of every collection of all 49 shipped maps confirms the splitting.
use crate::Res;

pub const HEADER: [u8; 16] = *b"bin1\x01\0\0\0\0\0\0\0\x03\0\0\0";
pub const KINDS: [&str; 18] = [
    "Bridges", "Streets", "Camps", "BaseBuildingsWithWorkshops", "Storehouses", "ConstructionBuildings",
    "ConsumerBuildings", "Mines", "Piles", "ResourceTrees", "ResourceFields", "OrnamentalDoodads", "AnimatedDoodads",
    "DecoTrees", "Cliffs", "Soundsources", "Fortifications", "ResourceSpawns",
];
pub const STREETS: usize = 1;
pub const CAMPS: usize = 2;

#[derive(Clone, PartialEq)]
pub struct Object {
    pub(crate) version: u32,
    pub name: String,
    pub x: f32,
    pub y: f32,
    /// degrees; streets keep their raw bytes instead
    pub rotation: f32,
    /// second end of a street
    pub end: Option<(f32, f32)>,
    /// bytes between rotation and script name: height, scale, amount, kind of model
    pub(crate) middle: Vec<u8>,
    /// name for scripts, such as StartStoreHousePlayer1; never set for streets
    pub script: String,
    /// owner, the same number as the party of the sector; 0 for nature
    pub party: u8,
    /// record after the known fields
    pub(crate) rest: Vec<u8>,
}

#[derive(Clone)]
pub struct Objects {
    pub kinds: Vec<Vec<Object>>,
}

fn u32_at(d: &[u8], at: usize) -> Option<u32> {
    d.get(at..at + 4).map(|b| u32::from_le_bytes(b.try_into().unwrap()))
}

fn f32_at(d: &[u8], at: usize) -> Option<f32> {
    u32_at(d, at).map(f32::from_bits)
}

/// Start of a record: the object with an empty rest, and the length of the known part.
fn head(d: &[u8], at: usize, street: bool) -> Option<(Object, usize)> {
    let version = u32_at(d, at).filter(|v| (1..=8).contains(v))?;
    let len = *d.get(at + 4)? as usize;
    let name = d.get(at + 5..at + 5 + len)?;
    if !(3..=64).contains(&len) || !name[0].is_ascii_alphabetic() || !name.iter().all(|c| c.is_ascii_alphanumeric() || *c == b'_' || *c == b' ') {
        return None;
    }
    let mut p = at + 5 + len;
    if street {
        if *d.get(p)? != 0 {
            return None;
        }
        p += 1;
    }
    let (x, y) = (f32_at(d, p + 4)?, f32_at(d, p + 8)?);
    let near = |v: f32| v.is_finite() && v.abs() < 400_000.0;
    if u32_at(d, p)? != 1 || !near(x) || !near(y) {
        return None;
    }
    let name = String::from_utf8(name.to_vec()).ok()?;
    let mut object =
        Object { version, name, x, y, rotation: 0.0, end: None, middle: vec![], script: String::new(), party: 0, rest: vec![] };
    if street {
        if u32_at(d, p + 12)? != 1 {
            return None;
        }
        object.end = Some((f32_at(d, p + 16)?, f32_at(d, p + 20)?));
        return Some((object, p + 24 - at));
    }
    object.rotation = f32_at(d, p + 12)?;
    // the script name follows a short run of numbers and the word InvalidID
    let from = p + 16;
    let tag = from + d.get(from..d.len().min(from + 128))?.windows(4).position(|w| w == b"Str_")?;
    let end = tag + 8 + u32_at(d, tag + 4)? as usize;
    object.middle = d[from..tag].to_vec();
    object.script = String::from_utf8(d.get(tag + 8..end)?.to_vec()).ok()?.trim_end_matches('\0').to_string();
    object.party = *d.get(end)?;
    Some((object, end + 1 - at))
}

impl Object {
    /// Stock of a deposit; mines hold 40 on most maps.
    pub fn amount(&self) -> u32 {
        // the last twelve bytes: scale, amount, kind of model
        self.middle.len().checked_sub(8).and_then(|at| u32_at(&self.middle, at)).unwrap_or(0)
    }

    pub fn set_amount(&mut self, amount: u32) {
        if let Some(at) = self.middle.len().checked_sub(8) {
            self.middle[at..at + 4].copy_from_slice(&amount.to_le_bytes());
        }
    }
}

impl Objects {
    pub fn parse(d: &[u8]) -> Res<Objects> {
        if d.len() < 16 || d[..16] != HEADER {
            return Err("MapData: unknown header or version".into());
        }
        let mut at = 16;
        let mut kinds = Vec::new();
        for (k, kind) in KINDS.iter().enumerate() {
            if d.get(at..at + 8) != Some(b"Coll\0\0\0\0") {
                return Err(format!("MapData: {kind} does not start at {at}"));
            }
            let count = u32_at(d, at + 8).ok_or("MapData: truncated")? as usize;
            at += 12;
            let mut list: Vec<Object> = Vec::with_capacity(count);
            let mut depth = 0i32;
            let mut rest_from = at;
            loop {
                let tag = d.get(at..at + 4);
                if tag.is_none() {
                    return Err(format!("MapData: {kind} does not end"));
                }
                if depth == 0 {
                    let closes = tag == Some(b"coll");
                    let start = if closes { None } else { head(d, at, k == STREETS) };
                    if closes || start.is_some() {
                        if let Some(last) = list.last_mut() {
                            last.rest = d[rest_from..at].to_vec();
                        }
                        if closes {
                            at += 4;
                            break;
                        }
                        let (object, len) = start.unwrap();
                        list.push(object);
                        at += len;
                        rest_from = at;
                        continue;
                    }
                }
                match tag {
                    Some(b"Coll") => (depth, at) = (depth + 1, at + 4),
                    Some(b"coll") => (depth, at) = (depth - 1, at + 4),
                    _ => at += 1,
                }
            }
            if list.len() != count {
                return Err(format!("MapData: {kind} lists {count} objects, found {}", list.len()));
            }
            kinds.push(list);
        }
        if at != d.len() {
            return Err(format!("MapData: {} bytes left", d.len() - at));
        }
        Ok(Objects { kinds })
    }

    pub fn write(&self) -> Vec<u8> {
        let mut o = HEADER.to_vec();
        for list in &self.kinds {
            o.extend(b"Coll\0\0\0\0");
            o.extend((list.len() as u32).to_le_bytes());
            for b in list {
                o.extend(b.version.to_le_bytes());
                o.push(b.name.len() as u8);
                o.extend(b.name.as_bytes());
                if b.end.is_some() {
                    o.push(0);
                }
                let point = |o: &mut Vec<u8>, x: f32, y: f32| {
                    o.extend(1u32.to_le_bytes());
                    o.extend(x.to_le_bytes());
                    o.extend(y.to_le_bytes());
                };
                point(&mut o, b.x, b.y);
                match b.end {
                    Some((x, y)) => point(&mut o, x, y),
                    None => {
                        o.extend(b.rotation.to_le_bytes());
                        o.extend(&b.middle);
                        o.extend(b"Str_");
                        let len = if b.script.is_empty() { 0 } else { b.script.len() + 1 };
                        o.extend((len as u32).to_le_bytes());
                        o.extend(b.script.as_bytes());
                        o.extend(&[0][..(len > 0) as usize]);
                        o.push(b.party);
                    }
                }
                o.extend(&b.rest);
            }
            o.extend(b"coll");
        }
        o
    }

    pub fn camps(&self) -> &[Object] {
        &self.kinds[CAMPS]
    }
}
