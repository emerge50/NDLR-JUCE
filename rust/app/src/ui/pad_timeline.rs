//! Timeline du Pad : ce que le style joue, comme un piano roll. Le temps va de gauche
//! à droite et les notes de bas en haut.

use gpui::{AnyElement, Context, IntoElement};
use ndlr_engine::pad_style::Score;

use super::pad::ENTRY_CAPTION;
use super::painter::{Align, Painter, Rect, alpha, brighter, colour, rect};
use super::widgets::{Elements, drawing};
use super::{Editor, PAD_TAB};

/// Noms des notes, à gauche, et numéros des mesures, en haut.
const NAMES: f32 = 32.0;
const BARS: f32 = 15.0;
const BEATS: f64 = 4.0;
/// Étendue minimale, en demi-tons, pour que les écarts restent comparables.
const SMALLEST_RANGE: i32 = 12;
const NOTE_NAMES: [&str; 12] = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"];

impl Editor {
    /// Ce que le Pad joue, ou jouera pour le pas en cours de saisie.
    fn timeline(&self) -> Timeline {
        let mut area = self.layout.rect("Pad / Timeline");
        let (pad, notes) = match self.harmony.entry {
            Some(step) => {
                area.take_top(ENTRY_CAPTION);
                (self.heard_pad(), self.entry_notes(step))
            }
            None => (self.heard_pad(), self.pad_voicing().notes),
        };
        Timeline::new(area, Score::new(&pad, &notes), &notes)
    }

    pub fn pad_timeline(&self, out: &mut Elements) {
        let timeline = self.timeline();
        out.push(drawing(timeline.area, move |p| timeline.paint(p)).into_any_element());
    }

    /// Tête de lecture et notes qui sonnent, redessinées à chaque image sans le reste.
    pub fn pad_playhead(&self, out: &mut Elements, _: &mut Context<Self>) {
        // Pendant la saisie, la timeline montre un pas qui n'est pas forcément joué.
        if self.generator_tab == PAD_TAB
            && self.view.running
            && self.heard_pad().enabled
            && self.harmony.entry.is_none()
        {
            let (timeline, ppq) = (self.timeline(), self.view.ppq);
            let playhead: AnyElement =
                drawing(timeline.area, move |p| timeline.paint_playhead(p, ppq)).into_any_element();
            out.push(playhead);
        }
    }
}

struct Timeline {
    area: Rect,
    score: Score,
    /// Notes de l'accord, de la plus grave à la plus aiguë.
    chord: Vec<i32>,
    /// Durée montrée, en noires : au moins une mesure.
    length: f64,
    /// Note de la ligne du bas, et nombre de lignes.
    lowest: i32,
    rows: i32,
}

impl Timeline {
    fn new(area: Rect, score: Score, chord: &[i32]) -> Self {
        let low = chord.iter().copied().min().unwrap_or(48);
        let high = chord.iter().copied().max().unwrap_or(low + SMALLEST_RANGE);
        let spare = (SMALLEST_RANGE - (high - low)).max(0);
        let length = score.length.max(BEATS);
        Self { area, score, chord: chord.to_vec(), length, lowest: low - spare / 2 - 1, rows: high - low + spare + 3 }
    }
    /// Zone des notes, dans la timeline.
    fn grid(&self) -> Rect {
        rect(NAMES, BARS, self.area.w - NAMES - 1.0, self.area.h - BARS - 1.0)
    }
    fn x(&self, ppq: f64) -> f32 {
        let grid = self.grid();
        grid.x + grid.w * (ppq / self.length) as f32
    }
    fn y(&self, note: i32) -> f32 {
        let grid = self.grid();
        grid.bottom() - grid.h * ((note - self.lowest) as f32 + 0.5) / self.rows as f32
    }
    /// Traits visibles : note, vélocité, début et fin. Le cycle se répète jusqu'au bord,
    /// et une note qui le dépasse continue au début.
    fn bars(&self) -> Vec<(i32, i32, f64, f64)> {
        let cycles = (self.length / self.score.length).round() as i32;
        (-1..cycles)
            .flat_map(|cycle| self.score.notes.iter().map(move |note| (cycle as f64 * self.score.length, note)))
            .map(|(offset, note)| (note.note, note.velocity, offset + note.start, offset + note.start + note.length))
            .filter(|&(_, _, _, end)| end > 1.0e-6)
            .map(|(note, velocity, start, end)| (note, velocity, start.max(0.0), end.min(self.length)))
            .collect()
    }
    fn bar_rect(&self, note: i32, start: f64, end: f64) -> Rect {
        let height = (self.grid().h / self.rows as f32 * 0.75).clamp(4.5, 8.0);
        let (left, right) = (self.x(start), self.x(end));
        // Un point sépare deux notes répétées.
        rect(left + 0.5, self.y(note) - height / 2.0, (right - left - 1.5).max(2.0), height)
    }

    fn paint(&self, p: &mut Painter) {
        let (green, grid) = (colour::GREEN, self.grid());
        let area = p.area().inset(1.0, 0.6);
        p.round(area, 6.0, alpha(colour::BACKGROUND, 0.58));
        p.outline(area, 6.0, 1.2, alpha(green, 0.52));

        let beats = self.length.round() as i32;
        for beat in 0..beats {
            let x = self.x(beat as f64);
            let bar = beat % BEATS as i32 == 0;
            p.vertical(
                x,
                if bar { area.y } else { grid.y },
                area.bottom(),
                alpha(green, if bar { 0.34 } else { 0.13 }),
            );
            let (text, strength) = if bar {
                (format!("{}", beat / BEATS as i32 + 1), 1.0)
            } else {
                (format!("{}.{}", beat / BEATS as i32 + 1, beat % BEATS as i32 + 1), 0.55)
            };
            let place = rect(x + 4.0, 1.0, 30.0, BARS);
            p.text(&text, place, 9.0, bar, Align::Left, alpha(colour::MUTED, strength));
        }

        let mut below = f32::MAX;
        for &note in &self.chord {
            let y = self.y(note);
            p.horizontal(y, grid.x, grid.right(), alpha(green, 0.10));
            // Deux notes voisines : seule la plus grave est nommée.
            if below - y >= 8.0 {
                let name = format!("{}{}", NOTE_NAMES[(note % 12) as usize], note / 12 - 2);
                p.text(&name, rect(3.0, y - 6.0, NAMES - 7.0, 12.0), 9.0, true, Align::Right, colour::MUTED);
                below = y;
            }
        }
        for (note, velocity, start, end) in self.bars() {
            p.round(self.bar_rect(note, start, end), 2.0, alpha(green, 0.25 + 0.65 * velocity as f32 / 127.0));
        }
    }

    fn paint_playhead(&self, p: &mut Painter, ppq: f64) {
        let position = ppq.rem_euclid(self.length);
        let lit = brighter(colour::GREEN, 0.9);
        for (note, _, start, end) in self.bars() {
            if start <= position && position < end {
                p.round(self.bar_rect(note, start, end), 2.0, lit);
            }
        }
        p.vertical(self.x(position), 1.0, p.height - 1.0, alpha(colour::ORANGE, 0.9));
    }
}

#[cfg(test)]
mod tests {
    use ndlr_engine::chords::PadSettings;
    use ndlr_engine::pad_style::STYLE_COUNT;

    use super::*;

    #[test]
    fn every_note_is_drawn_inside_the_timeline() {
        for (style, speed) in (0..STYLE_COUNT as i32).flat_map(|style| (0..3).map(move |speed| (style, speed))) {
            for chord in [&[][..], &[60], &[48, 52, 55], &[0, 127], &[36, 55, 60, 64, 70, 74, 78, 81]] {
                let pad = PadSettings { style, speed, legato: true, ..Default::default() };
                let timeline = Timeline::new(rect(0.0, 0.0, 520.0, 122.0), Score::new(&pad, chord), chord);
                let grid = timeline.grid();
                for (note, _, start, end) in timeline.bars() {
                    let bar = timeline.bar_rect(note, start, end);
                    assert!(
                        bar.x >= grid.x
                            && bar.right() <= grid.right() + 1.0
                            && bar.y >= grid.y - 2.0
                            && bar.bottom() <= grid.bottom() + 2.0,
                        "style {style}, {chord:?} : {bar:?}"
                    );
                }
            }
        }
    }
}
