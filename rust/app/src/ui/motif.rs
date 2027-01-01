//! Onglets des générateurs, réglages des motifs et Pattern Editor.

use gpui::{AnyElement, Context, CursorStyle, IntoElement};
use ndlr_engine::memories::{is_editing_pattern, read_pattern};
use ndlr_engine::motif::{PATTERN_MAXIMA, apply_amplitude};
use ndlr_engine::params::FACTORY_PATTERN_NAMES;
use ndlr_engine::processor::destination::motif as motif_dest;

use super::menu::MenuItem;
use super::painter::{Align, Painter, Rect, alpha, brighter, colour, rect};
use super::view::motif_destination;
use super::widgets::{ButtonStyle, Elements, StartFace, slot_text};
use super::{Editor, PAD_TAB, Press, motif_accent};

pub const REGISTER_NAMES: [&str; 5] = ["-2", "-1", "0", "+1", "+2"];
const VARIATION_NAMES: [&str; 6] = ["Forward", "Reverse", "Ping-pong", "Ping-pong hold", "Odds / evens", "Random"];
const ACCENT_NAMES: [&str; 10] = [
    "Rhythm",
    "Humanized",
    "Motif fixed",
    "H-L (2)",
    "H-L-L-L (4)",
    "H-L-H-L-L-L (6)",
    "H-L-L (3)",
    "H-H-L-L (4)",
    "H-L-L-H-L-L (6)",
    "H-L-H-L-H-L-L-L (8)",
];
/// Premier emplacement utilisateur ; avant lui, les patterns d'usine.
const FIRST_USER: i32 = FACTORY_PATTERN_NAMES.len() as i32;

impl Editor {
    pub fn generator_tabs(&self, out: &mut Elements, cx: &mut Context<Self>) {
        out.push(self.page("Generator Tabs"));
        let tabs = [
            ("Generator Tabs / Tab MOTIF 1", "MOTIF 1", colour::CYAN),
            ("Generator Tabs / Tab MOTIF 2", "MOTIF 2", colour::ORANGE),
            ("Generator Tabs / Tab DRONE", "BASS", colour::GREEN),
            ("Generator Tabs / Tab PAD", "PAD", colour::GREEN),
        ];
        for (index, (place, text, accent)) in tabs.into_iter().enumerate() {
            out.push(self.tab(place, text, self.generator_tab == index, accent, cx, move |this| {
                this.generator_tab = index;
                if index < 2 {
                    this.motif = index;
                }
            }));
        }
        match self.generator_tab {
            2 => self.bass_panel(out, cx),
            PAD_TAB => self.pad_panel(out, cx),
            _ => {
                self.motif_panel(out, cx);
                self.pattern_panel(out, cx);
            }
        }
    }

    fn motif_panel(&self, out: &mut Elements, cx: &mut Context<Self>) {
        let (motif, accent) = (self.motif, motif_accent(self.motif));
        let place = |name: &str| format!("Motif {} / {name}", motif + 1);
        let heard =
            |destination: i32, name: &str| self.view.heard(motif_destination(motif, destination), &self.motif_id(name));
        out.push(self.panel(self.layout.rect(&format!("Motif {}", motif + 1)), "", accent));
        let velocity = heard(motif_dest::VELOCITY, "velocity");
        for (name, text, align) in [
            ("Variation Label", "VARIATION", Align::Centre),
            ("Humanize Label", "HUMANIZE", Align::Centre),
            ("Accent Label", "ACCENT", Align::Centre),
            ("Register Label", "REGISTER", Align::Centre),
            ("Source Label", "SOURCE", Align::Centre),
            ("MIDI Label", "MIDI CH", Align::Centre),
            // Aligné à gauche : le nom ne bouge pas quand la valeur change.
            ("Velocity Label", &format!("VELOCITY  {velocity}"), Align::Left),
        ] {
            out.push(self.label(&place(name), text, 13.0, align, colour::MUTED));
        }
        let on = heard(motif_dest::ON, "on") != 0;
        let id = self.motif_id("on");
        let state = (self.view.params.on(&id), on);
        out.push(self.start_button(&place("On"), StartFace::Words, &id, state, true, accent, cx));
        let id = self.motif_id("velocity");
        out.push(self.slider(&place("Velocity"), &id, velocity as f32, true, accent, cx));
        out.push(self.channel_combo(&place("MIDI Channel"), &self.motif_id("channel"), 1, accent, cx));
        let value = heard(motif_dest::VARIATION, "variation");
        let id = self.motif_id("variation");
        out.push(self.param_combo(&place("Variation"), &id, value, 0, &VARIATION_NAMES, accent, true, cx));
        let mut humanize = self.param_knob(&self.motif_id("humanize"), accent);
        humanize.text = format!("{} %", humanize.value * 10.0);
        humanize.typed_scale = 10.0;
        out.push(self.knob(&place("Humanize"), humanize, cx));
        let value = heard(motif_dest::ACCENT, "accent");
        let id = self.motif_id("accent");
        out.push(self.param_combo(&place("Accent"), &id, value, 1, &ACCENT_NAMES, accent, true, cx));
        let value = heard(motif_dest::POSITION, "position");
        let id = self.motif_id("position");
        out.push(self.param_combo(&place("Register"), &id, value, 0, &REGISTER_NAMES, accent, true, cx));
        let sources = [place("Source / Chord"), place("Source / Scale"), place("Source / Chromatic")];
        let sources = [(&*sources[0], "CHORD"), (&*sources[1], "SCALE"), (&*sources[2], "CHROMATIC")];
        self.choices(&sources, &self.motif_id("patternType"), accent, 11.0, out, cx);
    }

    fn pattern_panel(&self, out: &mut Elements, cx: &mut Context<Self>) {
        let (motif, accent) = (self.motif, motif_accent(self.motif));
        let view = &self.view;
        out.push(self.panel(self.layout.rect("Pattern Editor"), "PATTERN EDITOR", accent));
        out.push(self.label("Pattern / Length Label", "LENGTH", 12.0, Align::Right, accent));
        let pattern = view.heard(motif_destination(motif, motif_dest::PATTERN), &self.motif_id("pattern"));
        let length = view.heard(motif_destination(motif, motif_dest::LENGTH), &self.motif_id("length"));
        out.push(self.knob("Pattern / Length", self.whole_knob(&self.motif_id("length"), length, accent), cx));

        let text = self.pattern_names().swap_remove(pattern as usize);
        out.push(self.combo("Pattern / Selector", text, accent, true, cx, move |this| {
            let entry = |(index, text): (usize, String)| {
                let choice = index as i32;
                MenuItem::action(text, move |this, _, _| {
                    // Un pattern choisi revient à sa version enregistrée et
                    // remplace celui de Perlin Noise.
                    this.set(&format!("motif{}.customPattern", motif + 1), 0);
                    this.set(&format!("motif{}.pattern", motif + 1), choice);
                    this.set(&format!("perlin.m{}", motif + 1), 0);
                })
                .ticked(choice == pattern)
            };
            this.pattern_names().into_iter().enumerate().map(entry).collect()
        }));
        // Avec Perlin, les barres affichées ne sont pas les notes que SAVE écrirait.
        let perlin = self.perlin_plays(motif);
        out.push(self.button(
            "Pattern / Save",
            "SAVE",
            15.0,
            ButtonStyle::Action,
            !perlin,
            accent,
            cx,
            move |this, press, window, _| {
                let names = this.pattern_names().into_iter().enumerate().skip(FIRST_USER as usize);
                let slots = names.map(|(index, name)| (index as i32, name)).collect();
                this.save_menu(press, slots, accent, window, move |this, slot| {
                    this.edit(|processor| processor.save_pattern(motif, slot))
                });
            },
        ));

        let maximum = PATTERN_MAXIMA[view.params.int(&self.motif_id("patternType")) as usize];
        let edited = is_editing_pattern(&view.params, motif, pattern);
        let mut content = read_pattern(&view.params, motif, pattern, edited);
        if perlin {
            content.steps = self.perlin_profile(motif);
        }
        let amplitude = view.modulated(motif_destination(motif, motif_dest::PITCH)).unwrap_or(50);
        let bars = Bars {
            values: content.steps.map(|value| apply_amplitude(value, amplitude, maximum)),
            gates: view.motifs[motif].gates.unwrap_or(content.gates),
            length: length.clamp(1, 16) as usize,
            maximum,
            playhead: view.motifs[motif].pattern_step,
        };
        out.push(self.pattern_bars(bars, accent, cx));
    }

    /// Noms des 40 patterns ; l'astérisque signale celui qui est modifié mais
    /// pas enregistré.
    fn pattern_names(&self) -> Vec<String> {
        let params = &self.view.params;
        let source = params.int(&self.motif_id("customPatternSource")) - 1;
        let is_edited = is_editing_pattern(params, self.motif, source) && {
            let [shown, saved] = [true, false].map(|edited| read_pattern(params, self.motif, source, edited));
            shown.steps != saved.steps || shown.gates != saved.gates
        };
        let factory = FACTORY_PATTERN_NAMES.iter().enumerate().map(|(index, name)| {
            let edited = is_edited && index as i32 == source;
            format!("{name}{}", if edited { " *" } else { "" })
        });
        let user = (1..=20).map(|slot| {
            let prefix = format!("pattern.user{slot}");
            // Les projets antérieurs à « used » : un contenu modifié compte aussi.
            let used = params.on(&format!("{prefix}.used"))
                || params.steps::<16>(&format!("{prefix}.step")) != read_pattern(params, self.motif, 0, false).steps;
            slot_text(FIRST_USER + slot, used, is_edited && FIRST_USER + slot - 1 == source)
        });
        factory.chain(user).collect()
    }

    fn pattern_bars(&self, bars: Bars, accent: u32, cx: &mut Context<Self>) -> AnyElement {
        let paint = move |p: &mut Painter| {
            if let Some(at) = p.mouse {
                let plot = Plot::new(p.area());
                let over = plot.is_near_gate(at, plot.step(at, bars.length), &bars.gates);
                let style = if over { CursorStyle::ResizeLeftRight } else { CursorStyle::ResizeUpDown };
                p.window.set_window_cursor_style(style);
            }
            bars.paint(p, accent);
        };
        self.control("Pattern / Bars", self.layout.rect("Pattern / Bars"), cx, paint, move |this, press, _, _| {
            if !press.right {
                this.press_bars(press, bars);
            }
        })
        .into_any_element()
    }

    /// Un geste horizontal règle la durée du pas, un geste vertical sa valeur.
    fn press_bars(&mut self, press: Press, bars: Bars) {
        let (motif, plot) = (self.motif, Plot::new(press.local()));
        let step = plot.step(press.at, bars.length);
        let near = plot.is_near_gate(press.at, step, &bars.gates);
        let mut edits_gate = (press.modifiers.shift || near).then_some(true);
        let mut apply = move |this: &mut Editor, now: Press| {
            let (dx, dy) = ((now.at.0 - press.at.0).abs(), (now.at.1 - press.at.1).abs());
            if edits_gate.is_none() && (now.released || dx.max(dy) >= 3.0) {
                edits_gate = Some(!now.released && dx > dy);
            }
            match edits_gate {
                Some(true) => {
                    let gate = (now.at.0 - plot.cell(step)) / plot.bar_width() * 127.0;
                    let gate = (gate.round() as i32).clamp(5, 127);
                    this.edit(|processor| processor.edit_pattern_gate(motif, step as i32, gate));
                }
                Some(false) => {
                    let level = (plot.area.bottom() - now.at.1) / plot.usable_height();
                    let value = (level * bars.maximum as f32).round() as i32;
                    let step = plot.step(now.at, bars.length) as i32;
                    let value = value.clamp(1, bars.maximum);
                    this.edit(|processor| processor.edit_pattern_step(motif, step, value));
                }
                None => {}
            }
        };
        if edits_gate.is_some() {
            apply(self, press);
        }
        self.follow(press, apply);
    }
}

#[derive(Clone, Copy)]
struct Bars {
    values: [i32; 16],
    gates: [i32; 16],
    length: usize,
    maximum: i32,
    playhead: i32,
}

/// Zone des barres, sans l'échelle ni les valeurs.
#[derive(Clone, Copy)]
struct Plot {
    area: Rect,
    step_width: f32,
}

impl Plot {
    fn new(area: Rect) -> Self {
        let area = rect(34.0, 6.0, area.w - 42.0, area.h - 22.0);
        Self { area, step_width: area.w / 16.0 }
    }
    fn cell(&self, step: usize) -> f32 {
        self.area.x + step as f32 * self.step_width + 2.0
    }
    fn bar_width(&self) -> f32 {
        (self.step_width - 4.0).max(1.0)
    }
    fn usable_height(&self) -> f32 {
        self.area.h - 4.0
    }
    fn gate_width(&self, gate: i32) -> f32 {
        (self.bar_width() * gate.clamp(5, 127) as f32 / 127.0).max(1.0)
    }
    fn step(&self, at: (f32, f32), length: usize) -> usize {
        (((at.0 - self.area.x) / self.step_width).max(0.0) as usize).min(length - 1)
    }
    fn is_near_gate(&self, at: (f32, f32), step: usize, gates: &[i32; 16]) -> bool {
        (at.0 - self.cell(step) - self.gate_width(gates[step])).abs() <= 6.0
    }
}

impl Bars {
    fn paint(&self, p: &mut Painter, accent: u32) {
        let plot = Plot::new(p.area());
        let area = plot.area;
        for step in 0..=16 {
            let strength = if step % 4 == 0 { 0.28 } else { 0.13 };
            let x = area.x + step as f32 * plot.step_width;
            p.vertical(x, area.y, area.bottom(), alpha(colour::GRID, strength));
        }
        scale_lines(
            p,
            area,
            area.bottom(),
            plot.usable_height(),
            self.maximum,
            rect(0.0, 0.0, area.x - 5.0, 12.0),
            9.0,
        );
        for step in 0..16 {
            let height = plot.usable_height() * self.values[step] as f32 / self.maximum as f32;
            let full = rect(plot.cell(step), area.bottom() - height, plot.bar_width(), height);
            let bar = rect(full.x, full.y, plot.gate_width(self.gates[step]), height);
            let active = step < self.length;
            let tint = if step as i32 == self.playhead { colour::YELLOW } else { accent };
            p.fill(full, alpha(colour::GRID, if active { 0.12 } else { 0.07 }));
            p.fill(bar, if active { tint } else { 0x293238 });
            if active {
                p.fill(rect(bar.right() - 1.5, bar.y, 1.5, bar.h), brighter(tint, 0.35));
            }
            let label = rect(full.x, area.bottom(), full.w, 14.0);
            let tint = if active { accent } else { 0x526069 };
            p.text(&self.values[step].to_string(), label, 10.0, false, Align::Centre, tint);
        }
        p.horizontal(area.bottom(), area.x, area.right(), 0x17443e);
    }
}

/// Graduations de 1 au maximum ; `label` donne la place des nombres, dont la
/// position verticale suit chaque ligne.
pub fn scale_lines(p: &mut Painter, area: Rect, baseline: f32, height: f32, maximum: i32, label: Rect, size: f32) {
    for tick in [1, maximum / 4, maximum / 2, maximum * 3 / 4, maximum] {
        let y = baseline - height * tick as f32 / maximum as f32;
        let strength = if tick == 1 || tick == maximum { 0.42 } else { 0.24 };
        p.horizontal(y, area.x, area.right(), alpha(colour::GRID, strength));
        let place = rect(label.x, y - label.h / 2.0, label.w, label.h);
        p.text(&tick.to_string(), place, size, true, Align::Right, alpha(0x8aa0a5, 0.82));
    }
}
