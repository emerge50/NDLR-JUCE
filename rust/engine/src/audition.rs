//! Accord d'un pas saisi sur le clavier du Pad, joué même à l'arrêt.

use crate::midi::MidiBuffer;
use crate::output::NoteOutput;

/// Durée minimale : un clic bref reste audible.
const SHORTEST: f64 = 0.4;

#[derive(Default)]
pub struct Audition {
    /// Accord demandé, pas encore joué.
    next: Option<Vec<i32>>,
    /// Touche encore enfoncée.
    pressed: bool,
    channel: i32,
    /// Notes qui sonnent.
    held: Vec<i32>,
    /// Durée minimale restante, en échantillons.
    remaining: f64,
}

impl Audition {
    /// Remplace l'accord qui sonne ; sans note, l'arrête.
    pub fn press(&mut self, notes: Vec<i32>) {
        self.next = Some(notes);
        self.pressed = true;
    }
    pub fn release(&mut self) {
        self.pressed = false;
    }

    pub(crate) fn process(
        &mut self,
        midi: &mut MidiBuffer,
        out: &mut NoteOutput,
        num_samples: i32,
        sample_rate: f64,
        channel: i32,
        velocity: i32,
    ) {
        let next = self.next.take();
        if next.is_some() || (!self.pressed && self.remaining <= 0.0) {
            for note in self.held.drain(..) {
                out.note_off(midi, self.channel, note, 0);
            }
        }
        if let Some(notes) = next {
            self.channel = channel.clamp(1, 16);
            for &note in &notes {
                out.note_on(midi, self.channel, note, velocity, 0);
            }
            self.held = notes;
            self.remaining = SHORTEST * sample_rate;
        }
        self.remaining -= num_samples as f64;
    }
}
