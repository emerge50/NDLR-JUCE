//! Moteur du NDLR, sans interface ni accès au matériel.
//!
//! [`NdlrEngine`] produit les notes MIDI d'un bloc à partir des réglages de
//! chaque module ; [`processor::Processor`] y ajoute les paramètres, la
//! modulation, l'entrée MIDI et la sauvegarde.

pub mod audition;
pub mod bass;
pub mod chords;
pub mod clock;
pub mod drone;
pub mod harmonic;
pub mod harmony;
pub mod lfo;
pub mod memories;
pub mod midi;
pub mod motif;
mod output;
pub mod pad;
pub mod params;
pub mod perlin;
pub mod processor;
pub mod progression;
pub mod rhythm;
pub mod sequencer;
pub mod state;
pub mod timing;
pub mod util;

use audition::Audition;
use bass::{BassPlayer, BassSettings};
use chords::{HarmonySettings, PadSettings};
use midi::{MidiBuffer, MidiMessage};
use motif::{MotifPlayer, MotifSettings};
use output::{Block, NoteOutput};
use pad::PadPlayer;
use progression::Progression;

/// Résolution interne : impulsions par noire.
pub const PPQN: i32 = 96;

pub const DIVISION_NAMES: [&str; 21] = [
    "1nd", "1n", "1nt", "2nd", "2n", "2nt", "4nd", "4n", "4nt", "8nd", "8n", "8nt", "16nd", "16n", "16nt", "32nd",
    "32n", "32nt", "64nd", "64n", "128n",
];

/// Durée d'une division rythmique, en impulsions.
pub fn division_ticks(division: i32) -> i32 {
    const TICKS: [i32; 21] = [576, 384, 256, 288, 192, 128, 144, 96, 64, 72, 48, 32, 36, 24, 16, 18, 12, 8, 9, 6, 3];
    TICKS[util::index(division, TICKS.len())]
}

/// Source du tempo et de la position.
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Transport {
    /// PLAY et TEMPO de l'application ; chaque départ repart de zéro.
    Internal { playing: bool, tempo: f64 },
    /// Position imposée, par exemple par une horloge MIDI externe.
    External { playing: bool, tempo: f64, ppq: f64 },
}

const MOTIF_SEEDS: [u32; 2] = [0x6d2b79f5, 0x1b873593];

pub struct NdlrEngine {
    sample_rate: f64,
    tempo: f64,
    running: bool,
    internal_ppq: f64,
    was_internal_playing: bool,
    position: f64,
    last_trigger: i32,
    out: NoteOutput,
    motifs: [MotifPlayer; 2],
    pad: PadPlayer,
    bass: BassPlayer,
    pub audition: Audition,
    pub progression: Progression,
}

/// Position affichée, à partir de 1.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct BarPosition {
    pub bar: i32,
    pub beat: i32,
    pub sixteenth: i32,
}

impl NdlrEngine {
    pub fn new(sample_rate: f64) -> Self {
        Self {
            sample_rate,
            tempo: 120.0,
            running: false,
            internal_ppq: 0.0,
            was_internal_playing: false,
            position: 0.0,
            last_trigger: 0,
            out: NoteOutput::default(),
            motifs: MOTIF_SEEDS.map(MotifPlayer::new),
            pad: PadPlayer::default(),
            bass: BassPlayer::default(),
            audition: Audition::default(),
            progression: Progression::default(),
        }
    }

    pub fn tempo(&self) -> f64 {
        self.tempo
    }
    pub fn is_running(&self) -> bool {
        self.running
    }
    pub fn motif(&self, motif: usize) -> &MotifPlayer {
        &self.motifs[motif]
    }
    pub fn bass(&self) -> &BassPlayer {
        &self.bass
    }
    /// Position interne au début du prochain bloc ; PLAY repart de zéro.
    pub fn next_internal_ppq(&self) -> f64 {
        if self.was_internal_playing { self.internal_ppq } else { 0.0 }
    }
    pub fn bar_position(&self) -> BarPosition {
        let ppq = self.position.max(0.0);
        let bar = (ppq / 4.0).floor();
        let beat = ((ppq - bar * 4.0 + 1.0e-9).floor()).min(3.0);
        let sixteenth = (((ppq - bar * 4.0 - beat) / 0.25 + 1.0e-9).floor()).clamp(0.0, 3.0);
        BarPosition { bar: bar as i32 + 1, beat: beat as i32 + 1, sixteenth: sixteenth as i32 + 1 }
    }

    /// Coupe toutes les notes et oublie leur état.
    pub fn panic(&mut self, midi: &mut MidiBuffer) {
        for motif in &mut self.motifs {
            motif.stop(midi, &mut self.out, 0);
        }
        for channel in 1..=16 {
            midi.add(MidiMessage::all_notes_off(channel), 0);
        }
        self.motifs = MOTIF_SEEDS.map(MotifPlayer::new);
        self.pad = PadPlayer::default();
        self.bass = BassPlayer::default();
        self.audition = Audition::default();
        self.last_trigger = 0;
        self.out = NoteOutput::default();
    }

    #[allow(clippy::too_many_arguments)]
    pub fn process(
        &mut self,
        midi: &mut MidiBuffer,
        num_samples: i32,
        transport: Transport,
        input_harmony: &HarmonySettings,
        motifs: [&MotifSettings; 2],
        bass: &BassSettings,
        pad: &PadSettings,
    ) {
        let (playing, start_ppq) = match transport {
            Transport::External { playing, tempo, ppq } => {
                self.tempo = tempo;
                self.was_internal_playing = false;
                (playing, ppq)
            }
            Transport::Internal { playing, tempo } => {
                self.tempo = tempo.clamp(20.0, 300.0);
                if playing && !self.was_internal_playing {
                    self.internal_ppq = 0.0;
                }
                let start = self.internal_ppq;
                if playing {
                    self.internal_ppq += num_samples as f64 * self.tempo / (60.0 * self.sample_rate);
                }
                self.was_internal_playing = playing;
                (playing, start)
            }
        };
        self.running = playing;
        self.position = start_ppq;
        let samples_per_quarter = self.sample_rate * 60.0 / self.tempo;
        let block = Block {
            num_samples,
            start_ppq,
            end_ppq: start_ppq + num_samples as f64 / samples_per_quarter,
            samples_per_quarter,
            playing,
        };

        // Le séquenceur harmonique peut remplacer le degré et la couleur.
        let mut harmony = *input_harmony;
        let manual_trigger = harmony.trigger_counter != self.last_trigger;
        self.last_trigger = harmony.trigger_counter;
        let mut retrigger = manual_trigger;
        self.progression.apply(&mut harmony, &mut retrigger, manual_trigger, &block, 4.0);

        for (player, settings) in self.motifs.iter_mut().zip(motifs) {
            player.process(midi, &mut self.out, &block, &harmony, settings);
        }
        self.pad.process(midi, &mut self.out, &block, &harmony, pad, retrigger);
        self.audition.process(midi, &mut self.out, num_samples, self.sample_rate, pad.midi_channel, pad.velocity);
        self.bass.process(midi, &mut self.out, &block, &harmony, bass, retrigger);
    }
}
