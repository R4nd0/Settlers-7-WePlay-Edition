//! Minimap.dds: one square DXT1 picture of the whole map with its first row in the north.
use crate::{dxt, place::Place, Axis, Res};

#[derive(Clone)]
pub struct Picture {
    header: Vec<u8>,
    pub side: usize,
    pub rgb: Vec<[u8; 3]>,
}

impl Picture {
    pub fn parse(dds: &[u8]) -> Res<Picture> {
        let int = |at: usize| u32::from_le_bytes(dds[at..at + 4].try_into().unwrap()) as usize;
        if dds.len() < 128 || &dds[84..88] != b"DXT1" || int(12) != int(16) || int(12) % 4 != 0 || dds.len() < 128 + int(12) * int(12) / 2 {
            return Err("Minimap.dds: not a square DXT1 picture".into());
        }
        let side = int(12);
        let mut rgb = vec![[0; 3]; side * side];
        for (i, block) in dds[128..128 + side * side / 2].chunks_exact(8).enumerate() {
            let (bx, by) = (i % (side / 4) * 4, i / (side / 4) * 4);
            for (k, c) in dxt::decode(block.try_into().unwrap()).into_iter().enumerate() {
                rgb[(by + k / 4) * side + bx + k % 4] = c;
            }
        }
        Ok(Picture { header: dds[..128].to_vec(), side, rgb })
    }

    pub fn write(&self) -> Vec<u8> {
        let mut out = self.header.clone();
        let blocks = self.side / 4;
        for b in 0..blocks * blocks {
            let (bx, by) = (b % blocks * 4, b / blocks * 4);
            let texels = std::array::from_fn(|k| self.rgb[(by + k / 4) * self.side + bx + k % 4].map(|v| v as i32));
            out.extend(dxt::encode(&texels));
        }
        out
    }

    /// Pixel at a position given as a share of the side, x to the east, y to the north.
    fn sample(&self, x: f32, y: f32) -> [u8; 3] {
        let last = self.side - 1;
        let at = |v: f32| (v * self.side as f32 - 0.5).clamp(0.0, last as f32);
        let (px, py) = (at(x), at(1.0 - y));
        let (x0, y0) = (px as usize, py as usize);
        let (fx, fy) = (px.fract(), py.fract());
        let get = |x: usize, y: usize| self.rgb[y.min(last) * self.side + x.min(last)];
        let (a, b, c, d) = (get(x0, y0), get(x0 + 1, y0), get(x0, y0 + 1), get(x0 + 1, y0 + 1));
        std::array::from_fn(|i| {
            let mix = |a: u8, b: u8, f: f32| a as f32 + (b as f32 - a as f32) * f;
            let (top, low) = (mix(a[i], b[i], fx), mix(c[i], d[i], fx));
            (top + (low - top) * fy).round() as u8
        })
    }

    pub fn placed(&self, p: &Place) -> Picture {
        let mut out = self.clone();
        let source = |axis: usize, share: f32| {
            let n = p.from as f32;
            let mut v = share * p.to as f32 - p.shift[axis] as f32;
            if p.flip[axis] {
                v = n - v;
            }
            v = v.rem_euclid(2.0 * n);
            (if v > n { 2.0 * n - v } else { v }) / n
        };
        for y in 0..self.side {
            let sy = source(1, 1.0 - (y as f32 + 0.5) / self.side as f32);
            for x in 0..self.side {
                out.rgb[y * self.side + x] = self.sample(source(0, (x as f32 + 0.5) / self.side as f32), sy);
            }
        }
        out
    }

    pub fn mirror(&mut self, axis: Axis, keep_low: bool) {
        let side = self.side;
        for (to, from) in axis.pairs(side, keep_low == (axis == Axis::X)) {
            self.rgb[to.1 * side + to.0] = self.rgb[from.1 * side + from.0];
        }
    }

    /// Takes the pixels of the other picture where `other` says so, given cells of a map of side n.
    pub fn join(&mut self, with: &Picture, n: usize, weight: impl Fn(f32, f32) -> f32) {
        for y in 0..self.side {
            for x in 0..self.side {
                let share = |v: usize| (v as f32 + 0.5) / self.side as f32;
                let (sx, sy) = (share(x), 1.0 - share(y));
                let w = weight(sx * n as f32, sy * n as f32);
                if w > 0.0 {
                    let (a, b) = (self.rgb[y * self.side + x], with.sample(sx, sy));
                    self.rgb[y * self.side + x] = std::array::from_fn(|i| (a[i] as f32 + (b[i] as f32 - a[i] as f32) * w).round() as u8);
                }
            }
        }
    }
}
