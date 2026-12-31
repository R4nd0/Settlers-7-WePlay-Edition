//! Which sector owns which land after a map was cut: land without its camp goes to a neighbour.
use crate::{dxt, map::Map, terrain};
use std::collections::BTreeMap;

/// Gives every connected piece of a sector that must not keep its name to the neighbour with the longest
/// common border. `open` limits the vertices that count, `keeps` decides from sector and vertices.
/// Returns the new owners (0 outside) and the number of vertices that changed hands.
pub fn share_out(side: usize, grid: &[u8], open: impl Fn(usize) -> bool, keeps: impl Fn(usize, &[usize]) -> bool) -> (Vec<u8>, usize) {
    let around = |v: usize| {
        let (x, y) = (v % side, v / side);
        [(x > 0).then(|| v - 1), (x + 1 < side).then(|| v + 1), (y > 0).then(|| v - side), (y + 1 < side).then(|| v + side)]
            .into_iter()
            .flatten()
            .filter(|&w| open(w))
    };
    let mut piece = vec![usize::MAX; grid.len()];
    let mut pieces: Vec<(Option<u8>, Vec<usize>)> = Vec::new();
    for start in 0..grid.len() {
        let s = grid[start];
        if s == 0 || piece[start] != usize::MAX || !open(start) {
            continue;
        }
        let (mut cells, mut at) = (vec![start], 0);
        piece[start] = pieces.len();
        while at < cells.len() {
            for w in around(cells[at]) {
                if piece[w] == usize::MAX && grid[w] == s {
                    piece[w] = pieces.len();
                    cells.push(w);
                }
            }
            at += 1;
        }
        pieces.push((keeps(s as usize, &cells).then_some(s), cells));
    }
    let mut moved = 0;
    loop {
        let mut best: Option<(usize, usize, u8)> = None; // contact, piece, sector
        for (i, (_, cells)) in pieces.iter().enumerate().filter(|p| p.1 .0.is_none()) {
            let mut contact = BTreeMap::new();
            for &v in cells {
                for w in around(v).filter(|&w| piece[w] != i && piece[w] != usize::MAX) {
                    if let Some(s) = pieces[piece[w]].0 {
                        *contact.entry(s).or_insert(0usize) += 1;
                    }
                }
            }
            if let Some((s, c)) = contact.into_iter().max_by_key(|c| c.1) {
                if best.is_none_or(|b| c > b.0) {
                    best = Some((c, i, s));
                }
            }
        }
        let Some((_, i, s)) = best else { break };
        moved += pieces[i].1.len();
        pieces[i].0 = Some(s);
    }
    let mut new = vec![0; grid.len()];
    for (owner, cells) in &pieces {
        cells.iter().for_each(|&v| new[v] = owner.unwrap_or(0));
    }
    (new, moved)
}

/// Distance of every tile of 8 by 8 cells from the next sector, in cells.
fn distance(map: &Map) -> (usize, Vec<usize>) {
    const TILE: usize = 8;
    let side = map.n / TILE;
    let mut far = vec![usize::MAX; side * side];
    let mut edge: Vec<usize> = Vec::new();
    for y in 0..map.n {
        for x in 0..map.n {
            let t = y / TILE * side + x / TILE;
            if far[t] > 0 && map.sectors.at(x, y) > 0 {
                far[t] = 0;
                edge.push(t);
            }
        }
    }
    let mut d = 0;
    while !edge.is_empty() {
        d += TILE;
        let mut next = Vec::new();
        for t in edge {
            let (x, y) = ((t % side) as i32, (t / side) as i32);
            for (a, b) in [(1, 0), (-1, 0), (0, 1), (0, -1), (1, 1), (-1, 1), (1, -1), (-1, -1)].map(|(i, j)| (x + i, y + j)) {
                if a >= 0 && b >= 0 && a < side as i32 && b < side as i32 && far[b as usize * side + a as usize] == usize::MAX {
                    far[b as usize * side + a as usize] = d;
                    next.push(b as usize * side + a as usize);
                }
            }
        }
        edge = next;
    }
    (side, far)
}

/// Ground that no player comes near keeps only the coarse picture. Halves the size of a map in an archive.
pub fn quiet(map: &mut Map, reach: usize) {
    let (side, far) = distance(map);
    let away = |x: usize, y: usize| far[(y / 8).min(side - 1) * side + (x / 8).min(side - 1)] > reach;
    let picture = map.terrain.diffuse[2].clone();
    let texel = |x: usize, y: usize| dxt::decode(&picture.get(x / 4, y / 4))[y % 4 * 4 + x % 4].map(|c| c as i32);
    for (level, unit, weights) in map.terrain.textures() {
        let width = level.width();
        for (x, y) in (0..width).flat_map(|y| (0..width).map(move |x| (x, y))) {
            if unit < 4 && away(x * unit, y * unit) {
                level.set(x, y, if weights { terrain::EQUAL_WEIGHTS } else { dxt::encode(&[texel(x * unit, y * unit); 16]) });
            }
        }
    }
}
