//! Émission des notes de tous les modules sur les mêmes canaux.

use crate::midi::{MidiBuffer, MidiMessage};

/// Compte les modules qui tiennent chaque note, pour ne la couper qu'au dernier.
pub struct NoteOutput {
    owners: [[u16; 128]; 16],
}

impl Default for NoteOutput {
    fn default() -> Self {
        Self { owners: [[0; 128]; 16] }
    }
}

impl NoteOutput {
    fn owners(&mut self, channel: i32, note: i32) -> &mut u16 {
        &mut self.owners[channel.clamp(1, 16) as usize - 1][note.clamp(0, 127) as usize]
    }
    pub fn note_on(&mut self, midi: &mut MidiBuffer, channel: i32, note: i32, velocity: i32, offset: i32) {
        let owners = self.owners(channel, note);
        let held = *owners > 0;
        *owners = (*owners + 1).min(1024);
        // Certains synthés empilent les Note On identiques et réclament autant de
        // Note Off. Une réarticulation explicite évite cette pile tout en gardant la
        // note tenue par l'autre module.
        if held {
            midi.add(MidiMessage::note_off(channel, note), offset);
        }
        midi.add(MidiMessage::note_on(channel, note, velocity.clamp(1, 127)), offset);
    }
    pub fn note_off(&mut self, midi: &mut MidiBuffer, channel: i32, note: i32, offset: i32) {
        let owners = self.owners(channel, note);
        *owners = owners.saturating_sub(1);
        if *owners == 0 {
            midi.add(MidiMessage::note_off(channel, note), offset);
        }
    }
}

/// Recul de la position, en noires, attribué aux irrégularités d'une horloge MIDI
/// externe : un top d'horloge. Un vrai retour en arrière est toujours plus grand.
pub const CLOCK_JITTER: f64 = 1.0 / 24.0;

/// Bloc traité : position et durée, en noires et en échantillons.
#[derive(Clone, Copy, Debug)]
pub struct Block {
    pub num_samples: i32,
    pub start_ppq: f64,
    pub end_ppq: f64,
    pub samples_per_quarter: f64,
    pub playing: bool,
}

impl Block {
    /// Position dans le bloc, en échantillons.
    pub fn offset(&self, ppq: f64) -> i32 {
        crate::util::round_f64((ppq - self.start_ppq) * self.samples_per_quarter)
            .clamp(0, (self.num_samples - 1).max(0))
    }
    /// Vrai si l'instant tombe avant la fin du bloc.
    pub fn contains(&self, ppq: f64) -> bool {
        ppq < self.end_ppq - 1.0e-12
    }
}
