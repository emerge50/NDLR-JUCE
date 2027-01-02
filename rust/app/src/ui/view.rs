//! Copie de ce que l'interface affiche, prise en une seule fois : le verrou du
//! moteur n'est tenu que quelques microsecondes, jamais pendant le dessin.

use ndlr_engine::BarPosition;
use ndlr_engine::chords::HarmonySettings;
use ndlr_engine::harmonic;
use ndlr_engine::lfo::LfoPreview;
use ndlr_engine::memories::{BASS_SLOTS, CHORD_SLOTS, RHYTHM_SLOTS, RhythmMemory};
use ndlr_engine::params::Params;
use ndlr_engine::processor::{Processor, destination as dest, read_harmony};
use ndlr_engine::progression::HarmonicLoop;
use ndlr_engine::sequencer::{self, EMPTY_STEP, NoteSet, PREVIEW_LENGTH};

pub struct MotifView {
    pub pattern_step: i32,
    pub rhythm_step: i32,
    pub length: i32,
    pub gates: Option<[i32; 16]>,
    /// Rythme joué à la place de celui du motif quand son emplacement est modulé.
    pub modulated_rhythm: Option<RhythmMemory>,
    pub rhythm_edited: bool,
}

pub struct View {
    pub params: Params,
    modulated: [Option<i32>; dest::COUNT],
    pub motifs: [MotifView; 2],
    pub rhythm_used: Vec<bool>,
    pub bass_step: i32,
    pub bass_used: Vec<bool>,
    pub bass_edited: bool,
    pub chords_used: Vec<bool>,
    pub chords_edited: bool,
    pub lfo: LfoPreview,
    pub running: bool,
    pub position: BarPosition,
    /// Position de lecture, en noires.
    pub ppq: f64,
    pub external_clock_detected: bool,
    pub sequencer: sequencer::Settings,
    pub sequencer_step: i32,
    pub sounding_step: i32,
    pub engine_chord: i32,
    pub preview: [i32; PREVIEW_LENGTH],
    pub harmonic_loop: Option<HarmonicLoop>,
    pub loop_position: i32,
    pub chord_counter: i32,
    pub can_rate: bool,
    pub learned: usize,
}

impl View {
    pub fn read(processor: &Processor) -> Self {
        let engine = &processor.engine;
        let progression = &engine.progression;
        let motif_view = |motif: usize| {
            let player = engine.motif(motif);
            let slot = processor.modulated(motif_destination(motif, dest::motif::RHYTHM));
            MotifView {
                pattern_step: player.pattern_step(),
                rhythm_step: player.rhythm_step(),
                length: player.length(),
                gates: processor.modulated_gates(motif),
                modulated_rhythm: slot.and_then(|slot| processor.rhythm_memory(slot)).filter(|m| m.used).cloned(),
                rhythm_edited: slot.is_none() && processor.is_rhythm_edited(motif),
            }
        };
        Self {
            params: processor.params.clone(),
            modulated: std::array::from_fn(|destination| processor.modulated(destination as i32)),
            motifs: [motif_view(0), motif_view(1)],
            rhythm_used: (1..=RHYTHM_SLOTS)
                .map(|slot| processor.rhythm_memory(slot).is_some_and(|memory| memory.used))
                .collect(),
            bass_step: engine.bass().pattern_step(),
            bass_used: (1..=BASS_SLOTS).map(|slot| processor.is_bass_slot_used(slot)).collect(),
            bass_edited: processor.is_bass_pattern_edited(),
            chords_used: (1..=CHORD_SLOTS).map(|slot| processor.is_chord_slot_used(slot)).collect(),
            chords_edited: processor.is_chord_sequence_edited(),
            lfo: processor.lfo_preview(),
            running: engine.is_running(),
            position: engine.bar_position(),
            ppq: engine.position(),
            external_clock_detected: processor.external_clock_detected(),
            sequencer: processor.sequencer_settings(),
            sequencer_step: progression.step(),
            sounding_step: progression.sounding_step(),
            engine_chord: progression.engine_chord(),
            preview: progression.preview(),
            harmonic_loop: progression.harmonic_loop(),
            loop_position: progression.loop_position(),
            chord_counter: progression.output().counter,
            can_rate: progression.can_rate_transition(),
            learned: progression.memory.count(),
        }
    }

    /// Un réglage ou l'état du séquenceur a changé, ou la lecture a démarré.
    pub fn settings_differ(&self, new: &Self) -> bool {
        self.params.version() != new.params.version()
            || self.rhythm_used != new.rhythm_used
            || self.bass_used != new.bass_used
            || self.bass_edited != new.bass_edited
            || self.chords_used != new.chords_used
            || self.chords_edited != new.chords_edited
            || self.running != new.running
            || self.external_clock_detected != new.external_clock_detected
            || self.sequencer != new.sequencer
            || self.sounding_step != new.sounding_step
            || self.engine_chord != new.engine_chord
            || self.preview != new.preview
            || self.harmonic_loop != new.harmonic_loop
            || self.loop_position != new.loop_position
            || self.chord_counter != new.chord_counter
            || self.can_rate != new.can_rate
            || self.learned != new.learned
            || self.lfo.settings != new.lfo.settings
    }
    /// La modulation a changé la tonalité, la gamme, le degré ou la couleur.
    pub fn harmony_differs(&self, new: &Self) -> bool {
        let harmony = dest::KEY as usize..=dest::COLOUR as usize;
        self.modulated[harmony.clone()] != new.modulated[harmony]
    }
    /// La modulation a changé Pad, Bass, un motif ou Perlin Noise.
    pub fn parts_differ(&self, new: &Self) -> bool {
        let parts = dest::PAD_ON as usize..;
        let content = |motif: &MotifView| (motif.length, motif.gates, motif.rhythm_edited);
        self.modulated[parts.clone()] != new.modulated[parts]
            || self
                .motifs
                .iter()
                .zip(&new.motifs)
                .any(|(old, new)| content(old) != content(new) || old.modulated_rhythm != new.modulated_rhythm)
    }
    /// Pas joués par chaque partie.
    pub fn steps(&self) -> [i32; 5] {
        let [first, second] = &self.motifs;
        [first.pattern_step, first.rhythm_step, second.pattern_step, second.rhythm_step, self.bass_step]
    }

    /// Valeur entendue : modulée si un slot agit sur `destination`.
    pub fn heard(&self, destination: i32, id: &str) -> i32 {
        let value = self.modulated(destination);
        // Seule destination dont les bornes ne sont pas celles du paramètre.
        let offset = match destination {
            dest::PAD_REGISTER => 2,
            dest::DEGREE => 1,
            _ => 0,
        };
        value.map_or_else(|| self.params.int(id), |value| value + offset)
    }
    pub fn modulated(&self, destination: i32) -> Option<i32> {
        self.modulated.get(destination as usize).copied().flatten()
    }

    /// Réglages d'harmonie avec leur modulation, sans l'accord du séquenceur.
    pub fn panel_harmony(&self) -> HarmonySettings {
        let mut harmony = read_harmony(&self.params);
        harmony.root = self.heard(dest::KEY, "harmony.root");
        harmony.scale = self.heard(dest::SCALE, "harmony.scale");
        harmony.degree = self.heard(dest::DEGREE, "harmony.degree") - 1;
        if let Some(colour) = self.modulated(dest::COLOUR) {
            if self.is_chromatic() {
                harmony.chromatic_type = colour;
            } else {
                harmony.chord_type = colour;
            }
        }
        harmony
    }
    pub fn is_chromatic(&self) -> bool {
        self.params.int("harmony.colourMode") == ndlr_engine::harmony::COLOUR_MODE_CHROMATIC
    }

    /// Accord joué par un pas ou par Harmonic Engine 2 ; `EMPTY_STEP` : celui du
    /// panneau Harmony.
    pub fn playing_chord(&self) -> i32 {
        match usize::try_from(self.sounding_step) {
            Ok(step) => self.sequencer.chords.get(step).copied().unwrap_or(EMPTY_STEP),
            Err(_) => self.engine_chord,
        }
    }

    /// Notes exactes du pas joué, 0 s'il n'a pas été saisi au clavier.
    pub fn playing_notes(&self) -> NoteSet {
        usize::try_from(self.sounding_step).map_or(0, |step| self.sequencer.notes[step])
    }

    /// Accords montrés par Harmonic Engine 2 et position de l'accord en cours.
    pub fn progression(&self) -> (Vec<i32>, usize) {
        if !self.sequencer.enabled {
            return (Vec::new(), 0);
        }
        if let (Some(chords), Ok(position)) = (self.harmonic_loop, usize::try_from(self.loop_position)) {
            // Progression verrouillée : seul le repère de l'accord en cours avance.
            let count = (self.sequencer.harmonic_loop as usize).min(chords.len());
            if position < count {
                return (chords[..count].to_vec(), position);
            }
        }
        let next = self.preview[..PREVIEW_LENGTH - 1].iter().copied().filter(|&code| sequencer::is_step_chord(code));
        (std::iter::once(self.playing_chord()).chain(next).collect(), 0)
    }
    pub fn engine_is_playing(&self) -> bool {
        harmonic::is_valid_chord(self.engine_chord)
    }
}

pub fn motif_destination(motif: usize, destination: i32) -> i32 {
    [dest::MOTIF_1, dest::MOTIF_2][motif] + destination
}
