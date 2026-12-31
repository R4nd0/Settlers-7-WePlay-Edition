//! Moves a whole map into a square of another size: cut off, turned over, or with room around it.
//!
//! Land beyond the edge of the source is its reflection, so the ground goes on without a step. Camps and
//! sectors are not reflected; decoration that belongs to nobody is.
use crate::{map::Map, mirror, objects::Object, scenery::turn, Axis, Res};

#[derive(Clone, Copy, Debug)]
pub struct Place {
    pub from: usize,
    pub to: usize,
    /// cells from the low corner of the target to the low corner of the source, a multiple of 4
    pub shift: [i32; 2],
    pub flip: [bool; 2],
}

pub const AXES: [Axis; 2] = [Axis::X, Axis::Y];
/// Lists of decoration that is reflected into the room around a map: animated, trees, cliffs.
const REFLECTED: [usize; 5] = [9, 11, 12, 13, 14];

impl Place {
    /// Element of the source to read for an element of the target, and whether it is seen turned over.
    /// `unit` is the size of an element in cells.
    pub fn cell(&self, axis: usize, at: usize, unit: usize) -> (usize, bool) {
        let n = (self.from / unit) as i32;
        let mut v = at as i32 - self.shift[axis] / unit as i32;
        let mut turned = self.flip[axis];
        if turned {
            v = n - 1 - v;
        }
        while !(0..n).contains(&v) {
            v = if v < 0 { -1 - v } else { 2 * n - 1 - v };
            turned = !turned;
        }
        (v as usize, turned)
    }

    /// The same for corner points; the last value tells whether the point lies on the source itself.
    pub fn vertex(&self, axis: usize, at: usize) -> (usize, bool, bool) {
        let n = self.from as i32;
        let mut v = at as i32 - self.shift[axis];
        let mut turned = self.flip[axis];
        if turned {
            v = n - v;
        }
        let real = (0..=n).contains(&v);
        while !(0..=n).contains(&v) {
            v = if v < 0 { -v } else { 2 * n - v };
            turned = !turned;
        }
        (v as usize, turned, real)
    }

    /// Where a point of the source comes to lie, in world units.
    pub fn point(&self, p: [f32; 2]) -> [f32; 2] {
        let size = self.from as f32 * 100.0;
        [0, 1].map(|i| (if self.flip[i] { size - p[i] } else { p[i] }) + self.shift[i] as f32 * 100.0)
    }

    pub fn turned(&self, rotation: f32) -> f32 {
        AXES.iter().zip(self.flip).fold(rotation, |r, (&axis, flip)| if flip { turn(r, axis) } else { r })
    }

    fn inside(&self, p: [f32; 2]) -> bool {
        let size = self.to as f32 * 100.0;
        p.iter().all(|v| (0.0..size).contains(v))
    }
}

/// Mirror image of an object: place, direction, and the other half of a gate.
pub fn image(o: &Object, axis: Axis, size: f32) -> Object {
    let along = axis as usize;
    let mut image = o.clone();
    let flip = |x: &mut f32, y: &mut f32| *[x, y][along] = size - [*x, *y][along];
    flip(&mut image.x, &mut image.y);
    if let Some((x, y)) = &mut image.end {
        flip(x, y);
    } else {
        image.rotation = turn(o.rotation, axis);
    }
    image.name = mirror::other_hand(&o.name);
    image
}

impl Map {
    pub fn placed(&self, p: Place) -> Res<Map> {
        if p.from != self.n || p.to % 128 != 0 || p.to == 0 || p.to > 2048 || p.shift.iter().any(|s| s % 4 != 0) {
            return Err(format!("{p:?} does not fit a map of {} cells", self.n));
        }
        let side = p.to + 1;
        let mut out = self.clone();
        out.n = p.to;
        out.terrain = self.terrain.placed(&p);
        out.clutter = self.clutter.placed(&p);
        out.mountains.place(&p);
        out.clouds.place(&p);
        out.minimap = self.minimap.placed(&p);
        let columns: Vec<_> = (0..side).map(|x| p.vertex(0, x)).collect();
        out.sectors.n = p.to;
        out.sectors.grid = Vec::with_capacity(side * side);
        for y in 0..side {
            let (sy, _, real) = p.vertex(1, y);
            out.sectors.grid.extend(columns.iter().map(|c| if real && c.2 { self.sectors.grid[sy * (self.n + 1) + c.0] } else { 0 }));
        }
        let columns: Vec<_> = (0..p.to).map(|x| p.cell(0, x, 1).0).collect();
        out.blocking = Vec::with_capacity(p.to * p.to);
        for y in 0..p.to {
            let row = p.cell(1, y, 1).0 * self.n;
            out.blocking.extend(columns.iter().map(|c| self.blocking[row + c]));
        }

        let names: std::collections::HashSet<&str> = self.objects.kinds.iter().flatten().map(|o| o.name.as_str()).collect();
        let shift = |o: &mut Object| {
            let by = p.shift.map(|s| s as f32 * 100.0);
            (o.x, o.y) = (o.x + by[0], o.y + by[1]);
            if let Some((x, y)) = &mut o.end {
                (*x, *y) = (*x + by[0], *y + by[1]);
            }
        };
        for (kind, list) in self.objects.kinds.iter().enumerate() {
            let mut new = Vec::with_capacity(list.len());
            for o in list {
                let mut own = o.clone();
                for (&axis, flip) in AXES.iter().zip(p.flip) {
                    if flip {
                        own = image(&own, axis, self.size());
                    }
                }
                if !names.contains(own.name.as_str()) {
                    own.name = o.name.clone();
                }
                let beyond = REFLECTED.contains(&kind) && self.sectors.at_world(o.x, o.y) == 0;
                for (ix, iy) in [(0, 0), (-1, 0), (1, 0), (0, -1), (0, 1), (-1, -1), (1, -1), (-1, 1), (1, 1)] {
                    let mut o = own.clone();
                    for (axis, i) in AXES.into_iter().zip([ix, iy]) {
                        if i != 0 {
                            o = image(&o, axis, if i < 0 { 0.0 } else { 2.0 * self.size() });
                        }
                    }
                    shift(&mut o);
                    if p.inside([o.x, o.y]) && o.end.is_none_or(|e| p.inside([e.0, e.1])) {
                        o.name = own.name.clone();
                        new.push(o);
                    }
                    if !beyond {
                        break;
                    }
                }
            }
            out.objects.kinds[kind] = new;
        }
        out.castles = self.castles.iter().map(|&(x, y)| p.point([x, y])).map(|[x, y]| (x, y)).collect();
        out.info = mirror::players_info(self, &out.castles)?;
        for name in ["X", "Y"] {
            out.info = out.info.replacen(&format!("<{name}>{}</{name}>", self.n), &format!("<{name}>{}</{name}>", p.to), 1);
        }
        out.sectors.rebuild();
        Ok(out)
    }
}
