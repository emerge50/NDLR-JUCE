//! Onglet Pad : réglages, et clavier qui montre les notes jouées.

use gpui::{AnyElement, Context, IntoElement};
use ndlr_engine::DIVISION_NAMES;
use ndlr_engine::chords::{PadVoicing, pad_voicing, voice_led_pad_voicing};
use ndlr_engine::harmony::{PAD_INVERSION_NAMES, PAD_VOICING_NAMES};
use ndlr_engine::processor::{destination as dest, read_pad};

use super::Editor;
use super::motif::REGISTER_NAMES;
use super::painter::{Align, Painter, Rect, alpha, colour, rect};
use super::widgets::{Elements, StartFace, drawing};

impl Editor {
    pub fn pad_panel(&self, out: &mut Elements, cx: &mut Context<Self>) {
        let green = colour::GREEN;
        let view = &self.view;
        out.push(self.panel(self.layout.rect("Pad"), "", green));
        out.push(self.pad_keyboard());
        let velocity = view.heard(dest::PAD_VELOCITY, "pad.velocity");
        for (place, text) in
            [("Voicing", "VOICING"), ("Inversion", "INVERSION"), ("Register", "REGISTER"), ("Division", "DIV")]
        {
            out.push(self.label(&format!("Pad / {place} Label"), text, 9.0, Align::Centre, colour::MUTED));
        }
        out.push(self.label("Pad / Velocity Label", format!("VELOCITY  {velocity}"), 13.0, Align::Left, colour::MUTED));
        out.push(self.label("Pad / MIDI Label", "MIDI CH", 13.0, Align::Centre, colour::MUTED));

        let on = view.heard(dest::PAD_ON, "pad.on") != 0;
        let state = (view.params.on("pad.on"), on);
        out.push(self.start_button("Pad / On", StartFace::Words, "pad.on", state, true, green, cx));
        for (place, text, id) in [
            ("Pad / Voice Leading", "VOICE LEADING", "pad.voiceLeading"),
            ("Pad / Strum", "STRUM", "pad.strum"),
            ("Pad / Group", "GROUP", "pad.group"),
            ("Pad / Legato", "LEGATO", "pad.legato"),
        ] {
            out.push(self.toggle(place, text, id, view.params.on(id), true, green, cx));
        }
        out.push(self.slider("Pad / Velocity", "pad.velocity", velocity as f32, true, green, cx));
        out.push(self.channel_combo("Pad / MIDI Channel", "pad.channel", 1, green, cx));
        for (place, id, destination, names) in [
            ("Pad / Voicing", "pad.voicing", dest::PAD_VOICING, &PAD_VOICING_NAMES[..]),
            ("Pad / Inversion", "pad.inversionMode", dest::PAD_INVERSION, &PAD_INVERSION_NAMES),
            ("Pad / Register", "pad.register", dest::PAD_REGISTER, &REGISTER_NAMES),
            ("Pad / Strum Division", "pad.strumDivision", dest::PAD_STRUM, &DIVISION_NAMES),
        ] {
            out.push(self.param_combo(place, id, view.heard(destination, id), 0, names, green, true, cx));
        }
    }

    /// Voicing affiché. Avec Voice Leading, il part du précédent, comme le moteur.
    pub fn pad_voicing(&self) -> PadVoicing {
        let view = &self.view;
        let mut harmony = view.panel_harmony();
        harmony.apply_step_chord(view.playing_chord());
        let mut pad = read_pad(&view.params);
        pad.voicing = view.heard(dest::PAD_VOICING, "pad.voicing");
        pad.inversion = view.heard(dest::PAD_INVERSION, "pad.inversionMode");
        pad.register_octaves = view.heard(dest::PAD_REGISTER, "pad.register") - 2;
        if pad.voice_leading && !self.pad_notes.is_empty() {
            voice_led_pad_voicing(&harmony, &pad, &self.pad_notes)
        } else {
            pad_voicing(&harmony, &pad)
        }
    }

    fn pad_keyboard(&self) -> AnyElement {
        let voicing = self.pad_voicing();
        drawing(self.layout.rect("Pad / Voicing Map"), move |p| paint_keyboard(p, &voicing)).into_any_element()
    }
}

/// Place des touches entre deux octaves.
struct Keyboard {
    area: Rect,
    first: i32,
    last: i32,
    white: f32,
}

impl Keyboard {
    /// Au moins quatre octaves autour des notes.
    fn around(area: Rect, notes: &[i32], fallback: i32) -> Self {
        let lowest = notes.iter().copied().min().unwrap_or(fallback);
        let highest = notes.iter().copied().max().unwrap_or(fallback);
        let (mut first, mut last) = ((lowest / 12).clamp(0, 10), (highest / 12).clamp(0, 10));
        while last - first < 3 {
            first = (first - 1).max(0);
            if last - first < 3 {
                last = (last + 1).min(10);
            }
        }
        let white = area.w / ((last - first + 1) * 7) as f32;
        Self { area, first: first * 12, last: (last * 12 + 11).min(127), white }
    }
    fn contains(&self, note: i32) -> bool {
        (self.first..=self.last).contains(&note)
    }
    fn key(&self, note: i32) -> Rect {
        const WHITE_INDEX: [i32; 12] = [0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6];
        let index = (note - self.first) / 12 * 7 + WHITE_INDEX[(note % 12) as usize];
        let x = self.area.x + index as f32 * self.white;
        if is_black(note) {
            let width = self.white * 0.58;
            rect(x + self.white - width / 2.0, self.area.y, width, self.area.h * 0.54)
        } else {
            rect(x, self.area.y, self.white, self.area.h)
        }
    }
    fn dot(&self, note: i32) -> (f32, f32) {
        let key = self.key(note);
        (key.centre().0, if is_black(note) { key.bottom() - 6.0 } else { self.area.bottom() - 22.0 })
    }
}

fn is_black(note: i32) -> bool {
    matches!(note % 12, 1 | 3 | 6 | 8 | 10)
}

fn paint_keyboard(p: &mut Painter, voicing: &PadVoicing) {
    let green = colour::GREEN;
    let area = p.area().inset(2.0, 0.6);
    p.round(area, 6.0, alpha(colour::BACKGROUND, 0.58));
    p.outline(area, 6.0, 1.2, alpha(green, 0.52));
    let keyboard = Keyboard::around(area, &voicing.notes, voicing.centre_note);
    for note in keyboard.first..=keyboard.last {
        let key = keyboard.key(note);
        if is_black(note) {
            let radius = (key.w * 0.24).min(5.0);
            // Ouverte en haut : la touche sort du cadre.
            let corner = |x: f32, dx: f32| {
                [(x, key.bottom() - radius), (x + dx * 0.3, key.bottom() - radius * 0.3), (x + dx, key.bottom())]
            };
            let mut outline = vec![(key.x, key.y)];
            outline.extend(corner(key.x, radius));
            outline.extend(corner(key.right(), -radius).into_iter().rev());
            outline.push((key.right(), key.y));
            p.polyline(&outline, 1.4, alpha(green, 0.44));
        } else if key.x > area.x + 1.0 {
            p.vertical(key.x, area.y, area.bottom(), alpha(green, 0.22));
        }
    }
    for &note in voicing.notes.iter().filter(|&&note| keyboard.contains(note)) {
        let key = keyboard.key(note).inset(0.8, 0.8);
        let (radius, strength) = if is_black(note) { ((key.w * 0.20).min(4.0), 0.25) } else { (0.0, 0.15) };
        p.round(key, radius, alpha(green, strength));
    }
    for note in (keyboard.first..=keyboard.last).step_by(12) {
        let name = keyboard.key(note).take_bottom(14.0);
        p.text(&format!("C{}", note / 12 - 2), name, 9.0, true, Align::Centre, alpha(colour::MUTED, 0.9));
    }
    for &note in voicing.notes.iter().filter(|&&note| keyboard.contains(note)) {
        let (x, y) = keyboard.dot(note);
        p.disc(x, y, 10.0, alpha(green, 0.20));
        p.disc(x, y, 5.4, green);
    }
    if keyboard.contains(voicing.target_note) {
        let (x, _) = keyboard.dot(voicing.target_note);
        p.vertical(x, area.y, area.bottom(), alpha(colour::ORANGE, 0.72));
    }
    if keyboard.contains(voicing.centre_note) {
        let (x, y) = keyboard.dot(voicing.centre_note);
        p.circle(x, y, 11.0, 1.5, colour::ORANGE);
    }
}
