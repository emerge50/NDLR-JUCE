//! Application complète, sans interface : paramètres, entrée MIDI, modulation,
//! moteur, horloge et état enregistré.

use crate::bass::{self, BassSettings};
use crate::chords::{HarmonySettings, PadSettings};
use crate::clock::{MidiClockTransport, OutputState};
use crate::harmony::{
    CHROMATIC_CHORDS, COLOUR_MODE_CHROMATIC, COLOUR_NAMES, PAD_INVERSION_NAMES, PAD_VOICING_NAMES, SCALES,
};
use crate::lfo::{self, LfoPreview, LfoSettings, LfoState};
use crate::memories::{self, RhythmMemory};
use crate::midi::{MidiBuffer, MidiMessage};
use crate::motif::{MotifSettings, PATTERN_MAXIMA};
use crate::output::CLOCK_JITTER;
use crate::pad_style;
use crate::params::Params;
use crate::perlin::{PatternQuery, PerlinNoise};
use crate::progression::HarmonicLoop;
use crate::sequencer::{self, EMPTY_STEP, MAX_STEPS, NoteSet, PAGE_STEPS};
use crate::state::{self, Tree};
use crate::util::{index, round_f32};
use crate::{NdlrEngine, Transport, timing};

/// Destinations de modulation (`mod.slotN.destination`).
pub mod destination {
    pub const KEY: i32 = 1;
    pub const SCALE: i32 = 2;
    pub const DEGREE: i32 = 3;
    pub const COLOUR: i32 = 4;
    pub const PAD_ON: i32 = 5;
    pub const PAD_REGISTER: i32 = 6;
    pub const PAD_INVERSION: i32 = 7;
    pub const PAD_VOICING: i32 = 8;
    pub const PAD_STRUM: i32 = 9;
    pub const PAD_VELOCITY: i32 = 10;
    pub const BASS_ON: i32 = 11;
    pub const BASS_POSITION: i32 = 12;
    pub const BASS_TYPE: i32 = 13;
    pub const BASS_LENGTH: i32 = 14;
    pub const BASS_VELOCITY: i32 = 15;
    /// Première destination de chaque motif, à ajouter à celles de `motif`.
    pub const MOTIF_1: i32 = 16;
    pub const MOTIF_2: i32 = 27;
    pub mod motif {
        pub const ON: i32 = 0;
        pub const POSITION: i32 = 1;
        pub const PATTERN: i32 = 2;
        pub const PITCH: i32 = 3;
        pub const LENGTH: i32 = 4;
        pub const VARIATION: i32 = 5;
        pub const DIVISION: i32 = 6;
        pub const VELOCITY: i32 = 7;
        pub const GATE: i32 = 8;
        pub const ACCENT: i32 = 9;
        pub const RHYTHM: i32 = 10;
    }
    pub const PERLIN_ZOOM: i32 = 38;
    pub const PERLIN_ROUGHNESS: i32 = 39;
    pub const PERLIN_SEED: i32 = 40;
    pub const PERLIN_BRIGHTNESS: i32 = 41;
    pub const PERLIN_SPACING: i32 = 42;
    pub const PERLIN_PERSISTENCE: i32 = 43;
    pub const PERLIN_RESOLUTION: i32 = 44;
    pub const PERLIN_X: i32 = 45;
    pub const PERLIN_Y: i32 = 46;
    pub const MIDI_CC: i32 = 47;
    /// Propre à la version Rust, donc après celles de la version JUCE.
    pub const PAD_STYLE: i32 = 48;
    pub const COUNT: usize = 49;
}
use destination as dest;

/// Sources de modulation après les trois LFO.
const SOURCE_VELOCITY: i32 = 4;
const SOURCE_PITCH_BEND: i32 = 5;
const SOURCE_CC: i32 = 6;

const MEMORY_PROPERTY: &str = "harmonicEngineMemory";
const LOOP_PROPERTY: &str = "harmonicEngineLoop";
/// La version JUCE exige exactement 16 accords ici : les suivants sont à part.
const STEPS_PROPERTY: &str = "harmonyStepChords";
const NEXT_STEPS_PROPERTY: &str = "harmonyStepChordsNext";
const NOTES_PROPERTY: &str = "harmonyStepNotes";

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct PerlinSettings {
    pub enabled: bool,
    pub motifs: [bool; 2],
    pub x: i32,
    pub y: i32,
    pub zoom: i32,
    pub spacing: i32,
    pub roughness: i32,
    pub persistence: i32,
    pub seed: i32,
    pub resolution: i32,
    pub brightness: i32,
}

impl PerlinSettings {
    pub fn read(params: &Params) -> Self {
        let int = |name: &str| params.int(&format!("perlin.{name}"));
        Self {
            enabled: int("on") != 0,
            motifs: [int("m1") != 0, int("m2") != 0],
            x: int("x"),
            y: int("y"),
            zoom: int("zoom"),
            spacing: int("spacing"),
            roughness: int("roughness"),
            persistence: int("persistence"),
            seed: int("seed"),
            resolution: int("resolution"),
            brightness: int("brightness"),
        }
    }

    pub fn query(&self, pattern_type: i32) -> PatternQuery {
        PatternQuery {
            maximum: PATTERN_MAXIMA[index(pattern_type, 3)],
            x: self.x as f32,
            y: self.y as f32,
            zoom: self.zoom as f32,
            resolution: self.resolution as f32,
            spacing: self.spacing as f32,
            roughness: 1.0 + self.roughness as f32 * 0.035,
            persistence: 0.2 + self.persistence as f32 * 0.0055,
            brightness: self.brightness as f32 / 100.0,
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq)]
struct ModSlot {
    on: bool,
    source: i32,
    destination: i32,
    cc_number: i32,
    /// 0 à 15.
    cc_channel: i32,
    amount: i32,
    low: i32,
    high: i32,
}

/// Réglages lus dans les paramètres, avant modulation.
#[derive(Clone)]
struct Settings {
    playing: bool,
    tempo: f64,
    external_clock: bool,
    clock_out: bool,
    harmony: HarmonySettings,
    sequencer: sequencer::Settings,
    motifs: [MotifSettings; 2],
    rhythm_slots: [i32; 2],
    bass: BassSettings,
    pad: PadSettings,
    perlin: PerlinSettings,
    lfos: [LfoSettings; 3],
    slots: [ModSlot; 8],
}

pub fn read_motif(params: &Params, motif: usize) -> MotifSettings {
    let p = format!("motif{}.", motif + 1);
    let int = |name: &str| params.int(&format!("{p}{name}"));
    let pattern = int("pattern");
    let custom_pattern = int("customPattern") != 0;
    let custom_pattern_source = int("customPatternSource") - 1;
    let edited = custom_pattern && pattern == custom_pattern_source;
    let user = format!("pattern.user{}.", (pattern - 19).clamp(1, 20));
    MotifSettings {
        enabled: int("on") != 0,
        division: int("division"),
        length: int("length"),
        variation: int("variation"),
        velocity: int("velocity"),
        midi_channel: int("channel"),
        pattern,
        pattern_type: int("patternType"),
        position: int("position"),
        rhythm_length: int("rhythmLength"),
        rhythm_state: params.steps(&format!("{p}rhythmState")),
        rhythm_velocity: params.steps(&format!("{p}rhythmVelocity")),
        rhythm_ratchet: params.steps(&format!("{p}rhythmRatchet")),
        ratchet_velocity_mode: int("ratchetVelocityMode"),
        rhythm_mode: int("rhythmMode"),
        euclidean_pulses: int("euclideanPulses"),
        rotation: int("rotation"),
        custom_pattern,
        custom_pattern_source,
        pattern_steps: params.steps(&if pattern >= 20 && !edited {
            format!("{user}step")
        } else {
            format!("{p}patternStep")
        }),
        // Les durées des patterns d'usine appartiennent au motif : elles ne
        // changent pas quand on passe d'un pattern à l'autre.
        pattern_gates: params.steps(&if pattern < 20 {
            format!("{p}patternGate")
        } else if edited {
            format!("{p}userGate")
        } else {
            format!("{user}gate")
        }),
        humanize: int("humanize"),
        accent: int("accent"),
        ..MotifSettings::default()
    }
}

pub fn read_bass(params: &Params) -> BassSettings {
    BassSettings {
        enabled: params.on("drone.on"),
        position: params.int("drone.position"),
        kind: params.int("drone.type"),
        source: params.int("drone.source"),
        division: params.int("drone.division"),
        pattern_length: params.int("drone.patternLength"),
        velocity: params.int("drone.velocity"),
        midi_channel: params.int("drone.channel"),
        pattern_state: params.steps("drone.patternState"),
        pattern_velocity: params.steps("drone.patternVelocity"),
        pattern_gate: params.steps("drone.patternGate"),
        pattern_extension: params.steps("drone.patternExtension"),
        pattern_modifier: params.steps("drone.patternModifier"),
    }
}

pub fn read_pad(params: &Params) -> PadSettings {
    PadSettings {
        enabled: params.on("pad.on"),
        voicing: params.int("pad.voicing"),
        inversion: params.int("pad.inversionMode"),
        register_octaves: params.int("pad.register") - 2,
        velocity: params.int("pad.velocity"),
        midi_channel: params.int("pad.channel"),
        strum: params.on("pad.strum"),
        strum_division: params.int("pad.strumDivision"),
        group: params.on("pad.group"),
        voice_leading: params.on("pad.voiceLeading"),
        legato: params.on("pad.legato"),
        style: params.int("pad.style"),
        speed: params.int("pad.speed"),
    }
}

/// Accord réglé dans le panneau, sans séquenceur ni modulation.
pub fn read_harmony(params: &Params) -> HarmonySettings {
    HarmonySettings {
        root: params.int("harmony.root"),
        scale: params.int("harmony.scale"),
        degree: params.int("harmony.degree") - 1,
        chord_type: params.int("harmony.type"),
        colour_mode: params.int("harmony.colourMode"),
        chromatic_type: params.int("harmony.chromaticType"),
        play_eleventh: params.on("harmony.eleventh"),
        ..HarmonySettings::default()
    }
}

/// Réglages du séquenceur harmonique ; les accords et le pas choisi à la main
/// ne sont pas des paramètres.
fn read_sequencer(params: &Params) -> sequencer::Settings {
    let seq = |name: &str| params.int(&format!("harmonySeq.{name}"));
    let engine = |name: &str| params.int(&format!("harmonicEngine.{name}"));
    let locked = engine("loop");
    sequencer::Settings {
        enabled: seq("on") != 0,
        hold: seq("hold") != 0,
        grid_bars: seq("bars"),
        steps: seq("steps"),
        pulses: seq("pulses"),
        rotation: seq("rotation"),
        seed: seq("seed"),
        use_harmonic_engine: seq("algorithm") != 0,
        harmonic: crate::harmonic::Settings {
            tension: engine("tension"),
            chromaticism: engine("chroma"),
            complexity: engine("complexity"),
            predictability: engine("predict"),
            voice_leading: engine("voiceLeading"),
            adaptation: engine("adapt"),
            diversity: engine("diversity"),
            influence: engine("influence"),
            phrase: engine("phrase"),
        },
        harmonic_loop: if locked > 0 { locked + 1 } else { 0 },
        ..sequencer::Settings::default()
    }
}

impl Settings {
    fn read(params: &Params) -> Self {
        Self {
            playing: params.on("transport.play"),
            tempo: params.get("transport.tempo") as f64,
            external_clock: params.on("transport.clockSource"),
            clock_out: params.on("transport.clockOut"),
            harmony: read_harmony(params),
            sequencer: read_sequencer(params),
            motifs: [0, 1].map(|motif| read_motif(params, motif)),
            rhythm_slots: [1, 2].map(|motif| params.int(&format!("motif{motif}.rhythmSlot"))),
            bass: read_bass(params),
            pad: read_pad(params),
            perlin: PerlinSettings::read(params),
            lfos: [0, 1, 2].map(|lfo| LfoSettings::read(params, lfo)),
            slots: std::array::from_fn(|slot| {
                let int = |name: &str| params.int(&format!("mod.slot{}.{name}", slot + 1));
                ModSlot {
                    on: int("on") != 0,
                    source: int("source"),
                    destination: int("destination"),
                    cc_number: int("ccNumber"),
                    cc_channel: int("ccChannel"),
                    amount: int("amount"),
                    low: int("low").min(int("high")),
                    high: int("low").max(int("high")),
                }
            }),
        }
    }
}

/// Dernières valeurs reçues sur l'entrée MIDI, sources de modulation.
struct MidiInputValues {
    cc: [[i32; 128]; 16],
    pitch_bend: [i32; 16],
    aftertouch: [i32; 16],
    velocity: i32,
}

impl MidiInputValues {
    /// Niveau de 0 à 1 d'une source autre qu'un LFO.
    fn level(&self, source: i32, cc_channel: i32, cc_number: i32) -> f32 {
        let channel = index(cc_channel, 16);
        match source {
            SOURCE_VELOCITY => self.velocity as f32 / 127.0,
            SOURCE_PITCH_BEND => self.pitch_bend[channel] as f32 / 16383.0,
            SOURCE_CC => self.cc[channel][index(cc_number, 128)] as f32 / 127.0,
            _ => self.aftertouch[channel] as f32 / 127.0,
        }
    }
}

/// Un slot de modulation appliqué à une valeur.
struct Modulator<'a> {
    level: f32,
    slot: &'a ModSlot,
    shown: Option<&'a mut Option<i32>>,
}

impl Modulator<'_> {
    fn apply(&mut self, base: i32, low: i32, high: i32) -> i32 {
        let range = (high - low) as f32;
        let percent = self.slot.low as f32 + (self.slot.high - self.slot.low) as f32 * self.level;
        let target = low as f32 + range * percent / 100.0;
        let value = round_f32(base as f32 + self.slot.amount as f32 * (target - base as f32) / 100.0).clamp(low, high);
        if let Some(shown) = &mut self.shown {
            **shown = Some(value);
        }
        value
    }
    fn change(&mut self, value: &mut i32, low: i32, high: i32) {
        *value = self.apply(*value, low, high);
    }
    fn toggle(&mut self, value: &mut bool) {
        *value = self.apply(*value as i32, 0, 1) > 0;
    }
}

pub struct Processor {
    sample_rate: f64,
    pub params: Params,
    /// Propriétés et mémoires du projet (tout sauf les paramètres).
    pub(crate) project: Tree,
    pub engine: NdlrEngine,
    clock: MidiClockTransport,
    clock_detected: bool,

    settings: Settings,
    settings_version: u64,
    rhythm_memories: Vec<RhythmMemory>,

    steps: [i32; MAX_STEPS],
    step_notes: [NoteSet; MAX_STEPS],
    /// Pas modifié par le degré choisi à la main en dernier.
    manual_step: i32,
    manual_changes: i32,
    trigger_counter: i32,
    committed_chord: i32,
    stored_loop: i32,

    input: MidiInputValues,
    panic_requested: bool,

    lfo_phase: [f64; 3],
    lfo_cycle: [u64; 3],
    lfo_states: [LfoState; 3],
    lfo_running: bool,
    /// Temps où le style modulé du Pad a été choisi, et ce style.
    style_beat: Option<(f64, i32)>,
    was_external_playing: bool,
    was_internal_playing: bool,
    /// Dernier CC envoyé par chaque slot : canal, numéro, valeur.
    sent_cc: [Option<(i32, i32, i32)>; 8],
    perlin_noise: PerlinNoise,

    modulated: [Option<i32>; dest::COUNT],
    modulated_gates: [Option<[i32; 16]>; 2],
}

impl Processor {
    pub fn new(sample_rate: f64) -> Self {
        let params = Params::default();
        let mut project = Tree::new(state::ROOT_TAG);
        state::mark_current(&mut project);
        Self {
            sample_rate,
            settings: Settings::read(&params),
            settings_version: params.version(),
            params,
            rhythm_memories: memories::read_rhythms(&project),
            project,
            engine: NdlrEngine::new(sample_rate),
            clock: MidiClockTransport::new(sample_rate),
            clock_detected: false,
            steps: [EMPTY_STEP; MAX_STEPS],
            step_notes: [0; MAX_STEPS],
            manual_step: -1,
            manual_changes: 0,
            trigger_counter: 0,
            committed_chord: 0,
            stored_loop: 0,
            input: MidiInputValues { cc: [[0; 128]; 16], pitch_bend: [8192; 16], aftertouch: [0; 16], velocity: 0 },
            panic_requested: false,
            lfo_phase: [0.0; 3],
            lfo_cycle: [0; 3],
            lfo_states: Default::default(),
            lfo_running: false,
            style_beat: None,
            was_external_playing: false,
            was_internal_playing: false,
            sent_cc: [None; 8],
            perlin_noise: PerlinNoise::default(),
            modulated: [None; dest::COUNT],
            modulated_gates: [None; 2],
        }
    }

    // --- Paramètres -------------------------------------------------------

    /// Change un paramètre. Un degré choisi à la main fait repartir le
    /// séquenceur harmonique de ce degré.
    pub fn set(&mut self, id: &str, value: impl Into<f64>) {
        self.set_for_step(id, value.into(), -1);
    }
    /// Choisit un degré en modifiant un pas du Chords Sequencer (-1 : aucun).
    pub fn set_degree(&mut self, degree: i32, step: i32) {
        self.set_for_step("harmony.degree", (degree + 1) as f64, step);
    }
    fn set_for_step(&mut self, id: &str, value: f64, step: i32) {
        if self.params.set(id, value as f32) && id == "harmony.degree" {
            self.manual_step = step;
            self.manual_changes = self.manual_changes.wrapping_add(1);
        }
    }

    pub fn request_panic(&mut self) {
        self.panic_requested = true;
    }

    // --- Accords du séquenceur harmonique ----------------------------------

    pub fn harmony_steps(&self) -> [i32; MAX_STEPS] {
        self.steps
    }
    /// Notes exactes des pas saisis au clavier, 0 pour les autres.
    pub fn harmony_notes(&self) -> [NoteSet; MAX_STEPS] {
        self.step_notes
    }
    pub fn set_harmony_steps(&mut self, chords: [i32; MAX_STEPS]) {
        self.set_harmony_chords(chords, [0; MAX_STEPS]);
    }
    pub fn set_harmony_chords(&mut self, chords: [i32; MAX_STEPS], notes: [NoteSet; MAX_STEPS]) {
        self.steps = chords.map(|code| if sequencer::is_step_chord(code) { code } else { EMPTY_STEP });
        let (first, next) = self.steps.split_at(PAGE_STEPS);
        self.project.set(STEPS_PROPERTY, join(first));
        if next.iter().all(|&code| code == EMPTY_STEP) {
            self.project.remove(NEXT_STEPS_PROPERTY);
        } else {
            self.project.set(NEXT_STEPS_PROPERTY, join(next));
        }
        self.step_notes = std::array::from_fn(|step| if self.steps[step] == EMPTY_STEP { 0 } else { notes[step] });
        match join_notes(&self.steps, &self.step_notes) {
            Some(notes) => self.project.set(NOTES_PROPERTY, notes),
            None => self.project.remove(NOTES_PROPERTY),
        }
    }
    fn stored_harmony_steps(&self) -> [i32; MAX_STEPS] {
        let mut steps = [EMPTY_STEP; MAX_STEPS];
        let (first, next) = steps.split_at_mut(PAGE_STEPS);
        if let Some(codes) = split::<PAGE_STEPS>(self.project.get(STEPS_PROPERTY)) {
            first.copy_from_slice(&codes);
        }
        if let Some(codes) = split::<{ MAX_STEPS - PAGE_STEPS }>(self.project.get(NEXT_STEPS_PROPERTY)) {
            next.copy_from_slice(&codes);
        }
        steps
    }
    pub fn sequencer_settings(&self) -> sequencer::Settings {
        sequencer::Settings {
            chords: self.steps,
            notes: self.step_notes,
            manual_step: self.manual_step,
            ..read_sequencer(&self.params)
        }
    }

    fn learning_rates(&self) -> (f64, f64) {
        (
            self.params.get("harmonicEngine.learnRate") as f64 / 100.0,
            self.params.get("harmonicEngine.forget") as f64 / 100.0,
        )
    }
    fn store_harmonic_memory(&mut self) {
        let memory = &self.engine.progression.memory;
        if memory.count() == 0 {
            self.project.remove(MEMORY_PROPERTY);
        } else {
            self.project.set(MEMORY_PROPERTY, memory.to_json());
        }
    }
    /// Évalue le dernier changement d'accord de Harmonic Engine 2.
    pub fn rate_harmonic_transition(&mut self, liked: bool) -> bool {
        let (rate, forget) = self.learning_rates();
        let done = self.engine.progression.rate_transition(if liked { 1.0 } else { -1.0 }, rate, forget);
        if done {
            self.store_harmonic_memory();
        }
        done
    }
    pub fn teach_harmonic_progression(&mut self, degrees: &str, mode: usize) -> bool {
        let (rate, forget) = self.learning_rates();
        let done = self.engine.progression.memory.learn_progression(degrees, mode, rate, forget);
        if done {
            self.store_harmonic_memory();
        }
        done
    }
    pub fn load_harmonic_profile(&mut self, json: &str) -> bool {
        let done = self.engine.progression.memory.load_json(json);
        if done {
            self.store_harmonic_memory();
        }
        done
    }
    pub fn clear_harmonic_memory(&mut self) {
        self.engine.progression.memory.clear();
        self.store_harmonic_memory();
    }

    // --- Affichage ---------------------------------------------------------

    /// Valeur modulée d'une destination, `None` si rien ne la module.
    pub fn modulated(&self, destination: i32) -> Option<i32> {
        self.modulated[index(destination, dest::COUNT)]
    }
    pub fn modulated_gates(&self, motif: usize) -> Option<[i32; 16]> {
        self.modulated_gates[motif]
    }
    pub fn external_clock_detected(&self) -> bool {
        self.clock_detected
    }
    pub fn lfo_preview(&self) -> LfoPreview {
        LfoPreview {
            settings: [0, 1, 2].map(|lfo| LfoSettings::read(&self.params, lfo)),
            states: self.lfo_states,
            tempo: self.engine.tempo(),
            running: self.lfo_running,
        }
    }

    // --- Projet ------------------------------------------------------------

    pub fn save_state(&self) -> Tree {
        let mut tree = self.project.clone();
        let params = self.params.iter().map(|(id, value)| {
            let mut node = Tree::new("PARAM");
            node.set("id", id);
            node.set("value", format!("{value:?}"));
            node
        });
        tree.children.splice(0..0, params);
        tree
    }

    /// Remplace tout le projet ; les réglages absents reprennent leur valeur initiale.
    pub fn load_state(&mut self, mut tree: Tree) {
        state::migrate(&mut tree);
        let version = self.params.version();
        self.params = Params::default();
        for node in tree.children.iter().filter(|child| child.tag == "PARAM") {
            if let (Some(id), Some(value)) = (node.get("id"), node.number("value")) {
                self.params.set(id, value);
            }
        }
        self.params.bump(version + 1);
        tree.children.retain(|child| child.tag != "PARAM");
        self.project = tree;

        let memory = &mut self.engine.progression.memory;
        if !self.project.get(MEMORY_PROPERTY).is_some_and(|json| memory.load_json(json)) {
            memory.clear();
        }
        let codes: Option<HarmonicLoop> = split(self.project.get(LOOP_PROPERTY));
        self.engine.progression.restore_loop(codes);
        let chords = self.stored_harmony_steps();
        let notes = split_notes(self.project.get(NOTES_PROPERTY), &chords);
        self.set_harmony_chords(chords, notes);
        self.refresh_rhythm_memories();
        self.manual_step = -1;
        self.manual_changes = self.manual_changes.wrapping_add(1);
    }

    pub(crate) fn refresh_rhythm_memories(&mut self) {
        self.rhythm_memories = memories::read_rhythms(&self.project);
    }
    /// Contenu d'un emplacement User (1 à 40) ; `None` s'il est vide.
    pub fn rhythm_memory(&self, slot: i32) -> Option<&RhythmMemory> {
        self.rhythm_memories.get(index(slot - 1, 40)).filter(|memory| memory.used)
    }

    // --- Traitement ----------------------------------------------------------

    /// Traite les messages reçus et produit ceux du bloc.
    pub fn process_block(&mut self, input: &MidiBuffer, output: &mut MidiBuffer, num_samples: i32) {
        output.clear();
        self.read_input(input);
        if self.settings_version != self.params.version() {
            self.settings = Settings::read(&self.params);
            self.settings_version = self.params.version();
        }
        let mut s = self.settings.clone();
        s.harmony.trigger_counter = self.trigger_counter;

        let external = self.clock.process_input(input, num_samples, s.external_clock);
        self.clock_detected = external.detected;

        // NDLR est un générateur, pas un MIDI Thru : l'entrée n'est jamais recopiée
        // en sortie, ce qui ferait une boucle avec un même bus IAC des deux côtés.
        if std::mem::take(&mut self.panic_requested) {
            self.engine.panic(output);
        }
        let transport = if s.external_clock {
            Transport::External { playing: external.running, tempo: external.bpm, ppq: external.ppq }
        } else {
            Transport::Internal { playing: s.playing, tempo: s.tempo }
        };

        // Le séquenceur harmonique reçoit le degré avant modulation.
        let progression = &mut self.engine.progression;
        progression.settings = sequencer::Settings {
            chords: self.steps,
            notes: self.step_notes,
            manual_step: self.manual_step,
            ..s.sequencer.clone()
        };
        progression.input_degree = s.harmony.degree;
        progression.manual_changes = self.manual_changes;

        let levels = self.process_lfos(&s, transport, num_samples);
        self.modulate(&mut s, levels, output);
        self.hold_style_until_next_beat(&mut s, transport, num_samples);
        if s.perlin.enabled {
            self.perlin_noise.set_seed(s.perlin.seed);
            for (motif, settings) in s.motifs.iter_mut().enumerate().filter(|(motif, _)| s.perlin.motifs[*motif]) {
                let query = s.perlin.query(settings.pattern_type);
                for step in 0..settings.length {
                    settings.pattern_steps[step as usize] = self.perlin_noise.pattern_value(step, motif, &query);
                }
                settings.custom_pattern = true;
                settings.custom_pattern_source = settings.pattern;
            }
        }

        self.engine.process(output, num_samples, transport, &s.harmony, [&s.motifs[0], &s.motifs[1]], &s.bass, &s.pad);
        self.clock.append_output(
            output,
            num_samples,
            OutputState { enabled: !s.external_clock && s.clock_out, playing: s.playing, bpm: s.tempo },
        );
        self.commit_sequencer();
    }

    fn read_input(&mut self, input: &MidiBuffer) {
        for event in input.iter() {
            let message = event.message;
            let channel = index(message.channel() - 1, 16);
            if message.is_controller() {
                self.input.cc[channel][index(message.data1(), 128)] = message.data2();
            } else if message.is_pitch_wheel() {
                self.input.pitch_bend[channel] = message.value14();
            } else if message.is_aftertouch() {
                self.input.aftertouch[channel] = message.data2();
            } else if message.is_channel_pressure() {
                self.input.aftertouch[channel] = message.data1();
            }
            if !message.is_note_on() {
                continue;
            }
            self.input.velocity = message.data2();
            let class = (message.data1() % 12) as usize;
            if message.channel() == self.params.int("harmony.keyMidiChannel") {
                // La tonalité suit le cercle des quintes, pas l'ordre des notes.
                const KEYS: [i32; 12] = [0, 7, 2, 9, 4, 11, 6, 1, 8, 3, 10, 5];
                self.set("harmony.root", KEYS[class]);
                self.trigger_counter = self.trigger_counter.wrapping_add(1);
            }
            if message.channel() == self.params.int("harmony.degreeMidiChannel") {
                const DEGREES: [i32; 12] = [0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6];
                if DEGREES[class] >= 0 {
                    self.set_degree(DEGREES[class], -1);
                    self.trigger_counter = self.trigger_counter.wrapping_add(1);
                }
            }
        }
    }

    /// Fait avancer les LFO et renvoie leurs valeurs brutes, modulées entre elles.
    fn process_lfos(&mut self, s: &Settings, transport: Transport, num_samples: i32) -> [f32; 3] {
        let (external_playing, external_position) = match transport {
            Transport::External { playing, tempo, ppq } if playing => (true, Some((ppq, tempo))),
            _ => (false, None),
        };
        let playing = external_playing || (s.playing && !s.external_clock);
        let internal_playing = s.playing && !s.external_clock;
        let started =
            (external_playing && !self.was_external_playing) || (internal_playing && !self.was_internal_playing);
        self.was_external_playing = external_playing;
        self.was_internal_playing = internal_playing;
        self.lfo_running = playing;

        // Les LFO SYNC lisent la même position que les motifs : ils restent calés
        // sur les mesures même si leurs réglages changent en cours de jeu.
        let (start_ppq, tempo) = external_position.unwrap_or((self.engine.next_internal_ppq(), s.tempo));
        let samples = num_samples as f64;
        let block_ppq = samples * tempo.clamp(20.0, 300.0) / (60.0 * self.sample_rate);
        for (lfo, settings) in s.lfos.iter().enumerate() {
            let (phase, cycle) = (&mut self.lfo_phase[lfo], &mut self.lfo_cycle[lfo]);
            if settings.sync {
                // À l'arrêt, le LFO garde sa dernière position.
                if playing {
                    let position = timing::phase_for_block(start_ppq, block_ppq, settings.period_in_quarters());
                    *phase = position.phase;
                    *cycle = position.cycle as u64;
                }
                continue;
            }
            if settings.retrigger && started {
                *phase = 0.0;
                *cycle = 0;
            } else {
                *phase += samples * settings.rate as f64 / self.sample_rate;
            }
            if *phase >= 1.0 {
                *phase -= phase.floor();
                *cycle = cycle.wrapping_add(1);
            }
        }

        // Chaque LFO lit la sortie non modulée des autres : le résultat ne dépend
        // pas de leur ordre, même si deux LFO se modulent l'un l'autre.
        std::array::from_fn(|lfo| {
            let settings = &s.lfos[lfo];
            let mut value = settings.gated_value(lfo, self.lfo_phase[lfo], self.lfo_cycle[lfo]);
            let amount = settings.amplitude.clamp(0, 100) as f32 / 100.0;
            let source = settings.amplitude_source;
            let mut source_level = 1.0;
            let active = (1..=7).contains(&source)
                && amount > 0.0
                && source as usize != lfo + 1
                && !(source <= 3 && s.lfos[source as usize - 1].sync && !playing);
            if active {
                let level = if source <= 3 {
                    let from = source as usize - 1;
                    let shifted = timing::phase_with_offset(self.lfo_phase[from], lfo::phase_offset(settings.phase));
                    let cycle = self.lfo_cycle[from].wrapping_add(shifted.cycle.max(0) as u64);
                    s.lfos[from].unipolar(s.lfos[from].gated_value(from, shifted.phase, cycle))
                } else {
                    self.input.level(source, settings.cc_channel, settings.cc_number)
                };
                source_level = level.clamp(0.0, 1.0);
                value *= 1.0 - amount + amount * source_level;
            }
            self.lfo_states[lfo] = LfoState {
                position: self.lfo_cycle[lfo] as f64 + self.lfo_phase[lfo],
                level: settings.unipolar(value),
                source_level,
            };
            value
        })
    }

    fn modulate(&mut self, s: &mut Settings, lfo_values: [f32; 3], output: &mut MidiBuffer) {
        self.modulated = [None; dest::COUNT];
        // Le style est modulé selon son rang dans le menu.
        let mut style = pad_style::menu_position(s.pad.style);
        let slots = s.slots;
        // La longueur de la Bass varie sur les mesures choisies avec LENGTH.
        let bass_length = (bass::bars(s.bass.pattern_length) * bass::BAR_STEPS) as i32;
        for (number, slot) in slots.iter().enumerate() {
            let sent = self.sent_cc[number].take();
            // Un LFO SYNC ne module rien à l'arrêt ; la première valeur au
            // prochain PLAY est alors toujours envoyée.
            let stopped = (1..=3).contains(&slot.source) && s.lfos[slot.source as usize - 1].sync && !self.lfo_running;
            if !slot.on || !(1..=7).contains(&slot.source) || slot.destination < 1 || stopped {
                continue;
            }
            let level = if slot.source <= 3 {
                let lfo = slot.source as usize - 1;
                s.lfos[lfo].unipolar(lfo_values[lfo])
            } else {
                self.input.level(slot.source, slot.cc_channel, slot.cc_number)
            }
            .clamp(0.0, 1.0);

            // MIDI CC est envoyé directement, seulement quand sa valeur change.
            if slot.destination == dest::MIDI_CC {
                let value = Modulator { level, slot, shown: None }.apply(0, 0, 127);
                let message = (slot.cc_channel + 1, slot.cc_number, value);
                if sent != Some(message) {
                    output.add(MidiMessage::controller(message.0, message.1, message.2), 0);
                }
                self.sent_cc[number] = Some(message);
                continue;
            }

            let destination = index(slot.destination, dest::COUNT) as i32;
            let mut m = Modulator { level, slot, shown: Some(&mut self.modulated[destination as usize]) };
            let last = |count: usize| count as i32 - 1;
            match destination {
                dest::KEY => m.change(&mut s.harmony.root, 0, 11),
                dest::SCALE => m.change(&mut s.harmony.scale, 0, last(SCALES.len())),
                dest::DEGREE => m.change(&mut s.harmony.degree, 0, 6),
                // Module la liste de couleurs du mode actif.
                dest::COLOUR if s.harmony.colour_mode == COLOUR_MODE_CHROMATIC => {
                    m.change(&mut s.harmony.chromatic_type, 0, last(CHROMATIC_CHORDS.len()))
                }
                dest::COLOUR => m.change(&mut s.harmony.chord_type, 0, last(COLOUR_NAMES.len())),

                dest::PAD_ON => m.toggle(&mut s.pad.enabled),
                dest::PAD_REGISTER => m.change(&mut s.pad.register_octaves, -2, 2),
                dest::PAD_INVERSION => m.change(&mut s.pad.inversion, 0, last(PAD_INVERSION_NAMES.len())),
                dest::PAD_VOICING => m.change(&mut s.pad.voicing, 0, last(PAD_VOICING_NAMES.len())),
                dest::PAD_STYLE => m.change(&mut style, 0, last(pad_style::STYLE_COUNT)),
                dest::PAD_STRUM => m.change(&mut s.pad.strum_division, 0, 20),
                dest::PAD_VELOCITY => m.change(&mut s.pad.velocity, 1, 127),

                dest::BASS_ON => m.toggle(&mut s.bass.enabled),
                dest::BASS_POSITION => m.change(&mut s.bass.position, 0, 3),
                dest::BASS_TYPE => m.change(&mut s.bass.kind, 0, 3),
                dest::BASS_LENGTH => m.change(&mut s.bass.pattern_length, 1, bass_length),
                dest::BASS_VELOCITY => m.change(&mut s.bass.velocity, 1, 127),

                dest::MOTIF_1..dest::PERLIN_ZOOM => {
                    let motif = (destination >= dest::MOTIF_2) as usize;
                    let settings = &mut s.motifs[motif];
                    match destination - [dest::MOTIF_1, dest::MOTIF_2][motif] {
                        dest::motif::ON => m.toggle(&mut settings.enabled),
                        dest::motif::POSITION => m.change(&mut settings.position, 0, 4),
                        dest::motif::PATTERN => m.change(&mut settings.pattern, 0, 39),
                        dest::motif::PITCH => m.change(&mut settings.pattern_amplitude, 0, 100),
                        dest::motif::LENGTH => m.change(&mut settings.length, 1, 16),
                        dest::motif::VARIATION => m.change(&mut settings.variation, 0, 5),
                        dest::motif::DIVISION => m.change(&mut settings.division, 0, 20),
                        dest::motif::VELOCITY => m.change(&mut settings.velocity, 1, 127),
                        dest::motif::GATE => {
                            for gate in &mut settings.pattern_gates {
                                m.change(gate, 5, 127);
                            }
                        }
                        dest::motif::ACCENT => m.change(&mut settings.accent, 1, 10),
                        _ => {
                            m.change(&mut s.rhythm_slots[motif], 1, 40);
                            // Un emplacement vide ne remplace pas le rythme courant.
                            let memory = &self.rhythm_memories[index(s.rhythm_slots[motif] - 1, 40)];
                            if memory.used {
                                memory.apply(settings);
                            }
                        }
                    }
                }

                dest::PERLIN_X => m.change(&mut s.perlin.x, 1, 1000),
                dest::PERLIN_Y => m.change(&mut s.perlin.y, 1, 1000),
                dest::PERLIN_ZOOM => m.change(&mut s.perlin.zoom, 1, 100),
                dest::PERLIN_SPACING => m.change(&mut s.perlin.spacing, 0, 100),
                dest::PERLIN_ROUGHNESS => m.change(&mut s.perlin.roughness, 1, 100),
                dest::PERLIN_PERSISTENCE => m.change(&mut s.perlin.persistence, 1, 100),
                dest::PERLIN_SEED => m.change(&mut s.perlin.seed, 0, 999),
                dest::PERLIN_RESOLUTION => m.change(&mut s.perlin.resolution, 10, 80),
                _ => m.change(&mut s.perlin.brightness, 0, 100),
            }
        }
        if let Some(shown) = &mut self.modulated[dest::PAD_STYLE as usize] {
            s.pad.style = pad_style::style_at(style);
            *shown = s.pad.style;
        }
        self.modulated_gates = [dest::MOTIF_1, dest::MOTIF_2].map(|motif| {
            self.modulated[(motif + dest::motif::GATE) as usize]?;
            Some(s.motifs[(motif == dest::MOTIF_2) as usize].pattern_gates)
        });
    }

    /// En lecture, le style modulé ne change qu'au début d'un temps : un LFO rapide ne
    /// hache pas le rythme.
    fn hold_style_until_next_beat(&mut self, s: &mut Settings, transport: Transport, num_samples: i32) {
        let (playing, start, tempo) = match transport {
            Transport::External { playing, tempo, ppq } => (playing, ppq, tempo),
            Transport::Internal { playing, tempo } => {
                (playing, self.engine.next_internal_ppq(), tempo.clamp(20.0, 300.0))
            }
        };
        let Some(shown) = self.modulated[dest::PAD_STYLE as usize].as_mut().filter(|_| playing) else {
            self.style_beat = None;
            return;
        };
        // Comme les accords, le style d'un temps vaut dès le bloc où ce temps tombe.
        let end = start + num_samples as f64 * tempo / (60.0 * self.sample_rate) - 1.0e-9;
        match self.style_beat {
            Some((beat, style)) if start > beat - CLOCK_JITTER && end < beat + 1.0 => {
                s.pad.style = style;
                *shown = style;
            }
            _ => self.style_beat = Some((end.floor(), s.pad.style)),
        }
    }

    /// Recopie l'accord du séquenceur dans les paramètres (roue, projet), sans
    /// qu'il compte comme un degré choisi à la main.
    fn commit_sequencer(&mut self) {
        let progression = &self.engine.progression;
        let chord = progression.output();
        if chord.counter != self.committed_chord && chord.degree >= 0 {
            self.committed_chord = chord.counter;
            self.params.set("harmony.degree", (chord.degree + 1) as f32);
        }
        if progression.loop_version() != self.stored_loop {
            self.stored_loop = progression.loop_version();
            if let Some(chords) = progression.harmonic_loop() {
                self.project.set(LOOP_PROPERTY, join(&chords));
            }
        }
    }
}

/// Notes des pas saisis au clavier, « pas:code:note note... » séparés par des
/// virgules ; `None` s'il n'y en a pas.
pub(crate) fn join_notes(codes: &[i32; MAX_STEPS], notes: &[NoteSet; MAX_STEPS]) -> Option<String> {
    let entries: Vec<String> = (0..MAX_STEPS)
        .filter(|&step| notes[step] != 0)
        .map(|step| {
            let list: Vec<i32> = sequencer::notes_of(notes[step]).collect();
            format!("{}:{}:{}", step + 1, codes[step], join(&list))
        })
        .collect();
    (!entries.is_empty()).then(|| entries.join(","))
}
/// Les notes d'un pas dont l'accord a changé depuis, dans la version JUCE, sont
/// ignorées.
pub(crate) fn split_notes(text: Option<&str>, codes: &[i32; MAX_STEPS]) -> [NoteSet; MAX_STEPS] {
    let mut notes = [0; MAX_STEPS];
    for entry in text.unwrap_or_default().split(',') {
        let mut parts = entry.split(':');
        let mut number = || parts.next()?.trim().parse::<i32>().ok();
        let (Some(step), Some(code)) = (number(), number()) else { continue };
        let Some(at) = usize::try_from(step - 1).ok().filter(|&at| at < MAX_STEPS && codes[at] == code) else {
            continue;
        };
        let list: Vec<i32> = parts.next().unwrap_or_default().split_whitespace().flat_map(str::parse).collect();
        notes[at] = sequencer::note_set(&list);
    }
    notes
}
pub(crate) fn join(codes: &[i32]) -> String {
    codes.iter().map(i32::to_string).collect::<Vec<_>>().join(" ")
}
/// `None` s'il n'y a pas exactement `N` nombres.
pub(crate) fn split<const N: usize>(text: Option<&str>) -> Option<[i32; N]> {
    let codes: Vec<i32> = text?.split_whitespace().map(|code| code.parse().ok()).collect::<Option<_>>()?;
    codes.try_into().ok()
}
