//! Tables d'harmonie : gammes, couleurs, accords chromatiques et voicings.

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Scale {
    notes: [i32; 7],
    len: usize,
}

impl Scale {
    const fn new(notes: &[i32]) -> Self {
        let mut result = Self { notes: [0; 7], len: notes.len() };
        let mut i = 0;
        while i < notes.len() {
            result.notes[i] = notes[i];
            i += 1;
        }
        result
    }
    /// Demi-tons depuis la tonique.
    pub fn intervals(&self) -> &[i32] {
        &self.notes[..self.len]
    }
    pub fn len(&self) -> i32 {
        self.len as i32
    }
    pub fn is_empty(&self) -> bool {
        self.len == 0
    }
}

pub struct ChromaticChord {
    /// Texte du menu COLORS.
    pub menu_name: &'static str,
    /// Suffixe du nom d'accord (C + symbol).
    pub symbol: &'static str,
    /// Index dans `CHROMATIC_GROUP_NAMES`.
    pub group: usize,
    pub intervals: &'static [i32],
}

/// Tonalités dans l'ordre du cercle des quintes, comme la roue.
pub const KEY_MIDI: [i32; 12] = [0, 7, 2, 9, 4, 11, 6, 1, 8, 3, 10, 5];

/// Deux modes d'enrichissement (`harmony.colourMode`) : en Diatonic, la couleur
/// empile des notes de la gamme active depuis le degré ; en Chromatic, elle est
/// un type d'accord fixe transposé sur la fondamentale du degré.
pub const COLOUR_MODE_DIATONIC: i32 = 0;
pub const COLOUR_MODE_CHROMATIC: i32 = 1;

pub const DIATONIC_7THS: i32 = 1;
pub const DIATONIC_9THS: i32 = 2;
pub const DIATONIC_11THS: i32 = 3;
pub const DIATONIC_13THS: i32 = 4;
pub const DIATONIC_SUS2: i32 = 5;
pub const DIATONIC_SUS4: i32 = 6;
pub const DIATONIC_6THS: i32 = 7;
pub const DIATONIC_ADD9: i32 = 8;
pub const DIATONIC_6_AND_9: i32 = 9;
pub const DIATONIC_7SUS4: i32 = 10;
pub const DIATONIC_9SUS4: i32 = 11;

pub const CHROMATIC_ELEVENTH: i32 = 17;

/// Ordre des voicings du Pad (version 3). Le Voicing décrit l'écartement des
/// voix ; l'Inversion choisit seulement la note de basse de l'accord de base.
/// Les extensions (9e, 11e, 13e) sont toujours empilées au-dessus. Modifier cet
/// ordre impose une migration.
pub const PAD_SPREAD: i32 = 1;
pub const PAD_OPEN: i32 = 2;
pub const PAD_DROP_2: i32 = 3;
pub const PAD_DROP_3: i32 = 4;
pub const PAD_DROP_2_AND_3: i32 = 5;
pub const PAD_SHELL: i32 = 6;
pub const PAD_ROOTLESS_A: i32 = 7;
pub const PAD_ROOTLESS_B: i32 = 8;
pub const PAD_QUARTAL: i32 = 9;
pub const PAD_GUITAR: i32 = 10;

pub const SCALE_NAMES: [&str; 15] = [
    "Major",
    "Dorian",
    "Phrygian",
    "Lydian",
    "Mixolydian",
    "Minor (Aeolian)",
    "Locrian",
    "Gypsy Min",
    "Harmonic Minor",
    "Minor Pentatonic",
    "Whole Tone",
    "Tonic 2nds",
    "Tonic 3rds",
    "Tonic 4ths",
    "Tonic 6ths",
];

pub const COLOUR_MODE_NAMES: [&str; 2] = ["Diatonic", "Chromatic"];

/// Couleurs diatoniques. L'index est sauvegardé (`harmony.type`) : ajouter à la
/// fin, sinon prévoir une migration (`harmonyColourVersion`).
pub const COLOUR_NAMES: [&str; 12] =
    ["Triads", "7ths", "9ths", "11ths", "13ths", "Sus 2", "Sus 4", "6ths", "Add 9", "6/9", "7sus4", "9sus4"];

/// Rangs dans la gamme depuis le degré (gamme à 7 notes). Un rang >= 7 est une
/// extension (9e, 11e, 13e) que le Pad place au-dessus de l'accord de base.
pub const DIATONIC_COLOUR_STEPS: [&[i32]; 12] = [
    &[0, 2, 4],               // Triads
    &[0, 2, 4, 6],            // 7ths
    &[0, 2, 4, 6, 8],         // 9ths
    &[0, 2, 4, 6, 8, 10],     // 11ths
    &[0, 2, 4, 6, 8, 10, 12], // 13ths (rang 10 = 11e, optionnel)
    &[0, 1, 4],               // Sus 2
    &[0, 3, 4],               // Sus 4
    &[0, 2, 4, 5],            // 6ths
    &[0, 2, 4, 8],            // Add 9
    &[0, 2, 4, 5, 8],         // 6/9
    &[0, 3, 4, 6],            // 7sus4
    &[0, 3, 4, 6, 8],         // 9sus4
];

pub const CHROMATIC_GROUP_NAMES: [&str; 4] = ["Basic chords", "Sevenths & sixths", "Extensions", "Alterations"];

/// Types d'accords chromatiques, en demi-tons depuis la fondamentale. Un
/// intervalle >= 12 est une extension placée au-dessus par le Pad. L'index est
/// sauvegardé (`harmony.chromaticType`) : ajouter à la fin.
pub const CHROMATIC_CHORDS: [ChromaticChord; 34] = [
    ChromaticChord { menu_name: "Major", symbol: "", group: 0, intervals: &[0, 4, 7] },
    ChromaticChord { menu_name: "Minor", symbol: "m", group: 0, intervals: &[0, 3, 7] },
    ChromaticChord { menu_name: "aug", symbol: "aug", group: 0, intervals: &[0, 4, 8] },
    ChromaticChord { menu_name: "dim", symbol: "dim", group: 0, intervals: &[0, 3, 6] },
    ChromaticChord { menu_name: "sus2", symbol: "sus2", group: 0, intervals: &[0, 2, 7] },
    ChromaticChord { menu_name: "sus4", symbol: "sus4", group: 0, intervals: &[0, 5, 7] },
    ChromaticChord { menu_name: "5", symbol: "5", group: 0, intervals: &[0, 7] },
    ChromaticChord { menu_name: "maj7", symbol: "maj7", group: 1, intervals: &[0, 4, 7, 11] },
    ChromaticChord { menu_name: "7", symbol: "7", group: 1, intervals: &[0, 4, 7, 10] },
    ChromaticChord { menu_name: "m7", symbol: "m7", group: 1, intervals: &[0, 3, 7, 10] },
    ChromaticChord { menu_name: "m(maj7)", symbol: "m(maj7)", group: 1, intervals: &[0, 3, 7, 11] },
    ChromaticChord { menu_name: "m7(b5)", symbol: "m7(b5)", group: 1, intervals: &[0, 3, 6, 10] },
    ChromaticChord { menu_name: "dim7", symbol: "dim7", group: 1, intervals: &[0, 3, 6, 9] },
    ChromaticChord { menu_name: "6", symbol: "6", group: 1, intervals: &[0, 4, 7, 9] },
    ChromaticChord { menu_name: "m6", symbol: "m6", group: 1, intervals: &[0, 3, 7, 9] },
    ChromaticChord { menu_name: "6/9", symbol: "6/9", group: 1, intervals: &[0, 4, 7, 9, 14] },
    ChromaticChord { menu_name: "add9", symbol: "add9", group: 2, intervals: &[0, 4, 7, 14] },
    ChromaticChord { menu_name: "m(add9)", symbol: "m(add9)", group: 2, intervals: &[0, 3, 7, 14] },
    ChromaticChord { menu_name: "maj9", symbol: "maj9", group: 2, intervals: &[0, 4, 7, 11, 14] },
    ChromaticChord { menu_name: "9", symbol: "9", group: 2, intervals: &[0, 4, 7, 10, 14] },
    ChromaticChord { menu_name: "m9", symbol: "m9", group: 2, intervals: &[0, 3, 7, 10, 14] },
    ChromaticChord { menu_name: "9sus4", symbol: "9sus4", group: 2, intervals: &[0, 5, 7, 10, 14] },
    ChromaticChord { menu_name: "maj11", symbol: "maj11", group: 2, intervals: &[0, 4, 7, 11, 14, 17] },
    ChromaticChord { menu_name: "m11", symbol: "m11", group: 2, intervals: &[0, 3, 7, 10, 14, 17] },
    ChromaticChord { menu_name: "maj13", symbol: "maj13", group: 2, intervals: &[0, 4, 7, 11, 14, 17, 21] },
    ChromaticChord { menu_name: "13", symbol: "13", group: 2, intervals: &[0, 4, 7, 10, 14, 17, 21] },
    ChromaticChord { menu_name: "m13", symbol: "m13", group: 2, intervals: &[0, 3, 7, 10, 14, 17, 21] },
    ChromaticChord { menu_name: "7(#5)", symbol: "7(#5)", group: 3, intervals: &[0, 4, 8, 10] },
    ChromaticChord { menu_name: "7(b5)", symbol: "7(b5)", group: 3, intervals: &[0, 4, 6, 10] },
    ChromaticChord { menu_name: "7(b9)", symbol: "7(b9)", group: 3, intervals: &[0, 4, 7, 10, 13] },
    ChromaticChord { menu_name: "7(#9)", symbol: "7(#9)", group: 3, intervals: &[0, 4, 7, 10, 15] },
    ChromaticChord { menu_name: "maj7(#11)", symbol: "maj7(#11)", group: 3, intervals: &[0, 4, 7, 11, 18] },
    ChromaticChord { menu_name: "maj9(#11)", symbol: "maj9(#11)", group: 3, intervals: &[0, 4, 7, 11, 14, 18] },
    ChromaticChord { menu_name: "maj13(#11)", symbol: "maj13(#11)", group: 3, intervals: &[0, 4, 7, 11, 14, 18, 21] },
];

pub const PAD_VOICING_NAMES: [&str; 11] = [
    "Close",
    "Spread",
    "Open",
    "Drop 2",
    "Drop 3",
    "Drop 2 & 3",
    "Shell",
    "Rootless A",
    "Rootless B",
    "Quartal",
    "Guitar",
];

pub const PAD_INVERSION_NAMES: [&str; 4] = ["Root Position", "1st Inversion", "2nd Inversion", "3rd Inversion"];

pub const SCALES: [Scale; 15] = [
    Scale::new(&[0, 2, 4, 5, 7, 9, 11]),
    Scale::new(&[0, 2, 3, 5, 7, 9, 10]),
    Scale::new(&[0, 1, 3, 5, 7, 8, 10]),
    Scale::new(&[0, 2, 4, 6, 7, 9, 11]),
    Scale::new(&[0, 2, 4, 5, 7, 9, 10]),
    Scale::new(&[0, 2, 3, 5, 7, 8, 10]),
    Scale::new(&[0, 1, 3, 5, 6, 8, 10]),
    Scale::new(&[0, 2, 3, 6, 7, 8, 10]),
    Scale::new(&[0, 2, 3, 5, 7, 8, 11]),
    Scale::new(&[0, 3, 5, 7, 10]),
    Scale::new(&[0, 2, 4, 6, 8, 10]),
    Scale::new(&[0, 2]),
    Scale::new(&[0, 4]),
    Scale::new(&[0, 5]),
    Scale::new(&[0, 9]),
];

/// Gammes des motifs (source SCALE) en mode chromatique, depuis la fondamentale
/// de l'accord. La première qui contient tout l'accord est retenue : l'ordre va
/// de la plus simple à la plus altérée, et chacune a sept notes.
pub const CHORD_SCALES: [Scale; 14] = [
    Scale::new(&[0, 2, 4, 5, 7, 9, 11]), // Majeure : maj, maj7, 6, sus
    Scale::new(&[0, 2, 4, 5, 7, 9, 10]), // Mixolydien : 7, 9, 13, 9sus4
    Scale::new(&[0, 2, 3, 5, 7, 9, 10]), // Dorien : m, m7, m6, m9
    Scale::new(&[0, 2, 4, 6, 7, 9, 11]), // Lydien : maj7(#11)
    Scale::new(&[0, 2, 3, 5, 7, 9, 11]), // Mineur mélodique : m(maj7)
    Scale::new(&[0, 2, 4, 6, 7, 9, 10]), // Lydien dominant : 7(b5)
    Scale::new(&[0, 2, 4, 6, 8, 9, 11]), // Lydien augmenté : aug
    Scale::new(&[0, 1, 3, 5, 6, 8, 10]), // Locrien : dim, m7(b5)
    Scale::new(&[0, 2, 3, 5, 6, 8, 10]), // Locrien 9 : m9(b5)
    Scale::new(&[0, 1, 3, 4, 6, 8, 10]), // Altérée : 7(#5), 7(b9b13)
    Scale::new(&[0, 1, 4, 5, 7, 8, 10]), // Phrygien dominant : 7(b9)
    Scale::new(&[0, 1, 3, 4, 6, 8, 9]),  // VIIe mode du mineur harmonique : dim7
    Scale::new(&[0, 3, 4, 6, 7, 9, 10]), // Majeure hongroise : 7(#9)
    Scale::new(&[0, 1, 3, 5, 7, 8, 10]), // Phrygien
];

/// Accords de 13e : leur 11e (juste ou augmentée) n'est jouée que si
/// `harmony.eleventh` est actif.
pub fn is_chromatic_thirteenth(index: usize) -> bool {
    CHROMATIC_CHORDS[index].intervals.last() == Some(&21)
}

/// Gamme de l'accord, en demi-tons depuis sa fondamentale. `chord_mask` : bit n =
/// note à n demi-tons ; `key_offset` : fondamentale depuis la tonique (0..11).
/// Un accord de la tonalité (majeure en mode chromatique) garde ses notes.
pub fn chord_scale(chord_mask: u32, key_offset: i32) -> Scale {
    let fits = |scale: &Scale| {
        let mask = scale.intervals().iter().fold(0u32, |mask, &note| mask | 1 << note);
        chord_mask & !mask == 0
    };
    let key = SCALES[0];
    if let Some(degree) = key.intervals().iter().position(|&note| note == key_offset) {
        let mut mode = key;
        for i in 0..7 {
            mode.notes[i] = (key.notes[(degree + i) % 7] - key_offset + 12) % 12;
        }
        if fits(&mode) {
            return mode;
        }
    }
    CHORD_SCALES.into_iter().find(fits).unwrap_or(key)
}
