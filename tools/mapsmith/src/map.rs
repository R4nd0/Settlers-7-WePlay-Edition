//! A map folder as it lies below Maps/Skirmish in Maps.bba.
use crate::{objects::Objects, scenery::Clutter, scenery::Mountains, sectors::Sectors, terrain::Terrain, Res};
use std::{fs, path::Path};

pub struct Map {
    pub n: usize,
    pub castles: Vec<(f32, f32)>,
    pub terrain: Terrain,
    pub sectors: Sectors,
    pub objects: Objects,
    pub clutter: Clutter,
    pub mountains: Mountains,
    pub blocking: Vec<u8>, // one byte per cell
    pub info: String,
    pub config: String,
    pub global: String,
}

pub const BLOCKING: [u8; 16] = *b"bin1\x01\0\0\0\0\0\0\0\x02\0\0\0";

pub fn read(folder: &Path, name: &str) -> Res<Vec<u8>> {
    fs::read(folder.join(name)).map_err(|e| format!("{}: {e}", folder.join(name).display()))
}

pub fn read_text(folder: &Path, name: &str) -> Res<String> {
    String::from_utf8(read(folder, name)?).map_err(|e| format!("{name}: {e}"))
}

/// Text of the first element with this name.
pub fn tag<'a>(text: &'a str, name: &str) -> Option<&'a str> {
    let from = text.find(&format!("<{name}>"))? + name.len() + 2;
    Some(&text[from..from + text[from..].find(&format!("</{name}>"))?])
}

/// All elements with this name, without the tags. Elements of the same name must not nest.
pub fn tags<'a>(text: &'a str, name: &str) -> Vec<&'a str> {
    let (open, close) = (format!("<{name}>"), format!("</{name}>"));
    text.split(open.as_str()).skip(1).filter_map(|t| t.find(&close).map(|e| &t[..e])).collect()
}

pub fn number(text: &str, name: &str) -> Res<f32> {
    tag(text, name).and_then(|t| t.trim().parse().ok()).ok_or(format!("no number in <{name}>"))
}

impl Map {
    pub fn load(folder: &Path) -> Res<Map> {
        let info = read_text(folder, "Info.xml")?;
        let n = number(&info, "X")? as usize;
        if n != number(&info, "Y")? as usize {
            return Err("the map is not square".into());
        }
        let castles = tags(&info, "Player")
            .iter()
            .filter_map(|p| tag(p, "CastlePos"))
            .map(|p| Ok((number(p, "X")?, number(p, "Y")?)))
            .collect::<Res<_>>()?;
        let blocking = read(folder, "BlockingData.bin.gz")?;
        if blocking.len() != 16 + n * n || blocking[..16] != BLOCKING {
            return Err("BlockingData: unknown layout".into());
        }
        Ok(Map {
            n,
            castles,
            terrain: Terrain::parse(&read(folder, "TerrainData.bin.gz")?, n)?,
            sectors: Sectors::parse(&read_text(folder, "SectorData.xml")?, n)?,
            objects: Objects::parse(&read(folder, "MapData.bin.gz")?)?,
            clutter: Clutter::parse(&read(folder, "Clutter.bin.gz")?, n)?,
            mountains: Mountains::parse(&read(folder, "Mountains.bin.gz")?)?,
            blocking: blocking[16..].to_vec(),
            info,
            config: read_text(folder, "MapConfigData.xml")?,
            global: read_text(folder, "Global.lua")?,
        })
    }

    pub fn size(&self) -> f32 {
        self.n as f32 * 100.0
    }
}
