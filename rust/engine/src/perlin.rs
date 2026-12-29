//! Bruit de Perlin qui remplit les patterns des deux motifs.

use crate::util::round_f32;

pub struct PerlinNoise {
    permutation: [i32; 512],
    seed: Option<i32>,
}

impl Default for PerlinNoise {
    fn default() -> Self {
        Self { permutation: [0; 512], seed: None }
    }
}

/// Réglages de lecture d'un pattern dans le bruit.
#[derive(Clone, Copy, Debug)]
pub struct PatternQuery {
    pub maximum: i32,
    pub x: f32,
    pub y: f32,
    pub zoom: f32,
    pub resolution: f32,
    pub spacing: f32,
    pub roughness: f32,
    pub persistence: f32,
    pub brightness: f32,
}

/// Taille d'une cellule de l'image dans l'espace de bruit.
pub fn cell_size(zoom: f32) -> f32 {
    0.03 + zoom * 0.0045
}

/// Distance entre les courbes des deux motifs, proportionnelle à l'image : 0
/// superpose les courbes, 100 place Motif 2 au bord bas, quels que soient ZOOM
/// et RES.
pub fn motif2_offset(spacing: f32, zoom: f32, resolution: f32) -> f32 {
    spacing * 0.01 * 0.45 * resolution * cell_size(zoom)
}

fn fade(t: f32) -> f32 {
    t * t * t * (t * (t * 6.0 - 15.0) + 10.0)
}
fn lerp(t: f32, a: f32, b: f32) -> f32 {
    a + t * (b - a)
}
fn grad(hash: i32, x: f32, y: f32) -> f32 {
    let h = hash & 7;
    let (u, v) = if h < 4 { (x, y) } else { (y, x) };
    (if h & 1 != 0 { -u } else { u }) + (if h & 2 != 0 { -2.0 * v } else { 2.0 * v })
}

impl PerlinNoise {
    pub fn set_seed(&mut self, seed: i32) {
        if self.seed == Some(seed) {
            return;
        }
        self.seed = Some(seed);
        let mut values: [i32; 256] = std::array::from_fn(|i| i as i32);
        let mut state = seed.wrapping_mul(7919).wrapping_add(13) as u32;
        for i in (1..256).rev() {
            state = state.wrapping_mul(1664525).wrapping_add(1013904223);
            values.swap(i, (state % (i as u32 + 1)) as usize);
        }
        self.permutation = std::array::from_fn(|i| values[i & 255]);
    }

    pub fn sample(&self, x: f32, y: f32, persistence: f32, roughness: f32) -> f32 {
        let (mut total, mut amplitude, mut frequency, mut sum) = (0.0f32, 1.0f32, 1.0f32, 0.0f32);
        for _ in 0..4 {
            total += self.noise(x * frequency, y * frequency) * amplitude;
            sum += amplitude;
            amplitude *= persistence;
            frequency *= 2.0;
        }
        (((total / sum * roughness).clamp(-1.0, 1.0) + 1.0) * 0.5).clamp(0.0, 1.0)
    }

    /// Valeur du pas `step` pour le motif 0 ou 1. La grille reste ancrée sur 16
    /// pas : raccourcir le pattern retire seulement les valeurs de droite.
    pub fn pattern_value(&self, step: i32, motif: usize, q: &PatternQuery) -> i32 {
        let step_spacing = cell_size(q.zoom) * (q.resolution / 16.0);
        let row = if motif == 0 { 0.0 } else { motif2_offset(q.spacing, q.zoom, q.resolution) };
        let value = self.sample(
            q.x * 0.005 + step as f32 * step_spacing,
            q.y * 0.005 + row,
            q.persistence,
            q.roughness,
        ) * q.brightness;
        round_f32(value * q.maximum as f32).clamp(1, q.maximum)
    }

    fn noise(&self, x: f32, y: f32) -> f32 {
        let (floor_x, floor_y) = (x.floor(), y.floor());
        let (cx, cy) = ((floor_x as i32 & 255) as usize, (floor_y as i32 & 255) as usize);
        let (xf, yf) = (x - floor_x, y - floor_y);
        let (u, v) = (fade(xf), fade(yf));
        let p = |i: usize| self.permutation[i];
        let aa = p(cx + p(cy) as usize);
        let ab = p(cx + p(cy + 1) as usize);
        let ba = p(cx + 1 + p(cy) as usize);
        let bb = p(cx + 1 + p(cy + 1) as usize);
        let a = lerp(u, grad(aa, xf, yf), grad(ba, xf - 1.0, yf));
        let b = lerp(u, grad(ab, xf, yf - 1.0), grad(bb, xf - 1.0, yf - 1.0));
        lerp(v, a, b)
    }
}
