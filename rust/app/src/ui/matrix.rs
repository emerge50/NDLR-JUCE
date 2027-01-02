//! Mod Matrix : huit liens entre une source et une destination.

use gpui::{AnyElement, Context, IntoElement, Styled};
use ndlr_engine::params::MOD_DESTINATION_NAMES;
use ndlr_engine::processor::destination as dest;

use super::Editor;
use super::menu::MenuItem;
use super::painter::{Align, Painter, alpha, colour, rect};
use super::widgets::{Elements, drawing};

pub const SOURCE_NAMES: [&str; 8] =
    ["Off", "LFO 1", "LFO 2", "LFO 3", "MIDI Vel", "Pitch Bend", "MIDI CC", "Aftertouch"];
pub const SOURCE_CC: i32 = 6;

/// Marge de RANGE, où la poignée dépasse des graduations.
const MARGIN: f32 = 12.0;

impl Editor {
    pub fn matrix_panel(&self, out: &mut Elements, cx: &mut Context<Self>) {
        let green = colour::GREEN;
        let params = &self.view.params;
        out.push(self.panel(self.layout.rect("Mod Matrix 3"), "MOD MATRIX", green));
        let mut any_cc = false;
        for slot in 1..=8 {
            let id = |name: &str| format!("mod.slot{slot}.{name}");
            let place = |name: &str| format!("Matrix 2 / Slot {slot} {name}");
            let on = params.on(&id("on"));
            out.push(self.toggle(&place("On"), &slot.to_string(), &id("on"), on, true, green, cx));
            let source = params.int(&id("source"));
            out.push(self.param_combo(&place("Source"), &id("source"), source, 0, &SOURCE_NAMES, green, true, cx));
            let destination = params.int(&id("destination"));
            let uses_cc = destination == dest::MIDI_CC || source == SOURCE_CC;
            any_cc |= uses_cc;
            let mut r = self.layout.rect(&place("Destination"));
            if uses_cc {
                // DESTINATION cède la moitié de sa place aux menus MIDI CC et MIDI CH.
                r.w = self.layout.rect(&place("CC Number")).x - 4.0 - r.x;
                out.push(self.number_combo(&place("CC Number"), &id("ccNumber"), 0, 0, 128, green, cx));
                out.push(self.channel_combo(&place("CC Channel"), &id("ccChannel"), 0, green, cx));
            }
            let (id, place) = (id("destination"), place("Destination"));
            let text = MOD_DESTINATION_NAMES[destination as usize];
            out.push(self.combo_in(r, &place, text, green, true, cx, move |_| {
                // Bass n'a plus de réglage TYPE : seul un slot qui le module déjà le propose.
                let offered = |choice: &i32| *choice != dest::BASS_TYPE || *choice == destination;
                let entry = |choice: i32| {
                    let id = id.clone();
                    MenuItem::action(MOD_DESTINATION_NAMES[choice as usize], move |this, _, _| this.set(&id, choice))
                        .ticked(choice == destination)
                };
                // Pad Style, ajouté après les autres, rejoint celles du Pad.
                (0..=dest::PAD_VOICING)
                    .chain([dest::PAD_STYLE])
                    .chain(dest::PAD_STRUM..=dest::MIDI_CC)
                    .filter(offered)
                    .map(entry)
                    .collect()
            }));
            self.amount(slot, out, cx);
            out.push(self.range(slot, cx));
        }
        for name in ["SLOT", "SOURCE", "AMOUNT", "RANGE %"] {
            out.push(self.label(&format!("Matrix 2 / Header {name}"), name, 13.0, Align::Centre, colour::MUTED));
        }
        let mut r = self.layout.rect("Matrix 2 / Header DESTINATION");
        if any_cc {
            r.w = self.layout.rect("Matrix 3 / Header MIDI CC").x - 4.0 - r.x;
        }
        let text = |p: &mut Painter| p.text("DESTINATION", p.area(), 13.0, true, Align::Centre, colour::MUTED);
        out.push(drawing(r, text).into_any_element());
        if any_cc {
            out.push(self.label("Matrix 3 / Header MIDI CC", "MIDI CC", 13.0, Align::Centre, colour::MUTED));
            out.push(self.label("Matrix 3 / Header MIDI Channel", "MIDI CH", 13.0, Align::Centre, colour::MUTED));
        }
    }

    /// Curseur AMOUNT, sur la ligne de celui de RANGE ; sa valeur est dessous, à la
    /// hauteur des graduations.
    fn amount(&self, slot: i32, out: &mut Elements, cx: &mut Context<Self>) {
        let place = format!("Matrix 2 / Slot {slot} Amount");
        let id = format!("mod.slot{slot}.amount");
        let value = self.view.params.int(&id);
        let r = self.layout.rect(&place);
        let below = rect(r.x, r.bottom(), r.w, 14.0);
        out.push(self.slider(&place, &id, value as f32, true, colour::GREEN, cx));
        out.push(self.typed_value(&place, below, r, &id, value.to_string(), colour::GREEN, cx));
    }

    /// Curseur à deux poignées : limites basse et haute de la modulation.
    fn range(&self, slot: i32, cx: &mut Context<Self>) -> AnyElement {
        let place = format!("Matrix 3 / Slot {slot} Range");
        let ids = [format!("mod.slot{slot}.low"), format!("mod.slot{slot}.high")];
        let [a, b] = [0, 1].map(|index: usize| self.view.params.int(&ids[index]));
        let (low, high) = (a.min(b), a.max(b));
        let r = self.layout.rect(&place);
        self.control(
            place,
            r,
            cx,
            move |p| paint_range(p, low, high),
            move |this, press, _, _| {
                if press.right {
                    return;
                }
                let value =
                    move |x: f32| ((x - MARGIN) / (r.w - 2.0 * MARGIN) * 100.0).round().clamp(0.0, 100.0) as i32;
                // La poignée la plus proche ; confondues, celle du côté du clic.
                let at = value(press.at.0);
                let grabs_low =
                    (at - low).abs() < (at - high).abs() || (at - low).abs() == (at - high).abs() && at < low;
                let ids = ids.clone();
                let apply = move |this: &mut Editor, now: super::Press| {
                    let value = value(now.at.0);
                    let (low, high) = if grabs_low { (value.min(high), high) } else { (low, value.max(low)) };
                    this.set(&ids[0], low);
                    this.set(&ids[1], high);
                };
                apply(this, press);
                this.follow(press, apply);
            },
        )
        .cursor_pointer()
        .into_any_element()
    }
}

fn paint_range(p: &mut Painter, low: i32, high: i32) {
    let (left, right, y) = (MARGIN, p.width - MARGIN, 12.0);
    let x = |percent: i32| left + (right - left) * percent as f32 / 100.0;
    for tick in (0..=100).step_by(10) {
        let major = tick % 20 == 0;
        let (x, height) = (x(tick), if major { 5.0 } else { 3.0 });
        p.fill(rect(x - 0.5, y + 6.0, 1.0, height), alpha(colour::MUTED, if major { 0.9 } else { 0.5 }));
        if major {
            let label = rect(x - 12.0, y + 11.5, 24.0, 11.0);
            p.text(&tick.to_string(), label, 9.5, false, Align::Centre, alpha(colour::MUTED, 0.9));
        }
    }
    p.fill(rect(left, y - 1.0, right - left, 2.0), colour::EDGE);
    p.fill(rect(x(low), y - 1.5, x(high) - x(low), 3.0), alpha(colour::GREEN, 0.75));
    p.disc(x(low), y, 10.0, colour::GREEN);
    p.disc(x(high), y, 10.0, colour::GREEN);
}
