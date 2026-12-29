//! Phases synchronisées au tempo et suites pseudo-aléatoires reproductibles.

#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Phase {
    pub phase: f64,
    pub cycle: i64,
}

pub fn phase_from_ppq(ppq: f64, period_in_quarters: f64) -> Phase {
    let cycles = ppq / period_in_quarters;
    let cycle = cycles.floor() as i64;
    Phase { phase: cycles - cycle as f64, cycle }
}

/// Phase valable pour les notes d'un bloc : si un cycle commence pendant le
/// bloc, la note jouée sur cette frontière doit déjà recevoir le nouveau cycle.
pub fn phase_for_block(start_ppq: f64, length_ppq: f64, period_in_quarters: f64) -> Phase {
    let length = if length_ppq > 1.0e-9 { length_ppq - 1.0e-9 } else { 0.0 };
    phase_from_ppq(start_ppq + length, period_in_quarters)
}

/// Un décalage d'un cycle entier équivaut à zéro (100 % = 360 degrés).
pub fn phase_with_offset(phase: f64, offset_in_cycles: f64) -> Phase {
    let shifted = phase + (offset_in_cycles - offset_in_cycles.floor());
    let cycle = shifted.floor() as i64;
    Phase { phase: shifted - cycle as f64, cycle }
}

/// Valeur de la forme Random, de 0 à 1, pour un cycle donné. Elle ne dépend que
/// du cycle et du LFO : la suite est reproductible, sans motif audible
/// (SplitMix64).
pub fn random_value(cycle: u64, lfo: u64) -> f32 {
    let mut z = cycle
        .wrapping_mul(0x9e3779b97f4a7c15)
        .wrapping_add(lfo.wrapping_add(1).wrapping_mul(0xd1b54a32d192ed03));
    z = (z ^ (z >> 30)).wrapping_mul(0xbf58476d1ce4e5b9);
    z = (z ^ (z >> 27)).wrapping_mul(0x94d049bb133111eb);
    z ^= z >> 31;
    (z >> 40) as f32 / 16777215.0
}

pub fn probability_gate(cycle: u64, lfo: u64, percent: i32) -> bool {
    match percent {
        p if p <= 0 => false,
        p if p >= 100 => true,
        // Suite distincte de celle de la forme Random du même LFO.
        p => random_value(cycle, lfo + 16) * 100.0 < p as f32,
    }
}

pub fn pattern_step(phase: f64, length: i32) -> i32 {
    let length = length.clamp(1, 16);
    (((phase - phase.floor()) * length as f64) as i32).clamp(0, length - 1)
}
