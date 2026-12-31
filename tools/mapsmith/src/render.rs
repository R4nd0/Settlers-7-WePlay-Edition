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

/// Figures of 3x5 dots for the numbers along the grid.
const DIGITS: [u16; 10] = [0o75557, 0o26227, 0o71747, 0o71717, 0o55711, 0o74717, 0o74757, 0o71111, 0o75757, 0o75717];

/// Colours that mean the same on every picture: party of a sector.
fn party_colour(party: i32, sector: usize) -> [u8; 3] {
    const CASTLES: [[u8; 3]; 8] =
        [[210, 40, 40], [40, 90, 220], [40, 170, 60], [230, 200, 30], [150, 60, 190], [40, 190, 200], [240, 130, 20], [240, 240, 240]];
    match party {
        1..=8 => CASTLES[party as usize - 1],
        11 => [255, 120, 200],
        12 => [120, 70, 20],
        10 | 14..=17 => [90, 30, 110],
        _ => [70 + (sector * 37 % 60) as u8, 90 + (sector * 53 % 60) as u8, 80 + (sector * 29 % 50) as u8],
    }
}

/// A cut-out with a grid whose numbers are cells. Layers: ground, height, slope, blocked, owner, deposits,
/// plan. Borders, roads, camps and castles are on every one. North is at the top.
pub fn view(map: &Map, layer: &str, [ax, ay, cells]: [f32; 3], path: &Path) -> Res<()> {
    const SIDE: usize = 1200;
    let step = [4, 8, 16, 32, 64, 128, 256].into_iter().find(|s| cells / *s as f32 <= 14.0).unwrap_or(512);
    if !["ground", "height", "slope", "blocked", "owner", "deposits", "plan"].contains(&layer) || !(8.0..=4096.0).contains(&cells) {
        return Err(format!("no layer {layer}, or the cut-out is smaller than 8 cells"));
    }
    let n = map.n;
    let h = &map.terrain.heights;
    let scale = SIDE as f32 / cells;
    let mut rgb = vec![[0u8; 3]; SIDE * SIDE];
    let used = |v: &f32| *v > 0.0;
    let (low, high) = h.iter().filter(|v| used(v)).fold((f32::MAX, f32::MIN), |(a, b), &v| (a.min(v), b.max(v)));
    for py in 0..SIDE {
        for px in 0..SIDE {
            let (x, y) = (ax + (px as f32 + 0.5) / scale, ay + ((SIDE - 1 - py) as f32 + 0.5) / scale);
            if !(0.0..n as f32).contains(&x) || !(0.0..n as f32).contains(&y) {
                continue;
            }
            let (cx, cy) = (x as usize, y as usize);
            let v = cy * (n + 1) + cx;
            let rise = [h[v + 1], h[v + n + 1], h[v + n + 2]].iter().map(|b| (b - h[v]).abs()).fold(0.0, f32::max);
            let light = ((h[v] - h[v + 1]) + (h[v + n + 1] - h[v])) / 400.0;
            let blocked = map.blocking[cy * n + cx] > 0;
            let sector = map.sectors.at_world(x * 100.0, y * 100.0);
            let wet = h[v] < map.terrain.water_height(v);
            let shade = |c: [f32; 3]| c.map(|c| (c * (1.0 + light.clamp(-0.5, 0.5))).clamp(0.0, 255.0) as u8);
            let mut c = match layer {
                "ground" => {
                    let t = |v: f32| ((v.fract()) * 4.0) as usize;
                    shade(dxt::decode(&map.terrain.diffuse[0].get(cx, cy))[t(y) * 4 + t(x)].map(|c| c as f32))
                }
                "height" => shade([(h[v] - low) / (high - low).max(1.0) * 255.0; 3]),
                "slope" => shade([(rise * 0.9).min(255.0), (255.0 - rise * 0.9).max(0.0), 40.0]),
                "blocked" => shade(if blocked { [200.0, 60.0, 50.0] } else { [190.0, 200.0, 180.0] }),
                _ => shade(party_colour(map.sectors.list[sector].player, sector).map(|c| c as f32)),
            };
            if layer == "plan" && blocked {
                c = c.map(|v| v / 2);
            }
            if wet && layer != "ground" {
                c = [c[0] / 3, c[1] / 2, 170];
            }
            if sector == 0 {
                c = c.map(|v| v / 3);
            }
            let next = map.sectors.at_world(x * 100.0 + 100.0, y * 100.0).max(map.sectors.at_world(x * 100.0, y * 100.0 + 100.0));
            if sector != next || sector != map.sectors.at_world(x * 100.0 + 100.0, y * 100.0) {
                c = [255, 230, 0];
            }
            let line = |v: f32| (v / step as f32).fract() * step as f32 * scale < 1.0;
            if line(x) || line(y) {
                c = c.map(|v| v / 2 + 90);
            }
            rgb[py * SIDE + px] = c;
        }
    }
    let mut dot = |px: i32, py: i32, r: i32, c: [u8; 3]| {
        for (dx, dy) in (-r..=r).flat_map(|dy| (-r..=r).map(move |dx| (dx, dy))) {
            let (a, b) = (px + dx, py + dy);
            if (0..SIDE as i32).contains(&a) && (0..SIDE as i32).contains(&b) {
                rgb[b as usize * SIDE + a as usize] = c;
            }
        }
    };
    let to = |x: f32, y: f32| (((x / 100.0 - ax) * scale) as i32, SIDE as i32 - 1 - ((y / 100.0 - ay) * scale) as i32);
    let size = |cells: f32| (cells * scale / 2.0) as i32;
    for (kind, list) in map.objects.kinds.iter().enumerate() {
        for o in list {
            let (px, py) = to(o.x, o.y);
            match (kind, o.end) {
                (STREETS, Some(e)) => {
                    let (ex, ey) = to(e.0, e.1);
                    let steps = (ex - px).abs().max((ey - py).abs()).max(1);
                    (0..=steps).for_each(|i| dot(px + (ex - px) * i / steps, py + (ey - py) * i / steps, size(0.8), [255, 255, 255]));
                    dot(px, py, size(1.6), [60, 60, 60]);
                }
                (0, _) => dot(px, py, size(5.0).max(1), [160, 110, 60]),
                (3..=6, _) => dot(px, py, size(7.0).max(1), [230, 120, 230]),
                (7 | 8 | 10 | 17, _) if layer == "deposits" || layer == "plan" => {
                    let colours = [("Coal", [20, 20, 20]), ("Iron", [200, 90, 40]), ("Gold", [255, 215, 0]), ("Stone", [180, 180, 190]), ("Fish", [60, 200, 255]), ("Hunting", [200, 160, 100]), ("Grain", [250, 240, 120])];
                    let c = colours.iter().find(|c| o.name.contains(c.0)).map_or([0, 255, 120], |c| c.1);
                    dot(px, py, size(5.0).max(2), c);
                }
                (9 | 13, _) if layer != "ground" => dot(px, py, size(1.0), [0, 80, 0]),
                (14, _) if layer == "slope" || layer == "blocked" => dot(px, py, size(2.0), [110, 80, 60]),
                (16, _) => dot(px, py, size(1.5), [40, 40, 90]),
                _ => {}
            }
        }
    }
    map.objects.camps().iter().for_each(|c| {
        let (px, py) = to(c.x, c.y);
        dot(px, py, 5, [0, 0, 0]);
        dot(px, py, 3, [255, 0, 0]);
    });
    let mut number = |value: usize, px: i32, py: i32, c: [u8; 3]| {
        for (i, d) in value.to_string().bytes().enumerate() {
            for (row, col) in (0..5).flat_map(|r| (0..3).map(move |c| (r, c))) {
                if DIGITS[(d - b'0') as usize] >> (14 - row * 3 - col) & 1 == 1 {
                    let (x, y) = (px + (i as i32 * 4 + col) * 3, py + row * 3);
                    dot(x + 1, y + 1, 1, c);
                }
            }
        }
    };
    if layer != "ground" {
        for c in map.objects.camps() {
            let (px, py) = to(c.x, c.y);
            number(map.sectors.at_world(c.x, c.y), px + 8, py - 6, [255, 255, 255]);
        }
    }
    for (i, c) in map.castles.iter().enumerate() {
        let (px, py) = to(c.0, c.1);
        number(i + 1, px - 22, py - 6, [0, 255, 255]);
    }
    let first = |a: f32| (a / step as f32).ceil() as usize * step;
    for g in (0..20).map(|i| i * step) {
        let (x, y) = (first(ax.max(0.0)) + g, first(ay.max(0.0)) + g);
        let ((px, _), (_, py)) = (to(x as f32 * 100.0, 0.0), to(0.0, y as f32 * 100.0));
        if x as f32 <= ax + cells {
            number(x, px + 3, SIDE as i32 - 20, [255, 255, 255]);
        }
        if y as f32 <= ay + cells {
            number(y, 3, py - 18, [255, 255, 255]);
        }
    }
    save(path, SIDE, rgb.as_flattened())
}
