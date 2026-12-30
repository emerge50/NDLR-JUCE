//! Motifs : pattern, rythme, accents, ratchets et liaisons.

use crate::chords::HarmonySettings;
use crate::midi::MidiBuffer;
use crate::output::{Block, CLOCK_JITTER, NoteOutput};
use crate::rhythm;
use crate::util::{index, round_f32};
use crate::{PPQN, division_ticks};

#[derive(Clone, Debug, PartialEq)]
pub struct MotifSettings {
    pub enabled: bool,
    pub division: i32,
    pub length: i32,
    pub variation: i32,
    pub velocity: i32,
    pub midi_channel: i32,
    pub pattern: i32,
    pub pattern_amplitude: i32,
    /// 0 Chord, 1 Scale, 2 Chromatic.
    pub pattern_type: i32,
    pub position: i32,
    pub rhythm_length: i32,
    /// 0 REST, 1 NOTE, 2 TIE.
    pub rhythm_state: [i32; 32],
    pub rhythm_velocity: [i32; 32],
    pub rhythm_ratchet: [i32; 32],
    pub ratchet_velocity_mode: i32,
    /// 0 manuel, 1 euclidien.
    pub rhythm_mode: i32,
    pub euclidean_pulses: i32,
    pub rotation: i32,
    pub custom_pattern: bool,
    pub custom_pattern_source: i32,
    pub pattern_steps: [i32; 16],
    pub pattern_gates: [i32; 16],
    pub humanize: i32,
    pub accent: i32,
}

impl Default for MotifSettings {
    fn default() -> Self {
        Self {
            enabled: true,
            division: 7,
            length: 16,
            variation: 0,
            velocity: 100,
            midi_channel: 1,
            pattern: 0,
            pattern_amplitude: 50,
            pattern_type: 0,
            position: 1,
            rhythm_length: 8,
            rhythm_state: [0; 32],
            rhythm_velocity: [0; 32],
            rhythm_ratchet: [0; 32],
            ratchet_velocity_mode: 0,
            rhythm_mode: 0,
            euclidean_pulses: 4,
            rotation: 0,
            custom_pattern: false,
            custom_pattern_source: 0,
            pattern_steps: [0; 16],
            pattern_gates: [102; 16],
            humanize: 0,
            accent: 1,
        }
    }
}

/// Valeur maximale d'un pas selon le type de pattern.
pub const PATTERN_MAXIMA: [i32; 3] = [20, 40, 60];

const PATTERNS: [[i32; 16]; 20] = [
    [0, 1, 2, 3, 4, 5, 6, 7, 6, 5, 4, 3, 2, 1, 0, 1],
    [0, 2, 4, 1, 3, 5, 2, 4, 6, 3, 5, 7, 4, 6, 5, 3],
    [0, 2, 0, 3, 0, 4, 0, 5, 0, 4, 0, 3, 0, 2, 0, 1],
    [0, 2, 1, 3, 2, 4, 3, 5, 4, 6, 5, 7, 6, 5, 4, 3],
    [0, 4, 1, 4, 2, 4, 3, 4, 2, 4, 1, 4, 0, 4, 1, 2],
    [0, 1, 2, 0, 1, 2, 3, 1, 2, 3, 4, 2, 3, 4, 5, 3],
    [0, 2, 4, 6, 1, 3, 5, 7, 0, 2, 4, 6, 1, 3, 5, 4],
    [0, 2, 1, 2, 0, 2, 1, 2, 0, 3, 1, 3, 0, 3, 1, 3],
    [0, 1, 3, 0, 1, 3, 5, 0, 1, 3, 5, 7, 3, 5, 7, 5],
    [0, 3, 5, 3, 0, 4, 6, 4, 0, 3, 5, 3, 1, 4, 6, 4],
    [0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 4, 3, 2, 1],
    [0, 7, 1, 6, 2, 5, 3, 4, 3, 5, 2, 6, 1, 7, 0, 4],
    [0, 1, 0, 0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 0, 1, 2],
    [0, 1, 2, 4, 0, 1, 3, 4, 0, 2, 3, 4, 0, 1, 2, 3],
    [0, 2, 4, 7, 0, 2, 4, 7, 0, 2, 5, 7, 0, 3, 5, 7],
    [0, 4, 2, 6, 1, 5, 3, 7, 0, 4, 2, 6, 1, 5, 3, 5],
    [0, 1, 3, 2, 4, 3, 5, 4, 6, 5, 7, 6, 8, 7, 6, 5],
    [0, 1, 0, 2, 1, 3, 2, 4, 3, 5, 4, 6, 5, 7, 6, 4],
    [0, 3, 1, 4, 2, 5, 3, 6, 4, 7, 5, 4, 3, 5, 2, 4],
    [0, 2, 5, 3, 0, 4, 6, 2, 0, 3, 5, 7, 2, 4, 6, 0],
];

/// Valeur (1 et plus) d'un pas d'un pattern d'usine.
pub fn factory_pattern_value(pattern: i32, step: i32) -> i32 {
    PATTERNS[index(pattern, 20)][index(step, 16)] + 1
}

/// 50 % conserve la forme d'origine. Les deux extrémités poussent tous les pas
/// vers le minimum ou le maximum du type de pattern actif.
pub fn apply_amplitude(value: i32, amplitude: i32, maximum: i32) -> i32 {
    let maximum = maximum.max(1);
    let offset = round_f32((amplitude.clamp(0, 100) - 50) as f32 / 50.0 * (maximum - 1) as f32);
    (value + offset).clamp(1, maximum)
}

/// Pas du pattern à jouer pour la `count`-ième note.
fn varied_step(count: i64, length: i32, variation: i32) -> i32 {
    let forward = (count % length as i64) as i32;
    match variation {
        1 => length - 1 - forward,
        // Ping-pong
        2 => {
            let period = (length * 2 - 2).max(1);
            let position = (count % period as i64) as i32;
            if position < length { position } else { period - position }
        }
        // Ping-pong qui rejoue les extrémités
        3 => {
            let period = length * 2;
            let position = (count % period as i64) as i32;
            if position < length { position } else { period - 1 - position }
        }
        // Pas impairs, puis pairs
        4 => {
            let odd = length / 2;
            if forward < odd { forward * 2 + 1 } else { (forward - odd) * 2 }
        }
        // Ordre aléatoire reproductible
        5 => {
            let mut value = count as u32;
            value ^= value >> 16;
            value = value.wrapping_mul(0x7feb352d);
            value ^= value >> 15;
            value = value.wrapping_mul(0x846ca68b);
            value ^= value >> 16;
            (value % length as u32) as i32
        }
        _ => forward,
    }
}

#[derive(Clone, Copy, Debug)]
struct Note {
    channel: i32,
    note: i32,
}

/// Sous-frappes restantes du pas en cours.
#[derive(Clone, Copy, Debug)]
struct Ratchet {
    target: Note,
    velocity: i32,
    gate: i32,
    total: i32,
    hit: i32,
    next_ppq: f64,
    interval: f64,
    tie_after: bool,
}

pub struct MotifPlayer {
    active: Option<Note>,
    scheduled_off: Option<(f64, Note)>,
    ratchet: Option<Ratchet>,
    note_counter: i64,
    /// Position du dernier pas joué.
    last_boundary_ppq: Option<f64>,
    last_lengths: Option<(i32, i32)>,
    random: u32,
    pattern_step: i32,
    rhythm_step: i32,
    length: i32,
}

impl MotifPlayer {
    pub fn new(humanize_seed: u32) -> Self {
        Self {
            active: None,
            scheduled_off: None,
            ratchet: None,
            note_counter: 0,
            last_boundary_ppq: None,
            last_lengths: None,
            random: humanize_seed.max(1),
            pattern_step: -1,
            rhythm_step: -1,
            length: 8,
        }
    }
    /// Dernier pas joué, -1 à l'arrêt.
    pub fn pattern_step(&self) -> i32 {
        self.pattern_step
    }
    pub fn rhythm_step(&self) -> i32 {
        self.rhythm_step
    }
    pub fn length(&self) -> i32 {
        self.length
    }

    pub fn stop(&mut self, midi: &mut MidiBuffer, out: &mut NoteOutput, offset: i32) {
        if let Some(active) = self.active.take() {
            out.note_off(midi, active.channel, active.note, offset);
        }
    }

    pub fn process(
        &mut self,
        midi: &mut MidiBuffer,
        out: &mut NoteOutput,
        block: &Block,
        harmony: &HarmonySettings,
        settings: &MotifSettings,
    ) {
        let length = settings.length.clamp(1, 16);
        let rhythm_length = settings.rhythm_length.clamp(4, 32);
        self.length = length;
        let lengths = Some((length, rhythm_length));
        let lengths_changed = self.last_lengths.is_some() && self.last_lengths != lengths;
        self.last_lengths = lengths;

        if !block.playing || !settings.enabled {
            self.stop(midi, out, 0);
            self.pattern_step = -1;
            self.rhythm_step = -1;
            self.note_counter = 0;
            self.last_boundary_ppq = None;
            self.ratchet = None;
            self.scheduled_off = None;
            return;
        }

        // Le pattern et le rythme gardent des longueurs indépendantes, mais changer
        // l'une d'elles les remet en phase au prochain pas joué.
        if lengths_changed {
            self.note_counter = 0;
            self.pattern_step = -1;
        }

        let ticks = division_ticks(settings.division);
        let step_ppq = ticks as f64 / PPQN as f64;
        let absolute_tick = (block.start_ppq * PPQN as f64 + 1.0e-9).floor() as i64;
        // Une valeur positive tourne la roue dans le sens horaire.
        let rotation = (-settings.rotation.clamp(1 - rhythm_length, rhythm_length - 1)).rem_euclid(rhythm_length);
        let euclidean = rhythm::euclidean(rhythm_length, settings.euclidean_pulses.clamp(1, rhythm_length), rotation);
        // Pas de la roue lu à cette position, et son état.
        let read = |step: i32| {
            if settings.rhythm_mode == 1 {
                (step as usize, euclidean[step as usize])
            } else {
                let source = ((step + rotation) % rhythm_length) as usize;
                (source, settings.rhythm_state[source])
            }
        };
        self.rhythm_step = (absolute_tick / ticks as i64).rem_euclid(rhythm_length as i64) as i32;

        let mut boundary = (block.start_ppq / step_ppq - 1.0e-9).ceil() as i64;
        // Quand un pas tombe pile sur la frontière entre deux blocs, un arrondi peut
        // le faire réapparaître au début du bloc suivant. Il a déjà été joué : on le
        // saute, comme après un léger recul d'une horloge externe. Seul un vrai retour
        // en arrière du transport relance le motif.
        if let Some(last) = self.last_boundary_ppq {
            if block.start_ppq < last - CLOCK_JITTER {
                self.note_counter = 0;
            } else {
                while boundary as f64 * step_ppq <= last + 1.0e-9 {
                    boundary += 1;
                }
            }
        }

        if let Some((ppq, note)) = self.scheduled_off.filter(|(ppq, _)| block.contains(*ppq)) {
            out.note_off(midi, note.channel, note.note, block.offset(ppq));
            self.scheduled_off = None;
            self.active = None;
        }
        // Termine d'abord les sous-frappes commencées dans le bloc précédent.
        self.play_ratchets(midi, out, block, settings.ratchet_velocity_mode);

        loop {
            let boundary_ppq = boundary as f64 * step_ppq;
            if !block.contains(boundary_ppq) {
                break;
            }
            let offset = block.offset(boundary_ppq);
            self.last_boundary_ppq = Some(boundary_ppq);
            let rhythm_step = boundary.rem_euclid(rhythm_length as i64) as i32;
            self.rhythm_step = rhythm_step;
            boundary += 1;

            let (source, state) = read(rhythm_step);
            match state {
                // REST coupe la note et n'avance pas le pattern.
                0 => {
                    self.stop(midi, out, offset);
                    continue;
                }
                // TIE prolonge la note et n'avance pas le pattern.
                2 => continue,
                _ => {}
            }

            let step = varied_step(self.note_counter, length, settings.variation);
            self.note_counter += 1;
            let target = Note {
                channel: settings.midi_channel.clamp(1, 16),
                note: harmony.midi_note(settings.pattern_type, settings.position, settings.pattern_value(step)),
            };
            let velocity = self.velocity(settings, rhythm_step, settings.rhythm_velocity[source]);
            let gate = settings.pattern_gates[step as usize].clamp(5, 127);
            let total = settings.rhythm_ratchet[source].clamp(1, 4);
            let tie_after = read((rhythm_step + 1) % rhythm_length).1 == 2;
            let interval = step_ppq / total as f64;
            let first_velocity =
                if settings.ratchet_velocity_mode == 1 && total > 1 { (velocity / total).max(1) } else { velocity };

            self.scheduled_off = None;
            self.stop(midi, out, offset);
            out.note_on(midi, target.channel, target.note, first_velocity, offset);
            self.active = Some(target);
            self.pattern_step = step;
            if !(tie_after && total == 1) {
                self.schedule_off(midi, out, block, boundary_ppq + interval * gate as f64 / 127.0, target);
            }
            self.ratchet = (total > 1).then_some(Ratchet {
                target,
                velocity,
                gate,
                total,
                hit: 1,
                next_ppq: boundary_ppq + interval,
                interval,
                tie_after,
            });
            self.play_ratchets(midi, out, block, settings.ratchet_velocity_mode);
        }
    }

    fn schedule_off(&mut self, midi: &mut MidiBuffer, out: &mut NoteOutput, block: &Block, ppq: f64, note: Note) {
        if block.contains(ppq) {
            out.note_off(midi, note.channel, note.note, block.offset(ppq));
            self.active = None;
        } else {
            self.scheduled_off = Some((ppq, note));
        }
    }

    fn play_ratchets(&mut self, midi: &mut MidiBuffer, out: &mut NoteOutput, block: &Block, velocity_mode: i32) {
        while let Some(ratchet) = self.ratchet.filter(|ratchet| block.contains(ratchet.next_ppq)) {
            if ratchet.next_ppq >= block.start_ppq - 1.0e-12 {
                let offset = block.offset(ratchet.next_ppq);
                self.scheduled_off = None;
                self.stop(midi, out, offset);
                let velocity = match velocity_mode {
                    1 => (ratchet.velocity * (ratchet.hit + 1) / ratchet.total).max(1),
                    2 => (ratchet.velocity * (ratchet.total - ratchet.hit) / ratchet.total).max(1),
                    _ => ratchet.velocity,
                };
                let target = ratchet.target;
                out.note_on(midi, target.channel, target.note, velocity, offset);
                self.active = Some(target);
                if !(ratchet.tie_after && ratchet.hit == ratchet.total - 1) {
                    let off = ratchet.next_ppq + ratchet.interval * ratchet.gate as f64 / 127.0;
                    self.schedule_off(midi, out, block, off, target);
                }
            }
            self.ratchet = (ratchet.hit + 1 < ratchet.total).then_some(Ratchet {
                hit: ratchet.hit + 1,
                next_ppq: ratchet.next_ppq + ratchet.interval,
                ..ratchet
            });
        }
    }

    fn velocity(&mut self, settings: &MotifSettings, rhythm_step: i32, step_velocity: i32) -> i32 {
        const ACCENTS: [&[i32]; 7] = [
            &[1, 0],
            &[1, 0, 0, 0],
            &[1, 0, 1, 0, 0, 0],
            &[1, 0, 0],
            &[1, 1, 0, 0],
            &[1, 0, 0, 1, 0, 0],
            &[1, 0, 1, 0, 1, 0, 0, 0],
        ];
        let mut velocity = round_f32((step_velocity.clamp(1, 127) * settings.velocity) as f32 / 127.0);
        if settings.accent == 3 {
            velocity = settings.velocity;
        } else if settings.accent >= 4 {
            let accents = ACCENTS[index(settings.accent - 4, 7)];
            velocity = if accents[rhythm_step as usize % accents.len()] != 0 {
                settings.velocity
            } else {
                round_f32(settings.velocity as f32 * 0.55)
            };
        }
        // L'accent 2 est le rythme humanisé : l'accent 1 (vélocité brute du rythme) et
        // les modes fixes restent ainsi distincts.
        if settings.accent == 2 && settings.humanize > 0 {
            self.random ^= self.random << 13;
            self.random ^= self.random >> 17;
            self.random ^= self.random << 5;
            let range = round_f32((velocity * settings.humanize) as f32 / 10.0).max(1);
            velocity += (self.random % (range * 2 + 1) as u32) as i32 - range;
        }
        velocity.clamp(1, 127)
    }
}

impl MotifSettings {
    /// Le pattern lu est celui du motif, et non celui d'usine.
    pub fn uses_stored_pattern(&self) -> bool {
        self.pattern >= 20 || (self.custom_pattern && self.pattern == self.custom_pattern_source)
    }
    /// Valeur jouée à ce pas, amplitude comprise.
    pub fn pattern_value(&self, step: i32) -> i32 {
        let value = if self.uses_stored_pattern() {
            self.pattern_steps[step as usize].max(1)
        } else {
            factory_pattern_value(self.pattern, step)
        };
        apply_amplitude(value, self.pattern_amplitude, PATTERN_MAXIMA[index(self.pattern_type, 3)])
    }
}
