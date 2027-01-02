//! Notes et nom de l'accord courant, voicings du Pad.

use crate::harmonic;
use crate::harmony::{self, *};
use crate::pad_style;
use crate::sequencer::{self, NoteSet, PanelChord, notes_of};
use crate::util::{index, round_f64};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct HarmonySettings {
    pub root: i32,
    pub scale: i32,
    pub degree: i32,
    /// Couleur diatonique (`harmony.type`).
    pub chord_type: i32,
    /// Change à chaque note MIDI qui redéclenche l'accord.
    pub trigger_counter: i32,
    pub colour_mode: i32,
    pub chromatic_type: i32,
    /// Jouer la 11e des accords de 13e.
    pub play_eleventh: bool,
    /// Accord complet choisi par Harmonic Engine 2 : il remplace le degré et la
    /// couleur, mais pas la gamme. -1 = aucun.
    pub engine_chord: i32,
    /// Notes exactes d'un pas saisi au clavier : elles remplacent l'accord, mais pas
    /// la gamme. 0 = aucune.
    pub notes: NoteSet,
}

impl Default for HarmonySettings {
    fn default() -> Self {
        Self {
            root: 0,
            scale: 0,
            degree: 0,
            chord_type: 0,
            trigger_counter: 0,
            colour_mode: 0,
            chromatic_type: 0,
            play_eleventh: true,
            engine_chord: -1,
            notes: 0,
        }
    }
}

/// Notes de l'accord : intervalles en demi-tons depuis la fondamentale, triés ;
/// un intervalle >= 12 est une extension (9e, 11e, 13e) que le Pad place
/// au-dessus de l'accord de base.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct ChordTones {
    pub root_class: i32,
    pub intervals: Vec<i32>,
}

impl ChordTones {
    fn add(&mut self, interval: i32) {
        if self.intervals.len() < 7 && !self.intervals.iter().any(|other| other % 12 == interval % 12) {
            self.intervals.push(interval);
        }
    }
    /// Classes de hauteurs (0..11) de l'accord.
    pub fn classes(&self) -> [bool; 12] {
        let mut classes = [false; 12];
        for interval in &self.intervals {
            classes[((self.root_class + interval) % 12) as usize] = true;
        }
        classes
    }
}

// Formules NDLR-Max (rangs dans la gamme) pour les gammes qui n'ont pas 7 notes.
// Types : 0 triade, 1 7e, 2 sus2, 3 sus4, 4 6te, 6 add9, 7 9e, 12 11e, 13 13e.
const FORMULAS_6: [&[i32]; 14] = [
    &[0, 2, 4],
    &[0, 2, 4, 5],
    &[0, 1, 4],
    &[0, 3, 4],
    &[0, 2, 4, 5],
    &[0, 1, 2, 4],
    &[0, 2, 4, 7],
    &[0, 2, 4, 5, 7],
    &[0, 3, 5],
    &[0, 3],
    &[0, 2, 5],
    &[0, 3, 7],
    &[0, 1, 2, 3, 4, 5],
    &[0, 1, 2, 3, 4, 5, 7],
];
const FORMULAS_5: [&[i32]; 14] = [
    &[0, 1, 3],
    &[0, 1, 3, 4],
    &[0, 1, 3],
    &[0, 2, 3],
    &[0, 1, 3, 4],
    &[0, 1, 2, 3],
    &[0, 1, 3, 5],
    &[0, 1, 3, 4, 5],
    &[0, 2, 4],
    &[0, 3],
    &[0, 1, 4],
    &[0, 3, 6],
    &[0, 1, 2, 3, 4],
    &[0, 1, 2, 3, 4, 5],
];

const SHARP_NAMES: [&str; 12] = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"];
const FLAT_NAMES: [&str; 12] = ["C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"];

impl HarmonySettings {
    /// En mode chromatique, le menu des gammes est inactif et les degrés suivent
    /// la gamme majeure (index 0).
    pub fn effective_scale(&self) -> i32 {
        if self.colour_mode != 0 { 0 } else { self.scale }
    }
    pub fn active_scale(&self) -> Scale {
        SCALES[index(self.effective_scale(), SCALES.len())]
    }
    /// Classe de hauteur (0..11) de la tonique.
    pub fn key_class(&self) -> i32 {
        KEY_MIDI[index(self.root, 12)]
    }

    /// Accord d'un pas du Chords Sequencer, avec ses notes s'il a été saisi au clavier.
    pub fn apply_step(&mut self, code: i32, notes: NoteSet) {
        self.apply_step_chord(code);
        if sequencer::is_step_chord(code) {
            self.notes = notes;
        }
    }

    /// Accord du panneau, dans la tonalité et le mode de couleur actuels, dont les
    /// notes sont les plus proches de `notes`.
    pub fn closest_chord(&self, notes: NoteSet) -> PanelChord {
        let wanted = classes_of(notes);
        let root = recognise(notes).map_or_else(|| bass_class(notes), |(root, _)| root);
        let chromatic = self.colour_mode == COLOUR_MODE_CHROMATIC;
        let kinds = if chromatic { CHROMATIC_CHORDS.len() } else { COLOUR_NAMES.len() } as i32;
        let degrees = self.active_scale().len().min(7);
        (0..kinds)
            .flat_map(|kind| (0..degrees).map(move |degree| (kind, degree)))
            .map(|(kind, degree)| PanelChord { degree, colour_mode: self.colour_mode, kind, eleventh: true })
            .min_by_key(|chord| {
                let mut harmony = *self;
                harmony.apply_step_chord(chord.encode());
                let tones = harmony.chord_tones();
                let missed = (0..12).filter(|&class| tones.classes()[class] != wanted[class]).count();
                2 * missed + (tones.root_class != root) as usize
            })
            .expect("une gamme a au moins un degré")
    }

    /// Remplace le degré, la couleur et la tonalité par ceux d'un pas du
    /// séquenceur ou d'un accord de Harmonic Engine 2.
    pub fn apply_step_chord(&mut self, code: i32) {
        self.notes = 0;
        self.engine_chord = if sequencer::is_engine_chord(code) { sequencer::base_chord(code) } else { -1 };
        if !sequencer::is_step_chord(code) {
            return;
        }
        if sequencer::has_own_tonality(code) {
            self.root = sequencer::step_root(code);
            self.scale = sequencer::step_scale(code);
        }
        self.degree = sequencer::step_degree(code);
        if let Some(chord) = PanelChord::decode(code) {
            self.colour_mode = chord.colour_mode;
            if chord.colour_mode == COLOUR_MODE_CHROMATIC {
                self.chromatic_type = chord.kind;
            } else {
                self.chord_type = chord.kind;
            }
            self.play_eleventh = chord.eleventh;
        }
    }

    pub fn chord_tones(&self) -> ChordTones {
        let scale = self.active_scale();
        let notes = scale.intervals();
        let key_class = self.key_class();
        if self.notes != 0 {
            let classes = classes_of(self.notes);
            let root_class = recognise(self.notes).map_or_else(|| bass_class(self.notes), |(root, _)| root);
            let present = |interval: &i32| classes[((root_class + interval) % 12) as usize];
            return ChordTones { root_class, intervals: (0..12).filter(present).collect() };
        }
        if harmonic::is_valid_chord(self.engine_chord) {
            return ChordTones {
                root_class: (key_class + harmonic::degree_of(self.engine_chord).offset) % 12,
                intervals: harmonic::voicing_of(self.engine_chord).intervals.to_vec(),
            };
        }
        let degree = self.degree.clamp(0, 6) % scale.len();
        let root_pitch = notes[degree as usize];
        let mut tones = ChordTones { root_class: (key_class + root_pitch) % 12, intervals: Vec::with_capacity(7) };

        if self.colour_mode == COLOUR_MODE_CHROMATIC {
            let kind = index(self.chromatic_type, CHROMATIC_CHORDS.len());
            for &interval in CHROMATIC_CHORDS[kind].intervals {
                let eleventh = interval == CHROMATIC_ELEVENTH || interval == CHROMATIC_ELEVENTH + 1;
                if !(eleventh && is_chromatic_thirteenth(kind) && !self.play_eleventh) {
                    tones.add(interval);
                }
            }
        } else {
            let colour = self.chord_type.clamp(0, COLOUR_NAMES.len() as i32 - 1);
            let mut add_steps = |steps: &[i32]| {
                for step in steps {
                    let at = degree + step;
                    tones.add(notes[(at % scale.len()) as usize] + 12 * (at / scale.len()) - root_pitch);
                }
            };
            match scale.len() {
                7 => {
                    for &step in DIATONIC_COLOUR_STEPS[colour as usize] {
                        if !(colour == DIATONIC_13THS && step == 10 && !self.play_eleventh) {
                            add_steps(&[step]);
                        }
                    }
                }
                2 => add_steps(&[0, 1]),
                len => {
                    let f = if len == 5 { &FORMULAS_5 } else { &FORMULAS_6 };
                    // Une seule note d'une formule, si elle en a assez.
                    let one = |kind: usize, at: usize| f[kind].get(at..at + 1).unwrap_or(&[]);
                    match colour {
                        DIATONIC_7THS => add_steps(f[1]),
                        DIATONIC_9THS => add_steps(f[7]),
                        DIATONIC_11THS => add_steps(f[12]),
                        DIATONIC_13THS => add_steps(f[13]),
                        DIATONIC_SUS2 => add_steps(f[2]),
                        DIATONIC_SUS4 => add_steps(f[3]),
                        DIATONIC_6THS => add_steps(f[4]),
                        DIATONIC_ADD9 => add_steps(f[6]),
                        DIATONIC_6_AND_9 => {
                            add_steps(f[4]);
                            add_steps(f[6]);
                        }
                        DIATONIC_7SUS4 | DIATONIC_9SUS4 => {
                            add_steps(f[3]);
                            add_steps(one(1, 3));
                            if colour == DIATONIC_9SUS4 {
                                add_steps(one(7, 4));
                            }
                        }
                        _ => add_steps(f[0]),
                    }
                    if colour == DIATONIC_13THS && !self.play_eleventh {
                        // 11e : quarte juste, sinon quarte augmentée si la quinte
                        // juste est là.
                        let find = |interval| tones.intervals.iter().position(|other| other % 12 == interval);
                        if let Some(at) = find(5).or_else(|| find(7).and_then(|_| find(6))) {
                            tones.intervals.remove(at);
                        }
                    }
                }
            }
        }
        tones.intervals.sort_unstable();
        tones
    }

    /// Gamme de la source SCALE et sa fondamentale. En mode chromatique, elle suit
    /// l'accord et part de sa fondamentale ; sinon c'est la gamme choisie, depuis
    /// la tonique.
    pub fn source_scale(&self, tones: &ChordTones) -> (Scale, i32) {
        let key_class = self.key_class();
        if self.colour_mode == COLOUR_MODE_CHROMATIC {
            let mask = tones.intervals.iter().fold(0, |mask, interval| mask | 1 << (interval % 12));
            return (harmony::chord_scale(mask, (tones.root_class - key_class + 12) % 12), tones.root_class);
        }
        (self.active_scale(), key_class)
    }

    /// Note MIDI d'une valeur de pattern (1 et plus) pour un type de pattern
    /// (0 Chord, 1 Scale, 2 Chromatic) et un registre (0..4).
    pub fn midi_note(&self, pattern_type: i32, position: i32, value: i32) -> i32 {
        const RANGE_STARTS: [i32; 5] = [12, 24, 48, 60, 72];
        const RANGE_ENDS: [i32; 5] = [47, 59, 71, 83, 95];
        let tones = self.chord_tones();
        let register = index(position, 5);
        let value = value.max(1);

        if pattern_type == 1 {
            // Les valeurs sont des degrés de la gamme depuis une tonique fixe :
            // 1..7 joue toujours une gamme complète, puis les octaves suivantes.
            let (scale, root_class) = self.source_scale(&tones);
            let step = value - 1;
            let note = 36
                + register as i32 * 12
                + root_class
                + scale.intervals()[(step % scale.len()) as usize]
                + step / scale.len() * 12;
            return note.clamp(0, 127);
        }

        let classes = tones.classes();
        let in_chord = |note: &i32| classes[(note % 12) as usize];
        let Some(lowest) = (RANGE_STARTS[register]..=RANGE_ENDS[register]).find(in_chord) else {
            return 48;
        };
        if pattern_type == 2 {
            return (lowest + value - 1).clamp(0, 127);
        }
        // Notes successives de l'accord, jusqu'en haut du clavier MIDI.
        (lowest..=127).filter(in_chord).take(value as usize).last().unwrap_or(48)
    }

    /// Nom usuel de l'accord réellement joué (Cmaj7, Cm7, C7, Bm7b5, C13...).
    pub fn chord_name(&self) -> String {
        let tones = self.chord_tones();
        let classes = tones.classes();
        let scale = self.active_scale();
        let key_class = self.key_class();
        let pitch = |interval: i32| ((key_class + interval) % 12) as usize;

        // Dièses ou bémols : on garde l'orthographe où les notes de la gamme
        // utilisent le moins de fois la même lettre (C Lydian : F#, pas Gb ; C
        // mineur : Eb, pas D#). À égalité, les tonalités G à B prennent des dièses.
        let repeated_letters = |names: &[&str; 12]| {
            let mut letters: Vec<u8> = scale.intervals().iter().map(|&i| names[pitch(i)].as_bytes()[0]).collect();
            letters.sort_unstable();
            letters.windows(2).filter(|pair| pair[0] == pair[1]).count()
        };
        let (sharps, flats) = (repeated_letters(&SHARP_NAMES), repeated_letters(&FLAT_NAMES));
        let use_sharps = if sharps != flats { sharps < flats } else { (1..=5).contains(&self.root) };
        let names = if use_sharps { &SHARP_NAMES } else { &FLAT_NAMES };

        if self.notes != 0 {
            return notes_name(self.notes, names);
        }
        if harmonic::is_valid_chord(self.engine_chord) {
            // bIII, bVI, subV... : une fondamentale hors gamme s'écrit en bémol.
            let root = tones.root_class as usize;
            let in_scale = scale.intervals().iter().any(|&i| pitch(i) == root);
            let names = if in_scale { names } else { &FLAT_NAMES };
            return format!("{}{}", names[root], harmonic::voicing_of(self.engine_chord).symbol);
        }

        let degree = self.degree.clamp(0, 6) % scale.len();
        let root = pitch(scale.intervals()[degree as usize]);
        let mut name = names[root].to_string();

        // Mode chromatique : le nom est celui du type d'accord choisi.
        if self.colour_mode == COLOUR_MODE_CHROMATIC {
            let kind = index(self.chromatic_type, CHROMATIC_CHORDS.len());
            let symbol = CHROMATIC_CHORDS[kind].symbol;
            if is_chromatic_thirteenth(kind) && !self.play_eleventh {
                return name + &symbol.replace("(#11)", "") + "(no 11)";
            }
            return name + symbol;
        }

        let has = |interval: usize| classes[(root + interval) % 12];
        if classes.iter().filter(|present| **present).count() <= 2 {
            // Gammes « Tonic » : simple dyade.
            if let Some(interval) = (1..12).find(|&interval| has(interval)) {
                name = format!("{name} + {}", names[(root + interval) % 12]);
            }
            return name;
        }

        let major_third = has(4);
        let minor_third = has(3) && !major_third;
        let perfect_fifth = has(7);
        let flat_fifth = has(6) && !perfect_fifth;
        let sharp_fifth = has(8) && !perfect_fifth;
        let major_seventh = has(11);
        let minor_seventh = has(10);
        let has_seventh = major_seventh || minor_seventh;
        let diminished_seventh = minor_third && flat_fifth && has(9) && !has_seventh;
        let ninth = has(2) && (major_third || minor_third || has(5));
        let eleventh = has(5) && (major_third || minor_third);

        // Extension la plus haute présente au-dessus de la septième.
        let extension = match () {
            _ if !has_seventh => "7",
            _ if has(9) => "13",
            _ if eleventh => "11",
            _ if ninth => "9",
            _ => "7",
        };

        if !major_third && !minor_third {
            if minor_seventh {
                name += if ninth && has(5) { "9" } else { "7" };
            } else if major_seventh {
                name += "maj7";
            }
            name += if has(5) {
                "sus4"
            } else if has(2) {
                "sus2"
            } else {
                ""
            };
            return name;
        }

        if minor_third {
            if diminished_seventh {
                return name + "dim7";
            }
            if flat_fifth && minor_seventh {
                return name + "m" + extension + "b5";
            }
            name += if flat_fifth && !has_seventh { "dim" } else { "m" };
            if major_seventh {
                name += &format!("(maj{extension})");
            } else if minor_seventh {
                name += extension;
            } else if has(9) {
                name += "6";
            }
        } else {
            if sharp_fifth && !has_seventh {
                name += "aug";
            }
            if major_seventh {
                name += "maj";
                name += extension;
            } else if minor_seventh {
                name += extension;
            } else if has(9) {
                name += "6";
            }
            if flat_fifth {
                name += "(b5)";
            }
            if sharp_fifth && has_seventh {
                name += "(#5)";
            }
        }
        if !has_seventh {
            if ninth && has(9) && name.ends_with('6') {
                name += "/9";
            } else if ninth {
                name += if minor_third { "(add9)" } else { "add9" };
            }
            if eleventh {
                name += "add11";
            }
        } else {
            // Extensions altérées présentes dans l'accord.
            for (present, text) in [
                (has(1), "(b9)"),
                (has(3) && major_third, "(#9)"),
                (has(6) && perfect_fifth, "(#11)"),
                (has(8) && perfect_fifth, "(b13)"),
            ] {
                if present {
                    name += text;
                }
            }
        }
        name
    }
}

fn bass_class(notes: NoteSet) -> i32 {
    notes_of(notes).next().unwrap_or(0) % 12
}
fn classes_of(notes: NoteSet) -> [bool; 12] {
    let mut classes = [false; 12];
    for note in notes_of(notes) {
        classes[(note % 12) as usize] = true;
    }
    classes
}

/// Fondamentale (0..11) et symbole de l'accord que forment ces notes. La basse est
/// essayée en premier : C E G A est un C6, et A C E G un Am7. La quinte d'un accord de
/// quatre notes ou plus peut manquer.
fn recognise(notes: NoteSet) -> Option<(i32, &'static str)> {
    let bass = bass_class(notes);
    let classes = classes_of(notes);
    let mask = |root: i32| {
        (0..12).filter(|i| classes[((root + i) % 12) as usize]).fold(0u32, |mask, interval| mask | 1 << interval)
    };
    const FIFTH: u32 = 1 << 7;
    [0, FIFTH].into_iter().find_map(|omitted| {
        (0..12).map(|up| (bass + up) % 12).find_map(|root| {
            CHROMATIC_CHORDS.iter().find_map(|chord| {
                let full = chord.intervals.iter().fold(0u32, |mask, interval| mask | 1 << (interval % 12));
                let fits = full & !omitted == mask(root)
                    && (omitted == 0 || (chord.intervals.len() > 3 && full & omitted != 0));
                fits.then_some((root, chord.symbol))
            })
        })
    })
}

/// « C/E » pour un accord renversé ; les notes elles-mêmes si elles ne forment pas un
/// accord connu.
fn notes_name(notes: NoteSet, names: &[&str; 12]) -> String {
    let bass = bass_class(notes);
    if let Some((root, symbol)) = recognise(notes) {
        let name = format!("{}{symbol}", names[root as usize]);
        return if root == bass { name } else { format!("{name}/{}", names[bass as usize]) };
    }
    let classes = classes_of(notes);
    let present: Vec<&str> = (0..12)
        .map(|up| ((bass + up) % 12) as usize)
        .filter(|&class| classes[class])
        .map(|class| names[class])
        .collect();
    present.join(if present.len() == 2 { " + " } else { " " })
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct PadSettings {
    pub enabled: bool,
    pub voicing: i32,
    pub inversion: i32,
    pub register_octaves: i32,
    pub velocity: i32,
    pub midi_channel: i32,
    pub strum: bool,
    pub strum_division: i32,
    pub group: bool,
    /// Option de jeu : à chaque changement d'accord, choisit l'inversion et
    /// l'octave qui font le moins bouger les voix.
    pub voice_leading: bool,
    /// Tient les notes communes à deux accords et ne rejoue que les autres.
    pub legato: bool,
    /// Rythme joué, voir `pad_style`.
    pub style: i32,
    pub speed: i32,
    /// Force des accents du style, de 0 à 100.
    pub dynamics: i32,
}

impl Default for PadSettings {
    fn default() -> Self {
        Self {
            enabled: false,
            voicing: 0,
            inversion: 0,
            register_octaves: 0,
            velocity: 100,
            midi_channel: 1,
            strum: false,
            strum_division: 16,
            group: false,
            voice_leading: false,
            legato: false,
            style: pad_style::HOLD,
            speed: pad_style::SPEED_NORMAL,
            dynamics: pad_style::DEFAULT_DYNAMICS,
        }
    }
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct PadVoicing {
    /// Fondamentale dans le registre demandé.
    pub target_note: i32,
    pub centre_note: i32,
    /// Notes jouées, de la plus grave à la plus aiguë.
    pub notes: Vec<i32>,
}

/// Empile `notes` au-dessus de la voix la plus haute de `voiced`.
fn stack(voiced: &mut Vec<i32>, notes: &[i32]) {
    for &note in notes {
        let top = voiced.iter().copied().max().unwrap_or(i32::MIN);
        voiced.push(if note > top { note } else { note + ((top - note) / 12 + 1) * 12 });
    }
}

/// Première note de la classe voulue à partir de `floor`.
fn above_class(class: i32, floor: i32) -> i32 {
    floor + (class - floor).rem_euclid(12)
}

pub fn pad_voicing(harmony: &HarmonySettings, pad: &PadSettings) -> PadVoicing {
    // Accord de base (fondamentale, tierce, quinte, septième) en position
    // fondamentale dans le registre central (C2 pour C), et extensions (9e, 11e,
    // 13e) au-dessus de l'accord de base.
    let tones = harmony.chord_tones();
    let root = 48 + tones.root_class;
    if harmony.notes != 0 {
        // Notes choisies une à une : ni voicing ni inversion, seul REGISTER les déplace.
        let shift = pad.register_octaves.clamp(-2, 2) * 12;
        let mut notes: Vec<i32> = notes_of(harmony.notes).map(|note| (note + shift).clamp(0, 127)).collect();
        notes.dedup();
        return PadVoicing { target_note: (root + shift).clamp(0, 127), centre_note: notes[notes.len() / 2], notes };
    }
    let (mut base, extensions): (Vec<i32>, Vec<i32>) =
        tones.intervals.iter().map(|interval| root + interval).partition(|note| *note < root + 12);
    if base.is_empty() {
        base.push(root);
    }
    let count = base.len();

    // L'inversion ne fait tourner que l'accord de base.
    let inversion = index(pad.inversion, PAD_INVERSION_NAMES.len());
    let mut at: Vec<i32> = Vec::with_capacity(count);
    for voice in 0..count {
        stack(&mut at, &[base[(voice + inversion) % count]]);
    }

    let mut voiced: Vec<i32> = Vec::with_capacity(12);
    match pad.voicing {
        PAD_SPREAD => {
            // Basse une octave sous l'accord, quinte au milieu, puis le reste de
            // l'accord dans l'octave supérieure.
            voiced.push(at[0] - 12);
            voiced.extend(at.get(2));
            voiced.push(at[0] + 12);
            voiced.extend(at.get(1).map(|note| note + 12));
            voiced.extend(at.iter().skip(3).map(|note| note + 12));
            stack(&mut voiced, &extensions);
        }
        PAD_OPEN => {
            voiced.push(at[0]);
            voiced.extend(at.get(2));
            voiced.extend(at.get(1).map(|note| note + 12));
            voiced.extend(at.iter().skip(3).map(|note| note + 12));
            stack(&mut voiced, &extensions);
        }
        PAD_DROP_2 | PAD_DROP_3 | PAD_DROP_2_AND_3 => {
            // Accord serré une octave plus haut, puis la 2e et/ou la 3e voix en
            // partant du haut descend d'une octave.
            for (i, note) in at.iter().enumerate() {
                let from_top = count - i;
                let dropped =
                    (from_top == 2 && pad.voicing != PAD_DROP_3) || (from_top == 3 && pad.voicing != PAD_DROP_2);
                voiced.push(if dropped { *note } else { note + 12 });
            }
            stack(&mut voiced, &extensions);
        }
        PAD_SHELL => {
            // Fondamentale, septième, puis tierce à l'octave : quinte omise.
            if count >= 3 {
                voiced.extend([at[0], at[count - 1], at[1] + 12]);
            } else {
                voiced.extend(&at);
            }
            stack(&mut voiced, &extensions);
        }
        PAD_ROOTLESS_A | PAD_ROOTLESS_B if count < 2 => {
            voiced.push(at[0]);
            stack(&mut voiced, &extensions);
        }
        PAD_ROOTLESS_A | PAD_ROOTLESS_B => {
            // Voicing sans fondamentale : tierce, quinte, septième, plus la 9e si
            // l'accord en a une. Une triade garde sa fondamentale à l'octave (sinon
            // il ne resterait que deux notes). L'inversion est ignorée : ces
            // voicings définissent leur propre basse.
            let mut notes = base[1..].to_vec();
            let has_ninth = extensions.first().is_some_and(|note| note - root - 12 < 4);
            if has_ninth {
                notes.push(extensions[0]);
            } else if count <= 3 {
                notes.push(root + 12);
            }
            // Rootless B commence sur la septième (7-9-3-5, ou 7-3-5 sans 9e) ;
            // pour une triade, sur la quinte.
            let seventh = notes.len() - if has_ninth || count <= 3 { 2 } else { 1 };
            let rotation = if pad.voicing == PAD_ROOTLESS_B { seventh } else { 0 };
            let mut first = notes[rotation];
            while first > notes[0] {
                first -= 12;
            }
            if pad.voicing == PAD_ROOTLESS_B && first == notes[0] {
                first -= 12;
            }
            voiced.push(first);
            for i in 1..notes.len() {
                voiced.push(above_class(notes[(i + rotation) % notes.len()] % 12, voiced[i - 1] + 1));
            }
            stack(&mut voiced, &extensions[has_ninth as usize..]);
        }
        PAD_QUARTAL => {
            // Quartes diatoniques empilées depuis la fondamentale : chaque voix est
            // la note de gamme la plus proche à une quarte ou plus au-dessus.
            let mut classes = [false; 12];
            for interval in harmony.active_scale().intervals() {
                classes[((harmony.key_class() + interval) % 12) as usize] = true;
            }
            // Un accord chromatique de Harmonic Engine 2 n'est pas dans la gamme :
            // empiler ses propres notes.
            if harmonic::is_valid_chord(harmony.engine_chord) && harmonic::degree_of(harmony.engine_chord).chromatic {
                classes = tones.classes();
            }
            voiced.push(root);
            for i in 1..(count + extensions.len()).clamp(3, 5) {
                let previous = voiced[i - 1];
                let next = (previous + 5..=previous + 11).find(|note| classes[(note % 12) as usize]);
                voiced.push(next.unwrap_or(previous + 5));
            }
        }
        PAD_GUITAR => guitar_voicing(at[0] % 12, &tones, &mut voiced),
        _ => {
            voiced.extend(&at);
            stack(&mut voiced, &extensions);
        }
    }

    let shift = pad.register_octaves.clamp(-2, 2) * 12;
    for note in &mut voiced {
        *note = (*note + shift).clamp(0, 127);
    }
    voiced.sort_unstable();
    voiced.dedup();
    PadVoicing { target_note: (root + shift).clamp(0, 127), centre_note: voiced[voiced.len() / 2], notes: voiced }
}

/// Accord de guitare jouable en accordage standard : la basse (fondamentale ou
/// note d'inversion) est sur la corde de Mi grave ou de La, puis chaque corde
/// aiguë prend une note de l'accord dans une fenêtre de quatre cases, en couvrant
/// d'abord tierce et septième.
fn guitar_voicing(bass_class: i32, tones: &ChordTones, voiced: &mut Vec<i32>) {
    const TUNING: [i32; 6] = [40, 45, 50, 55, 59, 64];
    let mut bass_string = 0;
    let mut bass_fret = (bass_class - TUNING[0]).rem_euclid(12);
    if bass_fret > 5 {
        bass_string = 1;
        bass_fret = (bass_class - TUNING[1]).rem_euclid(12);
    }
    voiced.push(TUNING[bass_string] + bass_fret);

    let classes = tones.classes();
    let mut extension_classes = [false; 12];
    for interval in tones.intervals.iter().filter(|interval| **interval >= 12) {
        extension_classes[((tones.root_class + interval) % 12) as usize] = true;
    }
    let mut used = [false; 12];
    used[bass_class as usize] = true;
    // Note encore absente : tierce/septième d'abord, puis extensions, quinte,
    // fondamentale. Note déjà jouée : on double de préférence la fondamentale, puis
    // la quinte, jamais d'abord la tierce.
    let rank = |class: i32, used: bool| {
        let extension = extension_classes[class as usize];
        match ((class - tones.root_class).rem_euclid(12), used) {
            (0, false) => 4,
            (7, false) => 3,
            (_, false) => {
                if extension {
                    2
                } else {
                    1
                }
            }
            (0, true) => 51,
            (7, true) => 52,
            (_, true) => {
                if extension {
                    53
                } else {
                    54
                }
            }
        }
    };
    for open in &TUNING[bass_string + 1..] {
        let top = *voiced.last().unwrap();
        let best = (0..=bass_fret + 2)
            .filter(|&fret| fret == 0 || fret >= bass_fret - 2)
            .filter(|&fret| classes[((open + fret) % 12) as usize] && open + fret > top)
            .min_by_key(|&fret| {
                let class = (open + fret) % 12;
                rank(class, used[class as usize]) * 10 + if fret == 0 { 0 } else { (fret - bass_fret).abs() }
            });
        if let Some(fret) = best {
            voiced.push(open + fret);
            used[((open + fret) % 12) as usize] = true;
        }
    }
}

/// Voice Leading essaie chaque inversion de l'accord de base (les extensions
/// restent au-dessus), place chacune dans l'octave la plus proche du registre
/// demandé, puis garde celle qui déplace le moins les voix par rapport à l'accord
/// précédent.
pub fn voice_led_pad_voicing(harmony: &HarmonySettings, pad: &PadSettings, previous: &[i32]) -> PadVoicing {
    let reference = pad_voicing(harmony, pad);
    if previous.is_empty() || harmony.notes != 0 {
        return reference;
    }
    let mean = |notes: &[i32]| notes.iter().map(|note| *note as f64).sum::<f64>() / notes.len() as f64;
    let reference_mean = mean(&reference.notes);

    let mut best = reference;
    let mut best_score = f64::MAX;
    for inversion in 0..PAD_INVERSION_NAMES.len() as i32 {
        let mut candidate = pad_voicing(harmony, &PadSettings { inversion, ..*pad });
        let shift = 12 * round_f64((reference_mean - mean(&candidate.notes)) / 12.0);
        for note in &mut candidate.notes {
            *note += shift;
        }
        if candidate.notes.iter().any(|note| !(0..=127).contains(note)) {
            continue;
        }
        // Mouvement voix par voix, de la plus grave à la plus aiguë. Si le nombre
        // de voix change, chaque voix est comparée à la voix précédente de même
        // rang relatif. À mouvement égal, on garde l'inversion choisie.
        let last = candidate.notes.len() - 1;
        let mut score = if inversion == pad.inversion { 0.0 } else { 0.001 };
        for (i, note) in candidate.notes.iter().enumerate() {
            let at = if last == 0 { 0 } else { round_f64((i * (previous.len() - 1)) as f64 / last as f64) as usize };
            score += (note - previous[at]).abs() as f64;
        }
        if score < best_score {
            best_score = score;
            best = candidate;
        }
    }
    best.centre_note = best.notes[best.notes.len() / 2];
    best
}
