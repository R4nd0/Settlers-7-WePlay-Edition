//! A map folder as it lies below Maps/Skirmish in Maps.bba.
use crate::{objects::Objects, picture::Picture, scenery::Clouds, scenery::Clutter, scenery::Mountains, sectors::Sectors, terrain::Terrain, Res};
use std::{fs, path::Path};

#[derive(Clone)]
pub struct Map {
    pub n: usize,
    pub castles: Vec<(f32, f32)>,
    pub terrain: Terrain,
    pub sectors: Sectors,
    pub objects: Objects,
    pub clutter: Clutter,
    pub mountains: Mountains,
    pub clouds: Clouds,
    pub minimap: Picture,
    pub blocking: Vec<u8>, // one byte per cell
    /// ground materials, and the number of variations of each
    pub materials: Vec<(String, u32)>,
    /// MapDataSettings.xml: camera limit and models to load
    pub settings: String,
    pub local: String,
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

/// The text with the first element of this name filled anew.
pub fn set(text: &str, name: &str, value: &str) -> Res<String> {
    let Some(old) = tag(text, name) else {
        let empty = format!("<{name}/>");
        let found = text.contains(&empty).then(|| text.replacen(&empty, &format!("<{name}>{value}</{name}>"), 1));
        return found.ok_or(format!("no <{name}>"));
    };
    Ok(text.replacen(&format!("<{name}>{old}</{name}>"), &format!("<{name}>{value}</{name}>"), 1))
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
        let names = read_text(folder, "MapTextureAtlas.xml")?;
        let counts = read_text(folder, "MapTextureAtlasVariations.xml").unwrap_or_default();
        let counts: Vec<u32> = tags(&counts, "Variations").iter().map(|v| v.trim().parse().unwrap_or(0)).collect();
        let materials = tags(&names, "Material").into_iter().enumerate();
        let materials = materials.map(|(i, m)| (m.to_string(), counts.get(i).copied().unwrap_or(0))).collect();
        Ok(Map {
            n,
            castles,
            terrain: Terrain::parse(&read(folder, "TerrainData.bin.gz")?, n)?,
            sectors: Sectors::parse(&read_text(folder, "SectorData.xml")?, n)?,
            objects: Objects::parse(&read(folder, "MapData.bin.gz")?)?,
            clutter: Clutter::parse(&read(folder, "Clutter.bin.gz")?, n)?,
            mountains: Mountains::parse(&read(folder, "Mountains.bin.gz")?)?,
            clouds: Clouds::parse(&read(folder, "Clouds.bin.gz")?)?,
            minimap: Picture::parse(&read(folder, "Minimap.dds")?)?,
            blocking: blocking[16..].to_vec(),
            materials,
            settings: read_text(folder, "MapDataSettings.xml")?,
            local: read_text(folder, "Local.lua")?,
            info,
            config: read_text(folder, "MapConfigData.xml")?,
            global: read_text(folder, "Global.lua")?,
        })
    }

    pub fn size(&self) -> f32 {
        self.n as f32 * 100.0
    }

    /// All files of the map folder. The same map always gives the same bytes.
    pub fn files(&self) -> Vec<(&'static str, Vec<u8>)> {
        let table = |version: u32, tag: &str, values: Vec<String>| {
            let rows: String = values.iter().map(|v| format!("  <{tag}>{v}</{tag}>\r\n")).collect();
            format!("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n<root>\r\n <BlockVersion name=\"root\" version=\"{version}\"/>\r\n <Mapping>\r\n{rows} </Mapping>\r\n</root>\r\n").into_bytes()
        };
        vec![
            ("BlockingData.bin.gz", [&BLOCKING[..], &self.blocking].concat()),
            ("Clouds.bin.gz", self.clouds.write()),
            ("Clutter.bin.gz", self.clutter.write()),
            ("Global.lua", self.global.clone().into_bytes()),
            ("Info.xml", self.info.clone().into_bytes()),
            ("Local.lua", self.local.clone().into_bytes()),
            ("MapConfigData.xml", self.config.clone().into_bytes()),
            ("MapData.bin.gz", self.objects.write()),
            ("MapDataSettings.xml", self.settings.clone().into_bytes()),
            ("MapTextureAtlas.xml", table(2, "Material", self.materials.iter().map(|m| m.0.clone()).collect())),
            ("MapTextureAtlasVariations.xml", table(1, "Variations", self.materials.iter().map(|m| m.1.to_string()).collect())),
            ("Minimap.dds", self.minimap.write()),
            ("Mountains.bin.gz", self.mountains.write()),
            ("SectorData.xml", self.sectors.write().into_bytes()),
            ("TerrainData.bin.gz", self.terrain.write()),
        ]
    }

    pub fn save(&self, target: &Path) -> Res<()> {
        if target.exists() {
            return Err(format!("{} exists already", target.display()));
        }
        let fail = |e: std::io::Error| format!("{}: {e}", target.display());
        fs::create_dir_all(target).map_err(fail)?;
        self.files().iter().try_for_each(|(name, data)| fs::write(target.join(name), data).map_err(fail))
    }

    /// Height of the ground at a world position, from the nearest corner point.
    pub fn height(&self, x: f32, y: f32) -> f32 {
        let v = |w: f32| (w / 100.0).round().clamp(0.0, self.n as f32) as usize;
        self.terrain.heights[v(y) * (self.n + 1) + v(x)]
    }
}
