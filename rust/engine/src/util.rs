//! Petites fonctions numériques aux mêmes arrondis que la version JUCE.

/// `juce::roundToInt` : arrondi au plus proche, l'égalité va au pair.
pub fn round_f32(value: f32) -> i32 {
    value.round_ties_even() as i32
}

pub fn round_f64(value: f64) -> i32 {
    value.round_ties_even() as i32
}

/// Indice de tableau borné : `value` ramenée dans `0..len`.
pub fn index(value: i32, len: usize) -> usize {
    value.clamp(0, len as i32 - 1) as usize
}
