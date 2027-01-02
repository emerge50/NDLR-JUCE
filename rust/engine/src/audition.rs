//! Note jouée à la main sur le clavier du Pad, même à l'arrêt.

use crate::midi::MidiBuffer;
use crate::output::NoteOutput;

/// Durée minimale : un clic bref reste audible.
const SHORTEST: f64 = 0.4;

#[derive(Default)]
pub struct Audition {
    /// Note demandée, pas encore jouée.
    next: Option<i32>,
    /// Touche encore enfoncée.
    pressed: bool,
    /// Canal et note qui sonnent.
    held: Option<(i32, i32)>,
    /// Durée minimale restante, en échantillons.
    remaining: f64,
}

impl Audition {
    pub fn press(&mut self, note: i32) {
        self.next = Some(note);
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
            if let Some((channel, note)) = self.held.take() {
                out.note_off(midi, channel, note, 0);
            }
        }
        if let Some(note) = next {
            let channel = channel.clamp(1, 16);
            out.note_on(midi, channel, note, velocity, 0);
            self.held = Some((channel, note));
            self.remaining = SHORTEST * sample_rate;
        }
        self.remaining -= num_samples as f64;
    }
}
