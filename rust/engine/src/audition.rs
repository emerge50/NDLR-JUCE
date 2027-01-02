//! Accord d'un pas saisi sur le clavier du Pad, tenu même à l'arrêt.

use crate::midi::MidiBuffer;
use crate::output::NoteOutput;

#[derive(Default)]
pub struct Audition {
    /// Accord demandé, pas encore joué.
    next: Option<Vec<i32>>,
    channel: i32,
    /// Notes qui sonnent.
    held: Vec<i32>,
}

impl Audition {
    /// Tient cet accord à la place du précédent ; sans note, l'arrête.
    pub fn hold(&mut self, notes: Vec<i32>) {
        self.next = Some(notes);
    }

    pub(crate) fn process(&mut self, midi: &mut MidiBuffer, out: &mut NoteOutput, channel: i32, velocity: i32) {
        let Some(notes) = self.next.take() else { return };
        for note in self.held.drain(..) {
            out.note_off(midi, self.channel, note, 0);
        }
        self.channel = channel.clamp(1, 16);
        for &note in &notes {
            out.note_on(midi, self.channel, note, velocity, 0);
        }
        self.held = notes;
    }
}
