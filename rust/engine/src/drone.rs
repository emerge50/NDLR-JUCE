//! Modificateurs de pas de la Bass (ex-Drone). L'ordre reprend celui
//! d'Omnisphere et occupe toute la plage 0..=126.

pub const NONE: i32 = 0;
pub const CHORD: i32 = 97;
pub const CHORD_VOICING_1: i32 = 98;
pub const CHORD_VOICING_2: i32 = 99;
pub const CHORD_INVERSION_PLUS_1: i32 = 100;
pub const CHORD_INVERSION_PLUS_3: i32 = 102;
pub const CHORD_INVERSION_MINUS_1: i32 = 103;
pub const CHORD_INVERSION_MINUS_3: i32 = 105;
pub const LOWEST: i32 = 106;
pub const HIGHEST: i32 = 107;
pub const DIVIDER_2: i32 = 108;
pub const DIVIDER_2_RISE: i32 = 111;
pub const DIVIDER_2_FALL: i32 = 114;
pub const DIVIDER_4_FALL: i32 = 116;
pub const DOWN_FULL: i32 = 117;
pub const DOWN_LOW: i32 = 118;
pub const DOWN_HIGH: i32 = 119;
pub const DOWN_INVERTED: i32 = 120;
pub const DOWN_INVERTED_LOW: i32 = 121;
pub const DOWN_INVERTED_HIGH: i32 = 122;
pub const UP_FULL: i32 = 123;
pub const UP_HIGH: i32 = 124;
pub const UP_INVERTED: i32 = 125;
pub const UP_INVERTED_HIGH: i32 = 126;
pub const COUNT: i32 = 127;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Family {
    None,
    Transpose,
    Slide,
    Chords,
    HiLow,
    StepDividers,
    Strum,
}

pub fn family(modifier: i32) -> Family {
    match modifier {
        1..=48 => Family::Transpose,
        49..=96 => Family::Slide,
        CHORD..=CHORD_INVERSION_MINUS_3 => Family::Chords,
        LOWEST | HIGHEST => Family::HiLow,
        DIVIDER_2..=DIVIDER_4_FALL => Family::StepDividers,
        DOWN_FULL..=UP_INVERTED_HIGH => Family::Strum,
        _ => Family::None,
    }
}

pub fn is_slide(modifier: i32) -> bool {
    family(modifier) == Family::Slide
}
pub fn is_strum(modifier: i32) -> bool {
    family(modifier) == Family::Strum
}
pub fn is_upstroke(modifier: i32) -> bool {
    (UP_FULL..=UP_INVERTED_HIGH).contains(&modifier)
}
pub fn is_inverted_strum(modifier: i32) -> bool {
    matches!(modifier, DOWN_INVERTED | DOWN_INVERTED_LOW | DOWN_INVERTED_HIGH | UP_INVERTED | UP_INVERTED_HIGH)
}

/// Modificateur d'une transposition de -24 à +24 demi-tons.
pub fn transpose_modifier(semitones: i32) -> i32 {
    match semitones {
        0 => NONE,
        s if s < 0 => 25 + s,
        s => 24 + s,
    }
}
pub fn slide_modifier(semitones: i32) -> i32 {
    match semitones {
        0 => NONE,
        s if s < 0 => 73 + s,
        s => 72 + s,
    }
}
pub fn transpose_of(modifier: i32) -> i32 {
    match modifier {
        1..=24 => modifier - 25,
        25..=48 => modifier - 24,
        _ => 0,
    }
}
pub fn slide_of(modifier: i32) -> i32 {
    match modifier {
        49..=72 => modifier - 73,
        73..=96 => modifier - 72,
        _ => 0,
    }
}
pub fn divider_of(modifier: i32) -> i32 {
    match modifier {
        DIVIDER_2..=DIVIDER_4_FALL => (modifier - DIVIDER_2) % 3 + 2,
        _ => 1,
    }
}
pub fn divider_rises(modifier: i32) -> bool {
    (DIVIDER_2_RISE..DIVIDER_2_FALL).contains(&modifier)
}
pub fn divider_falls(modifier: i32) -> bool {
    (DIVIDER_2_FALL..=DIVIDER_4_FALL).contains(&modifier)
}
pub fn chord_inversion_of(modifier: i32) -> i32 {
    match modifier {
        CHORD_INVERSION_PLUS_1..=CHORD_INVERSION_PLUS_3 => modifier - CHORD_INVERSION_PLUS_1 + 1,
        CHORD_INVERSION_MINUS_1..=CHORD_INVERSION_MINUS_3 => -(modifier - CHORD_INVERSION_MINUS_1 + 1),
        _ => 0,
    }
}

pub fn signed(value: i32) -> String {
    if value > 0 { format!("+{value}") } else { value.to_string() }
}

const NAMES: [&str; 30] = [
    "Chord",
    "Chord Voicing 1",
    "Chord Voicing 2",
    "Chord Inversion +1",
    "Chord Inversion +2",
    "Chord Inversion +3",
    "Chord Inversion -1",
    "Chord Inversion -2",
    "Chord Inversion -3",
    "Lowest",
    "Highest",
    "Step Divider 2",
    "Step Divider 3",
    "Step Divider 4",
    "Step Divider 2 Rise",
    "Step Divider 3 Rise",
    "Step Divider 4 Rise",
    "Step Divider 2 Fall",
    "Step Divider 3 Fall",
    "Step Divider 4 Fall",
    "Down Full",
    "Down Lo",
    "Down Hi",
    "Down Inv",
    "Down Inv Lo",
    "Down Inv Hi",
    "Up Full",
    "Up Hi",
    "Up Inv",
    "Up Inv Hi",
];
const LABELS: [&str; 30] = [
    "Chd", "V1", "V2", "+", "++", "+++", "-", "--", "---", "Lo", "Hi", "II", "III", "IIII", "II+", "III+", "IV+",
    "II-", "III-", "IV-", "Dn", "DL", "DH", "D+", "DL+", "DH+", "Up", "UH", "U+", "UH+",
];

pub fn name(modifier: i32) -> String {
    match family(modifier) {
        Family::None => "None".into(),
        Family::Transpose => format!("Transpose {}", signed(transpose_of(modifier))),
        Family::Slide => format!("Slide {}", signed(slide_of(modifier))),
        _ => NAMES[(modifier - CHORD) as usize].into(),
    }
}

/// Texte court affiché dans la grille.
pub fn label(modifier: i32) -> String {
    match family(modifier) {
        Family::None => String::new(),
        Family::Transpose => signed(transpose_of(modifier)),
        Family::Slide => signed(slide_of(modifier)),
        _ => LABELS[(modifier - CHORD) as usize].into(),
    }
}

/// Convertit les numéros des patterns de version 2 et antérieures.
pub fn migrate_legacy(legacy: i32) -> i32 {
    match legacy {
        1 => transpose_modifier(-12),
        2 => transpose_modifier(-7),
        3 => transpose_modifier(-5),
        4..=7 => transpose_modifier(legacy - 8),
        8..=12 => transpose_modifier(legacy - 7),
        13 => transpose_modifier(7),
        14 => transpose_modifier(12),
        15 => CHORD,
        16 => LOWEST,
        17 => HIGHEST,
        18 | 19 => CHORD_INVERSION_PLUS_1 + legacy - 18,
        20..=22 => DIVIDER_2 + legacy - 20,
        _ => NONE,
    }
}
