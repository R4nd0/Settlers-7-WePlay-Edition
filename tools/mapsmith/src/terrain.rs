//! TerrainData.bin.gz, version 8 ("bin1" container, not gzip).
//!
//! Layout, read from the game's loader and equal to the size of every shipped map:
//!   16   header "bin1", 1, 0, 8
//!    1   IsOceanEnabled
//!   4*V  HeightArray, f32 per vertex, V = (N+1)^2
//!   8*V  WaterData: flow x, flow y, kind, level, f32 height
//!   16   WaterLevels, 4 f32
//!        blend weights: DXT1 tiles of 32x32 blocks for 32x32 cells, then two smaller levels
//!        ground colours: the same tiles, then tiles of 32x32 blocks for 64x64 cells, then one 2048x2048
//!        picture, one texel per cell, of which a smaller map uses the low corner
//!   4*P^2 IndexMap: four materials per cell, P = N rounded up to a power of two
//!
//! The smaller weight levels hold equal weights for three quarters of every shipped map and a shrunken
//! picture in the low corner. New maps get equal weights everywhere.
use crate::{dxt, dxt::Block, place::Place, place::AXES, Axis, Res};

pub const HEADER: [u8; 16] = *b"bin1\x01\0\0\0\0\0\0\0\x08\0\0\0";
pub const TILE: usize = 32;
const PICTURE: usize = 512; // blocks per side of the whole-map picture
/// 63 of 255 for every material, as the shipped maps store it.
pub const EQUAL_WEIGHTS: Block = [0xf7, 0xbd, 0, 0, 0xff, 0xff, 0xff, 0xff];

/// One detail level: `side` tiles per map side, `blocks` DXT1 blocks per tile side.
#[derive(Clone)]
pub struct Level {
    pub side: usize,
    pub blocks: usize,
    pub data: Vec<Block>,
}

impl Level {
    fn index(&self, x: usize, y: usize) -> usize {
        let b = self.blocks;
        (y / b * self.side + x / b) * b * b + y % b * b + x % b
    }
    pub fn get(&self, x: usize, y: usize) -> Block {
        self.data[self.index(x, y)]
    }
    pub fn set(&mut self, x: usize, y: usize, block: Block) {
        let i = self.index(x, y);
        self.data[i] = block;
    }
    pub fn width(&self) -> usize {
        self.side * self.blocks
    }
}

#[derive(Clone)]
pub struct Terrain {
    pub n: usize,
    pub ocean: u8,
    pub heights: Vec<f32>,
    pub water: Vec<[u8; 8]>,
    pub water_levels: [f32; 4],
    pub alpha: Vec<Level>,
    pub diffuse: Vec<Level>,
    pub materials: Vec<[u8; 4]>,
}

pub fn index_side(n: usize) -> usize {
    n.next_power_of_two()
}

pub fn file_size(n: usize) -> usize {
    let (v, p) = ((n + 1) * (n + 1), index_side(n));
    17 + 12 * v + 16 + n * n * 41 / 2 + PICTURE * PICTURE * 8 + 4 * p * p
}

fn floats(raw: &[u8]) -> Vec<f32> {
    raw.chunks_exact(4).map(|c| f32::from_le_bytes(c.try_into().unwrap())).collect()
}

/// Cells on both sides of a mirror axis that lose their edge.
const ROUND: usize = 12;

impl Terrain {
    pub fn parse(raw: &[u8], n: usize) -> Res<Terrain> {
        if n % 128 != 0 || n == 0 {
            return Err(format!("map side {n} is not a multiple of 128"));
        }
        if raw.len() < 16 || raw[..16] != HEADER {
            return Err("TerrainData: unknown header or version".into());
        }
        if raw.len() != file_size(n) {
            return Err(format!("TerrainData: {} bytes, expected {} for side {n}", raw.len(), file_size(n)));
        }
        let mut at = 17;
        let mut take = |count: usize| {
            at += count;
            &raw[at - count..at]
        };
        let v = (n + 1) * (n + 1);
        let heights = floats(take(4 * v));
        let water = take(8 * v).chunks_exact(8).map(|c| c.try_into().unwrap()).collect();
        let water_levels = floats(take(16)).try_into().unwrap();
        let side = n / TILE;
        let mut level = |side: usize, blocks: usize| Level {
            side,
            blocks,
            data: take(side * side * blocks * blocks * 8).chunks_exact(8).map(|c| c.try_into().unwrap()).collect(),
        };
        let alpha = vec![level(side, 32), level(side, 16), level(side, 8)];
        let diffuse = vec![level(side, 32), level(side / 2, 32), level(1, PICTURE)];
        let p = index_side(n);
        let materials = take(4 * p * p).chunks_exact(4).map(|c| c.try_into().unwrap()).collect();
        Ok(Terrain { n, ocean: raw[16], heights, water, water_levels, alpha, diffuse, materials })
    }

    pub fn write(&self) -> Vec<u8> {
        let mut out = Vec::with_capacity(file_size(self.n));
        out.extend(HEADER);
        out.push(self.ocean);
        self.heights.iter().for_each(|h| out.extend(h.to_le_bytes()));
        self.water.iter().for_each(|w| out.extend(w));
        self.water_levels.iter().for_each(|h| out.extend(h.to_le_bytes()));
        for level in self.alpha.iter().chain(&self.diffuse) {
            level.data.iter().for_each(|b| out.extend(b));
        }
        self.materials.iter().for_each(|m| out.extend(m));
        out
    }

    /// Height of the water at a corner point: one of the four levels of the map, or its own.
    pub fn water_height(&self, v: usize) -> f32 {
        let w = self.water[v];
        match self.water_levels.get(w[3] as usize) {
            Some(level) => *level,
            None => f32::from_le_bytes([w[4], w[5], w[6], w[7]]),
        }
    }

    /// The detail levels with the cells per block of each and whether it holds blend weights.
    /// The two smaller weight levels are left out: they hold equal weights.
    pub fn textures(&mut self) -> [(&mut Level, usize, bool); 4] {
        let [weights, ..] = &mut self.alpha[..] else { unreachable!() };
        let [near, far, picture] = &mut self.diffuse[..] else { unreachable!() };
        [(weights, 1, true), (near, 1, false), (far, 2, false), (picture, 4, false)]
    }

    pub fn placed(&self, p: &Place) -> Terrain {
        let (n, to, side) = (self.n, p.to, p.to + 1);
        let blank = |side: usize, blocks: usize| Level { side, blocks, data: vec![EQUAL_WEIGHTS; side * side * blocks * blocks] };
        let tiles = to / TILE;
        let mut out = Terrain {
            n: to,
            ocean: self.ocean,
            heights: Vec::with_capacity(side * side),
            water: Vec::with_capacity(side * side),
            water_levels: self.water_levels,
            alpha: vec![blank(tiles, 32), blank(tiles, 16), blank(tiles, 8)],
            diffuse: vec![blank(tiles, 32), blank(tiles / 2, 32), blank(1, PICTURE)],
            materials: vec![[0; 4]; index_side(to).pow(2)],
        };
        let columns: Vec<_> = (0..side).map(|x| p.vertex(0, x)).collect();
        for y in 0..side {
            let (sy, fy, _) = p.vertex(1, y);
            for &(sx, fx, _) in &columns {
                out.heights.push(self.heights[sy * (n + 1) + sx]);
                let mut w = self.water[sy * (n + 1) + sx];
                if w[..2] != [0, 0] {
                    w[0] = if fx { 255 - w[0] } else { w[0] };
                    w[1] = if fy { 255 - w[1] } else { w[1] };
                }
                out.water.push(w);
            }
        }
        let mut old = self.clone();
        for ((new, unit, weights), (old, ..)) in out.textures().into_iter().zip(old.textures()) {
            let columns: Vec<_> = (0..to / unit).map(|x| p.cell(0, x, unit)).collect();
            for y in 0..to / unit {
                let (sy, fy) = p.cell(1, y, unit);
                for (x, &(sx, fx)) in columns.iter().enumerate() {
                    let mut block = old.get(sx, sy);
                    for (axis, _) in AXES.into_iter().zip([fx, fy]).filter(|a| a.1) {
                        block = dxt::flip(&block, axis);
                        if weights {
                            block = dxt::recolour(&block, |c| mirror_weights(c, axis));
                        }
                    }
                    new.set(x, y, block);
                }
            }
        }
        let (a, b) = (index_side(n), index_side(to));
        for y in 0..to {
            let (sy, fy) = p.cell(1, y, 1);
            for x in 0..to {
                let (sx, fx) = p.cell(0, x, 1);
                let mut m = self.materials[sy * a + sx];
                for (axis, _) in AXES.into_iter().zip([fx, fy]).filter(|a| a.1) {
                    m = mirror_materials(m, axis);
                }
                out.materials[y * b + x] = m;
            }
        }
        out
    }

    /// Rounds the edge that a mirrored slope has on its axis: the ground beside the axis moves towards it,
    /// by half of `ROUND` on the axis itself, so that the slope ends level there.
    pub fn round_axis(&mut self, axis: Axis) {
        let (side, middle) = (self.n + 1, self.n / 2);
        for along in 0..side {
            let v = |across: usize| match axis {
                Axis::X => along * side + across,
                Axis::Y => across * side + along,
            };
            let old: [f32; ROUND + 1] = std::array::from_fn(|d| self.heights[v(middle - d)]);
            for d in 0..ROUND {
                let from = (ROUND * ROUND + d * d) as f32 / (2 * ROUND) as f32;
                let (i, part) = (from as usize, from.fract());
                let h = old[i] + (old[(i + 1).min(ROUND)] - old[i]) * part;
                self.heights[v(middle - d)] = h;
                self.heights[v(middle + d)] = h;
            }
        }
    }

    /// Overwrites the half that is not kept with the mirror image of the kept half.
    pub fn mirror(&mut self, axis: Axis, keep_low: bool) {
        let n = self.n;
        let side = n + 1;
        for (to, from) in axis.pairs(side, keep_low) {
            self.heights[to.1 * side + to.0] = self.heights[from.1 * side + from.0];
            let mut w = self.water[from.1 * side + from.0];
            if w[..2] != [0, 0] {
                w[axis as usize] = 255 - w[axis as usize];
            }
            self.water[to.1 * side + to.0] = w;
        }
        for (i, level) in self.alpha.iter_mut().chain(self.diffuse.iter_mut()).enumerate() {
            if i == 1 || i == 2 {
                level.data.fill(EQUAL_WEIGHTS);
                continue;
            }
            let weights = i == 0;
            let used = if level.blocks == PICTURE { n / 4 } else { level.width() };
            for (to, from) in axis.pairs(used, keep_low) {
                let mut block = dxt::flip(&level.get(from.0, from.1), axis);
                if weights {
                    block = dxt::recolour(&block, |c| mirror_weights(c, axis));
                }
                level.set(to.0, to.1, block);
            }
        }
        let p = index_side(n);
        for (to, from) in axis.pairs(n, keep_low) {
            self.materials[to.1 * p + to.0] = mirror_materials(self.materials[from.1 * p + from.0], axis);
        }
    }
}

/// The four materials belong to the corners of a cell: 0 low x/high y, 1 high/high, 2 high/low, 3 low/low.
pub fn mirror_materials(m: [u8; 4], axis: Axis) -> [u8; 4] {
    match axis {
        Axis::X => [m[1], m[0], m[3], m[2]],
        Axis::Y => [m[3], m[2], m[1], m[0]],
    }
}

/// Red weighs material 2, green 1, blue 0; material 3 gets the rest.
pub fn mirror_weights([r, g, b]: [i32; 3], axis: Axis) -> [i32; 3] {
    let rest = 255 - r - g - b;
    match axis {
        Axis::X => [rest, b, g],
        Axis::Y => [g, r, rest],
    }
}
