//! Onglet Pad : réglages, et clavier qui montre les notes jouées.

use gpui::{AnyElement, Context, IntoElement, Styled};
use ndlr_engine::DIVISION_NAMES;
use ndlr_engine::chords::{PadSettings, PadVoicing, pad_voicing, voice_led_pad_voicing};
use ndlr_engine::harmony::{PAD_INVERSION_NAMES, PAD_VOICING_NAMES};
use ndlr_engine::pad_style::{HOLD, SPEED_NAMES, style_families, style_name};
use ndlr_engine::processor::{destination as dest, read_pad};
use ndlr_engine::sequencer::{is_step_chord, note_set};

use super::Editor;
use super::menu::MenuItem;
use super::motif::REGISTER_NAMES;
use super::painter::{Align, Painter, Rect, alpha, brighter, colour, rect};
use super::widgets::{ButtonStyle, Elements, StartFace, drawing};

/// Hauteur de la légende de saisie.
pub const ENTRY_CAPTION: f32 = 42.0;

impl Editor {
    pub fn pad_panel(&self, out: &mut Elements, cx: &mut Context<Self>) {
        let green = colour::GREEN;
        let view = &self.view;
        out.push(self.panel(self.layout.rect("Pad"), "", green));
        out.push(self.pad_keyboard(cx));
        out.extend(self.harmony.entry.map(|step| self.entry_caption(step)));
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
        for (place, text, id) in [("Pad / Strum", "STRUM", "pad.strum"), ("Pad / Group", "GROUP", "pad.group")] {
            out.push(self.toggle(place, text, id, view.params.on(id), true, green, cx));
        }
        // Accolés, mais indépendants : les deux peuvent être actifs.
        for (place, text, id, first) in [
            ("Pad / Voice Leading", "VOICE LEADING", "pad.voiceLeading", true),
            ("Pad / Legato", "LEGATO", "pad.legato", false),
        ] {
            let style = ButtonStyle::Choice { selected: view.params.on(id), first, last: !first };
            out.push(self.button(place, text, 12.0, style, true, green, cx, move |this, _, _, _| {
                let on = this.view.params.on(id);
                this.set(id, if on { 0.0 } else { 1.0 });
            }));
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
        self.pad_style(out, cx);
        self.pad_timeline(out);
    }

    /// Style de jeu et SPEED, qui n'agit pas sur Hold.
    fn pad_style(&self, out: &mut Elements, cx: &mut Context<Self>) {
        let (green, params) = (colour::GREEN, &self.view.params);
        let (style, speed) = (self.view.heard(dest::PAD_STYLE, "pad.style"), params.int("pad.speed"));
        for (place, text) in [("Pad / Style Label", "STYLE"), ("Pad / Speed Label", "SPEED")] {
            out.push(self.label(place, text, 9.0, Align::Left, colour::MUTED));
        }
        out.push(self.combo("Pad / Style", style_name(style), green, true, cx, move |_| {
            let entry = |choice: i32| {
                MenuItem::action(style_name(choice), move |this, _, _| this.set("pad.style", choice))
                    .ticked(choice == style)
            };
            let families = style_families().map(|(family, styles)| {
                let current = styles.contains(&style);
                MenuItem::submenu(family, styles.into_iter().map(entry).collect()).ticked(current)
            });
            std::iter::once(entry(HOLD)).chain(families).collect()
        }));
        for (index, text) in SPEED_NAMES.iter().enumerate() {
            let choice = index as i32;
            let (first, last) = (index == 0, index + 1 == SPEED_NAMES.len());
            let button = ButtonStyle::Choice { selected: choice == speed, first, last };
            let place = format!("Pad / Speed / {}", index + 1);
            out.push(self.button(&place, text, 13.0, button, style != HOLD, green, cx, move |this, _, _, _| {
                this.set("pad.speed", choice);
            }));
        }
    }

    /// Réglages du Pad avec leur modulation.
    pub fn heard_pad(&self) -> PadSettings {
        let view = &self.view;
        PadSettings {
            enabled: view.heard(dest::PAD_ON, "pad.on") != 0,
            voicing: view.heard(dest::PAD_VOICING, "pad.voicing"),
            inversion: view.heard(dest::PAD_INVERSION, "pad.inversionMode"),
            register_octaves: view.heard(dest::PAD_REGISTER, "pad.register") - 2,
            velocity: view.heard(dest::PAD_VELOCITY, "pad.velocity"),
            style: view.heard(dest::PAD_STYLE, "pad.style"),
            strum_division: view.heard(dest::PAD_STRUM, "pad.strumDivision"),
            ..read_pad(&view.params)
        }
    }

    /// Voicing affiché. Avec Voice Leading, il part du précédent, comme le moteur.
    pub fn pad_voicing(&self) -> PadVoicing {
        let view = &self.view;
        let mut harmony = view.panel_harmony();
        harmony.apply_step(view.playing_chord(), view.playing_notes());
        let pad = self.heard_pad();
        if pad.voice_leading && !self.pad_notes.is_empty() {
            voice_led_pad_voicing(&harmony, &pad, &self.pad_notes)
        } else {
            pad_voicing(&harmony, &pad)
        }
    }

    fn pad_keyboard(&self, cx: &mut Context<Self>) -> AnyElement {
        const PLACE: &str = "Pad / Voicing Map";
        let area = self.layout.rect(PLACE);
        let Some(step) = self.harmony.entry else {
            let voicing = self.pad_voicing();
            return drawing(area, move |p| paint_keyboard(p, &voicing)).into_any_element();
        };
        let notes = self.entry_notes(step);
        let paint = move |p: &mut Painter| paint_entry(p, &notes);
        self.control(PLACE, area, cx, paint, |this, press, _, _| {
            let Some(step) = this.harmony.entry else { return };
            let mut notes = this.entry_notes(step);
            let Some(note) = Keyboard::for_entry(press.local(), &notes).note_at(press.at) else { return };
            match notes.iter().position(|&other| other == note) {
                Some(at) => {
                    notes.remove(at);
                }
                None => notes.push(note),
            }
            // Le clavier montre les notes entendues ; le pas les garde sans REGISTER.
            let shift = this.entry_shift();
            let notes: Vec<i32> = notes.into_iter().map(|note| note - shift).collect();
            this.write_entry(note_set(&notes));
        })
        .cursor_pointer()
        .into_any_element()
    }

    /// Pas en cours de saisie et son accord, sous STYLE. La timeline lui laisse sa place.
    fn entry_caption(&self, step: usize) -> AnyElement {
        let timeline = self.layout.rect("Pad / Timeline");
        let code = self.view.sequencer.chords[step];
        let name = is_step_chord(code).then(|| self.describe(code, self.view.sequencer.notes[step]).0);
        let title = format!("STEP {}   {}", step + 1, name.as_deref().unwrap_or("-"));
        drawing(rect(timeline.x, timeline.y - 4.0, 300.0, ENTRY_CAPTION), move |p| {
            let (tint, mut area) = (brighter(colour::GREEN, 0.35), p.area());
            p.text(&title, area.take_top(24.0), 15.0, true, Align::Left, tint);
            p.text("Click keys to add or remove notes, Esc to finish", area, 10.5, false, Align::Left, colour::MUTED);
        })
        .into_any_element()
    }

    /// Décalage de REGISTER, sans modulation pour que le clavier reste en place.
    fn entry_shift(&self) -> i32 {
        12 * (self.view.params.int("pad.register") - 2)
    }

    /// Notes du pas en cours de saisie. Un accord choisi autrement donne celles que le
    /// Pad en fait, comme point de départ.
    pub fn entry_notes(&self, step: usize) -> Vec<i32> {
        let (code, notes) = (self.view.sequencer.chords[step], self.view.sequencer.notes[step]);
        if !is_step_chord(code) {
            return Vec::new();
        }
        let mut harmony = self.view.panel_harmony();
        harmony.apply_step(code, notes);
        pad_voicing(&harmony, &read_pad(&self.view.params)).notes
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
    /// Cinq octaves fixes, et plus si des notes en sortent : les touches ne bougent
    /// pas pendant la saisie.
    fn for_entry(area: Rect, notes: &[i32]) -> Self {
        let lowest = notes.iter().copied().min().unwrap_or(36).min(36);
        let highest = notes.iter().copied().max().unwrap_or(95).max(95);
        Self::around(Self::frame(area), &[lowest, highest], lowest)
    }
    fn frame(area: Rect) -> Rect {
        area.inset(2.0, 0.6)
    }
    /// Touche sous la souris ; les noires sont devant.
    fn note_at(&self, at: (f32, f32)) -> Option<i32> {
        let under =
            |black: bool| (self.first..=self.last).find(|&note| is_black(note) == black && self.key(note).contains(at));
        under(true).or_else(|| under(false))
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
    let area = Keyboard::frame(p.area());
    p.round(area, 6.0, alpha(colour::BACKGROUND, 0.58));
    p.outline(area, 6.0, 1.2, alpha(colour::GREEN, 0.52));
    let keyboard = Keyboard::around(area, &voicing.notes, voicing.centre_note);
    paint_keys(p, &keyboard, &voicing.notes);
    if keyboard.contains(voicing.target_note) {
        let (x, _) = keyboard.dot(voicing.target_note);
        p.vertical(x, area.y, area.bottom(), alpha(colour::ORANGE, 0.72));
    }
    if keyboard.contains(voicing.centre_note) {
        let (x, y) = keyboard.dot(voicing.centre_note);
        p.circle(x, y, 11.0, 1.5, colour::ORANGE);
    }
}

/// Clavier en mode saisie : cadre vert vif, comme le pas, et touche survolée éclairée.
fn paint_entry(p: &mut Painter, notes: &[i32]) {
    let lit = brighter(colour::GREEN, 0.35);
    let area = Keyboard::frame(p.area());
    let keyboard = Keyboard::for_entry(p.area(), notes);
    p.round(area, 6.0, alpha(colour::GREEN, 0.10));
    if let Some(note) = p.mouse.and_then(|mouse| keyboard.note_at(mouse)) {
        p.round(keyboard.key(note).inset(0.8, 0.8), 2.0, alpha(lit, 0.22));
    }
    paint_keys(p, &keyboard, notes);
    p.outline(area.inset(0.5, 0.5), 6.0, 2.0, lit);
}

fn paint_keys(p: &mut Painter, keyboard: &Keyboard, notes: &[i32]) {
    let green = colour::GREEN;
    let area = keyboard.area;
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
    for &note in notes.iter().filter(|&&note| keyboard.contains(note)) {
        let key = keyboard.key(note).inset(0.8, 0.8);
        let (radius, strength) = if is_black(note) { ((key.w * 0.20).min(4.0), 0.25) } else { (0.0, 0.15) };
        p.round(key, radius, alpha(green, strength));
    }
    for note in (keyboard.first..=keyboard.last).step_by(12) {
        let name = keyboard.key(note).take_bottom(14.0);
        p.text(&format!("C{}", note / 12 - 2), name, 9.0, true, Align::Centre, alpha(colour::MUTED, 0.9));
    }
    for &note in notes.iter().filter(|&&note| keyboard.contains(note)) {
        let (x, y) = keyboard.dot(note);
        p.disc(x, y, 10.0, alpha(green, 0.20));
        p.disc(x, y, 5.4, green);
    }
}
