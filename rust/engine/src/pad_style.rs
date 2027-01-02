//! Styles de jeu du Pad : des rythmes qui se répartissent les notes de l'accord.
//!
//! [`Score`] donne les notes d'un cycle : le moteur les joue et l'interface les
//! dessine.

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
pub const DEFAULT_DYNAMICS: i32 = 60;

/// Attaque d'un style. Un rang plus grand que l'accord revient vers le grave.
struct Hit {
    /// Début et durée, en impulsions.
    at: i32,
    length: i32,
    /// Rang de la voix la plus grave, 0 pour la basse.
    voice: usize,
    /// Joue aussi toutes les voix au-dessus.
    block: bool,
    /// 100 : au niveau de VELOCITY.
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
    /// Durée, en mesures de quatre temps.
    bars: i32,
    hits: &'static [Hit],
}

const BAR: i32 = 4 * PPQN;

/// Motifs écrits pour NDLR. L'index est enregistré dans les projets : ajouter à la fin.
/// 24 impulsions font une double croche, 32 une croche de triolet.
const STYLES: [Style; 9] = [
    Style { name: "Hold", bars: 1, hits: &[all(0, BAR, 100)] },
    Style { name: "Pulse", bars: 1, hits: &[all(0, 84, 100), all(96, 84, 65), all(192, 84, 85), all(288, 84, 65)] },
    Style { name: "Offbeat", bars: 1, hits: &[all(48, 30, 85), all(144, 30, 100), all(240, 30, 80), all(336, 30, 95)] },
    Style {
        name: "Bass + Chord",
        bars: 1,
        hits: &[one(0, 90, 0, 100), from(1, 96, 60, 65), one(192, 90, 0, 90), from(1, 288, 60, 75)],
    },
    Style {
        name: "Broken",
        bars: 2,
        hits: &[
            one(0, 372, 0, 100),
            one(48, 324, 1, 65),
            one(96, 276, 2, 75),
            from(3, 144, 228, 85),
            one(BAR, 372, 0, 90),
            one(BAR + 48, 324, 2, 65),
            one(BAR + 96, 276, 1, 70),
            from(3, BAR + 192, 180, 80),
        ],
    },
    Style {
        name: "Ballad",
        bars: 2,
        hits: &[
            one(0, 372, 0, 100),
            from(1, 48, 132, 50),
            from(1, 192, 132, 65),
            one(336, 40, 2, 45),
            one(BAR, 372, 0, 85),
            from(1, BAR + 96, 180, 60),
            one(BAR + 288, 42, 1, 45),
            one(BAR + 336, 42, 2, 55),
        ],
    },
    Style {
        name: "Syncopated",
        bars: 2,
        hits: &[
            all(0, 60, 100),
            all(72, 48, 70),
            all(168, 60, 95),
            all(264, 48, 75),
            all(336, 40, 85),
            all(BAR, 60, 95),
            all(BAR + 72, 48, 70),
            all(BAR + 144, 60, 80),
            all(BAR + 240, 72, 100),
            all(BAR + 336, 24, 60),
        ],
    },
    Style {
        name: "Jazz Comp",
        bars: 2,
        hits: &[
            all(0, 80, 80),
            all(160, 28, 100),
            from(1, 352, 26, 65),
            from(1, BAR + 64, 28, 90),
            all(BAR + 192, 72, 70),
            from(1, BAR + 256, 24, 95),
        ],
    },
    Style {
        name: "Triplet",
        bars: 1,
        hits: &[
            one(0, 58, 0, 100),
            from(1, 64, 26, 55),
            from(1, 96, 54, 75),
            from(1, 160, 26, 55),
            one(192, 58, 0, 90),
            from(1, 256, 26, 60),
            from(1, 288, 54, 75),
            one(352, 28, 2, 60),
        ],
    },
];
pub const STYLE_COUNT: usize = STYLES.len();

pub fn style_names() -> [&'static str; STYLE_COUNT] {
    std::array::from_fn(|style| STYLES[style].name)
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
            let dynamics = if held { 0 } else { pad.dynamics.clamp(0, 100) };
            let level = 1.0 - (100 - hit.accent) as f64 / 100.0 * dynamics as f64 / 100.0;
            let velocity = round_f64(pad.velocity as f64 * level).clamp(1, 127);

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
    fn every_style_fits_its_bars_and_any_chord() {
        for (style, Style { name, bars, hits }) in STYLES.iter().enumerate() {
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
