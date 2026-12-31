//! DXT1 blocks: 8 bytes for 4x4 texels (two RGB565 colours, 2-bit indices).

pub type Block = [u8; 8];

fn rgb565(value: u16) -> [i32; 3] {
    [(value >> 11) as i32 * 255 / 31, ((value >> 5) & 63) as i32 * 255 / 63, (value & 31) as i32 * 255 / 31]
}

fn pack565(c: [i32; 3]) -> u16 {
    let q = |v: i32, max: i32| ((v.clamp(0, 255) * max + 127) / 255) as u16;
    q(c[0], 31) << 11 | q(c[1], 63) << 5 | q(c[2], 31)
}

fn colours(block: &Block) -> (u16, u16) {
    (u16::from_le_bytes([block[0], block[1]]), u16::from_le_bytes([block[2], block[3]]))
}

/// The 16 texels of a block, row by row.
pub fn decode(block: &Block) -> [[u8; 3]; 16] {
    let (c0, c1) = colours(block);
    let (a, b) = (rgb565(c0), rgb565(c1));
    let mix = |wa: i32, wb: i32, d: i32| [0, 1, 2].map(|i| (wa * a[i] + wb * b[i]) / d);
    let palette = if c0 > c1 { [a, b, mix(2, 1, 3), mix(1, 2, 3)] } else { [a, b, mix(1, 1, 2), [0; 3]] };
    let bits = u32::from_le_bytes([block[4], block[5], block[6], block[7]]);
    std::array::from_fn(|i| palette[(bits >> (2 * i) & 3) as usize].map(|v| v as u8))
}

/// Mirrors the texels inside a block. Lossless.
pub fn flip(block: &Block, axis: crate::Axis) -> Block {
    let mut out = *block;
    match axis {
        crate::Axis::X => {
            for row in 4..8 {
                let v = block[row];
                out[row] = v >> 6 | (v >> 2 & 0x0c) | (v << 2 & 0x30) | v << 6;
            }
        }
        crate::Axis::Y => {
            for row in 0..4 {
                out[4 + row] = block[7 - row];
            }
        }
    }
    out
}

/// Changes the colours of a block by a linear map whose results may leave 0..255.
///
/// Mapping the two end colours is exact while they stay in range. Blocks of equal weights are stored as
/// one third of a colour outside the valid weights, so such blocks are encoded anew from their texels.
pub fn recolour(block: &Block, map: impl Fn([i32; 3]) -> [i32; 3]) -> Block {
    let (c0, c1) = colours(block);
    let bits = u32::from_le_bytes([block[4], block[5], block[6], block[7]]);
    let (a, b) = (map(rgb565(c0)), map(rgb565(c1)));
    let inside = a.iter().chain(&b).all(|v| (-4..=259).contains(v));
    let (n0, n1) = (pack565(a), pack565(b));
    if inside && c0 > c1 && n0 != n1 {
        return if n0 > n1 { join(n0, n1, bits) } else { join(n1, n0, bits ^ 0x5555_5555) }; // 0<->1 and 2<->3
    }
    if inside && c0 <= c1 && map([0; 3]) == [0; 3] {
        // three colours and black: black stays black, so only the end colours may change places
        let ends_swapped = bits ^ (!(bits >> 1) & 0x5555_5555);
        return if n0 <= n1 { join(n0, n1, bits) } else { join(n1, n0, ends_swapped) };
    }
    encode(&decode(block).map(|t| map(t.map(|v| v as i32)).map(|v| v.clamp(0, 255))))
}

fn join(c0: u16, c1: u16, bits: u32) -> Block {
    let (a, b, i) = (c0.to_le_bytes(), c1.to_le_bytes(), bits.to_le_bytes());
    [a[0], a[1], b[0], b[1], i[0], i[1], i[2], i[3]]
}

fn distance(a: [i32; 3], b: [i32; 3]) -> i32 {
    (0..3).map(|i| (a[i] - b[i]).pow(2)).sum()
}

/// Encodes 16 texels between the two that differ most.
pub fn encode(texels: &[[i32; 3]; 16]) -> Block {
    let mut ends = (0, texels[0], texels[0]);
    for (i, &a) in texels.iter().enumerate() {
        for &b in &texels[..i] {
            let d = distance(a, b);
            if d > ends.0 {
                ends = (d, a, b);
            }
        }
    }
    let (mut c0, mut c1) = (pack565(ends.1), pack565(ends.2));
    if c0 == c1 {
        return join(c0, c1, 0);
    }
    if c0 < c1 {
        std::mem::swap(&mut c0, &mut c1);
    }
    let (a, b) = (rgb565(c0), rgb565(c1));
    let palette = [a, b, [0, 1, 2].map(|i| (2 * a[i] + b[i]) / 3), [0, 1, 2].map(|i| (a[i] + 2 * b[i]) / 3)];
    let bits = texels.iter().enumerate().fold(0u32, |bits, (i, &t)| {
        let best = (0..4).min_by_key(|&k| distance(palette[k], t)).unwrap();
        bits | (best as u32) << (2 * i)
    });
    join(c0, c1, bits)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::Axis;

    #[test]
    fn flip_moves_texels() {
        let block = [0x34, 0xf2, 0x11, 0x08, 0x1b, 0xe4, 0x4e, 0x07];
        let plain = decode(&block);
        let (x, y) = (decode(&flip(&block, Axis::X)), decode(&flip(&block, Axis::Y)));
        for i in 0..16 {
            assert_eq!(x[i], plain[i / 4 * 4 + 3 - i % 4]);
            assert_eq!(y[i], plain[(3 - i / 4) * 4 + i % 4]);
        }
        assert_eq!(flip(&flip(&block, Axis::X), Axis::X), block);
    }

    #[test]
    fn recolour_maps_every_texel() {
        // four-colour mode, three-colour mode with black, and equal weights from an end colour outside the weights
        let blocks = [
            [0x34, 0xf2, 0x11, 0x08, 0x1b, 0xe4, 0x4e, 0x07],
            [0x11, 0x08, 0x34, 0xf2, 0x1b, 0xe4, 0x4e, 0x07],
            [0xf7, 0xbd, 0, 0, 0xff, 0xff, 0xff, 0xff],
            [0; 8],
        ];
        let swap = |c: [i32; 3]| [c[2], c[1], c[0]];
        let rest = |c: [i32; 3]| [255 - c[0] - c[1] - c[2], c[2], c[1]];
        for (i, block) in blocks.iter().enumerate() {
            let maps: &[&dyn Fn([i32; 3]) -> [i32; 3]] = if i < 2 { &[&swap] } else { &[&swap, &rest] };
            for map in maps {
                for (new, old) in decode(&recolour(block, map)).iter().zip(decode(block)) {
                    let wanted = map(old.map(|v| v as i32));
                    for k in 0..3 {
                        assert!((new[k] as i32 - wanted[k]).abs() <= 9, "{i}: {new:?} {wanted:?}");
                    }
                }
            }
        }
    }
}
