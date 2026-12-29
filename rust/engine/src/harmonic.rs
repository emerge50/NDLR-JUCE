//! Portage de Harmonic Engine 2.0 (Max for v8, `harmonic_engine_v2.js`).
//!
//! Second algorithme du séquenceur harmonique : il choisit des accords complets
//! (diatoniques, empruntés, dominantes secondaires, substitution tritonique)
//! selon leur fonction, une cible de tension qui suit la phrase, la cadence, les
//! accords récents, les notes communes et des préférences apprises (Like /
//! Dislike, progressions, profils JSON). Tout est déterministe pour une graine
//! donnée.

use Function::*;
use Quality::*;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Quality {
    Maj,
    Min,
    Dom,
    Alt,
    Half,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Function {
    Tonic,
    Predominant,
    Dominant,
    Colour,
}

pub struct Voicing {
    pub symbol: &'static str,
    /// Depuis la fondamentale ; >= 12 : extension du Pad.
    pub intervals: &'static [i32],
}

pub struct Degree {
    pub id: &'static str,
    /// Demi-tons depuis la tonique.
    pub offset: i32,
    pub quality: Quality,
    pub function: Function,
    /// 0..1
    pub tension: f64,
    pub chromatic: bool,
    /// Résolution attendue (index).
    pub target: Option<usize>,
    /// Degré de la roue du NDLR, 0..6.
    pub step: i32,
}

#[allow(clippy::too_many_arguments)]
const fn degree(
    id: &'static str,
    offset: i32,
    quality: Quality,
    function: Function,
    tension: f64,
    chromatic: bool,
    target: Option<usize>,
    step: i32,
) -> Degree {
    Degree { id, offset, quality, function, tension, chromatic, target, step }
}

/// Trois niveaux de COMPLEXITY par qualité.
pub const VOICINGS: [[Voicing; 3]; 5] = [
    [
        Voicing { symbol: "maj7", intervals: &[0, 4, 7, 11] },
        Voicing { symbol: "maj9", intervals: &[0, 4, 7, 11, 14] },
        Voicing { symbol: "maj13", intervals: &[0, 4, 11, 14, 21] },
    ],
    [
        Voicing { symbol: "m7", intervals: &[0, 3, 7, 10] },
        Voicing { symbol: "m9", intervals: &[0, 3, 7, 10, 14] },
        Voicing { symbol: "m11", intervals: &[0, 3, 10, 14, 17] },
    ],
    [
        Voicing { symbol: "7", intervals: &[0, 4, 7, 10] },
        Voicing { symbol: "9", intervals: &[0, 4, 7, 10, 14] },
        Voicing { symbol: "13", intervals: &[0, 4, 10, 14, 21] },
    ],
    [
        Voicing { symbol: "7b9", intervals: &[0, 4, 7, 10, 13] },
        Voicing { symbol: "7b9b13", intervals: &[0, 4, 10, 13, 20] },
        Voicing { symbol: "7#9b13", intervals: &[0, 4, 10, 15, 20] },
    ],
    [
        Voicing { symbol: "m7b5", intervals: &[0, 3, 6, 10] },
        Voicing { symbol: "m7b5", intervals: &[0, 3, 6, 10] },
        Voicing { symbol: "m9b5", intervals: &[0, 3, 6, 10, 14] },
    ],
];

const MAJOR: [Degree; 16] = [
    degree("I", 0, Maj, Tonic, 0.1, false, None, 0),
    degree("ii", 2, Min, Predominant, 0.35, false, None, 1),
    degree("iii", 4, Min, Tonic, 0.28, false, None, 2),
    degree("IV", 5, Maj, Predominant, 0.25, false, None, 3),
    degree("V", 7, Dom, Dominant, 0.75, false, None, 4),
    degree("vi", 9, Min, Tonic, 0.22, false, None, 5),
    degree("vii", 11, Half, Dominant, 0.83, false, None, 6),
    degree("iv", 5, Min, Predominant, 0.56, true, None, 3),
    degree("bIII", 3, Maj, Colour, 0.52, true, None, 2),
    degree("bVI", 8, Maj, Colour, 0.65, true, None, 5),
    degree("bVII", 10, Dom, Dominant, 0.64, true, None, 6),
    degree("V/ii", 9, Alt, Dominant, 0.93, true, Some(1), 5),
    degree("V/vi", 4, Alt, Dominant, 0.92, true, Some(5), 2),
    degree("V/V", 2, Dom, Dominant, 0.86, true, Some(4), 1),
    degree("V/IV", 0, Dom, Dominant, 0.82, true, Some(3), 0),
    degree("subV", 1, Dom, Dominant, 0.89, true, Some(0), 1),
];

const MINOR: [Degree; 14] = [
    degree("i", 0, Min, Tonic, 0.12, false, None, 0),
    degree("ii", 2, Half, Predominant, 0.52, false, None, 1),
    degree("bIII", 3, Maj, Tonic, 0.26, false, None, 2),
    degree("iv", 5, Min, Predominant, 0.35, false, None, 3),
    degree("v", 7, Min, Dominant, 0.57, false, None, 4),
    degree("bVI", 8, Maj, Predominant, 0.27, false, None, 5),
    degree("bVII", 10, Dom, Dominant, 0.66, false, None, 6),
    degree("V", 7, Alt, Dominant, 0.91, true, Some(0), 4),
    degree("IV", 5, Dom, Predominant, 0.59, true, None, 3),
    degree("bII", 1, Maj, Predominant, 0.74, true, None, 1),
    degree("I", 0, Maj, Colour, 0.56, true, None, 0),
    degree("V/iv", 0, Alt, Dominant, 0.9, true, Some(3), 0),
    degree("V/bIII", 10, Alt, Dominant, 0.88, true, Some(2), 6),
    degree("subV", 1, Dom, Dominant, 0.9, true, Some(0), 1),
];

pub const MAX_DEGREES: usize = 16;

/// Accords disponibles dans le mode 0 (majeur) ou 1 (mineur).
pub fn pool(mode: usize) -> &'static [Degree] {
    if mode == 0 { &MAJOR } else { &MINOR }
}

/// Un accord tient dans un entier (mode, degré, niveau). -1 = pas d'accord.
pub fn encode_chord(mode: usize, index: usize, tier: usize) -> i32 {
    (mode * 64 + index * 4 + tier) as i32
}
pub fn is_valid_chord(code: i32) -> bool {
    (0..128).contains(&code) && code % 4 < 3 && ((code % 64 / 4) as usize) < pool(code as usize / 64).len()
}
pub fn degree_of(code: i32) -> &'static Degree {
    &pool(code as usize / 64)[(code % 64 / 4) as usize]
}
pub fn voicing_of(code: i32) -> &'static Voicing {
    &VOICINGS[degree_of(code).quality as usize][(code % 4) as usize]
}

/// Mémoire long terme : log-poids (-2..2) de chaque transition, indépendants de
/// la tonalité.
#[derive(Clone, Debug)]
pub struct Memory {
    values: Vec<f64>,
    version: u32,
}

impl Default for Memory {
    fn default() -> Self {
        Self { values: vec![0.0; Self::SIZE], version: 0 }
    }
}

impl Memory {
    pub const SIZE: usize = 2 * MAX_DEGREES * MAX_DEGREES;

    pub fn key(mode: usize, from: usize, to: usize) -> usize {
        (mode * MAX_DEGREES + from) * MAX_DEGREES + to
    }
    pub fn get(&self, index: usize) -> f64 {
        self.values[index]
    }
    pub fn set(&mut self, index: usize, value: f64) {
        let value = value.clamp(-2.0, 2.0);
        self.values[index] = if value.abs() < 0.00001 { 0.0 } else { value };
        self.version = self.version.wrapping_add(1);
    }
    pub fn learn(&mut self, index: usize, reward: f64, rate: f64) {
        self.set(index, self.get(index) + rate * reward);
    }
    /// Oubli : seulement avant un apprentissage explicite, jamais en jouant.
    pub fn decay(&mut self, forget: f64) {
        if forget <= 0.0 {
            return;
        }
        for index in 0..Self::SIZE {
            if self.get(index) != 0.0 {
                let value = self.get(index) * (1.0 - forget);
                self.set(index, if value.abs() < 0.001 { 0.0 } else { value });
            }
        }
    }
    pub fn clear(&mut self) {
        self.values.fill(0.0);
        self.version = self.version.wrapping_add(1);
    }
    pub fn count(&self) -> usize {
        self.values.iter().filter(|value| **value != 0.0).count()
    }
    pub fn version(&self) -> u32 {
        self.version
    }

    /// Profil au format JSON du patch Max :
    /// `{ "format": "harmonic-engine-memory", "version": 1,
    ///    "preferences": { "0:V>I": 0.45 } }` (0 = majeur, 1 = mineur).
    pub fn to_json(&self) -> String {
        let mut preferences = serde_json::Map::new();
        for mode in 0..2 {
            for (from, a) in pool(mode).iter().enumerate() {
                for (to, b) in pool(mode).iter().enumerate() {
                    let value = self.get(Self::key(mode, from, to));
                    if value != 0.0 {
                        preferences.insert(format!("{mode}:{}>{}", a.id, b.id), value.into());
                    }
                }
            }
        }
        let profile = serde_json::json!({
            "format": "harmonic-engine-memory", "version": 1, "preferences": preferences,
        });
        serde_json::to_string_pretty(&profile).unwrap_or_default()
    }

    /// Lit un profil entier ; `None` s'il est invalide.
    fn parse_json(json: &str) -> Option<Vec<f64>> {
        let profile: serde_json::Value = serde_json::from_str(json).ok()?;
        if profile["format"].as_str()? != "harmonic-engine-memory" || profile["version"].as_f64()? != 1.0 {
            return None;
        }
        let mut values = vec![0.0; Self::SIZE];
        for (name, value) in profile["preferences"].as_object()? {
            let (mode, pair) = name.split_once(':')?;
            let mode = match mode {
                "0" => 0,
                "1" => 1,
                _ => return None,
            };
            let (from, to) = pair.split_once('>')?;
            let value = value.as_f64().filter(|value| value.abs() <= 2.0)?;
            values[Self::key(mode, find_degree(mode, from)?, find_degree(mode, to)?)] = value;
        }
        Some(values)
    }

    /// Remplace toute la mémoire, ou ne change rien si le profil est invalide.
    pub fn load_json(&mut self, json: &str) -> bool {
        let Some(values) = Self::parse_json(json) else { return false };
        for (index, value) in values.into_iter().enumerate() {
            self.set(index, value);
        }
        true
    }

    /// Apprend une suite de degrés, par exemple "I vi ii V I". Refusée en entier
    /// si un degré est inconnu dans ce mode ou s'il y en a moins de deux.
    pub fn learn_progression(&mut self, text: &str, mode: usize, rate: f64, forget: f64) -> bool {
        let degrees: Option<Vec<usize>> = text
            .split([' ', ',', '\t', '\r', '\n'])
            .filter(|token| !token.is_empty())
            .map(|token| find_degree(mode, token))
            .collect();
        let Some(degrees) = degrees.filter(|degrees| (2..=256).contains(&degrees.len())) else {
            return false;
        };
        self.decay(forget);
        for pair in degrees.windows(2) {
            self.learn(Self::key(mode, pair[0], pair[1]), 1.0, rate);
        }
        true
    }
}

fn find_degree(mode: usize, id: &str) -> Option<usize> {
    pool(mode).iter().position(|degree| degree.id == id)
}

/// Tous les réglages vont de 0 à 100, sauf `phrase`.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Settings {
    pub tension: i32,
    pub chromaticism: i32,
    pub complexity: i32,
    pub predictability: i32,
    pub voice_leading: i32,
    pub adaptation: i32,
    pub diversity: i32,
    pub influence: i32,
    /// 2..16 accords.
    pub phrase: i32,
}

impl Default for Settings {
    fn default() -> Self {
        Self {
            tension: 45,
            chromaticism: 35,
            complexity: 55,
            predictability: 65,
            voice_leading: 80,
            adaptation: 70,
            diversity: 60,
            influence: 80,
            phrase: 8,
        }
    }
}

#[derive(Clone, Debug)]
pub struct Engine {
    mode: usize,
    current: usize,
    code: i32,
    /// Huit derniers accords au plus, du plus ancien au plus récent.
    recent: Vec<usize>,
    phrase_position: i32,
    phrase_length: i32,
    transition: Option<usize>,
    rng: u32,
}

impl Default for Engine {
    fn default() -> Self {
        Self {
            mode: 0,
            current: 0,
            code: 0,
            recent: Vec::with_capacity(8),
            phrase_position: 0,
            phrase_length: 8,
            transition: None,
            rng: 1,
        }
    }
}

impl Engine {
    /// Repart de l'accord diatonique du degré donné, premier de la phrase.
    pub fn restart(&mut self, step: i32, mode: usize, rng: u32, settings: &Settings) {
        self.mode = mode.min(1);
        self.rng = rng;
        // Les 7 premiers accords de chaque table sont I..VII.
        self.current = step.clamp(0, 6) as usize;
        self.code = encode_chord(self.mode, self.current, self.tier_for(self.current, settings));
        self.recent.clear();
        self.remember(self.current);
        self.phrase_length = settings.phrase.clamp(2, 16);
        self.phrase_position = 1 % self.phrase_length;
        self.transition = None;
    }

    pub fn chord(&self) -> i32 {
        self.code
    }
    pub fn step(&self) -> i32 {
        self.degree(self.current).step
    }
    pub fn mode(&self) -> usize {
        self.mode
    }
    /// Clé `Memory` de la dernière transition, aucune après un nouveau départ.
    pub fn last_transition(&self) -> Option<usize> {
        self.transition
    }

    pub fn advance(&mut self, settings: &Settings, memory: &Memory) -> i32 {
        let wanted = settings.phrase.clamp(2, 16);
        if wanted != self.phrase_length {
            self.phrase_length = wanted;
            self.phrase_position = 0;
        }
        let weights = self.distribution(settings, memory);
        let total: f64 = weights.iter().sum();
        let mut pick = self.next01() * total;
        let mut next = 0;
        for (index, &weight) in weights.iter().enumerate().filter(|(_, weight)| **weight > 0.0) {
            next = index;
            pick -= weight;
            if pick < 0.0 {
                break;
            }
        }
        self.transition = Some(Memory::key(self.mode, self.current, next));
        self.current = next;
        self.code = encode_chord(self.mode, next, self.tier_for(next, settings));
        self.remember(next);
        self.phrase_position = (self.phrase_position + 1) % self.phrase_length;
        self.code
    }

    /// Joue un accord imposé (progression verrouillée) au lieu d'en choisir un.
    pub fn play(&mut self, code: i32) {
        let mode = code as usize / 64;
        let next = (code % 64 / 4) as usize;
        if mode != self.mode {
            self.recent.clear(); // les index récents appartiennent à l'autre table
        }
        self.transition = (mode == self.mode).then(|| Memory::key(mode, self.current, next));
        self.mode = mode;
        self.current = next;
        self.code = code;
        self.remember(next);
        self.phrase_position = (self.phrase_position + 1) % self.phrase_length;
    }

    /// Poids (non normalisés) de chaque accord suivant possible.
    pub fn distribution(&self, settings: &Settings, memory: &Memory) -> [f64; MAX_DEGREES] {
        const TRANSITIONS: [[f64; 4]; 4] = [
            [2.0, 5.0, 2.5, 2.0], // T
            [1.9, 1.6, 6.0, 2.1], // P
            [7.0, 1.4, 1.0, 1.4], // D
            [3.0, 4.0, 3.0, 1.0], // C
        ];
        let mut result = [0.0; MAX_DEGREES];
        let last = self.degree(self.current);
        let drive = self.target_tension(settings);
        let adventurous = settings.chromaticism as f64 / 100.0;
        let exponent = 0.25 + 1.75 * settings.predictability as f64 / 100.0;
        let previous_classes = self.class_mask(self.current, (self.code % 4) as usize);
        for (index, candidate) in pool(self.mode).iter().enumerate() {
            if candidate.chromatic && settings.chromaticism <= 0 {
                continue;
            }
            let mut weight = TRANSITIONS[last.function as usize][candidate.function as usize];
            if last.target == Some(index) {
                weight *= 8.0;
            }
            if index == self.current {
                weight *= 0.08;
            }
            if last.function == Dominant && index == 0 {
                weight *= 1.6;
            }
            weight = weight.powf(exponent);
            let distance = candidate.tension - drive;
            weight *= 0.15 + (-(distance * distance) / 0.14).exp();
            weight *= if candidate.chromatic { adventurous * 1.6 } else { 1.0 };
            weight *=
                (memory.get(Memory::key(self.mode, self.current, index)) * settings.influence as f64 / 100.0).exp();
            weight *= self.recent_penalty(index, settings) * self.cadence(index, settings);
            let common = (previous_classes & self.class_mask(index, self.tier_for(index, settings))).count_ones();
            weight *= (0.24 * common as f64 * settings.voice_leading as f64 / 100.0 * settings.adaptation as f64
                / 100.0)
                .exp();
            result[index] = weight;
        }
        result
    }

    fn degree(&self, index: usize) -> &'static Degree {
        &pool(self.mode)[index]
    }

    /// Tension visée pour le prochain accord : monte jusqu'aux trois quarts de la
    /// phrase puis redescend. ADAPT 0 : valeur fixe de TENSION.
    fn target_tension(&self, settings: &Settings) -> f64 {
        let adaptation = settings.adaptation as f64 / 100.0;
        let phase = self.phrase_position as f64 / (self.phrase_length - 1) as f64;
        let arch = if phase <= 0.75 { phase / 0.75 } else { (1.0 - phase) / 0.25 };
        let planned = 0.10 + 0.80 * arch;
        let tail = &self.recent[self.recent.len().saturating_sub(3)..];
        let mut mean = 0.0;
        if !tail.is_empty() {
            for &index in tail {
                mean += self.degree(index).tension;
            }
            mean /= tail.len() as f64;
        }
        let pressure = (mean - 0.60).max(0.0);
        (settings.tension as f64 / 100.0 * (1.0 - 0.75 * adaptation) + planned * 0.75 * adaptation
            - 0.45 * adaptation * pressure)
            .clamp(0.0, 1.0)
    }

    fn recent_penalty(&self, index: usize, settings: &Settings) -> f64 {
        let mut recurrences = 0.0;
        for (i, &recent) in self.recent.iter().enumerate() {
            if recent == index {
                recurrences += 0.78f64.powf((self.recent.len() - 1 - i) as f64);
            }
        }
        (-1.5 * settings.diversity as f64 / 100.0 * recurrences).exp()
    }

    fn cadence(&self, index: usize, settings: &Settings) -> f64 {
        let adaptation = settings.adaptation as f64 / 100.0;
        if self.phrase_position == self.phrase_length - 1 {
            ((if index == 0 { 2.6 } else { -0.6 }) * adaptation).exp()
        } else if self.phrase_position == self.phrase_length - 2 && self.phrase_length > 2 {
            if self.degree(index).function == Dominant { (1.7 * adaptation).exp() } else { 1.0 }
        } else if self.phrase_position == 0 && index == 0 {
            (0.8 * adaptation).exp()
        } else {
            1.0
        }
    }

    /// Un accord diatonique le reste avec ses extensions : si l'une d'elles sort
    /// de la gamme (majeure ou mineure naturelle), on prend un niveau inférieur.
    fn tier_for(&self, index: usize, settings: &Settings) -> usize {
        let wanted = (settings.complexity * 3 / 101).clamp(0, 2) as usize;
        if self.degree(index).chromatic {
            return wanted;
        }
        let scale = if self.mode == 0 { 0xab5 } else { 0x5ad }; // 0 2 4 5 7 9 11 / 0 2 3 5 7 8 10
        (0..=wanted).rev().find(|&tier| self.class_mask(index, tier) & !scale == 0).unwrap_or(wanted)
    }

    /// Classes de hauteurs de l'accord, relatives à la tonique.
    fn class_mask(&self, index: usize, tier: usize) -> u32 {
        let item = self.degree(index);
        VOICINGS[item.quality as usize][tier]
            .intervals
            .iter()
            .fold(0, |mask, interval| mask | 1 << ((item.offset + interval) % 12))
    }

    fn remember(&mut self, index: usize) {
        if self.recent.len() == 8 {
            self.recent.remove(0);
        }
        self.recent.push(index);
    }

    fn next01(&mut self) -> f64 {
        // Même générateur que le script Max.
        self.rng = self.rng.wrapping_mul(1664525).wrapping_add(1013904223);
        self.rng as f64 / 4294967296.0
    }
}
