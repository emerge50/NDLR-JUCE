//! Onglet Bass : grille de 16 pas, avec durées et variantes de chaque pas.

use gpui::{AnyElement, Context, CursorStyle, IntoElement, Window};
use ndlr_engine::DIVISION_NAMES;
use ndlr_engine::drone::{self, Family};
use ndlr_engine::processor::destination as dest;

use super::menu::MenuItem;
use super::painter::{Align, Painter, Rect, alpha, brighter, colour, rect};
use super::widgets::{ButtonStyle, Elements, slot_text};
use super::{Editor, Press};

const POSITION_NAMES: [&str; 4] = ["C1-B2", "C2-B3", "C3-B4", "C4-B5"];
const TYPE_NAMES: [&str; 4] = ["Root", "Root+Oct", "Root+5", "Root+5+Oct"];

/// Couleurs des variantes : contour, texte.
const TRANSPOSE: (u32, u32) = (0x4a80a7, 0x7fd1fe);
const SLIDE: (u32, u32) = (0x9c8f44, 0xab9e51);
const CHORDS: (u32, u32) = (0x3f9e31, 0x76d363);
const LOWEST: (u32, u32) = (0xc17f35, 0xe79e49);
const HIGHEST: (u32, u32) = (0xc56e98, 0xe894ba);
const DIVIDERS: (u32, u32) = (0x93aa37, 0x93aa37);
const STRUM: (u32, u32) = (0xd0644b, 0xd0644b);

fn modifier_colours(modifier: i32) -> (u32, u32) {
    match drone::family(modifier) {
        Family::Transpose => TRANSPOSE,
        Family::Slide => SLIDE,
        Family::Chords => CHORDS,
        Family::StepDividers => DIVIDERS,
        Family::Strum => STRUM,
        Family::HiLow if modifier == drone::LOWEST => LOWEST,
        Family::HiLow => HIGHEST,
        Family::None => (colour::GREEN, colour::GREEN),
    }
}

#[derive(Clone, Copy)]
struct Pattern {
    states: [i32; 16],
    velocities: [i32; 16],
    gates: [i32; 16],
    extensions: [i32; 16],
    modifiers: [i32; 16],
    length: usize,
    playhead: i32,
}

/// Zones de la grille, de haut en bas : variantes, barres, pas, longueur.
#[derive(Clone, Copy)]
struct Grid {
    modifiers: Rect,
    plot: Rect,
    toggles: Rect,
    range: Rect,
    step_width: f32,
}

impl Grid {
    fn new(area: Rect) -> Self {
        let mut rows = area.inset(3.0, 0.0);
        let modifiers = rows.take_top(24.0);
        rows.take_bottom(11.0);
        let toggles = rows.take_bottom(30.0);
        let range = area.inset(5.0, 2.0).take_bottom(6.0);
        Self { modifiers, plot: rows, toggles, range, step_width: rows.w / 16.0 }
    }
    fn x(&self, step: usize) -> f32 {
        self.plot.x + step as f32 * self.step_width
    }
    fn cell_width(&self) -> f32 {
        (self.step_width - 4.0).max(1.0)
    }
    fn step(&self, at: (f32, f32)) -> usize {
        (((at.0 - self.plot.x) / self.step_width).max(0.0) as usize).min(15)
    }
    fn range_handle(&self, length: usize) -> Rect {
        let x = self.range.x + self.range.w * length as f32 / 16.0;
        rect(x - 2.5, self.range.y - 2.0, 5.0, self.range.h + 4.0)
    }
    /// Fin de la note du pas, qui peut couvrir les pas suivants.
    fn gate_end(&self, pattern: &Pattern, step: usize) -> f32 {
        let longest = (pattern.length as i32 - step as i32 - 1).max(0);
        let extension = pattern.extensions[step].clamp(0, longest) as f32;
        let gate = pattern.gates[step].clamp(5, 127) as f32 / 127.0;
        (self.x(step) + 2.0 + extension * self.step_width + self.cell_width() * gate).min(self.plot.right())
    }
    fn gate_near(&self, pattern: &Pattern, at: (f32, f32)) -> Option<usize> {
        self.plot.contains(at).then_some(())?;
        (0..pattern.length)
            .find(|&step| pattern.states[step] == 1 && (at.0 - self.gate_end(pattern, step)).abs() <= 6.0)
    }
    fn is_on_range(&self, pattern: &Pattern, at: (f32, f32)) -> bool {
        self.range_handle(pattern.length).inset(-7.0, -5.0).contains(at)
    }
}

impl Editor {
    pub fn bass_panel(&self, out: &mut Elements, cx: &mut Context<Self>) {
        let green = colour::GREEN;
        let view = &self.view;
        out.push(self.panel(self.layout.rect("Drone"), "", green));
        for (place, text) in
            [("Position", "POSITION"), ("Type", "TYPE"), ("Source", "SOURCE"), ("Division", "DIV"), ("MIDI", "MIDI CH")]
        {
            out.push(self.label(&format!("Drone / {place} Label"), text, 13.0, Align::Centre, colour::MUTED));
        }
        let on = view.heard(dest::BASS_ON, "drone.on") != 0;
        out.push(self.toggle("Drone / On", "ON", "drone.on", on, true, green, cx));

        let slot = view.params.int("drone.patternSlot");
        let text = self.bass_slots().swap_remove(slot as usize - 1).1;
        out.push(self.combo("Drone / Pattern Slot", text, green, true, cx, move |this| {
            let entry = |(choice, text): (i32, String)| {
                MenuItem::action(text, move |this, _, _| this.edit(|processor| processor.load_bass_pattern(choice)))
                    .ticked(choice == slot)
            };
            this.bass_slots().into_iter().map(entry).collect()
        }));
        out.push(self.button(
            "Drone / Pattern Save",
            "SAVE",
            15.0,
            ButtonStyle::Action,
            true,
            green,
            cx,
            |this, press, window, _| {
                let slots = this.bass_slots();
                this.save_menu(press, slots, colour::GREEN, window, |this, slot| {
                    this.edit(|processor| processor.save_bass_pattern(slot))
                });
            },
        ));
        out.push(self.channel_combo("Drone / MIDI Channel", "drone.channel", 1, green, cx));
        let value = view.heard(dest::BASS_POSITION, "drone.position");
        out.push(self.param_combo("Drone / Position", "drone.position", value, 0, &POSITION_NAMES, green, true, cx));
        let value = view.heard(dest::BASS_TYPE, "drone.type");
        out.push(self.param_combo("Drone / Type", "drone.type", value, 0, &TYPE_NAMES, green, true, cx));
        let sources = [
            ("Drone / Source / Key", "KEY"),
            ("Drone / Source / Chord", "CHORD"),
            ("Drone / Source / Scale", "SCALE"),
            ("Drone / Source / Chromatic", "CHROMATIC"),
        ];
        self.choices(&sources, "drone.source", green, 14.0, out, cx);
        let value = view.params.int("drone.division");
        out.push(self.param_combo("Drone / Division", "drone.division", value, 0, &DIVISION_NAMES, green, true, cx));
        out.push(self.bass_grid(cx));
    }

    fn bass_slots(&self) -> Vec<(i32, String)> {
        let saved = self.view.params.int("drone.patternSlot");
        let text = |(index, &used): (usize, &bool)| {
            let slot = index as i32 + 1;
            (slot, slot_text(slot, used, self.view.bass_edited && slot == saved))
        };
        self.view.bass_used.iter().enumerate().map(text).collect()
    }

    fn bass_pattern(&self) -> Pattern {
        let params = &self.view.params;
        Pattern {
            states: params.steps("drone.patternState"),
            velocities: params.steps("drone.patternVelocity"),
            gates: params.steps("drone.patternGate"),
            extensions: params.steps("drone.patternExtension"),
            modifiers: params.steps("drone.patternModifier"),
            length: self.view.heard(dest::BASS_LENGTH, "drone.patternLength").clamp(1, 16) as usize,
            playhead: self.view.bass_step,
        }
    }

    fn bass_grid(&self, cx: &mut Context<Self>) -> AnyElement {
        let pattern = self.bass_pattern();
        let r = self.layout.rect("Drone / Pattern Grid");
        self.control(
            "Drone / Pattern Grid",
            r,
            cx,
            move |p| paint_grid(p, &pattern),
            |this, press, window, _| this.press_grid(press, window),
        )
        .into_any_element()
    }

    fn set_step(&mut self, name: &str, step: usize, value: i32) {
        self.set(&format!("drone.pattern{name}{}", step + 1), value);
    }

    fn press_grid(&mut self, press: Press, window: &mut Window) {
        let pattern = self.bass_pattern();
        let grid = Grid::new(press.local());
        let step = grid.step(press.at);
        if !press.right && grid.is_on_range(&pattern, press.at) {
            self.follow(press, move |this, now| {
                let length = ((now.at.0 - grid.range.x) / grid.range.w * 16.0).round();
                this.set("drone.patternLength", length.clamp(1.0, 16.0));
            });
        } else if grid.modifiers.contains(press.at) {
            if press.right || press.clicks > 1 {
                self.set_step("Modifier", step, drone::NONE);
            } else {
                let cell = rect(grid.x(step), 0.0, grid.step_width, grid.modifiers.h);
                let items = modifier_items(step, pattern.modifiers[step]);
                self.open_menu(cell.offset(press.area.x, press.area.y), colour::GREEN, items, window);
            }
        } else if press.right {
            // Rien d'autre ne se règle au clic droit.
        } else if grid.toggles.contains(press.at) {
            self.set_step("State", step, (pattern.states[step] != 1) as i32);
        } else if grid.plot.contains(press.at) {
            if press.clicks == 2 {
                self.set_step("Velocity", step, 90);
                self.set_step("Gate", step, 127);
                self.set_step("Extension", step, 0);
            } else if let Some(step) = grid.gate_near(&pattern, press.at) {
                self.follow(press, move |this, now| {
                    let longest = (pattern.length - step) as i32 * 127;
                    let length = (now.at.0 - grid.x(step) - 2.0) / grid.step_width * 127.0;
                    let (gate, extension) = split_length((length.round() as i32).clamp(5, longest));
                    this.set_step("Gate", step, gate);
                    this.set_step("Extension", step, extension);
                });
            } else {
                let velocity = move |this: &mut Editor, now: Press| {
                    let level = ((grid.plot.bottom() - now.at.1) / grid.plot.h).clamp(0.0, 1.0);
                    this.set_step("Velocity", step, ((level * 127.0).round() as i32).max(1));
                };
                velocity(self, press);
                self.follow(press, velocity);
            }
        }
    }
}

/// Durée en 127e de pas : fraction du dernier pas, et nombre de pas entiers.
fn split_length(units: i32) -> (i32, i32) {
    let extension = (units - 1) / 127;
    match units - extension * 127 {
        // Une fraction trop courte s'arrondit au pas entier précédent, ou à 5.
        gate if gate < 3 && extension > 0 => (127, extension - 1),
        gate => (gate.max(5), extension),
    }
}

fn modifier_items(step: usize, current: i32) -> Vec<MenuItem> {
    let id = format!("drone.patternModifier{}", step + 1);
    let item = |modifier: i32, text: String, tint: u32| {
        let id = id.clone();
        MenuItem::action(text, move |this, _, _| this.set(&id, modifier)).ticked(modifier == current).coloured(tint)
    };
    let named = |modifiers: std::ops::RangeInclusive<i32>| -> Vec<MenuItem> {
        modifiers.map(|modifier| item(modifier, drone::name(modifier), modifier_colours(modifier).1)).collect()
    };
    let semitones = |modifier: fn(i32) -> i32, tint: u32| -> Vec<MenuItem> {
        let values = (-24..=24).filter(|&value| value != 0);
        values.map(|value| item(modifier(value), drone::signed(value), tint)).collect()
    };
    let family = |text: &'static str, kind: Family, tint: u32, items: Vec<MenuItem>| {
        MenuItem::submenu(text, items).ticked(drone::family(current) == kind).coloured(tint)
    };
    let strums = vec![
        MenuItem::submenu("Downstroke", named(drone::DOWN_FULL..=drone::DOWN_INVERTED_HIGH)).coloured(STRUM.1),
        MenuItem::submenu("Upstroke", named(drone::UP_FULL..=drone::UP_INVERTED_HIGH)).coloured(STRUM.1),
    ];
    vec![
        item(drone::NONE, "None".into(), colour::TEXT),
        family("Transpose", Family::Transpose, TRANSPOSE.1, semitones(drone::transpose_modifier, TRANSPOSE.1)),
        family("Slide", Family::Slide, SLIDE.1, semitones(drone::slide_modifier, SLIDE.1)),
        family("Chords", Family::Chords, CHORDS.1, named(drone::CHORD..=drone::CHORD_INVERSION_MINUS_3)),
        family("Hi-Low", Family::HiLow, LOWEST.1, named(drone::LOWEST..=drone::HIGHEST)),
        family("Step Dividers", Family::StepDividers, DIVIDERS.1, named(drone::DIVIDER_2..=drone::DIVIDER_4_FALL)),
        family("Strum", Family::Strum, STRUM.1, strums),
    ]
}

fn paint_grid(p: &mut Painter, pattern: &Pattern) {
    let grid = Grid::new(p.area());
    if let Some(at) = p.mouse {
        let style = if grid.is_on_range(pattern, at) || grid.gate_near(pattern, at).is_some() {
            CursorStyle::ResizeLeftRight
        } else if grid.modifiers.contains(at) || grid.toggles.contains(at) {
            CursorStyle::PointingHand
        } else {
            CursorStyle::ResizeUpDown
        };
        p.window.set_window_cursor_style(style);
    }
    p.fill(p.area(), colour::FIELD);
    for step in 0..=16 {
        let strength = if step % 4 == 0 { 0.42 } else { 0.20 };
        p.vertical(grid.x(step), 0.0, grid.toggles.bottom(), alpha(colour::GRID, strength));
    }
    for line in 1..4 {
        let y = grid.plot.y + grid.plot.h * line as f32 / 4.0;
        p.horizontal(y, grid.plot.x, grid.plot.right(), alpha(colour::GRID, 0.14));
    }
    for step in 0..16 {
        let in_range = step < pattern.length;
        let enabled = pattern.states[step] == 1;
        let current = in_range && step as i32 == pattern.playhead;
        let (x, width) = (grid.x(step) + 2.0, grid.cell_width());
        let background = alpha(colour::GRID, if in_range { 0.11 } else { 0.045 });
        p.fill(rect(x, grid.plot.y + 1.0, width, grid.plot.h - 2.0), background);

        let height = (grid.plot.h * pattern.velocities[step].clamp(1, 127) as f32 / 127.0).max(2.0);
        let bar = rect(x, grid.plot.bottom() - height, (grid.gate_end(pattern, step) - x).max(2.0), height);
        let edge = rect(bar.right() - 2.0, bar.y, 2.0, bar.h);
        if current || (enabled && in_range) {
            let tint = if current { colour::YELLOW } else { colour::GREEN };
            p.fill(bar, tint);
            p.fill(edge, brighter(tint, 0.35));
        } else {
            let strength = if in_range { 0.28 } else { 0.12 };
            p.fill(bar, alpha(colour::GRID, strength));
            p.fill(edge, alpha(brighter(colour::GRID, 0.35), strength));
        }

        let modifier = pattern.modifiers[step];
        if modifier != drone::NONE {
            let (border, text) = modifier_colours(modifier);
            let cell = rect(x, 2.0, width, grid.modifiers.h - 4.0);
            p.outline(cell, 2.0, 1.4, alpha(border, if in_range { 0.92 } else { 0.28 }));
            let size = (width / 3.2).clamp(7.0, 10.0);
            let tint = alpha(text, if in_range { 1.0 } else { 0.34 });
            p.text(&drone::label(modifier), cell, size, true, Align::Centre, tint);
        }

        let toggle = rect(x, grid.toggles.y + 2.0, width, grid.toggles.h - 4.0);
        let fill = if enabled && in_range {
            alpha(colour::GREEN, 0.92)
        } else {
            alpha(colour::GRID, if in_range { 0.20 } else { 0.08 })
        };
        p.round(toggle, 3.0, fill);
        if enabled {
            p.fill(rect(toggle.x + toggle.w * 0.32, toggle.y + 4.0, toggle.w * 0.36, 2.0), 0xd33a32);
        }
        let tint = if current {
            alpha(colour::YELLOW, 1.0)
        } else if in_range {
            alpha(0xb6c4c7, 1.0)
        } else {
            alpha(colour::GRID, 0.35)
        };
        let number = rect(toggle.x, toggle.bottom() - 11.0, toggle.w, 11.0);
        p.text(&(step + 1).to_string(), number, 9.0, true, Align::Centre, tint);
    }
    p.round(grid.range, 2.0, alpha(colour::GRID, 0.24));
    let mut used = grid.range;
    used.w *= pattern.length as f32 / 16.0;
    p.round(used, 2.0, alpha(colour::GREEN, 0.72));
    p.round(grid.range_handle(pattern.length), 2.0, brighter(colour::GREEN, 0.35));
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_length_splits_into_steps_and_gate() {
        assert_eq!(split_length(5), (5, 0));
        assert_eq!(split_length(127), (127, 0));
        assert_eq!(split_length(128), (127, 0));
        assert_eq!(split_length(130), (5, 1));
        assert_eq!(split_length(254), (127, 1));
        assert_eq!(split_length(16 * 127), (127, 15));
    }
}
