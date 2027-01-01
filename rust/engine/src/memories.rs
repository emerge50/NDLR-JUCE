//! Emplacements User : patterns mélodiques, rythmes, patterns de Bass et suites
//! d'accords du Chords Sequencer.
//!
//! Choisir un emplacement le charge ; seul SAVE le modifie.

use std::collections::HashMap;

use crate::bass;
use crate::motif::{MotifSettings, factory_pattern_value};
use crate::params::Params;
use crate::processor::{Processor, join, join_notes, split, split_notes};
use crate::rhythm;
use crate::sequencer::{EMPTY_STEP, MAX_STEPS, NoteSet};
use crate::state::{Tree, number};

const RHYTHMS: &str = "RhythmMemories";
const BASS_PATTERNS: &str = "DronePatternMemories";
const CHORD_SEQUENCES: &str = "ChordSequenceMemories";
pub const RHYTHM_SLOTS: i32 = 40;
pub const BASS_SLOTS: i32 = 20;
pub const CHORD_SLOTS: i32 = 20;

/// Paramètres d'un rythme enregistrés une fois : nom et valeur initiale.
const RHYTHM_FIELDS: [(&str, i32); 6] = [
    ("rhythmMode", 0),
    ("division", 7),
    ("rhythmLength", 8),
    ("euclideanPulses", 4),
    ("rotation", 0),
    ("ratchetVelocityMode", 0),
];
/// … et par pas : fin du paramètre, propriété, valeur initiale.
const RHYTHM_STEPS: [(&str, &str, i32); 3] =
    [("rhythmState", "state", 1), ("rhythmVelocity", "velocity", 100), ("rhythmRatchet", "ratchet", 1)];
const BASS_FIELDS: [(&str, i32); 3] = [("source", 1), ("division", 7), ("patternLength", 16)];
const BASS_STEPS: [(&str, &str); 5] = [
    ("patternState", "state"),
    ("patternVelocity", "velocity"),
    ("patternGate", "gate"),
    ("patternExtension", "extension"),
    ("patternModifier", "modifier"),
];

#[derive(Clone, Debug, PartialEq)]
pub struct RhythmMemory {
    pub used: bool,
    pub length: i32,
    pub mode: i32,
    pub pulses: i32,
    pub rotation: i32,
    pub division: i32,
    pub ratchet_velocity_mode: i32,
    pub state: [i32; 32],
    pub velocity: [i32; 32],
    pub ratchet: [i32; 32],
}

impl RhythmMemory {
    fn read(memory: Option<&Tree>) -> Self {
        let empty = Tree::default();
        let tree = memory.unwrap_or(&empty);
        let steps = |name: &str, initial| std::array::from_fn(|step| tree.int(&format!("{name}{}", step + 1), initial));
        Self {
            used: memory.is_some(),
            length: tree.int("rhythmLength", 8),
            mode: tree.int("rhythmMode", 0),
            pulses: tree.int("euclideanPulses", 4),
            rotation: tree.int("rotation", 0),
            division: tree.int("division", 7),
            ratchet_velocity_mode: tree.int("ratchetVelocityMode", 0),
            state: steps("state", 1),
            velocity: steps("velocity", 100),
            ratchet: steps("ratchet", 1),
        }
    }

    pub fn apply(&self, settings: &mut MotifSettings) {
        settings.rhythm_length = self.length.clamp(4, 32);
        settings.rhythm_mode = self.mode.clamp(0, 1);
        settings.euclidean_pulses = self.pulses.clamp(1, settings.rhythm_length);
        settings.rotation = self.rotation.clamp(1 - settings.rhythm_length, settings.rhythm_length - 1);
        settings.division = self.division.clamp(0, 20);
        settings.ratchet_velocity_mode = self.ratchet_velocity_mode.clamp(0, 2);
        settings.rhythm_state = self.state;
        settings.rhythm_velocity = self.velocity;
        settings.rhythm_ratchet = self.ratchet;
    }
}

fn is_used(memory: &Tree) -> bool {
    memory.get("used").is_some_and(|used| used != "0" && used != "false")
}

fn used_memory<'a>(project: &'a Tree, bank: &str, name: &str) -> Option<&'a Tree> {
    project.child(bank)?.child(name).filter(|memory| is_used(memory))
}

/// Les emplacements 21 à 40 étaient d'abord séparés par motif ; en cas de
/// doublon, celui du motif 1 est prioritaire.
fn rhythm_tree(project: &Tree, slot: i32) -> Option<&Tree> {
    let names: &[&str] = if slot >= 21 { &["User", "M1User", "M2User"] } else { &["User"] };
    names.iter().find_map(|name| used_memory(project, RHYTHMS, &format!("{name}{slot}")))
}

pub(crate) fn read_rhythms(project: &Tree) -> Vec<RhythmMemory> {
    (1..=RHYTHM_SLOTS).map(|slot| RhythmMemory::read(rhythm_tree(project, slot))).collect()
}

type SlotValues = Vec<(String, i32)>;

fn rhythm_values(project: &Tree, motif: usize, slot: i32) -> SlotValues {
    let memory = rhythm_tree(project, slot);
    let read = |name: &str, initial| memory.map_or(initial, |memory| memory.int(name, initial));
    let prefix = format!("motif{}.", motif + 1);
    let fields = RHYTHM_FIELDS.iter().map(|&(name, initial)| (format!("{prefix}{name}"), read(name, initial)));
    let steps = (1..=32).flat_map(|step| RHYTHM_STEPS.map(|field| (step, field))).map(|(step, field)| {
        let (parameter, name, initial) = field;
        (format!("{prefix}{parameter}{step}"), read(&format!("{name}{step}"), initial))
    });
    fields.chain(steps).collect()
}

fn bass_values(project: &Tree, slot: i32) -> SlotValues {
    let memory = used_memory(project, BASS_PATTERNS, &format!("User{slot}"));
    // Relu à chaque image : un index évite de parcourir les 320 attributs pour chacun.
    let saved: HashMap<&str, &str> = memory
        .map(|memory| memory.attributes.iter().map(|(name, value)| (name.as_str(), value.as_str())).collect())
        .unwrap_or_default();
    let read = |name: &str, initial| saved.get(name).and_then(|value| number(value)).map_or(initial, |v| v as i32);
    let mut values: SlotValues =
        BASS_FIELDS.iter().map(|&(name, initial)| (format!("drone.{name}"), read(name, initial))).collect();
    for step in 1..=bass::MAX_STEPS {
        // Pattern initial : un seul pas, long de toute la première mesure.
        let first = step == 1;
        let extension = if memory.is_none() && first { 15 } else { 0 };
        for ((parameter, name), initial) in BASS_STEPS.into_iter().zip([first as i32, 90, 127, extension, 0]) {
            values.push((format!("drone.{parameter}{step}"), read(&format!("{name}{step}"), initial)));
        }
    }
    values
}

/// Réglages et accords du Chords Sequencer dans un emplacement.
#[derive(PartialEq)]
struct ChordSequence {
    bars: i32,
    steps: i32,
    chords: [i32; MAX_STEPS],
    notes: [NoteSet; MAX_STEPS],
}

impl ChordSequence {
    /// Un emplacement vide contient quatre pas vides, comme un nouveau projet.
    fn read(project: &Tree, slot: i32) -> Self {
        let memory = used_memory(project, CHORD_SEQUENCES, &format!("User{slot}"));
        let int = |name: &str, initial| memory.map_or(initial, |memory| memory.int(name, initial));
        let chords = split(memory.and_then(|memory| memory.get("chords"))).unwrap_or([EMPTY_STEP; MAX_STEPS]);
        Self {
            bars: int("bars", 1).clamp(1, 32),
            steps: int("steps", 4).clamp(1, MAX_STEPS as i32),
            notes: split_notes(memory.and_then(|memory| memory.get("notes")), &chords),
            chords,
        }
    }
}

/// Même arrondi et mêmes limites que lors du chargement.
fn differs(params: &Params, values: &SlotValues) -> bool {
    values.iter().any(|(id, value)| {
        crate::params::find(id).is_some_and(|def| def.snap(*value as f32) != def.snap(params.get(id)))
    })
}

/// Pas et durées d'un pattern mélodique.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct PatternContent {
    pub steps: [i32; 16],
    pub gates: [i32; 16],
}

/// Pattern enregistré (0 à 19 : usine, 20 à 39 : User) ou copie modifiée du
/// motif. Les durées des patterns d'usine appartiennent toujours au motif.
pub fn read_pattern(params: &Params, motif: usize, pattern: i32, edited: bool) -> PatternContent {
    let prefix = format!("motif{}.", motif + 1);
    let slot = format!("pattern.user{}.", pattern - 19);
    PatternContent {
        steps: if edited {
            params.steps(&format!("{prefix}patternStep"))
        } else if pattern < 20 {
            std::array::from_fn(|step| factory_pattern_value(pattern, step as i32))
        } else {
            params.steps(&format!("{slot}step"))
        },
        gates: params.steps(&if pattern < 20 {
            format!("{prefix}patternGate")
        } else if edited {
            format!("{prefix}userGate")
        } else {
            format!("{slot}gate")
        }),
    }
}

/// Un motif garde au plus une copie modifiée, celle de `customPatternSource`.
pub fn is_editing_pattern(params: &Params, motif: usize, pattern: i32) -> bool {
    let prefix = format!("motif{}.", motif + 1);
    params.on(&format!("{prefix}customPattern")) && params.int(&format!("{prefix}customPatternSource")) - 1 == pattern
}

/// Position enregistrée du pas affiché : ROTATION positive tourne dans le sens
/// des aiguilles d'une montre.
pub fn rhythm_base_step(params: &Params, motif: usize, step: i32) -> i32 {
    let prefix = format!("motif{}.", motif + 1);
    let length = params.int(&format!("{prefix}rhythmLength")).clamp(4, 32);
    let rotation = params.int(&format!("{prefix}rotation")).clamp(1 - length, length - 1);
    (step - rotation).rem_euclid(length)
}

impl Processor {
    fn set_all(&mut self, values: SlotValues) {
        for (id, value) in values {
            self.set(&id, value);
        }
    }

    // --- Rythmes -----------------------------------------------------------

    /// Un emplacement vide donne un point de départ neutre, sans devenir utilisé.
    pub fn load_rhythm(&mut self, motif: usize, slot: i32) {
        self.set(&format!("motif{}.rhythmSlot", motif + 1), slot);
        self.set_all(rhythm_values(&self.project, motif, slot));
    }
    pub fn save_rhythm(&mut self, motif: usize, slot: i32) {
        let prefix = format!("motif{}.", motif + 1);
        let memory = self.project.child_or_new(RHYTHMS).child_or_new(&format!("User{slot}"));
        memory.set("used", 1);
        for (name, _) in RHYTHM_FIELDS {
            memory.set(name, self.params.int(&format!("{prefix}{name}")));
        }
        for step in 1..=32 {
            for (parameter, name, _) in RHYTHM_STEPS {
                memory.set(&format!("{name}{step}"), self.params.int(&format!("{prefix}{parameter}{step}")));
            }
        }
        self.set(&format!("{prefix}rhythmSlot"), slot);
        self.refresh_rhythm_memories();
    }
    /// Vrai si le rythme courant s'écarte de son emplacement.
    pub fn is_rhythm_edited(&self, motif: usize) -> bool {
        let slot = self.params.int(&format!("motif{}.rhythmSlot", motif + 1));
        differs(&self.params, &rhythm_values(&self.project, motif, slot))
    }
    /// Passe du rythme euclidien au rythme libre en gardant les pas affichés.
    pub fn set_rhythm_mode(&mut self, motif: usize, mode: i32) {
        let prefix = format!("motif{}.", motif + 1);
        if self.params.int(&format!("{prefix}rhythmMode")) == 1 && mode == 0 {
            let length = self.params.int(&format!("{prefix}rhythmLength")).clamp(4, 32);
            let pulses = self.params.int(&format!("{prefix}euclideanPulses")).clamp(1, length);
            let rotation = rhythm_base_step(&self.params, motif, 0);
            let euclidean = rhythm::euclidean(length, pulses, rotation);
            // Le rythme libre applique encore ROTATION : chaque pas est écrit à sa
            // position d'origine.
            for step in 0..length {
                let base = (step + rotation) % length;
                self.set(&format!("{prefix}rhythmState{}", base + 1), euclidean[step as usize]);
            }
        }
        self.set(&format!("{prefix}rhythmMode"), mode);
    }

    // --- Bass ----------------------------------------------------------------

    pub fn load_bass_pattern(&mut self, slot: i32) {
        self.set("drone.patternSlot", slot);
        self.set_all(bass_values(&self.project, slot));
    }
    pub fn save_bass_pattern(&mut self, slot: i32) {
        let memory = self.project.child_or_new(BASS_PATTERNS).child_or_new(&format!("User{slot}"));
        memory.set("used", 1);
        for (name, _) in BASS_FIELDS {
            memory.set(name, self.params.int(&format!("drone.{name}")));
        }
        for step in 1..=bass::MAX_STEPS {
            for (parameter, name) in BASS_STEPS {
                memory.set(&format!("{name}{step}"), self.params.int(&format!("drone.{parameter}{step}")));
            }
        }
        self.set("drone.patternSlot", slot);
    }
    pub fn is_bass_slot_used(&self, slot: i32) -> bool {
        used_memory(&self.project, BASS_PATTERNS, &format!("User{slot}")).is_some()
    }
    pub fn is_bass_pattern_edited(&self) -> bool {
        differs(&self.params, &bass_values(&self.project, self.params.int("drone.patternSlot")))
    }

    // --- Chords Sequencer ------------------------------------------------------

    fn chord_sequence(&self) -> ChordSequence {
        ChordSequence {
            bars: self.params.int("harmonySeq.bars"),
            steps: self.params.int("harmonySeq.steps"),
            chords: self.harmony_steps(),
            notes: self.harmony_notes(),
        }
    }
    pub fn load_chord_sequence(&mut self, slot: i32) {
        let saved = ChordSequence::read(&self.project, slot);
        self.set("harmonySeq.slot", slot);
        self.set("harmonySeq.bars", saved.bars);
        self.set("harmonySeq.steps", saved.steps);
        self.set_harmony_chords(saved.chords, saved.notes);
    }
    pub fn save_chord_sequence(&mut self, slot: i32) {
        let current = self.chord_sequence();
        let memory = self.project.child_or_new(CHORD_SEQUENCES).child_or_new(&format!("User{slot}"));
        memory.set("used", 1);
        memory.set("bars", current.bars);
        memory.set("steps", current.steps);
        memory.set("chords", join(&current.chords));
        match join_notes(&current.chords, &current.notes) {
            Some(notes) => memory.set("notes", notes),
            None => memory.remove("notes"),
        }
        self.set("harmonySeq.slot", slot);
    }
    pub fn is_chord_slot_used(&self, slot: i32) -> bool {
        used_memory(&self.project, CHORD_SEQUENCES, &format!("User{slot}")).is_some()
    }
    pub fn is_chord_sequence_edited(&self) -> bool {
        self.chord_sequence() != ChordSequence::read(&self.project, self.params.int("harmonySeq.slot"))
    }

    // --- Patterns mélodiques ---------------------------------------------------

    /// La première modification copie le pattern affiché ; l'original ne change
    /// qu'avec SAVE.
    fn prepare_pattern_edit(&mut self, motif: usize, pattern: i32) {
        if is_editing_pattern(&self.params, motif, pattern) {
            return;
        }
        let prefix = format!("motif{}.", motif + 1);
        let content = read_pattern(&self.params, motif, pattern, false);
        for step in 0..16 {
            self.set(&format!("{prefix}patternStep{}", step + 1), content.steps[step]);
            if pattern >= 20 {
                self.set(&format!("{prefix}userGate{}", step + 1), content.gates[step]);
            }
        }
        self.set(&format!("{prefix}customPatternSource"), pattern + 1);
        self.set(&format!("{prefix}customPattern"), 1);
    }
    pub fn edit_pattern_step(&mut self, motif: usize, step: i32, value: i32) {
        let prefix = format!("motif{}.", motif + 1);
        self.prepare_pattern_edit(motif, self.params.int(&format!("{prefix}pattern")));
        self.set(&format!("{prefix}patternStep{}", step + 1), value);
    }
    pub fn edit_pattern_gate(&mut self, motif: usize, step: i32, gate: i32) {
        let prefix = format!("motif{}.", motif + 1);
        let pattern = self.params.int(&format!("{prefix}pattern"));
        if pattern >= 20 {
            self.prepare_pattern_edit(motif, pattern);
        }
        let name = if pattern < 20 { "patternGate" } else { "userGate" };
        self.set(&format!("{prefix}{name}{}", step + 1), gate);
    }
    /// Enregistre le pattern affiché dans un emplacement User (20 à 39).
    pub fn save_pattern(&mut self, motif: usize, destination: i32) {
        let prefix = format!("motif{}.", motif + 1);
        let pattern = self.params.int(&format!("{prefix}pattern"));
        let edited = is_editing_pattern(&self.params, motif, pattern);
        let content = read_pattern(&self.params, motif, pattern, edited);
        let slot = format!("pattern.user{}.", destination - 19);
        for step in 0..16 {
            self.set(&format!("{slot}step{}", step + 1), content.steps[step]);
            self.set(&format!("{slot}gate{}", step + 1), content.gates[step]);
        }
        self.set(&format!("{slot}used"), 1);
        self.set(&format!("{prefix}customPattern"), 0);
        self.set(&format!("{prefix}pattern"), destination);
    }
}
