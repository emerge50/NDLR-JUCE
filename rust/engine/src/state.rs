//! État enregistré d'un projet : lecture, écriture et conversion des anciennes
//! versions. Le format est celui de la version JUCE (XML, avec ou sans l'en-tête
//! binaire de `copyXmlToBinary`).

use crate::harmony::{
    COLOUR_MODE_CHROMATIC, COLOUR_MODE_DIATONIC, DIATONIC_6THS, DIATONIC_7THS, DIATONIC_9SUS4, DIATONIC_9THS,
    DIATONIC_11THS, DIATONIC_13THS, DIATONIC_SUS2, DIATONIC_SUS4, PAD_DROP_2, PAD_DROP_2_AND_3, PAD_DROP_3, PAD_GUITAR,
    PAD_OPEN, PAD_SHELL, PAD_SPREAD,
};
use crate::motif::factory_pattern_value;
use crate::processor::destination as dest;
use crate::util::{index, round_f32};
use crate::{bass, drone, params};

pub const ROOT_TAG: &str = "NDLRState";
const BINARY_MAGIC: u32 = 0x2132_4356;
const PAD_CLOSE: i32 = 0;

/// Valeur numérique d'un attribut.
pub(crate) fn number(text: &str) -> Option<f32> {
    text.trim().parse::<f64>().ok().map(|value| value as f32)
}

/// Élément XML : attributs dans l'ordre et enfants.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Tree {
    pub tag: String,
    pub attributes: Vec<(String, String)>,
    pub children: Vec<Tree>,
}

impl Tree {
    pub fn new(tag: &str) -> Self {
        Self { tag: tag.into(), ..Self::default() }
    }

    pub fn get(&self, name: &str) -> Option<&str> {
        self.attributes.iter().find(|(key, _)| key == name).map(|(_, value)| value.as_str())
    }
    pub fn number(&self, name: &str) -> Option<f32> {
        number(self.get(name)?)
    }
    pub fn int(&self, name: &str, fallback: i32) -> i32 {
        self.number(name).map_or(fallback, |value| value as i32)
    }
    pub fn set(&mut self, name: &str, value: impl ToString) {
        let value = value.to_string();
        match self.attributes.iter_mut().find(|(key, _)| key == name) {
            Some((_, current)) => *current = value,
            None => self.attributes.push((name.into(), value)),
        }
    }
    pub fn remove(&mut self, name: &str) {
        self.attributes.retain(|(key, _)| key != name);
    }
    pub fn child(&self, tag: &str) -> Option<&Tree> {
        self.children.iter().find(|child| child.tag == tag)
    }
    pub fn child_mut(&mut self, tag: &str) -> Option<&mut Tree> {
        self.children.iter_mut().find(|child| child.tag == tag)
    }
    pub fn child_or_new(&mut self, tag: &str) -> &mut Tree {
        let position = self.children.iter().position(|child| child.tag == tag).unwrap_or_else(|| {
            self.children.push(Tree::new(tag));
            self.children.len() - 1
        });
        &mut self.children[position]
    }

    /// Lit un document XML ; `None` s'il est invalide.
    pub fn from_xml(text: &str) -> Option<Tree> {
        fn convert(node: roxmltree::Node) -> Tree {
            Tree {
                tag: node.tag_name().name().into(),
                attributes: node.attributes().map(|a| (a.name().to_string(), a.value().to_string())).collect(),
                children: node.children().filter(|child| child.is_element()).map(convert).collect(),
            }
        }
        roxmltree::Document::parse(text).ok().map(|document| convert(document.root_element()))
    }

    pub fn to_xml(&self) -> String {
        fn escape(out: &mut String, text: &str) {
            for c in text.chars() {
                match c {
                    '&' => out.push_str("&amp;"),
                    '<' => out.push_str("&lt;"),
                    '>' => out.push_str("&gt;"),
                    '"' => out.push_str("&quot;"),
                    '\n' | '\r' | '\t' => out.push_str(&format!("&#{};", c as u32)),
                    c => out.push(c),
                }
            }
        }
        fn write(out: &mut String, tree: &Tree, indent: usize) {
            let pad = "  ".repeat(indent);
            out.push_str(&format!("{pad}<{}", tree.tag));
            for (key, value) in &tree.attributes {
                out.push_str(&format!(" {key}=\""));
                escape(out, value);
                out.push('"');
            }
            if tree.children.is_empty() {
                out.push_str("/>\n");
                return;
            }
            out.push_str(">\n");
            for child in &tree.children {
                write(out, child, indent + 1);
            }
            out.push_str(&format!("{pad}</{}>\n", tree.tag));
        }
        let mut out = String::from("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n\n");
        write(&mut out, self, 0);
        out
    }

    /// Valeur d'un paramètre enregistré.
    fn param(&self, id: &str) -> Option<f32> {
        self.children.iter().find(|child| child.tag == "PARAM" && child.get("id") == Some(id))?.number("value")
    }
    fn param_or(&self, id: &str, fallback: f32) -> f32 {
        self.param(id).unwrap_or(fallback)
    }
    fn param_int(&self, id: &str, fallback: i32) -> i32 {
        round_f32(self.param_or(id, fallback as f32))
    }
    fn write_param(&mut self, id: &str, value: f32) {
        let position = self.children.iter().position(|child| child.tag == "PARAM" && child.get("id") == Some(id));
        let node = match position {
            Some(position) => &mut self.children[position],
            None => {
                let mut node = Tree::new("PARAM");
                node.set("id", id);
                self.children.push(node);
                self.children.last_mut().unwrap()
            }
        };
        node.set("value", format!("{value:?}"));
    }
}

/// Lit un projet enregistré par l'une ou l'autre version de l'application.
pub fn parse(data: &[u8]) -> Option<Tree> {
    let word = |at: usize| data.get(at..at + 4).map(|b| u32::from_le_bytes(b.try_into().unwrap()));
    let text = if word(0) == Some(BINARY_MAGIC) {
        let length = (word(4)? as usize).min(data.len() - 8);
        &data[8..8 + length]
    } else {
        data
    };
    let text = std::str::from_utf8(text).ok()?.trim_end_matches('\0');
    Tree::from_xml(text).filter(|tree| tree.tag == ROOT_TAG)
}

/// Fichier relisible par la version JUCE (`getXmlFromBinary`).
pub fn to_binary(tree: &Tree) -> Vec<u8> {
    let xml = tree.to_xml();
    let mut data = Vec::with_capacity(xml.len() + 9);
    data.extend(BINARY_MAGIC.to_le_bytes());
    data.extend((xml.len() as u32).to_le_bytes());
    data.extend(xml.as_bytes());
    data.push(0);
    data
}

/// Versions des conversions, notées dans chaque projet enregistré.
const VERSIONS: [(&str, i32); 8] = [
    ("modDestinationOrderVersion", 3),
    ("lfoRateUnitVersion", 1),
    ("lfoDivisionOrderVersion", 1),
    ("padInversionModeVersion", 3),
    ("padVoicingVersion", 3),
    ("patternGateVersion", 1),
    ("dronePatternVersion", 4),
    ("harmonyColourVersion", 1),
];

pub fn mark_current(tree: &mut Tree) {
    for (name, version) in VERSIONS {
        tree.set(name, version);
    }
}

/// Convertit un projet d'une ancienne version.
pub fn migrate(state: &mut Tree) {
    migrate_colours(state);
    migrate_bass(state);
    migrate_pattern_gates(state);
    migrate_pad(state);
    migrate_lfos(state);
    migrate_destinations(state);
    migrate_user_patterns(state);
    migrate_perlin(state);
    mark_current(state);
}

/// L'ancienne liste unique de couleurs est répartie entre les couleurs
/// diatoniques et les types chromatiques les plus proches.
fn migrate_colours(state: &mut Tree) {
    if state.int("harmonyColourVersion", 0) >= 1 {
        return;
    }
    const D: i32 = COLOUR_MODE_DIATONIC;
    const C: i32 = COLOUR_MODE_CHROMATIC;
    // (mode, couleur diatonique, type chromatique)
    const LEGACY: [(i32, i32, i32); 11] = [
        (D, 0, 0),
        (D, DIATONIC_7THS, 0),
        (D, DIATONIC_9THS, 0),
        (D, DIATONIC_11THS, 0),
        (D, DIATONIC_13THS, 0),
        (D, DIATONIC_SUS4, 0),
        (D, DIATONIC_6THS, 0),
        (C, DIATONIC_9THS, 20),  // Cm9
        (C, DIATONIC_9SUS4, 21), // C9sus4
        (C, DIATONIC_7THS, 8),   // C7
        (D, DIATONIC_SUS2, 0),
    ];
    let (mode, diatonic, chromatic) = LEGACY[index(state.param_int("harmony.type", 0), LEGACY.len())];
    state.write_param("harmony.type", diatonic as f32);
    state.write_param("harmony.colourMode", mode as f32);
    state.write_param("harmony.chromaticType", chromatic as f32);
}

/// Pas joués et durée du pattern équivalent à un ancien TRIGGER.
fn legacy_trigger_pattern(trigger: i32) -> (i32, [i32; 16]) {
    let mut pattern = [0; 16];
    let (length, steps): (i32, &[usize]) = match trigger {
        1 | 9 => {
            pattern = [2; 16];
            (16, &[0])
        }
        7 | 15 => (3, &[0]),
        8 | 16 => (5, &[0]),
        17 => (8, &[0, 3, 5, 7]),
        18 => (8, &[3, 5, 6]),
        19 => (8, &[0, 3, 4, 6]),
        _ => (
            4,
            match if trigger <= 8 { trigger - 1 } else { trigger - 9 } {
                1 => &[0],
                2 => &[0, 1],
                3 => &[0, 2],
                4 => &[1, 3],
                5 => &[0, 1, 2, 3],
                _ => &[],
            },
        ),
    };
    for &step in steps {
        pattern[step] = 1;
    }
    (length, pattern)
}

/// Pas LEGACY TIE qui suivent chaque note : ils deviennent sa longueur.
fn extensions(states: [i32; 16]) -> [i32; 16] {
    std::array::from_fn(|step| {
        if states[step] != 1 {
            return 0;
        }
        states[step + 1..].iter().take_while(|&&state| state == 2).count() as i32
    })
}

fn migrate_bass(state: &mut Tree) {
    let version = state.int("dronePatternVersion", 0);
    if version < 1 {
        let trigger = state.param_int("drone.trigger", 9).clamp(1, 19);
        let velocity = state.param_or("drone.velocity", 90.0).clamp(1.0, 127.0);
        let (length, pattern) = legacy_trigger_pattern(trigger);
        state.write_param("drone.source", if trigger >= 9 { 1.0 } else { 0.0 });
        state.write_param("drone.patternLength", length as f32);
        state.write_param("drone.patternSlot", 1.0);
        for (step, &value) in pattern.iter().enumerate() {
            let number = step + 1;
            state.write_param(&format!("drone.patternState{number}"), value as f32);
            state.write_param(&format!("drone.patternVelocity{number}"), velocity);
            state.write_param(&format!("drone.patternGate{number}"), 127.0);
        }
    }

    if version < 2 {
        let states =
            std::array::from_fn(|step| state.param_int(&format!("drone.patternState{}", step + 1), (step == 0) as i32));
        for (step, extension) in extensions(states).into_iter().enumerate() {
            let number = step + 1;
            state.write_param(&format!("drone.patternState{number}"), (states[step] == 1) as i32 as f32);
            state.write_param(&format!("drone.patternExtension{number}"), extension as f32);
            state.write_param(&format!("drone.patternModifier{number}"), drone::NONE as f32);
        }
        for_each_bass_memory(state, |memory| {
            let states = std::array::from_fn(|step| memory.int(&format!("state{}", step + 1), (step == 0) as i32));
            for (step, extension) in extensions(states).into_iter().enumerate() {
                let number = step + 1;
                memory.set(&format!("state{number}"), (states[step] == 1) as i32);
                memory.set(&format!("extension{number}"), extension);
                memory.set(&format!("modifier{number}"), drone::NONE);
            }
        });
    }

    if version < 3 {
        for step in 1..=16 {
            let id = format!("drone.patternModifier{step}");
            let legacy = state.param_int(&id, 0);
            state.write_param(&id, drone::migrate_legacy(legacy) as f32);
        }
        for_each_bass_memory(state, |memory| {
            for step in 1..=16 {
                let name = format!("modifier{step}");
                let legacy = memory.int(&name, 0);
                memory.set(&name, drone::migrate_legacy(legacy));
            }
        });
    }

    if version < 4 {
        // CHORD transposait librement depuis la fondamentale de l'accord : c'est
        // désormais le rôle de CHROMATIC, qui garde le son des anciens patterns.
        let convert = |source: i32| if source == bass::SOURCE_KEY { source } else { bass::SOURCE_CHROMATIC };
        let source = convert(state.param_int("drone.source", 1));
        state.write_param("drone.source", source as f32);
        for_each_bass_memory(state, |memory| {
            let source = convert(memory.int("source", 1));
            memory.set("source", source);
        });
    }
}

fn for_each_bass_memory(state: &mut Tree, mut change: impl FnMut(&mut Tree)) {
    if let Some(memories) = state.child_mut("DronePatternMemories") {
        for memory in memories.children.iter_mut().filter(|child| child.tag.starts_with("User")) {
            change(memory);
        }
    }
}

/// GATE, commun au motif, devient une durée par pas.
fn migrate_pattern_gates(state: &mut Tree) {
    if state.int("patternGateVersion", 0) >= 1 {
        return;
    }
    for motif in 1..=2 {
        let gate = state.param_or(&format!("motif{motif}.gate"), 102.0).clamp(5.0, 127.0);
        for step in 1..=16 {
            state.write_param(&format!("motif{motif}.patternGate{step}"), gate);
        }
    }
    for slot in 1..=20 {
        for step in 1..=16 {
            state.write_param(&format!("pattern.user{slot}.gate{step}"), 102.0);
        }
    }
}

/// Voicing de la version 1 (None, Dynamic, Grouping, Open 1 à 3, Guitar, Drop 2,
/// 3, 4, 2 & 3, Voicing Lock) dans la liste de la version 2, où 11 = Voice Leading.
fn legacy_voicing(voicing: i32, inversion: i32) -> i32 {
    const VOICINGS: [i32; 12] = [
        PAD_CLOSE,
        PAD_SPREAD,
        PAD_CLOSE,
        PAD_OPEN,
        PAD_SPREAD,
        PAD_SPREAD,
        PAD_GUITAR,
        PAD_DROP_2,
        PAD_DROP_3,
        PAD_OPEN,
        PAD_DROP_2_AND_3,
        11,
    ];
    match (voicing, inversion) {
        (0, 3) => PAD_DROP_2,
        (0, 4) => PAD_DROP_2_AND_3,
        (0, 5) => PAD_SHELL,
        (0, 6) => PAD_SPREAD,
        _ => VOICINGS[index(voicing, VOICINGS.len())],
    }
}

fn migrate_pad(state: &mut Tree) {
    let inversion_version = state.int("padInversionModeVersion", 0);
    if inversion_version < 2 {
        let mut inversion = state.param_int("pad.inversionMode", 0);
        if inversion_version < 1 && state.param_or("pad.invert", 0.0) >= 0.5 {
            inversion = 3;
        }
        // L'ancien mode AUTO n'a pas d'équivalent.
        if inversion == 3 {
            inversion = 0;
        }
        state.write_param("pad.inversionMode", inversion.clamp(0, 6) as f32);
    }

    let mut voicing_version = state.int("padVoicingVersion", 0);
    if voicing_version < 1 {
        const SPREADS: [i32; 6] = [0, 3, 2, 1, 3, 2];
        let spread = state.param_int("pad.spread", 1).clamp(1, 6);
        state.write_param("pad.voicing", SPREADS[spread as usize - 1] as f32);
        state.write_param("pad.register", 2.0);
        voicing_version = 1;
    }

    // Version 2 : nouvelle liste de voicings et inversions réduites à quatre. Les
    // anciennes inversions spéciales deviennent des voicings si le voicing était None.
    if voicing_version < 2 || inversion_version < 3 {
        let mut voicing = state.param_int("pad.voicing", 0).clamp(0, 11);
        let mut inversion = state.param_int("pad.inversionMode", 0).clamp(0, 6);
        if voicing_version < 2 {
            voicing = legacy_voicing(voicing, inversion);
        }
        if inversion_version < 3 && inversion > 2 {
            inversion = 0;
        }
        state.write_param("pad.voicing", voicing as f32);
        state.write_param("pad.inversionMode", inversion as f32);
    }

    // Version 3 : Voice Leading devient une option.
    if voicing_version < 3 && state.param_int("pad.voicing", 0) >= 11 {
        state.write_param("pad.voicing", PAD_CLOSE as f32);
        state.write_param("pad.voiceLeading", 1.0);
    }
}

fn migrate_lfos(state: &mut Tree) {
    // Le RATE libre était une période en secondes ; il est en hertz.
    if state.int("lfoRateUnitVersion", 0) < 1 {
        for lfo in 1..=3 {
            let id = format!("mod.lfo{lfo}.rate");
            let (low, high) = params::LFO_RATE_RANGE;
            let rate = (1.0 / state.param_or(&id, 4.0).max(0.001)).clamp(low, high);
            state.write_param(&id, rate);
        }
    }
    // 64 et 32 mesures ont été ajoutées en tête des divisions SYNC.
    if state.int("lfoDivisionOrderVersion", 0) < 1 {
        for lfo in 1..=3 {
            let id = format!("mod.lfo{lfo}.division");
            let division = state.param_or(&id, 4.0).clamp(0.0, 8.0) + 2.0;
            state.write_param(&id, division);
        }
    }
}

/// Les destinations de modulation ont changé d'ordre deux fois.
fn migrate_destinations(state: &mut Tree) {
    let version = state.int("modDestinationOrderVersion", 0);
    if version >= 3 {
        return;
    }
    const PERLIN_TAIL: [i32; 8] = [
        dest::PERLIN_ZOOM,
        dest::PERLIN_SPACING,
        dest::PERLIN_ROUGHNESS,
        dest::PERLIN_PERSISTENCE,
        dest::PERLIN_SEED,
        dest::PERLIN_RESOLUTION,
        dest::PERLIN_BRIGHTNESS,
        dest::MIDI_CC,
    ];
    const M1: i32 = dest::MOTIF_1;
    const M2: i32 = dest::MOTIF_2;
    use dest::motif::*;
    const FIRST_LIST: [i32; 36] = [
        0,
        1,
        2,
        3,
        4,
        dest::PAD_REGISTER,
        dest::PAD_INVERSION,
        dest::PAD_VOICING,
        dest::PAD_STRUM,
        dest::BASS_POSITION,
        dest::BASS_TYPE,
        dest::BASS_LENGTH,
        M1 + POSITION,
        M1 + PATTERN,
        M1 + LENGTH,
        M1 + VARIATION,
        M1 + DIVISION,
        M1 + VELOCITY,
        M2 + POSITION,
        M2 + PATTERN,
        M2 + LENGTH,
        M2 + VARIATION,
        M2 + DIVISION,
        M2 + VELOCITY,
        dest::PAD_VELOCITY,
        dest::PAD_ON,
        dest::BASS_ON,
        M1 + GATE,
        M1 + ACCENT,
        M1 + RHYTHM,
        M1 + ON,
        M2 + GATE,
        M2 + ACCENT,
        M2 + RHYTHM,
        M2 + ON,
        dest::MIDI_CC,
    ];
    // Version 1 : ACTIVE PATTERN PITCH n'existait pas encore.
    let from_version_1 = |saved: i32| match saved.clamp(0, 43) {
        saved @ 0..=18 => saved,
        saved @ 19..=28 => saved + 1,
        saved @ 29..=35 => saved + 2,
        saved => PERLIN_TAIL[saved as usize - 36],
    };
    // Version 2 : seules les destinations Perlin et MIDI CC ont bougé.
    let from_version_2 = |saved: i32| {
        if saved < dest::PERLIN_ZOOM {
            saved.max(0)
        } else {
            PERLIN_TAIL[index(saved - dest::PERLIN_ZOOM, PERLIN_TAIL.len())]
        }
    };
    for slot in 1..=8 {
        let id = format!("mod.slot{slot}.destination");
        let saved = state.param_int(&id, 0);
        let current = match version {
            ..1 => FIRST_LIST[index(saved, FIRST_LIST.len())],
            1 => from_version_1(saved),
            _ => from_version_2(saved),
        };
        state.write_param(&id, current as f32);
    }
}

/// Les deux motifs avaient chacun leur banque User ; la première utilisée gagne.
fn migrate_user_patterns(state: &mut Tree) {
    for slot in 1..=20 {
        let shared = format!("pattern.user{slot}.");
        let used = |prefix: &str| state.param_or(&format!("{prefix}used"), 0.0) >= 0.5;
        if used(&shared) {
            continue;
        }
        let Some(source) = [1, 2].map(|motif| format!("motif{motif}.user{slot}.")).into_iter().find(|p| used(p)) else {
            continue;
        };
        for step in 1..=16 {
            let value = state.param_or(&format!("{source}step{step}"), factory_pattern_value(0, step - 1) as f32);
            state.write_param(&format!("{shared}step{step}"), value);
        }
        state.write_param(&format!("{shared}used"), 1.0);
    }
}

/// L'ancienne interface Perlin réservait les patterns User 39 et 40.
fn migrate_perlin(state: &mut Tree) {
    if state.param_or("perlin.on", 0.0) < 0.5 {
        return;
    }
    for (motif, reserved) in [(1, 38), (2, 39)] {
        let pattern = format!("motif{motif}.pattern");
        if state.param_or(&format!("perlin.m{motif}"), 0.0) >= 0.5 && state.param_int(&pattern, 0) == reserved {
            let previous = state.param_or(&format!("perlin.previousM{motif}Pattern"), 0.0);
            state.write_param(&pattern, previous);
        }
    }
}
