//! Styles de jeu du Pad : des rythmes qui se répartissent les notes de l'accord.
//!
//! [`Score`] donne les notes d'un cycle : le moteur les joue et l'interface les
//! dessine.

use std::sync::LazyLock;

use crate::chords::PadSettings;
use crate::midi::MidiBuffer;
use crate::output::{Block, CLOCK_JITTER, NoteOutput};
use crate::util::{index, round_f64};
use crate::{PPQN, division_ticks};

/// Accord tenu, sans rythme.
pub const HOLD: i32 = 0;
/// Valeurs de `pad.speed`.
pub const SPEED_NAMES: [&str; 3] = ["÷2", "×1", "×2"];
pub const SPEED_NORMAL: i32 = 1;

/// Attaque d'un style. Un rang plus grand que l'accord revient vers le grave.
struct Hit {
    /// Début et durée, en impulsions.
    at: i32,
    length: i32,
    /// Rang de la voix la plus grave, 0 pour la basse.
    voice: usize,
    /// Joue aussi toutes les voix au-dessus.
    block: bool,
    /// Part de VELOCITY, en pour cent.
    accent: i32,
}

/// Une seule voix.
const fn one(at: i32, length: i32, voice: usize, accent: i32) -> Hit {
    Hit { at, length, voice, block: false, accent }
}
/// La voix et toutes celles du dessus.
const fn from(voice: usize, at: i32, length: i32, accent: i32) -> Hit {
    Hit { at, length, voice, block: true, accent }
}
const fn all(at: i32, length: i32, accent: i32) -> Hit {
    from(0, at, length, accent)
}

struct Style {
    name: &'static str,
    /// Sous-menu de STYLE ; vide pour Hold.
    family: &'static str,
    /// Durée, en mesures de quatre temps.
    bars: i32,
    hits: &'static [Hit],
}

const BAR: i32 = 4 * PPQN;

/// Motifs écrits pour NDLR. L'index est enregistré dans les projets : ajouter à la fin.
/// 24 impulsions font une double croche, 32 une croche de triolet.
const STYLES: [Style; 41] = [
    Style { name: "Hold", family: "", bars: 1, hits: &[all(0, BAR, 100)] },
    Style {
        name: "Pulse",
        family: "Steady",
        bars: 1,
        hits: &[all(0, 84, 100), all(96, 84, 79), all(192, 84, 91), all(288, 84, 79)],
    },
    Style {
        name: "Offbeat",
        family: "Steady",
        bars: 1,
        hits: &[all(48, 30, 91), all(144, 30, 100), all(240, 30, 88), all(336, 30, 97)],
    },
    Style {
        name: "Bass + Chord",
        family: "Steady",
        bars: 1,
        hits: &[one(0, 90, 0, 100), from(1, 96, 60, 79), one(192, 90, 0, 94), from(1, 288, 60, 85)],
    },
    Style {
        name: "Broken",
        family: "Flowing",
        bars: 2,
        hits: &[
            one(0, 372, 0, 100),
            one(48, 324, 1, 79),
            one(96, 276, 2, 85),
            from(3, 144, 228, 91),
            one(BAR, 372, 0, 94),
            one(BAR + 48, 324, 2, 79),
            one(BAR + 96, 276, 1, 82),
            from(3, BAR + 192, 180, 88),
        ],
    },
    Style {
        name: "Ballad",
        family: "Slow",
        bars: 2,
        hits: &[
            one(0, 372, 0, 100),
            from(1, 48, 132, 70),
            from(1, 192, 132, 79),
            one(336, 40, 2, 67),
            one(BAR, 372, 0, 91),
            from(1, BAR + 96, 180, 76),
            one(BAR + 288, 42, 1, 67),
            one(BAR + 336, 42, 2, 73),
        ],
    },
    Style {
        name: "Syncopated",
        family: "Rhythmic",
        bars: 2,
        hits: &[
            all(0, 60, 100),
            all(72, 48, 82),
            all(168, 60, 97),
            all(264, 48, 85),
            all(336, 40, 91),
            all(BAR, 60, 97),
            all(BAR + 72, 48, 82),
            all(BAR + 144, 60, 88),
            all(BAR + 240, 72, 100),
            all(BAR + 336, 24, 76),
        ],
    },
    Style {
        name: "Jazz Comp",
        family: "Jazz",
        bars: 2,
        hits: &[
            all(0, 80, 88),
            all(160, 28, 100),
            from(1, 352, 26, 79),
            from(1, BAR + 64, 28, 94),
            all(BAR + 192, 72, 82),
            from(1, BAR + 256, 24, 97),
        ],
    },
    Style {
        name: "Triplet",
        family: "Triplets",
        bars: 1,
        hits: &[
            one(0, 58, 0, 100),
            from(1, 64, 26, 73),
            from(1, 96, 54, 85),
            from(1, 160, 26, 73),
            one(192, 58, 0, 94),
            from(1, 256, 26, 76),
            from(1, 288, 54, 85),
            one(352, 28, 2, 76),
        ],
    },
    Style {
        name: "Eighths",
        family: "Steady",
        bars: 1,
        hits: &[
            all(0, 40, 100),
            all(48, 40, 74),
            all(96, 40, 84),
            all(144, 40, 74),
            all(192, 40, 94),
            all(240, 40, 74),
            all(288, 40, 84),
            all(336, 40, 78),
        ],
    },
    Style { name: "Two Beats", family: "Steady", bars: 1, hits: &[all(0, 180, 100), all(192, 180, 86)] },
    Style {
        name: "Staccato",
        family: "Steady",
        bars: 1,
        hits: &[all(0, 20, 100), all(96, 20, 82), all(192, 20, 92), all(288, 20, 82)],
    },
    Style {
        name: "Lullaby",
        family: "Slow",
        bars: 2,
        hits: &[
            one(0, 186, 0, 90),
            one(96, 90, 1, 70),
            one(144, 42, 2, 66),
            from(2, 192, 180, 76),
            one(BAR, 186, 0, 86),
            one(BAR + 48, 132, 2, 68),
            one(BAR + 96, 90, 1, 68),
            from(1, BAR + 192, 180, 78),
        ],
    },
    Style {
        name: "Breath",
        family: "Slow",
        bars: 2,
        hits: &[one(0, 740, 0, 90), from(1, 96, 400, 68), from(1, 576, 164, 76)],
    },
    Style {
        name: "Slow Rise",
        family: "Slow",
        bars: 2,
        hits: &[
            one(0, 756, 0, 80),
            one(96, 460, 1, 70),
            one(192, 364, 2, 78),
            from(3, 288, 268, 86),
            from(1, 576, 180, 94),
        ],
    },
    Style {
        name: "Alberti",
        family: "Flowing",
        bars: 1,
        hits: &[
            one(0, 46, 0, 100),
            one(48, 46, 2, 74),
            one(96, 46, 1, 80),
            one(144, 46, 2, 74),
            one(192, 46, 0, 90),
            from(3, 240, 46, 78),
            one(288, 46, 1, 80),
            one(336, 46, 2, 74),
        ],
    },
    Style {
        name: "Waves",
        family: "Flowing",
        bars: 1,
        hits: &[
            one(0, 46, 0, 100),
            one(24, 46, 1, 70),
            one(48, 46, 2, 76),
            from(3, 72, 46, 84),
            one(96, 46, 2, 74),
            one(120, 46, 1, 70),
            one(144, 46, 0, 92),
            one(168, 46, 1, 70),
            one(192, 46, 2, 78),
            from(3, 216, 46, 86),
            one(240, 46, 2, 74),
            one(264, 46, 1, 70),
            one(288, 46, 0, 90),
            one(312, 46, 2, 72),
            one(336, 46, 1, 78),
            one(360, 24, 2, 72),
        ],
    },
    Style {
        name: "Picking",
        family: "Flowing",
        bars: 1,
        hits: &[
            one(0, 180, 0, 100),
            one(48, 130, 2, 76),
            one(96, 90, 1, 82),
            from(3, 144, 120, 86),
            one(192, 180, 0, 92),
            one(216, 120, 2, 74),
            one(288, 90, 1, 80),
            from(3, 312, 66, 84),
        ],
    },
    Style {
        name: "Harp",
        family: "Flowing",
        bars: 1,
        hits: &[
            one(0, 372, 0, 94),
            one(24, 250, 1, 76),
            one(48, 180, 2, 82),
            from(3, 72, 300, 90),
            one(240, 132, 2, 72),
            one(288, 84, 1, 68),
        ],
    },
    Style {
        name: "Tresillo",
        family: "Rhythmic",
        bars: 1,
        hits: &[
            all(0, 64, 100),
            all(72, 64, 82),
            all(144, 42, 90),
            all(192, 64, 96),
            all(264, 64, 80),
            all(336, 42, 88),
        ],
    },
    Style {
        name: "Gallop",
        family: "Rhythmic",
        bars: 1,
        hits: &[
            all(0, 42, 100),
            all(48, 18, 74),
            all(72, 18, 80),
            all(96, 42, 94),
            all(144, 18, 68),
            all(168, 18, 74),
            all(192, 42, 100),
            all(240, 18, 74),
            all(264, 18, 80),
            all(288, 42, 94),
            all(336, 18, 68),
            all(360, 18, 74),
        ],
    },
    Style {
        name: "House",
        family: "Rhythmic",
        bars: 1,
        hits: &[all(48, 36, 94), all(144, 36, 86), all(216, 18, 76), all(240, 36, 100), all(336, 36, 86)],
    },
    Style {
        name: "Skank",
        family: "Rhythmic",
        bars: 1,
        hits: &[
            one(0, 84, 0, 88),
            from(1, 96, 26, 100),
            one(192, 60, 0, 84),
            one(264, 20, 0, 76),
            from(1, 288, 26, 96),
        ],
    },
    Style {
        name: "Funk",
        family: "Rhythmic",
        bars: 1,
        hits: &[
            all(0, 30, 100),
            all(72, 18, 76),
            all(144, 20, 88),
            all(168, 18, 74),
            all(240, 40, 96),
            all(312, 18, 78),
        ],
    },
    Style {
        name: "Crescendo",
        family: "Expressive",
        bars: 2,
        hits: &[
            all(0, 88, 46),
            all(96, 88, 54),
            all(192, 88, 62),
            all(288, 88, 70),
            all(384, 88, 78),
            all(480, 88, 86),
            all(576, 88, 93),
            all(672, 88, 100),
        ],
    },
    Style {
        name: "Decrescendo",
        family: "Expressive",
        bars: 2,
        hits: &[
            all(0, 88, 100),
            all(96, 88, 93),
            all(192, 88, 86),
            all(288, 88, 78),
            all(384, 88, 70),
            all(480, 88, 62),
            all(576, 88, 54),
            all(672, 88, 46),
        ],
    },
    Style {
        name: "Heartbeat",
        family: "Expressive",
        bars: 1,
        hits: &[all(0, 30, 100), all(72, 42, 68), all(192, 30, 92), all(264, 42, 64)],
    },
    Style {
        name: "Question",
        family: "Expressive",
        bars: 2,
        hits: &[
            one(0, 372, 0, 94),
            from(1, 96, 84, 76),
            from(1, 192, 180, 90),
            one(BAR, 372, 0, 82),
            one(BAR + 96, 90, 2, 72),
            one(BAR + 192, 180, 1, 66),
        ],
    },
    Style { name: "Charleston", family: "Jazz", bars: 1, hits: &[all(0, 132, 90), all(160, 30, 100)] },
    Style {
        name: "Bossa",
        family: "Jazz",
        bars: 2,
        hits: &[
            one(0, 132, 0, 92),
            from(1, 0, 40, 84),
            from(1, 72, 40, 78),
            from(1, 144, 42, 92),
            one(192, 180, 0, 86),
            from(1, 240, 40, 80),
            from(1, 312, 60, 90),
            one(BAR, 132, 0, 92),
            from(1, BAR + 48, 40, 80),
            from(1, BAR + 144, 60, 90),
            one(BAR + 192, 180, 0, 86),
            from(1, BAR + 216, 40, 78),
            from(1, BAR + 288, 60, 88),
        ],
    },
    Style {
        name: "Late Night",
        family: "Jazz",
        bars: 2,
        hits: &[
            one(0, 360, 0, 84),
            from(1, 64, 250, 70),
            one(BAR, 360, 0, 80),
            from(1, BAR + 160, 150, 78),
            one(BAR + 352, 28, 2, 66),
        ],
    },
    Style {
        name: "Swing Push",
        family: "Swing",
        bars: 1,
        hits: &[all(64, 26, 86), all(160, 58, 100), all(288, 40, 82), all(352, 28, 94)],
    },
    Style {
        name: "Shuffle",
        family: "Swing",
        bars: 1,
        hits: &[
            all(0, 56, 98),
            all(64, 26, 80),
            all(96, 56, 92),
            all(160, 26, 74),
            all(192, 56, 98),
            all(256, 26, 80),
            all(288, 56, 92),
            all(352, 26, 74),
        ],
    },
    Style {
        name: "Stride",
        family: "Swing",
        bars: 1,
        hits: &[
            one(0, 84, 0, 100),
            from(1, 96, 44, 82),
            one(192, 84, 2, 92),
            from(1, 288, 44, 84),
            one(352, 28, 1, 72),
        ],
    },
    Style {
        name: "Twelve Eight",
        family: "Triplets",
        bars: 1,
        hits: &[
            one(0, 30, 0, 100),
            one(32, 30, 1, 72),
            one(64, 30, 2, 76),
            from(3, 96, 30, 88),
            one(128, 30, 2, 74),
            one(160, 30, 1, 72),
            one(192, 30, 0, 94),
            one(224, 30, 1, 72),
            one(256, 30, 2, 76),
            from(3, 288, 30, 86),
            one(320, 30, 2, 74),
            one(352, 30, 1, 76),
        ],
    },
    Style {
        name: "Three on Two",
        family: "Triplets",
        bars: 1,
        hits: &[
            all(0, 54, 100),
            all(64, 54, 78),
            all(128, 54, 88),
            all(192, 54, 94),
            all(256, 54, 78),
            all(320, 54, 86),
        ],
    },
    Style {
        name: "Rolling",
        family: "Triplets",
        bars: 1,
        hits: &[
            one(0, 184, 0, 100),
            one(32, 152, 1, 74),
            from(2, 64, 120, 84),
            one(192, 184, 0, 92),
            one(224, 152, 1, 72),
            from(2, 256, 120, 82),
        ],
    },
    Style {
        name: "Scattered",
        family: "Free",
        bars: 2,
        hits: &[
            one(0, 40, 2, 82),
            one(72, 110, 0, 96),
            from(1, 216, 30, 74),
            one(312, 90, 1, 66),
            all(BAR + 24, 20, 100),
            one(BAR + 120, 42, 3, 70),
            from(2, BAR + 168, 140, 86),
            one(BAR + 336, 40, 0, 78),
        ],
    },
    Style {
        name: "Mirror",
        family: "Free",
        bars: 2,
        hits: &[
            one(0, 72, 0, 96),
            one(72, 48, 1, 78),
            one(120, 24, 2, 72),
            from(3, 144, 24, 84),
            all(288, 192, 90),
            from(3, 600, 24, 84),
            one(624, 24, 2, 72),
            one(648, 48, 1, 78),
            one(696, 72, 0, 96),
        ],
    },
    Style {
        name: "Islands",
        family: "Free",
        bars: 2,
        hits: &[from(2, 0, 250, 76), one(288, 440, 0, 92), from(1, 528, 200, 70)],
    },
    Style {
        name: "Stutter",
        family: "Free",
        bars: 1,
        hits: &[
            all(0, 14, 100),
            all(24, 14, 74),
            all(48, 60, 86),
            all(216, 14, 94),
            all(240, 14, 74),
            all(264, 90, 84),
        ],
    },
];
pub const STYLE_COUNT: usize = STYLES.len();

pub fn style_name(style: i32) -> &'static str {
    STYLES[index(style, STYLE_COUNT)].name
}

/// Familles de styles, sans Hold, dans l'ordre du menu. Les familles vont du plus posé au
/// plus libre, à la manière de celles des Performances de Scaler.
const FAMILIES: [&str; 9] =
    ["Steady", "Slow", "Flowing", "Rhythmic", "Expressive", "Jazz", "Swing", "Triplets", "Free"];

/// Chaque famille et ses styles.
pub fn style_families() -> impl Iterator<Item = (&'static str, Vec<i32>)> {
    FAMILIES.iter().map(|&family| {
        (family, (0..STYLE_COUNT as i32).filter(|&style| STYLES[style as usize].family == family).collect())
    })
}

/// Styles dans l'ordre du menu : la modulation le suit, pour qu'une partie de sa course
/// reste dans une famille.
static MENU_ORDER: LazyLock<Vec<i32>> =
    LazyLock::new(|| std::iter::once(HOLD).chain(style_families().flat_map(|(_, styles)| styles)).collect());

/// Rang d'un style dans le menu, et l'inverse.
pub fn menu_position(style: i32) -> i32 {
    MENU_ORDER.iter().position(|&other| other == style).unwrap_or(0) as i32
}
pub fn style_at(position: i32) -> i32 {
    MENU_ORDER[index(position, STYLE_COUNT)]
}

/// Note d'un cycle. Débuts et durées sont en noires.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct ScoreNote {
    /// Entre 0 et la durée du cycle.
    pub start: f64,
    /// La fin peut dépasser le cycle.
    pub length: f64,
    pub note: i32,
    pub velocity: i32,
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct Score {
    /// Durée du cycle, en noires.
    pub length: f64,
    /// Dans l'ordre où elles commencent.
    pub notes: Vec<ScoreNote>,
}

impl Score {
    /// Le style des réglages, appliqué à un accord dont les notes sont triées.
    pub fn new(pad: &PadSettings, chord: &[i32]) -> Self {
        let style = &STYLES[index(pad.style, STYLE_COUNT)];
        let held = index(pad.style, STYLE_COUNT) as i32 == HOLD;
        // Hold ne dépend que de l'accord.
        let speed = if held { 1.0 } else { [2.0, 1.0, 0.5][index(pad.speed, SPEED_NAMES.len())] };
        let quarters = |ticks: i32| ticks as f64 / PPQN as f64 * speed;
        let length = quarters(style.bars * BAR);
        let mut notes: Vec<ScoreNote> = Vec::new();
        if chord.is_empty() {
            return Self { length, notes };
        }
        for (i, hit) in style.hits.iter().enumerate() {
            let start = quarters(hit.at);
            let mut end = start + quarters(hit.length);
            if pad.legato {
                let next = style.hits.get(i + 1).map_or(length + quarters(style.hits[0].at), |next| quarters(next.at));
                end = end.max(next);
            }
            let velocity = round_f64((pad.velocity * hit.accent) as f64 / 100.0).clamp(1, 127);

            let voices = voices(hit, chord);
            // Notes que le strum joue d'abord ensemble.
            let together = if pad.group { 3 } else { 1 };
            let strummed = if pad.strum { voices.len().saturating_sub(together) } else { 0 };
            let mut interval = division_ticks(pad.strum_division) as f64 / PPQN as f64;
            if strummed > 0 && !held {
                // La dernière note garde la moitié de la durée, même pour un accord bref.
                interval = interval.min(quarters(hit.length) / 2.0 / strummed as f64);
            }
            for (voice, &note) in voices.iter().enumerate() {
                let rank = if pad.strum { (voice + 1).saturating_sub(together) } else { 0 };
                let start = start + rank as f64 * interval;
                if start < end {
                    notes.push(ScoreNote { start, length: end - start, note, velocity });
                }
            }
        }
        notes.sort_by(|a, b| a.start.total_cmp(&b.start));
        // Une note s'arrête quand la même est rejouée, y compris au cycle suivant.
        for i in 0..notes.len() {
            let ScoreNote { start, note, .. } = notes[i];
            let later = notes[i + 1..].iter().map(|other| (other, other.start));
            let wrapped = notes[..=i].iter().map(|other| (other, other.start + length));
            if let Some((_, again)) = later.chain(wrapped).find(|(other, _)| other.note == note) {
                notes[i].length = notes[i].length.min(again - start);
            }
        }
        // Un accord d'une note peut demander deux fois la même au même instant.
        notes.retain(|note| note.length > EPSILON);
        Self { length, notes }
    }
}

fn voices<'a>(hit: &Hit, chord: &'a [i32]) -> &'a [i32] {
    let top = chord.len() - 1;
    if hit.voice <= top {
        return &chord[hit.voice..if hit.block { chord.len() } else { hit.voice + 1 }];
    }
    // Aller-retour : 0 1 2 1 0 1... pour un accord de trois notes.
    let at = if top == 0 { 0 } else { hit.voice % (2 * top) };
    let at = at.min(2 * top - at);
    &chord[at..=at]
}

/// Une note entamée avant un changement d'accord n'est reprise que s'il lui reste une
/// triple croche, pour éviter les notes trop brèves.
const SHORTEST_RESUMED: f64 = 0.125;
/// Différence de calcul tolérée entre deux positions.
const EPSILON: f64 = 1.0e-9;

/// Joue un [`Score`] en boucle, calé sur la mesure.
#[derive(Default)]
pub struct StylePlayer {
    score: Score,
    /// Notes qui sonnent et leur fin.
    held: Vec<(i32, f64)>,
    channel: i32,
    /// Position jusqu'où les attaques sont jouées ; `None` à l'arrêt.
    done: Option<f64>,
    /// Derniers réglages et accord, d'où vient `score`.
    last: Option<(PadSettings, Vec<i32>)>,
}

impl StylePlayer {
    /// Renvoie `true` s'il jouait.
    pub(crate) fn stop(&mut self, midi: &mut MidiBuffer, out: &mut NoteOutput) -> bool {
        for (note, _) in self.held.drain(..) {
            out.note_off(midi, self.channel, note, 0);
        }
        self.last = None;
        self.done.take().is_some()
    }

    pub(crate) fn process(
        &mut self,
        midi: &mut MidiBuffer,
        out: &mut NoteOutput,
        block: &Block,
        settings: &PadSettings,
        chord: &[i32],
    ) {
        let (start, end) = (block.start_ppq, block.end_ppq);
        // Une horloge externe recule parfois d'une fraction de top : rien n'est rejoué.
        let done = self.done.filter(|&done| start > done - CLOCK_JITTER && start < done + CLOCK_JITTER);
        let mut resume = done.is_none();
        let changed = match &self.last {
            Some((last, notes)) => last != settings || notes != chord,
            None => true,
        };
        if changed {
            resume |= self.last.as_ref().is_none_or(|(last, notes)| {
                notes != chord
                    || (last.style, last.speed, last.midi_channel)
                        != (settings.style, settings.speed, settings.midi_channel)
            });
            self.score = Score::new(settings, chord);
            self.last = Some((*settings, chord.to_vec()));
        }
        let from = done.unwrap_or(start - EPSILON);
        self.done = Some((end - EPSILON).max(from));

        if resume {
            self.resume(midi, out, block, settings, from, done.is_some());
        }
        for (at, played) in self.attacks(from, end - EPSILON) {
            self.release(midi, out, block, at, settings.legato);
            if let Some(held) = self.held.iter().position(|(note, _)| *note == played.note) {
                self.held.remove(held);
                out.note_off(midi, self.channel, played.note, block.offset(at));
            }
            out.note_on(midi, self.channel, played.note, played.velocity, block.offset(at));
            self.held.push((played.note, at + played.length));
        }
        self.release(midi, out, block, end, true);
    }

    /// Attaques dont la position est dans `from..to`, dans l'ordre.
    fn attacks(&self, from: f64, to: f64) -> Vec<(f64, ScoreNote)> {
        let length = self.score.length;
        let cycles = (from / length).floor() as i64..=(to / length).floor() as i64;
        cycles
            .flat_map(|cycle| self.score.notes.iter().map(move |note| (cycle as f64 * length + note.start, *note)))
            .filter(|(at, _)| (from..to).contains(at))
            .collect()
    }

    /// Arrête les notes finies avant `to`, et celles qui finissent à `to` sauf si
    /// `after_attack` : avec LEGATO, elles s'arrêtent après l'attaque suivante.
    fn release(&mut self, midi: &mut MidiBuffer, out: &mut NoteOutput, block: &Block, to: f64, after_attack: bool) {
        let limit = if after_attack { to - EPSILON } else { to + EPSILON };
        let channel = self.channel;
        self.held.retain(|&(note, end)| {
            let keep = end >= limit;
            if !keep {
                out.note_off(midi, channel, note, block.offset(end));
            }
            keep
        });
    }

    /// Remplace les notes qui sonnent par celles que le style tient à cet instant. Avec
    /// LEGATO, les notes communes ne sont pas rejouées.
    fn resume(
        &mut self,
        midi: &mut MidiBuffer,
        out: &mut NoteOutput,
        block: &Block,
        settings: &PadSettings,
        from: f64,
        continuing: bool,
    ) {
        let length = self.score.length;
        let cycle = (from / length).floor();
        let mut sounding: Vec<(ScoreNote, f64)> = Vec::new();
        for start in [cycle - 1.0, cycle].map(|cycle| cycle * length) {
            for note in &self.score.notes {
                let end = start + note.start + note.length;
                if start + note.start < from && end >= block.end_ppq + SHORTEST_RESUMED {
                    sounding.push((*note, end));
                }
            }
        }
        let channel = settings.midi_channel.clamp(1, 16);
        let mut leaving = std::mem::take(&mut self.held);
        if settings.legato && continuing && channel == self.channel {
            leaving.retain(|&(note, _)| {
                let Some(at) = sounding.iter().position(|(other, _)| other.note == note) else { return true };
                self.held.push((note, sounding.remove(at).1));
                false
            });
        }
        let old_channel = std::mem::replace(&mut self.channel, channel);
        let (before, after) = if settings.legato { (Vec::new(), leaving) } else { (leaving, Vec::new()) };
        for (note, _) in before {
            out.note_off(midi, old_channel, note, 0);
        }
        for (note, end) in sounding {
            out.note_on(midi, channel, note.note, note.velocity, 0);
            self.held.push((note.note, end));
        }
        for (note, _) in after {
            out.note_off(midi, old_channel, note, 0);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn every_style_is_in_the_menu_once() {
        let mut listed: Vec<i32> = style_families().flat_map(|(_, styles)| styles).collect();
        listed.sort_unstable();
        assert_eq!(listed, (1..STYLE_COUNT as i32).collect::<Vec<_>>());
        let mut names: Vec<&str> = STYLES.iter().map(|style| style.name).collect();
        names.sort_unstable();
        names.dedup();
        assert_eq!(names.len(), STYLE_COUNT);
    }

    #[test]
    fn every_style_fits_its_bars_and_any_chord() {
        for (style, Style { name, bars, hits, .. }) in STYLES.iter().enumerate() {
            assert!(hits.is_sorted_by_key(|hit| hit.at), "{name}");
            assert!(hits.iter().all(|hit| hit.length > 0 && hit.at + hit.length <= bars * BAR), "{name}");
            for size in 0..=12 {
                let chord: Vec<i32> = (0..size).map(|voice| 48 + 3 * voice).collect();
                for (strum, group, legato) in [(false, false, false), (true, false, false), (true, true, true)] {
                    let pad =
                        PadSettings { style: style as i32, strum, group, legato, velocity: 127, ..Default::default() };
                    let score = Score::new(&pad, &chord);
                    assert_eq!(score.notes.is_empty(), size == 0, "{name}");
                    for (i, note) in score.notes.iter().enumerate() {
                        assert!((0.0..score.length).contains(&note.start) && note.length > 0.0, "{name} {note:?}");
                        // La même note ne se chevauche jamais.
                        let overlaps = score.notes[i + 1..]
                            .iter()
                            .any(|other| other.note == note.note && other.start < note.start + note.length - EPSILON);
                        assert!(!overlaps, "{name}, {size} notes");
                    }
                    // Toutes les voix de l'accord s'entendent.
                    assert!(chord.iter().all(|&note| score.notes.iter().any(|other| other.note == note)), "{name}");
                }
            }
        }
    }
}
