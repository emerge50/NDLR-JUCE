//! Pad : accord tenu, relancé quand l'accord ou son articulation change.

use crate::chords::{HarmonySettings, PadSettings, pad_voicing, voice_led_pad_voicing};
use crate::midi::MidiBuffer;
use crate::output::{Block, NoteOutput};
use crate::{PPQN, division_ticks};

#[derive(Default)]
pub struct PadPlayer {
    notes: Vec<i32>,
    /// Notes déjà jouées : un strum n'en joue qu'une partie au départ.
    sounded: usize,
    channel: i32,
    next_strum_ppq: f64,
    strum_interval: f64,
    /// Derniers réglages, pour relancer l'accord quand l'un d'eux change.
    last: Option<PadSettings>,
}

impl PadPlayer {
    fn stop(&mut self, midi: &mut MidiBuffer, out: &mut NoteOutput) {
        for &note in &self.notes[..self.sounded] {
            out.note_off(midi, self.channel, note, 0);
        }
        self.notes.clear();
        self.sounded = 0;
    }

    fn sound(&mut self, midi: &mut MidiBuffer, out: &mut NoteOutput, velocity: i32, offset: i32) {
        out.note_on(midi, self.channel, self.notes[self.sounded], velocity, offset);
        self.sounded += 1;
    }

    pub fn process(
        &mut self,
        midi: &mut MidiBuffer,
        out: &mut NoteOutput,
        block: &Block,
        harmony: &HarmonySettings,
        settings: &PadSettings,
        retrigger: bool,
    ) {
        if !block.playing || !settings.enabled {
            self.stop(midi, out);
            return;
        }
        while self.sounded > 0 && self.sounded < self.notes.len() && block.contains(self.next_strum_ppq) {
            self.sound(midi, out, settings.velocity, block.offset(self.next_strum_ppq));
            self.next_strum_ppq += self.strum_interval;
        }

        let voicing = if settings.voice_leading {
            voice_led_pad_voicing(harmony, settings, &self.notes)
        } else {
            pad_voicing(harmony, settings)
        };
        // Activer Voice Leading ne relance pas l'accord s'il garde ses notes.
        let articulation = Some(PadSettings { voice_leading: false, ..*settings });
        if voicing.notes != self.notes || articulation != self.last || retrigger {
            self.stop(midi, out);
            self.notes = voicing.notes;
            self.channel = settings.midi_channel.clamp(1, 16);
            self.strum_interval = division_ticks(settings.strum_division) as f64 / PPQN as f64;
            let initial = match (settings.strum, settings.group) {
                (false, _) => self.notes.len(),
                (true, true) => 3,
                (true, false) => 1,
            };
            for _ in 0..initial.min(self.notes.len()) {
                self.sound(midi, out, settings.velocity, 0);
            }
            self.next_strum_ppq = block.start_ppq + self.strum_interval;
        }
        self.last = articulation;
    }
}
