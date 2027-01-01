//! Onglets du bas : trois LFO, Perlin Noise et Harmony Seq.

use gpui::{Context, IntoElement};
use ndlr_engine::lfo::SHAPE_PULSE;
use ndlr_engine::params::{LFO_DIVISION_NAMES, LFO_SHAPE_COUNT, LFO_WAVE_NAMES, pattern_name};

use super::matrix::{SOURCE_CC, SOURCE_NAMES};
use super::menu::MenuItem;
use super::painter::{Align, Painter, Rect, alpha, colour, rect};
use super::widgets::{Elements, drawing};
use super::{Editor, HARMONY_SEQ_TAB};

const SHAPE_RANDOM: i32 = SHAPE_PULSE + 1;
const MODE_NAMES: [&str; 3] = ["FREE", "RETRIGGER", "SYNC"];
/// Points calculés le long de la courbe.
const SAMPLES: usize = 512;

fn shape_name(shape: usize) -> String {
    match LFO_WAVE_NAMES.get(shape) {
        Some(name) => name.to_string(),
        None => pattern_name(shape - LFO_WAVE_NAMES.len()),
    }
}

impl Editor {
    pub fn lfo_tabs(&self, out: &mut Elements, cx: &mut Context<Self>) {
        out.push(self.page("LFO Tabs"));
        for (index, text) in ["LFO 1", "LFO 2", "LFO 3", "Perlin Noise", "Harmony Seq"].into_iter().enumerate() {
            let place = format!("LFO Tabs / Tab {text}");
            let selected = self.lfo_tab == index;
            out.push(self.tab(&place, text, selected, colour::GREEN, cx, move |this| this.lfo_tab = index));
        }
        match self.lfo_tab {
            3 => self.perlin_page(out, cx),
            HARMONY_SEQ_TAB => self.harmony_seq_page(out, cx),
            lfo => self.lfo_page(lfo, out, cx),
        }
    }

    fn lfo_page(&self, lfo: usize, out: &mut Elements, cx: &mut Context<Self>) {
        let green = colour::GREEN;
        let settings = &self.view.lfo.settings[lfo];
        let place = |name: &str| format!("LFO Tabs / LFO {} / {name}", lfo + 1);
        let id = |name: &str| format!("mod.lfo{}.{name}", lfo + 1);
        let mut label = |name: &str, text: &str| {
            out.push(self.label(&place(&format!("{name} Label")), text, 12.0, Align::Left, 0x7f9193))
        };

        let is_pattern = settings.shape as usize >= LFO_WAVE_NAMES.len();
        let source = settings.amplitude_source;
        // Vélocité, Pitch Bend, CC et Aftertouch n'ont pas de phase.
        let has_channel = (5..=7).contains(&source);
        label("SHAPE", "SHAPE");
        label("MODE", "MODE");
        label("PROBABILITY %", &format!("PROBABILITY  {} %", settings.probability));
        label("MOD SOURCE", "MOD SOURCE");
        label("AMPLITUDE %", &format!("AMPLITUDE  {} %", settings.amplitude));
        if is_pattern {
            label("PULSE WIDTH %", &format!("LENGTH  {}", settings.length));
        } else {
            label("PULSE WIDTH %", &format!("PULSE WIDTH  {} %", settings.pulse_width));
        }
        if !settings.sync {
            label("RATE Hz / DIV", &format!("RATE  {:.2} Hz", settings.rate));
        }
        if has_channel {
            label("MIDI CH", "MIDI CH");
        } else {
            label("MOD PHASE %", &format!("MOD PHASE  {} %", settings.phase));
        }
        if source == SOURCE_CC {
            label("MIDI CC", "MIDI CC");
        }

        let shape = settings.shape;
        let shape_id = id("shape");
        out.push(self.combo(&place("Shape"), shape_name(shape as usize), green, true, cx, move |_| {
            let entry = |index: usize| {
                let (id, choice) = (shape_id.clone(), index as i32);
                MenuItem::action(shape_name(index), move |this, _, _| this.set(&id, choice)).ticked(choice == shape)
            };
            (0..LFO_SHAPE_COUNT).map(entry).collect()
        }));
        let mode = if settings.sync { 2 } else { settings.retrigger as usize };
        let (sync, retrigger) = (id("sync"), id("retrigger"));
        out.push(self.combo(&place("Mode"), MODE_NAMES[mode], green, true, cx, move |_| {
            let entry = |(index, name): (usize, &&'static str)| {
                let (sync, retrigger) = (sync.clone(), retrigger.clone());
                MenuItem::action(*name, move |this, _, _| {
                    this.set(&sync, (index == 2) as i32);
                    this.set(&retrigger, (index == 1) as i32);
                })
                .ticked(index == mode)
            };
            MODE_NAMES.iter().enumerate().map(entry).collect()
        }));
        let mut slider = |name: &str, param: &str, value: f32, enabled: bool, cx: &mut Context<Self>| {
            out.push(self.slider(&place(name), &id(param), value, enabled, green, cx))
        };
        if is_pattern {
            slider("Length", "length", settings.length as f32, true, cx);
        } else {
            slider("Pulse Width", "pulseWidth", settings.pulse_width as f32, shape == SHAPE_PULSE, cx);
        }
        if !settings.sync {
            slider("Rate", "rate", settings.rate, true, cx);
        }
        slider("Probability", "probability", settings.probability as f32, true, cx);
        let is_modulated = source != 0 && source != lfo as i32 + 1;
        slider("Amplitude", "amplitude", settings.amplitude as f32, is_modulated, cx);
        if !has_channel {
            slider("Phase", "phase", settings.phase as f32, is_modulated && source <= 3, cx);
        }
        if settings.sync {
            let division = settings.division;
            let id = id("division");
            out.push(self.param_combo(&place("Division"), &id, division, 0, &LFO_DIVISION_NAMES, green, true, cx));
        }

        let source_id = id("amplitudeSource");
        out.push(self.combo(&place("Amplitude Source"), SOURCE_NAMES[source as usize], green, true, cx, move |_| {
            let entry = |(index, name): (usize, &&'static str)| {
                let (id, choice) = (source_id.clone(), index as i32);
                // Un LFO ne se module pas lui-même.
                MenuItem::action(*name, move |this, _, _| this.set(&id, choice))
                    .ticked(choice == source)
                    .enabled(index != lfo + 1)
            };
            SOURCE_NAMES.iter().enumerate().map(entry).collect()
        }));
        if source == SOURCE_CC {
            let id = id("amplitudeCcNumber");
            out.push(self.number_combo(&place("Amplitude CC Number"), &id, 0, 0, 128, green, cx));
        }
        if has_channel {
            out.push(self.channel_combo(&place("Amplitude CC Channel"), &id("amplitudeCcChannel"), 0, green, cx));
        }
    }

    /// Le scope bouge même à l'arrêt : c'est un panneau à part.
    pub fn lfo_scope(&self, out: &mut Elements, _: &mut Context<Self>) {
        let lfo = self.lfo_tab;
        if lfo < 3 {
            let scope = Scope::new(&self.view.lfo, lfo);
            let r = self.layout.rect(&format!("LFO Tabs / LFO {} / Scope", lfo + 1));
            out.push(drawing(r, move |p| scope.paint(p)).into_any_element());
        }
    }
}

/// Aperçu d'un LFO : forme d'onde, tête de lecture et niveau.
struct Scope {
    /// De 0 à 1, de gauche à droite.
    values: Vec<f32>,
    /// Même forme sans PROBABILITY ni MOD SOURCE.
    shape: Vec<f32>,
    title: String,
    duration: String,
    labels: Vec<String>,
    /// Une étiquette par case, et non par trait.
    labels_in_cells: bool,
    position: f32,
    level: f32,
}

impl Scope {
    fn new(preview: &ndlr_engine::lfo::LfoPreview, lfo: usize) -> Self {
        let (settings, state) = (&preview.settings[lfo], preview.states[lfo]);
        let seconds = preview.period_seconds(lfo);

        // Un cycle suffit, sauf si les cycles diffèrent entre eux. Avec un autre
        // LFO plus lent en MOD SOURCE, on montre si possible un de ses cycles.
        let mut cycles: i32 = match settings.probability {
            _ if settings.shape == SHAPE_RANDOM => 8,
            1..=99 => 4,
            _ => 1,
        };
        let source = settings.amplitude_source;
        if (1..=3).contains(&source) && source as usize != lfo + 1 && settings.amplitude > 0 {
            let ratio = preview.period_seconds(source as usize - 1) / seconds;
            cycles = cycles.max((ratio.min(8.0) - 0.001).ceil() as i32);
        }
        let first = (state.position / cycles as f64).floor() * cycles as f64;
        let curve = |modulated: bool| {
            let at = |sample: usize| first + (sample as f64 + 0.5) * cycles as f64 / SAMPLES as f64;
            (0..SAMPLES).map(|sample| preview.level(lfo, at(sample), modulated)).collect()
        };

        let bars = 2f64.powi(6 - settings.division);
        let speed = if settings.sync {
            LFO_DIVISION_NAMES[settings.division as usize].to_string()
        } else {
            format!("{:.2} Hz", settings.rate)
        };
        let mut duration =
            if seconds >= 1.0 { format!("{} s", compact(seconds, 2)) } else { format!("{:.0} ms", seconds * 1000.0) };
        let labels_in_cells = cycles > 1 || settings.shape as usize >= LFO_WAVE_NAMES.len();
        let labels = if labels_in_cells {
            let cells = if cycles > 1 { cycles } else { settings.length.clamp(1, 16) };
            (1..=cells).map(|cell| cell.to_string()).collect()
        } else {
            let beats = settings.sync && bars < 4.0;
            let total = match (settings.sync, beats) {
                (true, true) => bars * 4.0,
                (true, false) => bars,
                (false, _) if seconds >= 1.0 => seconds,
                (false, _) => seconds * 1000.0,
            };
            if settings.sync {
                duration = format!("{}  |  {duration}", if beats { "beats" } else { "bars" });
            }
            let decimals = if settings.sync || seconds >= 1.0 { 2 } else { 1 };
            (0..=4).map(|quarter| compact(total * quarter as f64 / 4.0, decimals)).collect()
        };
        // À l'arrêt, un LFO SYNC attend sur la courbe qui sera jouée.
        let waits = settings.sync && !preview.running;
        Self {
            values: curve(true),
            shape: curve(false),
            title: if cycles > 1 { format!("{cycles} x {speed}") } else { speed },
            duration,
            labels,
            labels_in_cells,
            position: ((state.position - first) / cycles as f64) as f32,
            level: if waits { preview.level(lfo, state.position, true) } else { state.level },
        }
    }

    fn paint(&self, p: &mut Painter) {
        let green = colour::GREEN;
        let frame = p.area().inset(0.5, 0.5);
        p.round(frame, 4.0, colour::FIELD);
        p.outline(frame, 4.0, 1.0, colour::EDGE);
        let mut area = p.area().inset(6.0, 4.0);
        let header = area.take_top(16.0);
        p.text(&self.title, header, 11.0, true, Align::Left, green);
        p.text(&self.duration, header, 11.0, true, Align::Right, colour::MUTED);
        let footer = area.take_bottom(14.0);
        let plot = rect(area.x + 24.0, area.y + 5.0, area.w - 36.0, area.h - 10.0);
        let y = |level: f32| plot.bottom() - level * plot.h;

        for line in 0..=4 {
            let y = y(line as f32 / 4.0);
            p.horizontal(y, plot.x, plot.right(), alpha(colour::EDGE, if line % 2 == 0 { 1.0 } else { 0.5 }));
            let label = rect(area.x, y.round() - 6.0, 20.0, 12.0);
            p.text(&(line * 25).to_string(), label, 10.0, false, Align::Right, colour::MUTED);
        }
        let cells = if self.labels_in_cells { self.labels.len() } else { self.labels.len() - 1 }.max(1);
        let width = plot.w / cells as f32;
        for line in 0..=cells {
            p.vertical(plot.x + width * line as f32, plot.y, plot.bottom(), alpha(colour::EDGE, 0.8));
        }
        for (index, label) in self.labels.iter().enumerate() {
            let x = plot.x + width * (index as f32 + if self.labels_in_cells { 0.5 } else { 0.0 });
            let mut place = Rect::centred(x, footer.centre().1, width.clamp(16.0, 30.0), footer.h);
            place.x = place.x.min(p.width - 3.0 - place.w).max(3.0);
            p.text(label, place, 10.0, false, Align::Centre, colour::MUTED);
        }

        let points = |values: &[f32]| -> Vec<(f32, f32)> {
            let mut points = vec![(plot.x, y(values[0]))];
            let x = |index: usize| plot.x + plot.w * (index as f32 + 0.5) / values.len() as f32;
            points.extend(values.iter().enumerate().map(|(index, &value)| (x(index), y(value))));
            points.push((plot.right(), y(values[values.len() - 1])));
            points
        };
        // La forme d'origine reste en filigrane sous PROBABILITY et MOD SOURCE.
        if self.shape != self.values {
            p.polyline(&points(&self.shape), 1.0, alpha(green, 0.28));
        }
        let curve = points(&self.values);
        let mut fill = curve.clone();
        fill.extend([(plot.right(), plot.bottom()), (plot.x, plot.bottom())]);
        p.polygon(&fill, alpha(green, 0.10));
        p.polyline(&curve, 1.8, green);
        let x = plot.x + plot.w * self.position.clamp(0.0, 1.0);
        p.fill(rect(x - 0.5, plot.y, 1.0, plot.h), alpha(colour::WHITE, 0.45));
        p.disc(x, y(self.level.clamp(0.0, 1.0)), 7.0, colour::WHITE);
    }
}

/// Nombre sans zéros inutiles : 2 et non 2.00.
fn compact(number: f64, decimals: usize) -> String {
    let text = format!("{number:.decimals$}");
    if text.contains('.') { text.trim_end_matches('0').trim_end_matches('.').into() } else { text }
}
