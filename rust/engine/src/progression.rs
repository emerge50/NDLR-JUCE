//! Exécution du séquenceur harmonique pendant la lecture.

use crate::chords::HarmonySettings;
use crate::harmonic::{Engine, Memory};
use crate::output::Block;
use crate::sequencer::{self, EMPTY_STEP, MAX_STEPS, PREVIEW_LENGTH, Settings};

/// Progression verrouillée (LOOP) : huit accords retenus au verrouillage, dont
/// les `harmonic_loop` premiers tournent en boucle.
pub type HarmonicLoop = [i32; PREVIEW_LENGTH];

#[derive(Default)]
pub struct Progression {
    pub settings: Settings,
    /// Degré courant avant modulation.
    pub input_degree: i32,
    /// Change à chaque degré choisi à la main (roue, preset) : le séquenceur
    /// repart alors de `input_degree`, comme pour une note MIDI.
    pub manual_changes: i32,
    pub memory: Memory,

    engine: Engine,
    loop_chords: Option<HarmonicLoop>,
    loop_rewind: bool,
    loop_version: i32,
    loop_position: usize,
    /// Mémoire, réglages et boucle du dernier aperçu calculé.
    preview_key: Option<(u32, crate::harmonic::Settings, usize)>,

    active: bool,
    was_playing: bool,
    used_harmonic_engine: bool,
    last_seed: i32,
    last_manual_changes: i32,
    last_boundary: i64,
    last_grid: f64,

    transition: Option<usize>,
    output: SequencerOutput,
    step: i32,
    preview: [i32; PREVIEW_LENGTH],
    engine_chord: i32,
    sounding_step: i32,
    loop_display: i32,
}

/// Dernier accord choisi par le séquenceur (`counter` change à chaque accord), à
/// recopier dans les paramètres.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct SequencerOutput {
    pub counter: i32,
    pub degree: i32,
}

/// Harmonic Engine 2 ne connaît que le majeur et le mineur : il suit la tierce de
/// la gamme active.
fn is_minor(harmony: &HarmonySettings) -> bool {
    let scale = harmony.active_scale();
    scale.intervals().contains(&3) && !scale.intervals().contains(&4)
}

impl Progression {
    pub fn output(&self) -> SequencerOutput {
        self.output
    }
    /// Pas courant du rythme, -1 à l'arrêt.
    pub fn step(&self) -> i32 {
        self.step
    }
    /// Prochains accords (codes de `sequencer`), `EMPTY_STEP` = aucun.
    pub fn preview(&self) -> [i32; PREVIEW_LENGTH] {
        self.preview
    }
    /// Pas du Chords Sequencer dont l'accord sonne, -1 si l'accord vient du panneau.
    pub fn sounding_step(&self) -> i32 {
        self.sounding_step
    }
    /// Accord joué par Harmonic Engine 2, -1 sinon.
    pub fn engine_chord(&self) -> i32 {
        self.engine_chord
    }
    pub fn harmonic_loop(&self) -> Option<HarmonicLoop> {
        self.loop_chords
    }
    /// Change à chaque nouveau verrouillage, pour la sauvegarde.
    pub fn loop_version(&self) -> i32 {
        self.loop_version
    }
    /// Accord en cours dans la boucle, -1 si rien n'est verrouillé.
    pub fn loop_position(&self) -> i32 {
        self.loop_display
    }
    /// Restaure la boucle d'un projet ; un accord invalide l'annule.
    pub fn restore_loop(&mut self, chords: Option<HarmonicLoop>) {
        self.loop_chords = chords.filter(|chords| chords.iter().all(|&code| crate::harmonic::is_valid_chord(code)));
        self.loop_rewind = self.loop_chords.is_some();
    }
    pub fn can_rate_transition(&self) -> bool {
        self.transition.is_some()
    }
    /// Évalue la dernière transition (`reward` -1..1), une seule fois chacune.
    /// Renvoie `false` s'il n'y a rien à évaluer.
    pub fn rate_transition(&mut self, reward: f64, rate: f64, forget: f64) -> bool {
        let Some(key) = self.transition.take() else { return false };
        if rate > 0.0 {
            self.memory.decay(forget);
            self.memory.learn(key, reward, rate);
        }
        true
    }

    /// Remplace l'accord de `harmony` par celui du séquenceur. `retrigger` devient
    /// vrai si l'accord change ; `manual_trigger` : note MIDI jouée à la main.
    pub fn apply(
        &mut self,
        harmony: &mut HarmonySettings,
        retrigger: &mut bool,
        manual_trigger: bool,
        block: &Block,
        quarters_per_bar: f64,
    ) {
        let settings = self.settings.clone();
        let playing = block.playing;
        let loop_length =
            if settings.harmonic_loop < 2 { 0 } else { (settings.harmonic_loop as usize).min(PREVIEW_LENGTH) };
        if loop_length == 0 {
            self.loop_chords = None;
        }
        self.loop_display = -1;
        if !settings.enabled {
            self.active = false;
            self.step = -1;
            self.sounding_step = -1;
            self.engine_chord = -1;
            self.transition = None;
            self.was_playing = playing;
            return;
        }

        // Un pas du rythme = grid_bars mesures (selon la signature rythmique).
        let grid = (settings.grid_bars.clamp(1, 32) as f64 * quarters_per_bar).max(1.0e-3);
        let current_boundary = (block.start_ppq / grid + 1.0e-9).floor() as i64;
        // Départ : activation, début de lecture ou nouvelle graine. Un accord joué à
        // la main (MIDI, roue) fait repartir Harmonic Engine 2 de cet accord ; en mode
        // Chords Sequencer, il sonne jusqu'au prochain pas joué.
        let rewound =
            !self.active || (playing && !self.was_playing) || settings.use_harmonic_engine != self.used_harmonic_engine;
        let started = rewound || settings.seed != self.last_seed;
        let mode = is_minor(harmony) as usize;
        let manual = manual_trigger || self.manual_changes != self.last_manual_changes;
        self.used_harmonic_engine = settings.use_harmonic_engine;
        self.last_manual_changes = self.manual_changes;
        self.last_seed = settings.seed;

        if settings.use_harmonic_engine {
            let locked = self.loop_chords.filter(|_| loop_length > 0);
            if let Some(chords) = locked {
                // Verrouillée, la progression ignore la graine, la gamme et les accords
                // joués à la main ; elle suit la tonalité et repart au début avec PLAY.
                if std::mem::take(&mut self.loop_rewind) || rewound {
                    self.loop_position = 0;
                    self.engine.play(chords[0]);
                    self.transition = None;
                    self.preview_key = None;
                }
            } else if started || manual || mode != self.engine.mode() {
                // Un changement de mode garde le degré joué, dans l'autre table.
                let degree = if started || manual { self.input_degree.clamp(0, 6) } else { self.engine.step() };
                self.engine.restart(degree, mode, sequencer::seed_state(settings.seed), &settings.harmonic);
                self.transition = None;
                self.preview_key = None;
            }
            if loop_length > 0 && locked.is_none() {
                // Verrouillage : l'accord en cours et les suivants, tels qu'affichés.
                let mut copy = self.engine.clone();
                let mut chords = [copy.chord(); PREVIEW_LENGTH];
                for chord in &mut chords[1..] {
                    *chord = copy.advance(&settings.harmonic, &self.memory);
                }
                self.loop_chords = Some(chords);
                self.loop_position = 0;
                self.loop_rewind = false;
                self.loop_version += 1;
            }
        }

        if started {
            // Le premier pas joue l'accord de départ : pas de changement à l'instant 0.
            self.last_boundary = current_boundary;
            self.active = true;
        } else if (grid - self.last_grid).abs() > 1.0e-9 {
            // La durée d'un pas a changé : les pas n'ont plus la même numérotation.
            self.last_boundary = current_boundary;
        } else if self.last_boundary as f64 * grid > block.start_ppq + 0.01 {
            // Retour en arrière : un pas pile au point de retour compte.
            self.last_boundary = (block.start_ppq / grid - 1.0e-9).ceil() as i64 - 1;
        }
        self.last_grid = grid;

        let mut changed = false;
        if !settings.use_harmonic_engine {
            // Un degré choisi à la main pour un pas fait entendre ce pas.
            if !playing || manual || rewound {
                self.sounding_step =
                    if playing && !manual_trigger { settings.manual_step.clamp(-1, MAX_STEPS as i32 - 1) } else { -1 };
            }
            // La lecture peut démarrer au milieu de la séquence, ou sur le premier pas.
            if playing && rewound {
                self.sounding_step = settings.sounding_step(self.last_boundary);
                changed = self.sounding_step >= 0;
            }
        }
        if playing {
            // Les pas qui tombent dans ce bloc s'appliquent dès son début : les notes
            // jouées sur le pas entendent déjà le nouvel accord.
            let mut boundary = self.last_boundary + 1;
            while block.contains(boundary as f64 * grid) {
                if settings.use_harmonic_engine {
                    if !settings.hold && settings.is_pulse(boundary) {
                        match self.loop_chords {
                            Some(chords) if loop_length > 0 => {
                                // Une boucle raccourcie repart à son début.
                                let next = self.loop_position + 1;
                                self.loop_position = if next < loop_length { next } else { 0 };
                                self.engine.play(chords[self.loop_position]);
                            }
                            _ => {
                                self.engine.advance(&settings.harmonic, &self.memory);
                            }
                        }
                        self.transition = self.engine.last_transition();
                        self.preview_key = None;
                        changed = true;
                    }
                } else if settings.changes_chord(boundary) {
                    self.sounding_step = settings.step_at(boundary);
                    changed = true;
                }
                self.last_boundary = boundary;
                boundary += 1;
            }
            self.step = settings.step_at(self.last_boundary);
        } else {
            self.last_boundary = current_boundary;
            self.step = -1;
        }

        if changed {
            *retrigger = true;
            self.output.degree = if settings.use_harmonic_engine {
                self.engine.step()
            } else {
                sequencer::step_degree(settings.chords[self.sounding_step as usize])
            };
            self.output.counter = self.output.counter.wrapping_add(1);
        }
        self.was_playing = playing;

        if settings.use_harmonic_engine {
            self.update_engine_preview(&settings, loop_length);
            harmony.degree = self.engine.step();
            harmony.engine_chord = self.engine.chord();
            self.engine_chord = harmony.engine_chord;
            self.loop_display = if loop_length > 0 { self.loop_position as i32 } else { -1 };
            self.sounding_step = -1;
            return;
        }

        self.transition = None;
        // Prochains accords : à l'arrêt, ceux que PLAY fera entendre.
        let first = if playing { self.last_boundary + 1 } else { 0 };
        let mut next = (first..first + settings.step_count() as i64 * PREVIEW_LENGTH as i64)
            .filter(|&boundary| settings.changes_chord(boundary))
            .map(|boundary| settings.chord_at(boundary));
        self.preview = std::array::from_fn(|_| next.next().unwrap_or(EMPTY_STEP));

        // Lu à chaque bloc : modifier le pas en cours s'entend aussitôt.
        let (code, notes) = match usize::try_from(self.sounding_step) {
            Ok(step) => (settings.chords[step], settings.notes[step]),
            Err(_) => (EMPTY_STEP, 0),
        };
        if !sequencer::is_step_chord(code) {
            self.sounding_step = -1;
        }
        harmony.apply_step(code, notes);
        self.engine_chord = harmony.engine_chord;
    }

    /// Recalculé seulement quand il peut changer.
    fn update_engine_preview(&mut self, settings: &Settings, loop_length: usize) {
        let key = (self.memory.version(), settings.harmonic, loop_length);
        if self.preview_key == Some(key) {
            return;
        }
        let mut copy = self.engine.clone();
        for (i, preview) in self.preview.iter_mut().enumerate() {
            match self.loop_chords {
                Some(chords) if loop_length > 0 => copy.play(chords[(self.loop_position + 1 + i) % loop_length]),
                _ => {
                    copy.advance(&settings.harmonic, &self.memory);
                }
            }
            *preview = copy.chord();
        }
        self.preview_key = Some(key);
    }
}
