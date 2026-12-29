//! LFO : formes, vitesse et aperçu de la sortie.

use std::f32::consts::TAU;

use crate::motif::factory_pattern_value;
use crate::params::{LFO_WAVE_NAMES, Params};
use crate::timing;

/// Durée des divisions SYNC, en noires (64 mesures à 1/16 de mesure).
pub const SYNC_QUARTERS: [f64; 11] = [256.0, 128.0, 64.0, 32.0, 16.0, 8.0, 4.0, 2.0, 1.0, 0.5, 0.25];

pub const SHAPE_SINE: i32 = 0;
pub const SHAPE_PULSE: i32 = 5;

#[derive(Clone, Debug, PartialEq)]
pub struct LfoSettings {
    pub shape: i32,
    pub rate: f32,
    pub sync: bool,
    /// Repart de zéro avec PLAY (RATE libre seulement).
    pub retrigger: bool,
    pub division: i32,
    pub probability: i32,
    pub pulse_width: i32,
    pub length: i32,
    pub phase: i32,
    pub amplitude_source: i32,
    pub amplitude: i32,
    pub cc_number: i32,
    /// 0 à 15.
    pub cc_channel: i32,
    /// Pas du pattern joué quand la forme n'est pas une onde.
    pattern: [i32; 16],
}

/// Position (cycles écoulés, partie entière comprise) et niveaux de 0 à 1.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct LfoState {
    pub position: f64,
    pub level: f32,
    pub source_level: f32,
}

impl Default for LfoState {
    fn default() -> Self {
        Self { position: 0.0, level: 0.0, source_level: 1.0 }
    }
}

impl LfoSettings {
    pub fn read(params: &Params, lfo: usize) -> Self {
        let p = format!("mod.lfo{}.", lfo + 1);
        let int = |name: &str| params.int(&format!("{p}{name}"));
        let shape = int("shape");
        let pattern = shape - LFO_WAVE_NAMES.len() as i32;
        Self {
            shape,
            rate: params.get(&format!("{p}rate")),
            sync: int("sync") != 0,
            retrigger: int("retrigger") != 0,
            division: int("division"),
            probability: int("probability"),
            pulse_width: int("pulseWidth"),
            length: int("length"),
            phase: int("phase"),
            amplitude_source: int("amplitudeSource"),
            amplitude: int("amplitude"),
            cc_number: int("amplitudeCcNumber"),
            cc_channel: int("amplitudeCcChannel"),
            pattern: match pattern {
                ..0 => [0; 16],
                0..20 => std::array::from_fn(|step| factory_pattern_value(pattern, step as i32)),
                _ => params.steps(&format!("pattern.user{}.step", pattern - 19)),
            },
        }
    }

    pub fn is_bipolar(&self) -> bool {
        self.shape == SHAPE_SINE
    }
    /// Ramène une valeur brute entre 0 et 1.
    pub fn unipolar(&self, value: f32) -> f32 {
        if self.is_bipolar() { (value + 1.0) * 0.5 } else { value }
    }
    pub fn period_in_quarters(&self) -> f64 {
        SYNC_QUARTERS[crate::util::index(self.division, SYNC_QUARTERS.len())]
    }
    pub fn period_seconds(&self, tempo: f64) -> f64 {
        if self.sync {
            self.period_in_quarters() * 60.0 / tempo.max(1.0)
        } else {
            1.0 / (self.rate as f64).max(0.001)
        }
    }

    /// Valeur brute : -1 à 1 pour Sine, 0 à 1 pour les autres formes.
    pub fn shape_value(&self, lfo: usize, phase: f64, cycle: u64) -> f32 {
        let phase32 = phase as f32;
        match self.shape {
            SHAPE_SINE => (phase32 * TAU).sin(),
            1 if phase32 < 0.5 => phase32 * 2.0,
            1 => 2.0 - phase32 * 2.0,
            2 => phase32,
            3 => 1.0 - phase32,
            4 => (phase32 < 0.5) as i32 as f32,
            SHAPE_PULSE => (phase32 < self.pulse_width as f32 / 100.0) as i32 as f32,
            6 => timing::random_value(cycle, lfo as u64),
            _ => {
                let length = self.length.clamp(1, 16);
                let maximum = self.pattern[..length as usize].iter().copied().fold(2, i32::max);
                let value = self.pattern[timing::pattern_step(phase32 as f64, length) as usize];
                (value.clamp(1, maximum) - 1) as f32 / (maximum - 1) as f32
            }
        }
    }

    /// Valeur brute avec PROBABILITY.
    pub fn gated_value(&self, lfo: usize, phase: f64, cycle: u64) -> f32 {
        if timing::probability_gate(cycle, lfo as u64, self.probability) {
            self.shape_value(lfo, phase, cycle)
        } else {
            0.0
        }
    }
}

/// Décalage de la source de modulation, entre 0 et 1 (100 % = 0).
pub(crate) fn phase_offset(percent: i32) -> f64 {
    ((percent.clamp(0, 100) % 100) as f32 / 100.0) as f64
}

/// Ce qu'il faut pour dessiner les trois LFO.
#[derive(Clone, Debug)]
pub struct LfoPreview {
    pub settings: [LfoSettings; 3],
    pub states: [LfoState; 3],
    pub tempo: f64,
    pub running: bool,
}

impl LfoPreview {
    pub fn period_seconds(&self, lfo: usize) -> f64 {
        self.settings[lfo].period_seconds(self.tempo)
    }

    /// Niveau de 0 à 1 : forme seule, ou sortie avec PROBABILITY et MOD SOURCE.
    pub fn level(&self, lfo: usize, position: f64, modulated: bool) -> f32 {
        let settings = &self.settings[lfo];
        let raw = |target: usize, at: f64| {
            let at = at.max(0.0);
            self.settings[target].gated_value(target, at - at.floor(), at.floor() as u64)
        };
        if !modulated {
            let phase = position - position.floor();
            return settings.unipolar(settings.shape_value(lfo, phase, position.max(0.0) as u64));
        }
        let value = raw(lfo, position);
        let amount = settings.amplitude.clamp(0, 100) as f32 / 100.0;
        let source = settings.amplitude_source;
        if !(1..=7).contains(&source) || source as usize == lfo + 1 || amount <= 0.0 {
            return settings.unipolar(value);
        }
        // Une source MIDI n'a pas d'avenir connu : son niveau actuel vaut partout.
        let mut source_level = self.states[lfo].source_level;
        if source <= 3 {
            let from = source as usize - 1;
            let source = &self.settings[from];
            // Comme dans le moteur, une source SYNC à l'arrêt ne module pas.
            if source.sync && !settings.sync && !self.running {
                return settings.unipolar(value);
            }
            let ratio = self.period_seconds(lfo) / self.period_seconds(from);
            let source_position = if settings.sync && source.sync {
                position * ratio
            } else {
                self.states[from].position + (position - self.states[lfo].position) * ratio
            };
            source_level = source.unipolar(raw(from, source_position + phase_offset(settings.phase)));
        }
        settings.unipolar(value * (1.0 - amount + amount * source_level.clamp(0.0, 1.0)))
    }
}
