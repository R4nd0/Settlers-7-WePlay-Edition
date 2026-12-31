//! SectorData.xml: which sector owns each vertex, who neighbours whom, border lines.
use crate::Res;
use std::collections::{BTreeMap, BTreeSet};
use std::fmt::Write;

pub const MAX: usize = 64;
const REGION: usize = 257; // sector list of 32x32 cells (256 bytes) and its length minus one

#[derive(Clone, Debug, PartialEq)]
pub struct Sector {
    pub colour: String,
    pub active: bool,
    pub neighbours: Vec<usize>,
    /// 0 none, 1-8 castle slots, 10-17 neutral parties
    pub player: i32,
}

#[derive(Clone)]
pub struct Sectors {
    pub n: usize,
    colours: String, // the ColorIDManager element as text
    pub list: Vec<Sector>,
    pub grid: Vec<u8>, // (N+1)^2, row by row
    regions: Vec<u8>,
    pub borders: Vec<Vec<Vec<(i32, i32)>>>,
}

fn hex(text: &str) -> Res<Vec<u8>> {
    text.split_ascii_whitespace().map(|t| u8::from_str_radix(t, 16).map_err(|e| format!("bad hex {t}: {e}"))).collect()
}

fn put_hex(out: &mut String, bytes: impl Iterator<Item = u8>) {
    for (i, b) in bytes.enumerate() {
        if i > 0 {
            out.push(' ');
        }
        out.push(char::from_digit((b >> 4) as u32, 16).unwrap());
        out.push(char::from_digit((b & 15) as u32, 16).unwrap());
    }
}

impl Sectors {
    pub fn parse(text: &str, n: usize) -> Res<Sectors> {
        let doc = roxmltree::Document::parse(text).map_err(|e| e.to_string())?;
        let root = doc.root_element();
        let child = |node: roxmltree::Node<'_, '_>, name: &str| {
            node.children().find(|c| c.has_tag_name(name)).map(|c| c.id()).ok_or(format!("SectorData.xml: no {name}"))
        };
        let get = |node, name: &str| child(node, name).map(|id| doc.get_node(id).unwrap());
        let value = |node, name: &str| get(node, name).map(|c| c.text().unwrap_or("").trim().to_string());
        let colours = text[get(root, "ColorIDManager")?.range()].to_string();
        let mut list = Vec::new();
        for s in get(root, "SectorInfos")?.children().filter(|c| c.has_tag_name("SectorInfo")) {
            list.push(Sector {
                colour: value(s, "SectorColorID")?,
                active: value(s, "Active")? == "true",
                neighbours: get(s, "Neighbours")?
                    .children()
                    .filter(|c| c.is_element())
                    .map(|c| c.text().unwrap_or("").parse().map_err(|_| "bad neighbour".to_string()))
                    .collect::<Res<_>>()?,
                player: value(s, "PlayerID")?.parse().map_err(|_| "bad PlayerID")?,
            });
        }
        let mut borders = Vec::new();
        for s in get(root, "BorderData")?.children().filter(|c| c.has_tag_name("Sector")) {
            let mut loops = Vec::new();
            for l in s.children().filter(|c| c.has_tag_name("Loop")) {
                let raw = hex(l.children().find(|c| c.has_tag_name("BorderPoints")).and_then(|c| c.text()).unwrap_or(""))?;
                let v: Vec<i32> = raw.chunks_exact(4).map(|c| i32::from_le_bytes(c.try_into().unwrap())).collect();
                loops.push(v.chunks_exact(2).map(|p| (p[0], p[1])).collect());
            }
            borders.push(loops);
        }
        let grid = hex(&value(root, "SectorData")?)?;
        if grid.len() != (n + 1) * (n + 1) || list.len() != MAX || borders.len() != MAX {
            return Err(format!("SectorData.xml: {} vertices, {} sectors for side {n}", grid.len(), list.len()));
        }
        Ok(Sectors { n, colours, list, grid, regions: hex(&value(root, "RegionData")?)?, borders })
    }

    pub fn write(&self) -> String {
        let mut o = String::with_capacity(self.grid.len() * 4);
        o += "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n<root>\r\n <BlockVersion name=\"root\" version=\"3\"/>\r\n ";
        o += &self.colours;
        o += "\r\n <SectorInfos>\r\n";
        for s in &self.list {
            let _ = write!(o, "  <SectorInfo>\r\n   <BlockVersion name=\"SectorInfo\" version=\"3\"/>\r\n   <SectorColorID>{}</SectorColorID>\r\n   <Active>{}</Active>\r\n", s.colour, s.active);
            o += "   <Neighbours>";
            if !s.neighbours.is_empty() {
                o += "\r\n";
                for i in &s.neighbours {
                    let _ = write!(o, "    <NeighbourID>{i}</NeighbourID>\r\n");
                }
            }
            let _ = write!(o, "   </Neighbours>\r\n   <PlayerID>{}</PlayerID>\r\n  </SectorInfo>\r\n", s.player);
        }
        o += " </SectorInfos>\r\n <SectorData>";
        put_hex(&mut o, self.grid.iter().copied());
        o += "</SectorData>\r\n <RegionData>";
        put_hex(&mut o, self.regions.iter().copied());
        o += "</RegionData>\r\n <BorderData>\r\n";
        for s in &self.borders {
            o += "  <Sector>\r\n";
            for l in s {
                let _ = write!(o, "   <Loop>\r\n    <NumPoints>{}</NumPoints>\r\n", l.len());
                if !l.is_empty() {
                    o += "    <BorderPoints>";
                    put_hex(&mut o, l.iter().flat_map(|p| [p.0, p.1]).flat_map(i32::to_le_bytes));
                    o += "</BorderPoints>\r\n";
                }
                o += "   </Loop>\r\n";
            }
            o += "  </Sector>\r\n";
        }
        o + " </BorderData>\r\n</root>\r\n"
    }

    pub fn at(&self, x: usize, y: usize) -> usize {
        self.grid[y * (self.n + 1) + x] as usize
    }

    /// Sector at a world position (100 units per cell).
    pub fn at_world(&self, x: f32, y: f32) -> usize {
        let v = |w: f32| (w / 100.0).round().clamp(0.0, self.n as f32) as usize;
        self.at(v(x), v(y))
    }

    pub fn areas(&self) -> [usize; 256] {
        let mut a = [0; 256];
        self.grid.iter().for_each(|&s| a[s as usize] += 1);
        a
    }

    /// Length of the common border of every pair of touching sectors, both ways.
    pub fn contacts(&self) -> BTreeMap<(usize, usize), usize> {
        let mut out = BTreeMap::new();
        for y in 0..=self.n {
            for x in 0..=self.n {
                let a = self.at(x, y);
                let mut touch = |b: usize| {
                    if a != b {
                        *out.entry((a, b)).or_default() += 1;
                        *out.entry((b, a)).or_default() += 1;
                    }
                };
                if x < self.n {
                    touch(self.at(x + 1, y));
                }
                if y < self.n {
                    touch(self.at(x, y + 1));
                }
            }
        }
        out
    }

    pub fn neighbour_sets(&self) -> Vec<BTreeSet<usize>> {
        let mut out = vec![BTreeSet::new(); MAX];
        for &(a, b) in self.contacts().keys() {
            if a < MAX && b < MAX {
                out[a].insert(b);
            }
        }
        out
    }

    /// Recomputes everything that follows from the grid and gives each used sector its own colour.
    pub fn rebuild(&mut self) {
        let sets = self.neighbour_sets();
        let used = self.areas();
        for (i, s) in self.list.iter_mut().enumerate() {
            s.active = used[i] > 0;
            s.neighbours = sets[i].iter().copied().collect();
        }
        let mut items = String::new();
        let mut item = |name: &str, [a, r, g, b]: [u8; 4]| {
            let _ = write!(items, "   <NamedItem>\r\n    <BlockVersion name=\"NamedItem\" version=\"1\"/>\r\n    <Name>{name}</Name>\r\n    <Item>\r\n     <BlockVersion name=\"Item\" version=\"1\"/>\r\n     <Alpha>{a}</Alpha>\r\n     <Red>{r}</Red>\r\n     <Green>{g}</Green>\r\n     <Blue>{b}</Blue>\r\n    </Item>\r\n   </NamedItem>\r\n");
        };
        item("default", [255; 4]);
        item("0x00202020", [0, 32, 32, 32]);
        for (i, s) in self.list.iter_mut().enumerate() {
            s.colour = match (i, s.active) {
                (_, false) => "InvalidID".into(),
                (0, _) => "0x00202020".into(),
                _ => {
                    let c = [40 + (i * 83 % 200) as u8, 40 + (i * 149 % 200) as u8, 40 + (i * 47 % 200) as u8];
                    let name = format!("0xFF{:02X}{:02X}{:02X}", c[0], c[1], c[2]);
                    item(&name, [255, c[0], c[1], c[2]]);
                    name
                }
            };
        }
        self.colours = format!("<ColorIDManager>\r\n  <BlockVersion name=\"ColorIDManager\" version=\"1\"/>\r\n  <NamedItems>\r\n{items}  </NamedItems>\r\n </ColorIDManager>");
        let r = self.n / 32;
        self.regions = Vec::with_capacity(r * r * REGION);
        for ry in 0..r {
            for rx in 0..r {
                let set: BTreeSet<u8> = (0..32 * 32).map(|i| self.at(rx * 32 + i % 32, ry * 32 + i / 32) as u8).collect();
                let mut row = [0; REGION];
                row[REGION - 1] = (set.len() - 1) as u8;
                set.into_iter().enumerate().for_each(|(i, s)| row[i] = s);
                self.regions.extend(row);
            }
        }
        self.borders = (0..MAX).map(|s| if s == 0 || used[s] == 0 { vec![vec![]] } else { self.trace(s) }).collect();
    }

    /// Border loops of a sector, walked between the vertices with the sector on one side.
    pub fn trace(&self, sector: usize) -> Vec<Vec<(i32, i32)>> {
        let n = self.n as i32;
        let is = |x: i32, y: i32| (0..=n).contains(&x) && (0..=n).contains(&y) && self.at(x as usize, y as usize) == sector;
        let mut seen = BTreeSet::new();
        let mut loops = Vec::new();
        for y in -1..=n {
            for x in 0..=n {
                // start at an upper edge: vertex (x, y) outside, (x, y+1) inside
                if is(x, y) || !is(x, y + 1) || seen.contains(&(x, y, 0)) {
                    continue;
                }
                let (mut ix, mut iy, mut dir) = (x, y + 1, 0usize);
                let mut points: Vec<(i32, i32)> = Vec::new();
                // dir: side of the inside vertex that is open; walk clockwise
                const OUT: [(i32, i32); 4] = [(0, -1), (1, 0), (0, 1), (-1, 0)];
                loop {
                    if dir == 0 && !seen.insert((ix, iy - 1, 0)) {
                        break;
                    }
                    // the square around the next corner, named by its upper left vertex
                    let square = match dir {
                        0 => (ix, iy - 1),
                        1 => (ix, iy),
                        2 => (ix - 1, iy),
                        _ => (ix - 1, iy - 1),
                    };
                    if points.last() != Some(&square) {
                        points.push(square);
                    }
                    let (along, out) = (OUT[(dir + 1) % 4], OUT[dir]);
                    let ahead = (ix + along.0, iy + along.1);
                    let diagonal = (ahead.0 + out.0, ahead.1 + out.1);
                    if is(diagonal.0, diagonal.1) && is(ahead.0, ahead.1) {
                        (ix, iy) = diagonal;
                        dir = (dir + 3) % 4;
                    } else if is(ahead.0, ahead.1) {
                        (ix, iy) = ahead;
                    } else {
                        dir = (dir + 1) % 4;
                    }
                }
                loops.push(thin(points));
            }
        }
        loops.sort_by_key(|l| std::cmp::Reverse(l.len()));
        loops
    }
}

/// Drops corner points whose neighbours touch diagonally, as in the shipped files.
fn thin(points: Vec<(i32, i32)>) -> Vec<(i32, i32)> {
    let mut out: Vec<(i32, i32)> = Vec::with_capacity(points.len());
    for (i, &p) in points.iter().enumerate() {
        let next = points[(i + 1) % points.len()];
        match out.last() {
            Some(&q) if q != p && (q.0 - next.0).abs() == 1 && (q.1 - next.1).abs() == 1 => {}
            _ => out.push(p),
        }
    }
    out
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Two sectors side by side in a 128-cell map.
    fn two() -> Sectors {
        let n = 128;
        let grid = (0..(n + 1) * (n + 1)).map(|v| match (v % (n + 1), v / (n + 1)) {
            (20..=59, 30..=79) => 1,
            (60..=99, 30..=79) => 2,
            _ => 0,
        });
        let empty = Sector { colour: String::new(), active: false, neighbours: vec![], player: 13 };
        let mut s = Sectors { n, colours: String::new(), list: vec![empty; MAX], grid: grid.collect(), regions: vec![], borders: vec![] };
        s.rebuild();
        s
    }

    #[test]
    fn rebuilt_sectors_survive_writing_and_reading() {
        let s = two();
        assert_eq!((s.list[1].neighbours.clone(), s.list[2].neighbours.clone()), (vec![0, 2], vec![0, 1]));
        assert!(s.list[2].active && !s.list[3].active);
        let text = s.write();
        let again = Sectors::parse(&text, s.n).unwrap();
        assert!(again.grid == s.grid && again.list == s.list && again.borders == s.borders);
        assert_eq!(again.write(), text);
    }

    #[test]
    fn a_border_is_one_closed_walk_between_inside_and_outside() {
        let s = two();
        assert_eq!(s.borders[1].len(), 1);
        let walk = &s.borders[1][0];
        for (i, a) in walk.iter().enumerate() {
            let b = walk[(i + 1) % walk.len()];
            assert!((a.0 - b.0).abs() <= 1 && (a.1 - b.1).abs() <= 1, "{a:?} {b:?}");
            let corners = [(0, 0), (1, 0), (0, 1), (1, 1)].map(|d| s.at((a.0 + d.0) as usize, (a.1 + d.1) as usize) == 1);
            assert!(corners.contains(&true) && corners.contains(&false));
        }
    }
}
