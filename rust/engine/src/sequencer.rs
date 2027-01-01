//! Séquenceur harmonique, à deux modes :
//!  - Chords Sequencer : chaque pas contient un accord choisi par l'utilisateur.
//!    Un pas sans accord garde l'accord précédent.
//!  - Harmonic Engine 2 : un rythme euclidien demande des accords au moteur.

use crate::{harmonic, harmony, rhythm};

/// Pas affichés ensemble ; aussi la limite de Harmonic Engine 2.
pub const PAGE_STEPS: usize = 16;
/// Pas du Chords Sequencer. La version JUCE n'en a que 16.
pub const MAX_STEPS: usize = 4 * PAGE_STEPS;
pub const PREVIEW_LENGTH: usize = 8;

/// Accord d'un pas, dans un entier :
///  - `EMPTY_STEP` : pas d'accord ;
///  - 0..127 : accord de Harmonic Engine 2 (`harmonic::encode_chord`) ;
///  - à partir de 128 : degré et couleur du panneau Harmony.
///
/// S'y ajoute `TONALITY_UNIT * (1 + tonalité + 12 * gamme)` si le pas a sa propre
/// tonalité et sa propre gamme ; sinon il suit celles du panneau Harmony.
pub const EMPTY_STEP: i32 = -1;
pub const TONALITY_UNIT: i32 = 2048;

/// Notes MIDI d'un pas saisi au clavier : bit n = note n. Le code du pas est alors
/// l'accord le plus proche, que lit la version JUCE.
pub type NoteSet = u128;

pub fn notes_of(set: NoteSet) -> impl Iterator<Item = i32> {
    (0..128).filter(move |note| set >> note & 1 != 0)
}
pub fn note_set(notes: &[i32]) -> NoteSet {
    notes.iter().filter(|note| (0..128).contains(*note)).fold(0, |set, note| set | 1 << note)
}

pub fn base_chord(code: i32) -> i32 {
    if code < 0 { code } else { code % TONALITY_UNIT }
}
pub fn has_own_tonality(code: i32) -> bool {
    code >= TONALITY_UNIT
}
pub fn step_root(code: i32) -> i32 {
    (code / TONALITY_UNIT - 1) % 12
}
pub fn step_scale(code: i32) -> i32 {
    (code / TONALITY_UNIT - 1) / 12
}
pub fn with_tonality(code: i32, root: i32, scale: i32) -> i32 {
    base_chord(code) + TONALITY_UNIT * (1 + root + 12 * scale)
}
/// Accord de Harmonic Engine 2, avec ou sans tonalité propre.
pub fn is_engine_chord(code: i32) -> bool {
    harmonic::is_valid_chord(base_chord(code))
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct PanelChord {
    /// 0..6
    pub degree: i32,
    pub colour_mode: i32,
    /// Couleur diatonique ou type chromatique.
    pub kind: i32,
    pub eleventh: bool,
}

impl PanelChord {
    pub fn encode(&self) -> i32 {
        128 + self.degree + 8 * self.colour_mode + 16 * self.eleventh as i32 + 32 * self.kind
    }
    pub fn decode(code: i32) -> Option<Self> {
        let bits = base_chord(code) - 128;
        if bits < 0 {
            return None;
        }
        let chord = Self { degree: bits % 8, colour_mode: bits / 8 % 2, kind: bits / 32, eleventh: bits / 16 % 2 != 0 };
        let kinds = if chord.colour_mode == harmony::COLOUR_MODE_CHROMATIC {
            harmony::CHROMATIC_CHORDS.len()
        } else {
            harmony::COLOUR_NAMES.len()
        };
        (chord.degree < 7 && (chord.kind as usize) < kinds).then_some(chord)
    }
}

pub fn is_step_chord(code: i32) -> bool {
    (is_engine_chord(code) || PanelChord::decode(code).is_some())
        && (!has_own_tonality(code) || (step_scale(code) as usize) < harmony::SCALE_NAMES.len())
}
pub fn step_degree(code: i32) -> i32 {
    match PanelChord::decode(code) {
        Some(chord) => chord.degree,
        None => harmonic::degree_of(base_chord(code)).step,
    }
}

#[derive(Clone, Debug, PartialEq)]
pub struct Settings {
    pub enabled: bool,
    /// Harmonic Engine 2 seulement.
    pub hold: bool,
    /// Durée d'un pas du rythme, en mesures (1..32).
    pub grid_bars: i32,
    pub steps: i32,
    /// Rythme de Harmonic Engine 2.
    pub pulses: i32,
    pub rotation: i32,
    pub chords: [i32; MAX_STEPS],
    /// Notes exactes des pas saisis au clavier, 0 pour les autres.
    pub notes: [NoteSet; MAX_STEPS],
    /// Pas modifié par le dernier degré choisi à la main, -1 sinon.
    pub manual_step: i32,
    /// Harmonic Engine 2 choisit les accords à la place des pas.
    pub use_harmonic_engine: bool,
    pub seed: i32,
    pub harmonic: harmonic::Settings,
    /// Progression verrouillée : 0 = non, sinon 2..8 accords.
    pub harmonic_loop: i32,
}

impl Default for Settings {
    fn default() -> Self {
        Self {
            enabled: false,
            hold: false,
            grid_bars: 1,
            steps: 4,
            pulses: 4,
            rotation: 0,
            chords: [EMPTY_STEP; MAX_STEPS],
            notes: [0; MAX_STEPS],
            manual_step: -1,
            use_harmonic_engine: false,
            seed: 1,
            harmonic: harmonic::Settings::default(),
            harmonic_loop: 0,
        }
    }
}

pub fn seed_state(seed: i32) -> u32 {
    (seed as u32).wrapping_mul(2654435761).wrapping_add(0x9e3779b9).max(1)
}

impl Settings {
    /// Pas joués. STEPS est commun aux deux modes, mais le rythme de Harmonic
    /// Engine 2 s'arrête à 16.
    pub fn step_count(&self) -> i32 {
        let longest = if self.use_harmonic_engine { PAGE_STEPS } else { MAX_STEPS };
        self.steps.clamp(1, longest as i32)
    }
    pub fn step_at(&self, boundary: i64) -> i32 {
        boundary.rem_euclid(self.step_count() as i64) as i32
    }
    pub fn chord_at(&self, boundary: i64) -> i32 {
        self.chords[self.step_at(boundary) as usize]
    }
    /// Rythme de Harmonic Engine 2 : un pas euclidien par grille.
    pub fn is_pulse(&self, boundary: i64) -> bool {
        rhythm::euclidean(self.step_count(), self.pulses, self.rotation)[self.step_at(boundary) as usize] != 0
    }
    /// Vrai si l'accord change à cette frontière en mode Chords Sequencer.
    pub fn changes_chord(&self, boundary: i64) -> bool {
        is_step_chord(self.chord_at(boundary))
    }
    /// Pas dont l'accord sonne à cette position, -1 si aucun n'a encore été joué.
    pub fn sounding_step(&self, boundary: i64) -> i32 {
        (0..MAX_STEPS as i64)
            .map(|back| boundary - back)
            .take_while(|&boundary| boundary >= 0)
            .find(|&boundary| self.changes_chord(boundary))
            .map_or(-1, |boundary| self.step_at(boundary))
    }
}

/// Accords choisis dans l'affichage de Harmonic Engine 2. La progression avance
/// pendant la sélection : chaque accord est repéré par son rang depuis le début
/// et non par sa place à l'écran. Un accord déjà joué reste sélectionné.
#[derive(Clone, Debug, Default)]
pub struct ChordSelection {
    /// Rang et code de chaque accord choisi, triés par rang.
    items: Vec<(i64, i32)>,
    displayed: Vec<i32>,
    first_rank: i64,
    locked: bool,
}

impl ChordSelection {
    /// `codes` : accords affichés ; `first` : rang du premier ; `locked` : boucle
    /// verrouillée.
    pub fn update(&mut self, codes: Vec<i32>, first: i64, locked: bool) {
        if locked != self.locked || codes.is_empty() {
            self.items.clear();
        }
        self.locked = locked;
        self.displayed = codes;
        self.first_rank = first;
        // Un accord remplacé (graine, réglage, LIKE...) n'est plus sélectionné.
        let displayed = &self.displayed;
        self.items.retain(|(rank, code)| rank - first < 0 || displayed.get((rank - first) as usize) == Some(code));
    }
    pub fn toggle(&mut self, index: usize) {
        let Some(&code) = self.displayed.get(index) else { return };
        let rank = self.first_rank + index as i64;
        match self.items.binary_search_by_key(&rank, |item| item.0) {
            Ok(at) => {
                self.items.remove(at);
            }
            Err(at) => self.items.insert(at, (rank, code)),
        }
    }
    pub fn clear(&mut self) {
        self.items.clear();
    }
    pub fn len(&self) -> usize {
        self.items.len()
    }
    pub fn is_empty(&self) -> bool {
        self.items.is_empty()
    }
    pub fn contains(&self, index: usize) -> bool {
        self.items.iter().any(|item| item.0 == self.first_rank + index as i64)
    }
    /// Dans l'ordre de la progression.
    pub fn codes(&self) -> Vec<i32> {
        self.items.iter().map(|item| item.1).collect()
    }
}
