//! Pictures of a map for a person or an agent to look at.
use crate::{dxt, map::Map, objects::STREETS, Res};
use std::path::Path;

fn save(path: &Path, side: usize, rgb: &[u8]) -> Res<()> {
    let file = std::fs::File::create(path).map_err(|e| format!("{}: {e}", path.display()))?;
    let mut encoder = png::Encoder::new(std::io::BufWriter::new(file), side as u32, side as u32);
    encoder.set_color(png::ColorType::Rgb);
    encoder.write_header().and_then(|mut w| w.write_image_data(rgb)).map_err(|e| e.to_string())
}

/// Ground colours with sector borders, roads, camps and trees. North is at the top as in the game.
pub fn overview(map: &Map, side: usize, path: &Path) -> Res<()> {
    let ground = &map.terrain.diffuse[2];
    let mut rgb = vec![0u8; side * side * 3];
    let vertex = |p: usize| (p * map.n + side / 2) / side;
    for y in 0..side {
        for x in 0..side {
            let (tx, ty) = (x * map.n / side, y * map.n / side);
            let mut c = dxt::decode(&ground.get(tx / 4, ty / 4))[ty % 4 * 4 + tx % 4];
            let (vx, vy) = (vertex(x), vertex(y));
            let s = map.sectors.at(vx, vy);
            if s != map.sectors.at((vx + 2).min(map.n), vy) || s != map.sectors.at(vx, (vy + 2).min(map.n)) {
                c = [255, 230, 0];
            } else if s == 0 {
                c = c.map(|v| v / 2);
            }
            rgb[((side - 1 - y) * side + x) * 3..][..3].copy_from_slice(&c);
        }
    }
    let scale = side as f32 / map.size();
    let mut dot = |x: f32, y: f32, r: i32, c: [u8; 3]| {
        let (px, py) = ((x * scale) as i32, side as i32 - 1 - (y * scale) as i32);
        for dy in -r..=r {
            for dx in -r..=r {
                let (a, b) = (px + dx, py + dy);
                if (0..side as i32).contains(&a) && (0..side as i32).contains(&b) {
                    rgb[(b as usize * side + a as usize) * 3..][..3].copy_from_slice(&c);
                }
            }
        }
    };
    for kind in [9, 13] {
        map.objects.kinds[kind].iter().for_each(|o| dot(o.x, o.y, 0, [0, 90, 0]));
    }
    for s in &map.objects.kinds[STREETS] {
        let (ex, ey) = s.end.unwrap();
        (0..=24).map(|i| i as f32 / 24.0).for_each(|t| dot(s.x + (ex - s.x) * t, s.y + (ey - s.y) * t, 0, [255; 3]));
    }
    map.objects.camps().iter().for_each(|c| dot(c.x, c.y, 4, [255, 0, 0]));
    map.castles.iter().for_each(|c| dot(c.0, c.1, 6, [0, 90, 255]));
    save(path, side, &rgb)
}
