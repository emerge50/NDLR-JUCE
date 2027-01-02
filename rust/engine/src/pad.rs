//! Pad : accord tenu, relancé quand l'accord ou son articulation change. Avec
//! Legato, seules les notes qui changent sont jouées. Un style de jeu remplace
//! l'accord tenu par un rythme.

use crate::chords::{HarmonySettings, PadSettings, pad_voicing, voice_led_pad_voicing};
use crate::midi::MidiBuffer;
use crate::output::{Block, NoteOutput};
use crate::pad_style::{HOLD, StylePlayer};
use crate::{PPQN, division_ticks};

#[derive(Default)]
pub struct PadPlayer {
    /// Accord demandé, y compris les notes que le strum n'a pas encore jouées.
    notes: Vec<i32>,
    /// Notes qui sonnent.
    held: Vec<i32>,
    /// Notes que le strum doit encore jouer, la prochaine en dernier.
    waiting: Vec<i32>,
    channel: i32,
    next_strum_ppq: f64,
    strum_interval: f64,
    /// Derniers réglages, pour relancer l'accord quand l'un d'eux change.
    last: Option<PadSettings>,
    styled: StylePlayer,
}

impl PadPlayer {
    fn stop(&mut self, midi: &mut MidiBuffer, out: &mut NoteOutput) {
        for note in self.held.drain(..) {
            out.note_off(midi, self.channel, note, 0);
        }
        self.waiting.clear();
        self.notes.clear();
    }

    fn sound_next(&mut self, midi: &mut MidiBuffer, out: &mut NoteOutput, velocity: i32, offset: i32) {
        if let Some(note) = self.waiting.pop() {
            out.note_on(midi, self.channel, note, velocity, offset);
            self.held.push(note);
        }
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
            self.styled.stop(midi, out);
            return;
        }
        let voicing = if settings.voice_leading {
            voice_led_pad_voicing(harmony, settings, &self.notes)
        } else {
            pad_voicing(harmony, settings)
        };
        if settings.style != HOLD {
            if !self.held.is_empty() || !self.waiting.is_empty() {
                self.stop(midi, out);
            }
            self.styled.process(midi, out, block, settings, &voicing.notes);
            self.notes = voicing.notes;
            return;
        }
        let resumed = self.styled.stop(midi, out);
        let channel = settings.midi_channel.clamp(1, 16);
        // Ces réglages ne relancent pas l'accord s'il garde ses notes.
        let articulation =
            Some(PadSettings { voice_leading: false, legato: false, speed: 0, dynamics: 0, ..*settings });
        let changed = resumed
            || voicing.notes != self.notes
            || if settings.legato { channel != self.channel } else { articulation != self.last || retrigger };
        self.last = articulation;
        if !changed {
            while !self.waiting.is_empty() && block.contains(self.next_strum_ppq) {
                self.sound_next(midi, out, settings.velocity, block.offset(self.next_strum_ppq));
                self.next_strum_ppq += self.strum_interval;
            }
            return;
        }

        if !settings.legato || channel != self.channel {
            self.stop(midi, out);
        }
        // Les notes de l'ancien accord absentes du nouveau s'arrêtent après l'attaque
        // des nouvelles : il n'y a pas de silence entre les deux.
        let mut leaving = std::mem::take(&mut self.held);
        self.waiting.clear();
        for &note in voicing.notes.iter().rev() {
            match leaving.iter().position(|&held| held == note) {
                Some(index) => self.held.push(leaving.remove(index)),
                None => self.waiting.push(note),
            }
        }
        self.notes = voicing.notes;
        self.channel = channel;
        self.strum_interval = division_ticks(settings.strum_division) as f64 / PPQN as f64;
        let initial = match (settings.strum, settings.group) {
            (false, _) => self.waiting.len(),
            (true, true) => 3,
            (true, false) => 1,
        };
        for _ in 0..initial {
            self.sound_next(midi, out, settings.velocity, 0);
        }
        for note in leaving {
            out.note_off(midi, self.channel, note, 0);
        }
        self.next_strum_ppq = block.start_ppq + self.strum_interval;
    }
}
