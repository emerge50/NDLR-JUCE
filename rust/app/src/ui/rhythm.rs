//! Rhythm Editor : roue des pas du motif affiché.

use std::f32::consts::TAU;

use gpui::{AnyElement, Context, InteractiveElement, IntoElement, ScrollEvent, Styled};
use ndlr_engine::DIVISION_NAMES;
use ndlr_engine::memories::{RhythmMemory, rhythm_base_step};
use ndlr_engine::processor::destination as dest;
use ndlr_engine::rhythm::euclidean;

use super::menu::MenuItem;
use super::painter::{Align, Painter, Rect, alpha, colour, rect};
use super::view::motif_destination;
use super::widgets::{ButtonStyle, Elements, slot_text};
use super::{Editor, Press};

const TIE: u32 = 0x00e661;
const REST: u32 = 0xff0d14;
const SELECTED: u32 = 0xf5ff00;
/// Disque central : division et vélocité des ratchets.
const HUB: f32 = 41.0;
const NOTE_ON: i32 = 1;
const NOTE_TIE: i32 = 2;

/// Rythme affiché, une fois la rotation appliquée.
struct Rhythm {
    length: i32,
    mode: i32,
    pulses: i32,
    rotation: i32,
    division: i32,
    ratchet_mode: i32,
    states: [i32; 32],
    velocities: [i32; 32],
    ratchets: [i32; 32],
}

impl Rhythm {
    fn from_memory(memory: &RhythmMemory) -> Self {
        Self {
            length: memory.length,
            mode: memory.mode,
            pulses: memory.pulses,
            rotation: memory.rotation,
            division: memory.division,
            ratchet_mode: memory.ratchet_velocity_mode,
            states: memory.state,
            velocities: memory.velocity,
            ratchets: memory.ratchet,
        }
    }
    fn turned(mut self) -> Self {
        self.length = self.length.clamp(4, 32);
        // Un cran positif tourne dans le sens horaire.
        let turn = (-self.rotation.clamp(1 - self.length, self.length - 1)).rem_euclid(self.length);
        if self.mode == 1 {
            self.states = euclidean(self.length, self.pulses.clamp(1, self.length), turn);
        } else {
            for steps in [&mut self.states, &mut self.velocities, &mut self.ratchets] {
                steps[..self.length as usize].rotate_left(turn as usize);
            }
        }
        self
    }
}

struct Wheel {
    centre: (f32, f32),
    radius: f32,
    length: usize,
}

impl Wheel {
    fn new(area: Rect, length: i32) -> Self {
        Self { centre: area.centre(), radius: (area.w.min(area.h) * 0.43).max(15.0), length: length as usize }
    }
    fn direction(&self, step: usize) -> (f32, f32) {
        let angle = TAU * step as f32 / self.length as f32;
        (angle.sin(), -angle.cos())
    }
    fn node(&self, step: usize) -> (f32, f32) {
        let (x, y) = self.direction(step);
        (self.centre.0 + x * self.radius, self.centre.1 + y * self.radius)
    }
    fn nearest(&self, at: (f32, f32)) -> Option<usize> {
        let distance = |step: usize| {
            let node = self.node(step);
            (at.0 - node.0).hypot(at.1 - node.1)
        };
        (0..self.length).min_by(|&a, &b| distance(a).total_cmp(&distance(b))).filter(|&step| distance(step) < 18.0)
    }
}

impl Editor {
    fn shown_rhythm(&self) -> Rhythm {
        let view = &self.view;
        if let Some(memory) = &view.motifs[self.motif].modulated_rhythm {
            return Rhythm::from_memory(memory).turned();
        }
        let int = |name: &str| view.params.int(&self.motif_id(name));
        Rhythm {
            length: int("rhythmLength"),
            mode: int("rhythmMode"),
            pulses: int("euclideanPulses"),
            rotation: int("rotation"),
            division: view.heard(motif_destination(self.motif, dest::motif::DIVISION), &self.motif_id("division")),
            ratchet_mode: int("ratchetVelocityMode"),
            states: view.params.steps(&self.motif_id("rhythmState")),
            velocities: view.params.steps(&self.motif_id("rhythmVelocity")),
            ratchets: view.params.steps(&self.motif_id("rhythmRatchet")),
        }
        .turned()
    }

    pub fn rhythm_panel(&self, out: &mut Elements, cx: &mut Context<Self>) {
        let (motif, accent) = (self.motif, self.motif_accent());
        let rhythm = self.shown_rhythm();
        out.push(self.panel(self.layout.rect("Rhythm Editor"), "RHYTHM EDITOR", accent));
        for (place, text) in [("Mode", "MODE"), ("Length", "LENGTH"), ("Beats", "BEATS"), ("Rotate", "ROTATE")] {
            out.push(self.label(&format!("Rhythm / {place} Label"), text, 13.0, Align::Left, colour::MUTED));
        }
        for (index, (place, text)) in
            [("Rhythm / Mode / Normal", "NORMAL"), ("Rhythm / Mode / Euclidean", "EUCLIDEAN")].into_iter().enumerate()
        {
            let style =
                ButtonStyle::Choice { selected: rhythm.mode == index as i32, first: index == 0, last: index == 1 };
            out.push(self.button(place, text, 11.0, style, true, accent, cx, move |this, _, _, _| {
                this.edit(|processor| processor.set_rhythm_mode(motif, index as i32))
            }));
        }
        for (place, name, value) in [
            ("Rhythm / Length", "rhythmLength", rhythm.length),
            ("Rhythm / Beats", "euclideanPulses", rhythm.pulses),
            ("Rhythm / Rotate", "rotation", rhythm.rotation),
        ] {
            let knob = self.whole_knob(&self.motif_id(name), value, accent);
            out.push(self.knob(place, knob, cx));
        }

        // Un emplacement modulé montre la mémoire jouée : SAVE écrirait le rythme
        // de base, qui n'est pas celui affiché.
        let destination = motif_destination(motif, dest::motif::RHYTHM);
        let modulated = self.view.modulated(destination).is_some();
        let slot = self.view.heard(destination, &self.motif_id("rhythmSlot"));
        let text = self.rhythm_slots().swap_remove(slot.clamp(1, 40) as usize - 1).1;
        out.push(self.combo("Rhythm / User Slot", text, accent, true, cx, move |this| {
            // Choisir un emplacement le charge aussitôt, même s'il est déjà choisi.
            let entry = |(choice, text): (i32, String)| {
                MenuItem::action(text, move |this, _, _| this.edit(|processor| processor.load_rhythm(motif, choice)))
                    .ticked(choice == slot)
            };
            this.rhythm_slots().into_iter().map(entry).collect()
        }));
        out.push(self.button(
            "Rhythm / Save",
            "SAVE",
            15.0,
            ButtonStyle::Action,
            !modulated,
            accent,
            cx,
            move |this, press, window, _| {
                let slots = this.rhythm_slots();
                this.save_menu(press, slots, accent, window, move |this, slot| {
                    this.edit(|processor| processor.save_rhythm(motif, slot))
                });
            },
        ));
        out.push(self.rhythm_wheel(rhythm, cx));
    }

    fn rhythm_slots(&self) -> Vec<(i32, String)> {
        let saved = self.view.params.int(&self.motif_id("rhythmSlot"));
        let edited = self.view.motifs[self.motif].rhythm_edited;
        let text = |(index, &used): (usize, &bool)| {
            let slot = index as i32 + 1;
            (slot, slot_text(slot, used, edited && slot == saved))
        };
        self.view.rhythm_used.iter().enumerate().map(text).collect()
    }

    fn rhythm_wheel(&self, rhythm: Rhythm, cx: &mut Context<Self>) -> AnyElement {
        let accent = self.motif_accent();
        let playhead = self.view.motifs[self.motif].rhythm_step;
        let selected = self.rhythm_step.min(rhythm.length as usize - 1);
        let paint = move |p: &mut Painter| paint_wheel(p, &rhythm, playhead, selected, accent);
        let r = self.layout.rect("Rhythm / Wheel");
        self.control("Rhythm / Wheel", r, cx, paint, |this, press, _, _| this.press_rhythm(press))
            .on_scroll(cx.listener(move |this, event: &ScrollEvent, _, cx| {
                // Au centre, la molette change DIVISION.
                let (x, y) = r.centre();
                let (dx, dy) = (f32::from(event.position.x) - x, f32::from(event.position.y) - y);
                if dx.hypot(dy) < HUB {
                    let notches = this.notches(event.delta);
                    this.step_division(notches.signum());
                    this.edited(cx);
                }
            }))
            .cursor_pointer()
            .into_any_element()
    }

    fn step_division(&mut self, steps: i32) {
        let id = self.motif_id("division");
        let division = self.view.params.int(&id) + steps;
        self.set(&id, division.clamp(0, 20));
    }

    fn press_rhythm(&mut self, press: Press) {
        let rhythm = self.shown_rhythm();
        let wheel = Wheel::new(press.local(), rhythm.length);
        let (dx, dy) = (press.at.0 - wheel.centre.0, press.at.1 - wheel.centre.1);
        if dx.hypot(dy) < HUB {
            if press.modifiers.alt {
                self.set(&self.motif_id("ratchetVelocityMode"), (rhythm.ratchet_mode + 1) % 3);
            } else {
                self.step_division(if dx < 0.0 { -1 } else { 1 });
            }
            return;
        }
        let Some(step) = wheel.nearest(press.at) else { return };
        self.rhythm_step = step;
        let base = rhythm_base_step(&self.view.params, self.motif, step as i32) + 1;
        let state = rhythm.states[step];
        if press.modifiers.alt && state == NOTE_ON {
            self.set(&self.motif_id(&format!("rhythmRatchet{base}")), rhythm.ratchets[step] % 4 + 1);
        } else if press.modifiers.shift {
            // Note, liaison, silence, puis note.
            self.set(&self.motif_id(&format!("rhythmState{base}")), (state + 1) % 3);
        } else if state == NOTE_ON {
            let id = self.motif_id(&format!("rhythmVelocity{base}"));
            let (node, (x, y)) = (wheel.node(step), wheel.direction(step));
            self.follow(press, move |this, now| {
                // Distance parcourue depuis le pas vers le centre.
                let inward = -((now.at.0 - node.0) * x + (now.at.1 - node.1) * y);
                if (now.at.0 - press.at.0).hypot(now.at.1 - press.at.1) >= 1.0 {
                    this.set(&id, (inward / (wheel.radius * 0.70) * 127.0).round().clamp(1.0, 127.0));
                }
            });
        }
    }
}

fn paint_wheel(p: &mut Painter, rhythm: &Rhythm, playhead: i32, selected: usize, accent: u32) {
    let wheel = Wheel::new(p.area(), rhythm.length);
    let (x, y) = wheel.centre;
    p.circle(x, y, wheel.radius * 2.0, 1.2, 0x1f3b3d);
    for step in 0..wheel.length {
        let (node, state) = (wheel.node(step), rhythm.states[step]);
        let is_selected = step == selected;
        let width = if is_selected { 3.0 } else { 2.0 };
        if state == NOTE_ON {
            let hits = rhythm.ratchets[step].clamp(1, 4);
            let mut length = rhythm.velocities[step] as f32 / 127.0 * wheel.radius * 0.70;
            if hits > 1 {
                // Les ratchets ne traversent jamais le disque central.
                length = length.min((wheel.radius - 45.0).max(0.0));
            }
            let (dx, dy) = wheel.direction(step);
            let at = |part: f32| (node.0 - dx * length * part, node.1 - dy * length * part);
            let tint = if is_selected { alpha(SELECTED, 1.0) } else { alpha(accent, 0.85) };
            for hit in 0..hits {
                let start = hit as f32 / hits as f32;
                p.line(at(start), at(start + 0.8 / hits as f32), width, tint);
            }
        } else if state == NOTE_TIE {
            let previous = wheel.node((step + wheel.length - 1) % wheel.length);
            p.line(previous, node, width, if is_selected { SELECTED } else { TIE });
        }
        if step as i32 == playhead {
            p.disc(node.0, node.1, 20.0, alpha(0xfcfcfc, 0.372));
        }
        let tint = match state {
            _ if is_selected => SELECTED,
            NOTE_ON => accent,
            NOTE_TIE => TIE,
            _ => REST,
        };
        p.disc(node.0, node.1, if is_selected { 14.0 } else { 11.0 }, tint);
        if is_selected {
            p.disc(node.0, node.1, 4.0, colour::WHITE);
        }
    }
    p.circle(x, y, 2.0 * HUB, 1.5, accent);
    let mut text = |text: &str, dx: f32, dy: f32, width: f32, height: f32| {
        let area = rect(x + dx - width / 2.0, y + dy - 11.0, width, 22.0);
        p.text(text, area, height, true, Align::Centre, accent);
    };
    text("DIVISION", 0.0, -25.0, 56.0, 8.0);
    text("-", -27.0, -7.0, 18.0, 16.0);
    text("+", 27.0, -7.0, 18.0, 16.0);
    text(DIVISION_NAMES[rhythm.division.clamp(0, 20) as usize], 0.0, -7.0, 48.0, 15.0);
    text(["=", "UP", "DN"][rhythm.ratchet_mode.clamp(0, 2) as usize], 0.0, 13.0, 42.0, 13.0);
}
