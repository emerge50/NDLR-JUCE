//! Panneau Harmony : roue des tonalités et des degrés, gamme et couleur.

use std::f32::consts::TAU;

use gpui::{AnyElement, Context, IntoElement, Styled};
use ndlr_engine::harmony::{
    CHROMATIC_CHORDS, CHROMATIC_GROUP_NAMES, COLOUR_MODE_CHROMATIC, COLOUR_MODE_NAMES, COLOUR_NAMES, DIATONIC_13THS,
    SCALE_NAMES, is_chromatic_thirteenth,
};
use ndlr_engine::sequencer::{self, PanelChord, is_step_chord};
use ndlr_engine::{chords::HarmonySettings, harmonic, processor::destination as dest};

use super::menu::MenuItem;
use super::painter::{Align, Painter, Rect, alpha, brighter, colour, rect, ring_sector};
use super::widgets::Elements;
use super::{Editor, Press};

const KEYS: [&str; 12] = ["C", "G", "D", "A", "E", "B", "Gb", "Db", "Ab", "Eb", "Bb", "F"];
pub const KEY_NAMES: [&str; 12] = ["C", "G", "D", "A", "E", "B", "F#", "Db", "Ab", "Eb", "Bb", "F"];
pub const ROMANS: [&str; 7] = ["I", "II", "III", "IV", "V", "VI", "VII"];

/// Rayons des anneaux, en proportion du rayon extérieur.
const MIDDLE: f32 = 0.62;
const INNER: f32 = 0.31;
const FOOTER: f32 = 24.0;

pub fn scale_name(harmony: &HarmonySettings) -> &'static str {
    if harmony.colour_mode == COLOUR_MODE_CHROMATIC {
        "Chromatic"
    } else {
        SCALE_NAMES[harmony.scale.clamp(0, SCALE_NAMES.len() as i32 - 1) as usize]
    }
}

impl Editor {
    /// Couleur de l'accord `code`, ou celle du panneau s'il est vide.
    pub fn colour_name(&self, code: i32) -> String {
        if sequencer::is_engine_chord(code) {
            return harmonic::degree_of(sequencer::base_chord(code)).id.into();
        }
        let (mode, kind) = match PanelChord::decode(code) {
            Some(chord) => (chord.colour_mode, chord.kind),
            None => {
                let harmony = self.view.panel_harmony();
                let chromatic = harmony.colour_mode == COLOUR_MODE_CHROMATIC;
                (harmony.colour_mode, if chromatic { harmony.chromatic_type } else { harmony.chord_type })
            }
        };
        if mode == COLOUR_MODE_CHROMATIC {
            CHROMATIC_CHORDS[kind as usize].menu_name.into()
        } else {
            COLOUR_NAMES[kind as usize].into()
        }
    }

    pub fn harmony_panel(&self, out: &mut Elements, cx: &mut Context<Self>) {
        let green = colour::GREEN;
        let view = &self.view;
        out.push(self.panel(self.layout.rect("Harmony"), "HARMONY", green));
        for (place, text, align) in [
            ("Harmony / Scales Label", "SCALES", Align::Left),
            ("Harmony / Colors Label", "COLORS", Align::Left),
            ("Harmony / Color Mode Label", "MODE", Align::Left),
        ] {
            out.push(self.label(place, text, 13.0, align, colour::MUTED));
        }

        let chromatic = view.is_chromatic();
        let selected = self.harmony.selected_chord(view);
        // SCALES règle le pas sélectionné, sinon la gamme générale. La gamme ne
        // sert pas en mode chromatique : ses degrés sont ceux de la gamme majeure.
        let edits_step = self.harmony.step.is_some();
        let scale = if sequencer::has_own_tonality(selected) {
            sequencer::step_scale(selected)
        } else {
            view.heard(dest::SCALE, "harmony.scale")
        };
        out.push(self.combo("Harmony / Scales", SCALE_NAMES[scale as usize], green, !chromatic, cx, move |_| {
            let entry = |(index, name): (usize, &&'static str)| {
                let choice = index as i32;
                MenuItem::action(*name, move |this, _, _| {
                    if edits_step {
                        this.write_step_tonality(None, Some(choice));
                    } else {
                        this.set("harmony.scale", choice);
                    }
                })
                .ticked(choice == scale)
            };
            SCALE_NAMES.iter().enumerate().map(entry).collect()
        }));

        // Harmonic Engine 2 et les pas ont leurs propres couleurs ; un pas
        // sélectionné se modifie avec ces menus.
        let can_edit = edits_step || !is_step_chord(view.playing_chord());
        let harmony = view.panel_harmony();
        let mode = view.params.int("harmony.colourMode");
        out.push(self.param_combo(
            "Harmony / Color Mode",
            "harmony.colourMode",
            mode,
            0,
            &COLOUR_MODE_NAMES,
            green,
            true,
            cx,
        ));
        let thirteenth = if chromatic {
            let kind = harmony.chromatic_type;
            out.push(self.combo(
                "Harmony / Colors",
                CHROMATIC_CHORDS[kind as usize].menu_name,
                green,
                can_edit,
                cx,
                move |_| chromatic_items(kind),
            ));
            is_chromatic_thirteenth(kind as usize)
        } else {
            let kind = harmony.chord_type;
            out.push(self.param_combo("Harmony / Colors", "harmony.type", kind, 0, &COLOUR_NAMES, green, can_edit, cx));
            kind == DIATONIC_13THS
        };
        let on = view.params.on("harmony.eleventh");
        out.push(self.toggle("Harmony / 11th", "11TH", "harmony.eleventh", on, can_edit && thirteenth, green, cx));
        out.push(self.harmony_wheel(selected, cx));
    }

    fn harmony_wheel(&self, selected: i32, cx: &mut Context<Self>) -> AnyElement {
        // La roue montre le pas sélectionné, sinon l'accord joué.
        let (chord, notes) = if is_step_chord(selected) {
            (selected, self.harmony.selected_notes(&self.view))
        } else {
            (self.view.playing_chord(), self.view.playing_notes())
        };
        let mut harmony = self.view.panel_harmony();
        harmony.apply_step(chord, notes);
        let kind = if notes != 0 { "Notes".into() } else { self.colour_name(chord) };
        let caption = format!("{} - {}  ({})", scale_name(&harmony), harmony.chord_name(), kind);
        let (key, degree) = (harmony.root.clamp(0, 11) as usize, harmony.degree.clamp(0, 6) as usize);
        let paint = move |p: &mut Painter| paint_wheel(p, key, degree, &caption);
        self.control("Harmony / Wheel", self.layout.rect("Harmony / Wheel"), cx, paint, |this, press, _, _| {
            this.press_wheel(press)
        })
        .cursor_pointer()
        .into_any_element()
    }

    fn press_wheel(&mut self, press: Press) {
        let (centre, radius) = wheel(press.local());
        let (dx, dy) = (press.at.0 - centre.0, press.at.1 - centre.1);
        let distance = dx.hypot(dy) / radius;
        let sector = |count: usize| {
            let angle = dx.atan2(-dy).rem_euclid(TAU);
            ((angle / TAU * count as f32).round() as i32).rem_euclid(count as i32)
        };
        if (MIDDLE..=1.0).contains(&distance) {
            let key = sector(12);
            if self.harmony.step.is_some() {
                self.write_step_tonality(Some(key), None);
            } else {
                self.set("harmony.root", key);
            }
        } else if (INNER..MIDDLE).contains(&distance) {
            let degree = sector(7);
            self.write_step(degree);
            let step = self.harmony.step.map_or(-1, |step| step as i32);
            self.edit(|processor| processor.set_degree(degree, step));
        }
    }
}

fn chromatic_items(current: i32) -> Vec<MenuItem> {
    let mut items = Vec::new();
    for (group, name) in CHROMATIC_GROUP_NAMES.iter().enumerate() {
        items.push(MenuItem::header(*name));
        for (index, chord) in CHROMATIC_CHORDS.iter().enumerate().filter(|(_, chord)| chord.group == group) {
            let choice = index as i32;
            items.push(
                MenuItem::action(chord.menu_name, move |this, _, _| this.set("harmony.chromaticType", choice))
                    .ticked(choice == current),
            );
        }
    }
    items
}

/// Centre et rayon extérieur de la roue.
fn wheel(area: Rect) -> ((f32, f32), f32) {
    let mut area = area.inset(5.0, 5.0);
    area.take_bottom(FOOTER);
    (area.centre(), area.w.min(area.h) * 0.49)
}

fn paint_wheel(p: &mut Painter, key: usize, degree: usize, caption: &str) {
    let (centre, radius) = wheel(p.area());
    let mut ring = |names: &[&str], selected: usize, inner: f32, outer: f32, fill: u32, lit: u32, height: f32| {
        for (index, name) in names.iter().enumerate() {
            let angle = |offset: f32| TAU * (index as f32 + offset) / names.len() as f32;
            let sector = ring_sector(centre, inner * radius, outer * radius, angle(-0.5), angle(0.5));
            p.polygon(&sector, if index == selected { lit } else { fill });
            let outline: Vec<_> = sector.iter().copied().chain(sector.first().copied()).collect();
            p.polyline(&outline, 1.2, colour::EDGE);
            let middle = (inner + outer) / 2.0 * radius;
            let (x, y) = (centre.0 + angle(0.0).sin() * middle, centre.1 - angle(0.0).cos() * middle);
            let tint = if index == selected { colour::BACKGROUND } else { 0xd3d3d3 };
            p.text(name, Rect::centred(x, y, 44.0, 24.0), height * radius, false, Align::Centre, tint);
        }
    };
    ring(&KEYS, key, MIDDLE, 1.0, 0x25282b, brighter(colour::GREEN, 0.35), 0.18);
    ring(&ROMANS, degree, INNER, MIDDLE, 0x202326, 0x03c162, 0.15);

    let diameter = INNER * radius * 1.85;
    p.disc(centre.0, centre.1, diameter, 0x181b1d);
    p.circle(centre.0, centre.1, diameter, 1.4, colour::GREEN);
    let text = format!("{} {}", KEYS[key], ROMANS[degree]);
    let area = Rect::centred(centre.0, centre.1, INNER * radius * 1.7, 28.0);
    p.text(&text, area, radius * 0.18, true, Align::Centre, colour::GREEN);
    let footer = rect(5.0, p.height - 5.0 - FOOTER, p.width - 10.0, FOOTER);
    p.text(caption, footer, (radius * 0.065).max(10.0), false, Align::Centre, alpha(colour::MUTED, 1.0));
}
