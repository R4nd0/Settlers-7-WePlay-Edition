//! Clutter.bin.gz (ground plants) and Mountains.bin.gz (background models). Both only decorate.
use crate::{Axis, Res};

const CLUTTER: [u8; 20] = *b"bin1\x01\0\0\0\0\0\0\0\x01\0\0\0\x01\0\0\0";
const PATCH: usize = 400; // clutter units per 32x32 region, 8 world units each

struct Reader<'a> {
    d: &'a [u8],
    at: usize,
}

impl Reader<'_> {
    fn u32(&mut self) -> Res<u32> {
        let b = self.d.get(self.at..self.at + 4).ok_or("scenery file ends early")?;
        self.at += 4;
        Ok(u32::from_le_bytes(b.try_into().unwrap()))
    }
    fn expect(&mut self, tag: &[u8]) -> Res<()> {
        if self.d.get(self.at..self.at + tag.len()) != Some(tag) {
            return Err(format!("scenery file: no {:?} at {}", String::from_utf8_lossy(tag), self.at));
        }
        self.at += tag.len();
        Ok(())
    }
    fn open(&mut self) -> Res<usize> {
        self.expect(b"Coll\0\0\0\0")?;
        Ok(self.u32()? as usize)
    }
    fn string(&mut self) -> Res<Vec<u8>> {
        self.expect(b"Str_")?;
        let n = self.u32()? as usize;
        self.at += n;
        Ok(self.d.get(self.at - n..self.at).ok_or("scenery file ends early")?.to_vec())
    }
}

fn put(o: &mut Vec<u8>, v: u32) {
    o.extend(v.to_le_bytes());
}

fn open(o: &mut Vec<u8>, count: usize) {
    o.extend(b"Coll\0\0\0\0");
    put(o, count as u32);
}

fn string(o: &mut Vec<u8>, s: &[u8]) {
    o.extend(b"Str_");
    put(o, s.len() as u32);
    o.extend(s);
}

/// Reversed direction of a model on the ground, in degrees.
pub fn turn(rotation: f32, axis: Axis) -> f32 {
    (if axis == Axis::X { 360.0 - rotation } else { 180.0 - rotation }).rem_euclid(360.0)
}

/// x, y in 8 world units, size in 1/256, rotation in degrees
type Plant = [u16; 4];

#[derive(Clone)]
pub struct Clutter {
    names: Vec<Vec<u8>>,
    side: usize,              // regions per map side
    plants: Vec<Vec<Plant>>, // [region * 128 + type]
}

impl Clutter {
    pub fn parse(d: &[u8], n: usize) -> Res<Clutter> {
        let mut r = Reader { d, at: 0 };
        r.expect(&CLUTTER)?;
        let names = (0..r.open()?).map(|_| r.string()).collect::<Res<Vec<_>>>()?;
        r.expect(b"coll")?;
        let side = n / 32;
        if r.open()? != side * side {
            return Err("Clutter: wrong number of regions".into());
        }
        let mut plants = vec![Vec::new(); side * side * 128];
        for region in 0..side * side {
            r.expect(&[1, 0, 0, 0])?;
            for quarter in 0..4 {
                let types = r.u32()?;
                if r.open()? != types.count_ones() as usize {
                    return Err("Clutter: type mask and lists disagree".into());
                }
                for bit in (0..32).filter(|b| types >> b & 1 == 1) {
                    let list = &mut plants[region * 128 + quarter * 32 + bit];
                    for _ in 0..r.open()? {
                        r.expect(&[1, 0, 0, 0, 1, 0, 0, 0])?;
                        let (a, b) = (r.u32()?, r.u32()?);
                        list.push([a as u16, (a >> 16) as u16, b as u16, (b >> 16) as u16]);
                    }
                    r.expect(b"coll")?;
                }
                r.expect(b"coll")?;
            }
        }
        r.expect(b"coll")?;
        Ok(Clutter { names, side, plants })
    }

    pub fn write(&self) -> Vec<u8> {
        let mut o = CLUTTER.to_vec();
        open(&mut o, self.names.len());
        self.names.iter().for_each(|n| string(&mut o, n));
        o.extend(b"coll");
        open(&mut o, self.side * self.side);
        for region in self.plants.chunks_exact(128) {
            put(&mut o, 1);
            for quarter in region.chunks_exact(32) {
                let types = (0..32).filter(|&b| !quarter[b].is_empty()).fold(0u32, |m, b| m | 1 << b);
                put(&mut o, types);
                open(&mut o, types.count_ones() as usize);
                for list in quarter.iter().filter(|l| !l.is_empty()) {
                    open(&mut o, list.len());
                    for p in list {
                        o.extend([1, 0, 0, 0, 1, 0, 0, 0]);
                        p.iter().for_each(|v| o.extend(v.to_le_bytes()));
                    }
                    o.extend(b"coll");
                }
                o.extend(b"coll");
            }
        }
        o.extend(b"coll");
        o
    }

    pub fn mirror(&mut self, axis: Axis, keep_low: bool) {
        let size = self.side * PATCH;
        let old = std::mem::replace(&mut self.plants, vec![Vec::new(); self.side * self.side * 128]);
        for (i, plant) in old.iter().enumerate().flat_map(|(i, l)| l.iter().map(move |p| (i % 128, *p))) {
            let along = plant[axis as usize] as usize;
            if (along * 2 < size) != keep_low {
                continue;
            }
            let mut image = plant;
            image[axis as usize] = (size - along).min(size - 1) as u16;
            image[3] = turn(plant[3] as i16 as f32, axis) as u16;
            for p in [plant, image] {
                let region = |v: u16| (v as usize / PATCH).min(self.side - 1);
                self.plants[(region(p[1]) * self.side + region(p[0])) * 128 + i].push(p);
            }
        }
    }
}

/// Background models: name, scale, rotation around x, y and z, position.
#[derive(Clone)]
pub struct Mountains {
    list: Vec<(Vec<u8>, [f32; 9])>,
}

impl Mountains {
    pub fn parse(d: &[u8]) -> Res<Mountains> {
        let mut r = Reader { d, at: 0 };
        r.expect(&CLUTTER)?;
        let mut list = Vec::new();
        for _ in 0..r.open()? {
            let name = r.string()?;
            let mut v = [0.0; 9];
            for part in v.chunks_exact_mut(3) {
                r.expect(&[1, 0, 0, 0])?;
                for f in part {
                    *f = f32::from_bits(r.u32()?);
                }
            }
            list.push((name, v));
        }
        r.expect(b"coll")?;
        Ok(Mountains { list })
    }

    pub fn write(&self) -> Vec<u8> {
        let mut o = CLUTTER.to_vec();
        open(&mut o, self.list.len());
        for (name, v) in &self.list {
            string(&mut o, name);
            for part in v.chunks_exact(3) {
                put(&mut o, 1);
                part.iter().for_each(|f| o.extend(f.to_le_bytes()));
            }
        }
        o.extend(b"coll");
        o
    }

    pub fn mirror(&mut self, axis: Axis, keep_low: bool, size: f32) {
        let at = 6 + axis as usize;
        self.list.retain(|m| (m.1[at] < size / 2.0) == keep_low);
        let images: Vec<_> = self
            .list
            .iter()
            .cloned()
            .map(|(name, mut v)| {
                v[at] = size - v[at];
                v[4] = (-v[4]).rem_euclid(360.0);
                v[5] = turn(v[5], axis);
                (name, v)
            })
            .collect();
        self.list.extend(images);
    }
}
