//! Paramètres : identifiants, plages, valeurs initiales et valeurs courantes.
//!
//! Les identifiants et les valeurs sont ceux de la version JUCE : les projets
//! enregistrés s'ouvrent dans les deux applications.

use std::collections::HashMap;
use std::sync::LazyLock;

use crate::harmony::{
    CHROMATIC_CHORDS, COLOUR_MODE_NAMES, COLOUR_NAMES, PAD_INVERSION_NAMES, PAD_VOICING_NAMES, SCALE_NAMES,
};
use crate::memories::CHORD_SLOTS;
use crate::motif::factory_pattern_value;
use crate::util::round_f32;
use crate::{DIVISION_NAMES, bass, drone, pad_style, sequencer};

pub const FACTORY_PATTERN_NAMES: [&str; 20] = [
    "Up-Down",
    "Third Jumps",
    "Root Pivot",
    "Rising Zigzag",
    "High Drone",
    "Cascade",
    "Odds-Evens",
    "Alberti",
    "Chord Staircase",
    "Bass + Chord",
    "Double Echo",
    "Mirror",
    "Clave",
    "Rhythmic",
    "Pentatonic Feel",
    "Alternating Pairs",
    "Spiral",
    "Linked Steps",
    "Fourth Jumps",
    "Rotating",
];
pub const LFO_WAVE_NAMES: [&str; 7] = ["Sine", "Triangle", "Ramp", "Saw", "Square", "Pulse", "Random"];
pub const LFO_DIVISION_NAMES: [&str; 11] = [
    "64 bars", "32 bars", "16 bars", "8 bars", "4 bars", "2 bars", "1 bar", "1/2 bar", "1/4 bar", "1/8 bar", "1/16 bar",
];
pub const MOD_SOURCE_NAMES: [&str; 8] =
    ["Off", "LFO 1", "LFO 2", "LFO 3", "MIDI Velocity", "Pitch Bend", "MIDI CC", "Aftertouch"];
pub const MOD_DESTINATION_NAMES: [&str; 48] = [
    "None",
    "Key",
    "Scales",
    "Degree",
    "Colors",
    "Pad On",
    "Pad Register",
    "Pad Inversion",
    "Pad Voicing",
    "Pad Strum",
    "Pad Velocity",
    "Bass On",
    "Bass Position",
    "Bass Type",
    "Bass Pattern Length",
    "Bass Velocity",
    "M1 On",
    "M1 Register",
    "M1 Pattern",
    "M1 Active Pattern Pitch",
    "M1 Length",
    "M1 Variation",
    "M1 Division",
    "M1 Velocity",
    "M1 Active Pattern Gate",
    "M1 Accent",
    "M1 Rhythm",
    "M2 On",
    "M2 Register",
    "M2 Pattern",
    "M2 Active Pattern Pitch",
    "M2 Length",
    "M2 Variation",
    "M2 Division",
    "M2 Velocity",
    "M2 Active Pattern Gate",
    "M2 Accent",
    "M2 Rhythm",
    "Perlin Zoom",
    "Perlin Roughness",
    "Perlin Seed",
    "Perlin Brightness",
    "Perlin Spacing",
    "Perlin Persistence",
    "Perlin Resolution",
    "Perlin X",
    "Perlin Y",
    "MIDI CC",
];

/// Formes d'un LFO : ondes, patterns d'usine puis patterns User.
pub const LFO_SHAPE_COUNT: usize = LFO_WAVE_NAMES.len() + 40;
pub const LFO_RATE_RANGE: (f32, f32) = (0.01, 20.0);

/// Nom d'un des 40 patterns (usine, puis User 21 à 40).
pub fn pattern_name(pattern: usize) -> String {
    FACTORY_PATTERN_NAMES.get(pattern).map_or_else(|| format!("User {}", pattern + 1), |name| name.to_string())
}

#[derive(Clone, Debug, PartialEq)]
pub struct ParamDef {
    pub id: String,
    pub min: f32,
    pub max: f32,
    pub step: f32,
    pub default: f32,
}

impl ParamDef {
    /// Valeur la plus proche permise.
    pub fn snap(&self, value: f32) -> f32 {
        if !value.is_finite() {
            return self.default;
        }
        let steps = ((value.clamp(self.min, self.max) - self.min) / self.step + 0.5).floor();
        (self.min + steps * self.step).clamp(self.min, self.max)
    }
}

struct Table {
    defs: Vec<ParamDef>,
    index: HashMap<String, usize>,
}

impl Table {
    fn add(&mut self, id: impl Into<String>, min: f32, max: f32, step: f32, default: f32) {
        let id = id.into();
        let previous = self.index.insert(id.clone(), self.defs.len());
        debug_assert!(previous.is_none(), "paramètre {id} déclaré deux fois");
        self.defs.push(ParamDef { id, min, max, step, default });
    }
    fn int(&mut self, id: impl Into<String>, min: i32, max: i32, default: i32) {
        self.add(id, min as f32, max as f32, 1.0, default as f32);
    }
    fn toggle(&mut self, id: impl Into<String>, default: bool) {
        self.int(id, 0, 1, default as i32);
    }
    fn choice(&mut self, id: impl Into<String>, count: usize, default: i32) {
        self.int(id, 0, count as i32 - 1, default);
    }
}

fn declare() -> Table {
    let mut t = Table { defs: Vec::new(), index: HashMap::new() };
    let divisions = DIVISION_NAMES.len();

    t.toggle("transport.play", false);
    t.add("transport.tempo", 20.0, 300.0, 0.1, 120.0);
    t.choice("transport.clockSource", 2, 0);
    t.toggle("transport.clockOut", false);

    t.choice("harmony.root", 12, 0);
    t.choice("harmony.scale", SCALE_NAMES.len(), 0);
    t.int("harmony.degree", 1, 7, 1);
    t.choice("harmony.type", COLOUR_NAMES.len(), 0);
    t.choice("harmony.colourMode", COLOUR_MODE_NAMES.len(), 0);
    t.choice("harmony.chromaticType", CHROMATIC_CHORDS.len(), 0);
    t.toggle("harmony.eleventh", true);
    t.int("harmony.keyMidiChannel", 1, 16, 1);
    t.int("harmony.degreeMidiChannel", 1, 16, 15);

    for motif in 1..=2 {
        let p = format!("motif{motif}.");
        t.toggle(format!("{p}on"), motif == 1);
        t.choice(format!("{p}division"), divisions, 7);
        t.int(format!("{p}length"), 1, 16, 8);
        t.choice(format!("{p}pattern"), 40, 0);
        t.choice(format!("{p}patternType"), 3, 0);
        t.choice(format!("{p}position"), 5, if motif == 1 { 1 } else { 3 });
        t.choice(format!("{p}variation"), 6, 0);
        t.int(format!("{p}velocity"), 1, 127, 100);
        t.int(format!("{p}humanize"), 0, 10, 0);
        t.int(format!("{p}accent"), 1, 10, 1);
        t.int(format!("{p}gate"), 5, 127, 102);
        t.int(format!("{p}channel"), 1, 16, motif);
        // Copie modifiée d'un pattern, en attente de SAVE.
        t.toggle(format!("{p}customPattern"), false);
        t.int(format!("{p}customPatternSource"), 1, 40, 1);
        for step in 1..=16 {
            t.int(format!("{p}patternStep{step}"), 1, 60, factory_pattern_value(0, step - 1));
            // Durées des patterns d'usine, propres au motif.
            t.int(format!("{p}patternGate{step}"), 5, 127, 102);
            // Durées de la copie modifiée d'un pattern User.
            t.int(format!("{p}userGate{step}"), 5, 127, 102);
        }
        t.int(format!("{p}rhythmLength"), 4, 32, 8);
        t.int(format!("{p}rhythmSlot"), 1, 40, 1);
        t.choice(format!("{p}ratchetVelocityMode"), 3, 0);
        t.choice(format!("{p}rhythmMode"), 2, 0);
        t.int(format!("{p}euclideanPulses"), 1, 32, 4);
        t.int(format!("{p}rotation"), -31, 31, 0);
        for step in 1..=32 {
            t.choice(format!("{p}rhythmState{step}"), 3, 1);
            t.int(format!("{p}rhythmVelocity{step}"), 1, 127, 100);
            t.int(format!("{p}rhythmRatchet{step}"), 1, 4, 1);
        }
    }
    // Patterns User 21 à 40, communs aux deux motifs.
    for slot in 1..=20 {
        t.toggle(format!("pattern.user{slot}.used"), false);
        for step in 1..=16 {
            t.int(format!("pattern.user{slot}.step{step}"), 1, 60, factory_pattern_value(0, step - 1));
            t.int(format!("pattern.user{slot}.gate{step}"), 5, 127, 102);
        }
    }

    t.toggle("drone.on", false);
    t.choice("drone.position", 4, 1);
    t.choice("drone.type", 4, 1);
    t.choice("drone.source", 4, 1);
    t.choice("drone.division", divisions, 7);
    t.int("drone.patternLength", 1, bass::MAX_STEPS as i32, 16);
    t.int("drone.patternSlot", 1, 20, 1);
    for step in 1..=bass::MAX_STEPS {
        let first = step == 1;
        t.choice(format!("drone.patternState{step}"), 3, first as i32);
        t.int(format!("drone.patternVelocity{step}"), 1, 127, 90);
        t.int(format!("drone.patternGate{step}"), 5, 127, 127);
        t.int(format!("drone.patternExtension{step}"), 0, bass::MAX_STEPS as i32 - 1, if first { 15 } else { 0 });
        t.choice(format!("drone.patternModifier{step}"), drone::COUNT as usize, drone::NONE);
    }
    t.int("drone.velocity", 1, 127, 90);
    t.int("drone.channel", 1, 16, 2);

    t.toggle("pad.on", false);
    t.choice("pad.voicing", PAD_VOICING_NAMES.len(), 0);
    t.choice("pad.register", 5, 2);
    t.int("pad.velocity", 1, 127, 100);
    t.int("pad.channel", 1, 16, 1);
    t.toggle("pad.strum", false);
    t.choice("pad.strumDivision", divisions, 16);
    t.toggle("pad.group", false);
    t.toggle("pad.voiceLeading", false);
    // Propre à la version Rust.
    t.toggle("pad.legato", false);
    t.choice("pad.style", pad_style::STYLE_COUNT, pad_style::HOLD);
    t.choice("pad.speed", pad_style::SPEED_NAMES.len(), pad_style::SPEED_NORMAL);
    t.int("pad.dynamics", 0, 100, pad_style::DEFAULT_DYNAMICS);
    t.choice("pad.inversionMode", PAD_INVERSION_NAMES.len(), 0);

    t.toggle("perlin.on", false);
    t.toggle("perlin.m1", true);
    t.toggle("perlin.m2", true);
    t.int("perlin.x", 1, 1000, 1);
    t.int("perlin.y", 1, 1000, 1);
    t.int("perlin.zoom", 1, 100, 1);
    t.int("perlin.spacing", 0, 100, 0);
    t.int("perlin.roughness", 1, 100, 1);
    t.int("perlin.persistence", 1, 100, 1);
    t.int("perlin.seed", 0, 999, 0);
    t.int("perlin.resolution", 10, 80, 52);
    t.int("perlin.brightness", 0, 100, 100);

    t.toggle("harmonySeq.on", false);
    t.toggle("harmonySeq.hold", false);
    t.int("harmonySeq.bars", 1, 32, 1);
    t.int("harmonySeq.steps", 1, sequencer::MAX_STEPS as i32, 4);
    t.int("harmonySeq.pulses", 1, 16, 4);
    t.int("harmonySeq.rotation", 0, 15, 0);
    t.int("harmonySeq.seed", 1, 999, 1);
    t.choice("harmonySeq.algorithm", 2, 0);
    t.int("harmonySeq.slot", 1, CHORD_SLOTS, 1);
    for (name, default) in [
        ("tension", 45),
        ("chroma", 35),
        ("complexity", 55),
        ("predict", 65),
        ("voiceLeading", 80),
        ("adapt", 70),
        ("diversity", 60),
        ("influence", 80),
        ("learnRate", 35),
        ("forget", 1),
    ] {
        t.int(format!("harmonicEngine.{name}"), 0, 100, default);
    }
    t.int("harmonicEngine.phrase", 2, 16, 8);
    t.choice("harmonicEngine.loop", 8, 0);

    for lfo in 1..=3 {
        let p = format!("mod.lfo{lfo}.");
        t.choice(format!("{p}shape"), LFO_SHAPE_COUNT, 0);
        t.add(format!("{p}rate"), LFO_RATE_RANGE.0, LFO_RATE_RANGE.1, 0.01, 1.0);
        t.toggle(format!("{p}sync"), false);
        t.toggle(format!("{p}retrigger"), false);
        t.choice(format!("{p}division"), LFO_DIVISION_NAMES.len(), 6);
        t.int(format!("{p}probability"), 0, 100, 100);
        t.int(format!("{p}pulseWidth"), 1, 99, 50);
        t.int(format!("{p}length"), 1, 16, 16);
        t.int(format!("{p}phase"), 0, 100, 0);
        t.choice(format!("{p}amplitudeSource"), MOD_SOURCE_NAMES.len(), 0);
        t.int(format!("{p}amplitude"), 0, 100, 0);
        t.choice(format!("{p}amplitudeCcNumber"), 128, 1);
        t.choice(format!("{p}amplitudeCcChannel"), 16, 0);
    }
    for slot in 1..=8 {
        let p = format!("mod.slot{slot}.");
        t.toggle(format!("{p}on"), false);
        t.choice(format!("{p}source"), MOD_SOURCE_NAMES.len(), 0);
        t.choice(format!("{p}destination"), MOD_DESTINATION_NAMES.len(), 0);
        t.choice(format!("{p}ccNumber"), 128, 1);
        t.choice(format!("{p}ccChannel"), 16, 0);
        t.int(format!("{p}amount"), 0, 100, 0);
        t.int(format!("{p}low"), 0, 100, 0);
        t.int(format!("{p}high"), 0, 100, 100);
    }
    t
}

static TABLE: LazyLock<Table> = LazyLock::new(declare);

/// Description d'un paramètre ; `None` si l'identifiant est inconnu.
pub fn find(id: &str) -> Option<&'static ParamDef> {
    TABLE.index.get(id).map(|&index| &TABLE.defs[index])
}

/// Valeurs courantes de tous les paramètres.
#[derive(Clone, Debug, PartialEq)]
pub struct Params {
    values: Vec<f32>,
    version: u64,
}

impl Default for Params {
    fn default() -> Self {
        Self { values: TABLE.defs.iter().map(|def| def.default).collect(), version: 0 }
    }
}

impl Params {
    /// Change dès qu'une valeur change.
    pub fn version(&self) -> u64 {
        self.version
    }
    pub fn get(&self, id: &str) -> f32 {
        match TABLE.index.get(id) {
            Some(&index) => self.values[index],
            None => panic!("paramètre inconnu : {id}"),
        }
    }
    pub fn int(&self, id: &str) -> i32 {
        round_f32(self.get(id))
    }
    pub fn on(&self, id: &str) -> bool {
        self.get(id) >= 0.5
    }
    /// Les 16, 32 ou 64 valeurs `prefixe1`, `prefixe2`, …
    pub fn steps<const N: usize>(&self, prefix: &str) -> [i32; N] {
        std::array::from_fn(|step| self.int(&format!("{prefix}{}", step + 1)))
    }
    /// Renvoie `true` si la valeur a changé ; un identifiant inconnu est ignoré.
    pub fn set(&mut self, id: &str, value: f32) -> bool {
        let Some(&index) = TABLE.index.get(id) else { return false };
        let value = TABLE.defs[index].snap(value);
        if self.values[index] == value {
            return false;
        }
        self.values[index] = value;
        self.version += 1;
        true
    }
    pub(crate) fn bump(&mut self, version: u64) {
        self.version = version;
    }
    pub fn iter(&self) -> impl Iterator<Item = (&'static str, f32)> {
        TABLE.defs.iter().zip(&self.values).map(|(def, &value)| (def.id.as_str(), value))
    }
}
