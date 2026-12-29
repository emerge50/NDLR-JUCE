//! Onglet Perlin Noise : champ de bruit et patterns que les motifs y lisent.

use gpui::{AnyElement, Context, IntoElement, Styled};
use ndlr_engine::motif::PATTERN_MAXIMA;
use ndlr_engine::perlin::{PerlinNoise, cell_size, motif2_offset};
use ndlr_engine::processor::{PerlinSettings, destination as dest};

use super::motif::scale_lines;
use super::painter::{Align, Painter, Rect, alpha, colour, rect};
use super::widgets::{Elements, drawing};
use super::{Editor, Press, motif_accent};

/// Réglages dans l'ordre de l'interface : nom, paramètre, destination.
const CONTROLS: [(&str, &str, i32); 7] = [
    ("ZOOM", "perlin.zoom", dest::PERLIN_ZOOM),
    ("SPC", "perlin.spacing", dest::PERLIN_SPACING),
    ("RUFF", "perlin.roughness", dest::PERLIN_ROUGHNESS),
    ("PER", "perlin.persistence", dest::PERLIN_PERSISTENCE),
    ("SEED", "perlin.seed", dest::PERLIN_SEED),
    ("RES", "perlin.resolution", dest::PERLIN_RESOLUTION),
    ("LUM", "perlin.brightness", dest::PERLIN_BRIGHTNESS),
];

struct Profile {
    name: &'static str,
    accent: u32,
    values: [i32; 16],
    length: usize,
    maximum: i32,
    enabled: bool,
}

impl Editor {
    fn perlin(&self) -> PerlinSettings {
        let view = &self.view;
        PerlinSettings {
            x: view.heard(dest::PERLIN_X, "perlin.x"),
            y: view.heard(dest::PERLIN_Y, "perlin.y"),
            zoom: view.heard(dest::PERLIN_ZOOM, "perlin.zoom"),
            spacing: view.heard(dest::PERLIN_SPACING, "perlin.spacing"),
            roughness: view.heard(dest::PERLIN_ROUGHNESS, "perlin.roughness"),
            persistence: view.heard(dest::PERLIN_PERSISTENCE, "perlin.persistence"),
            seed: view.heard(dest::PERLIN_SEED, "perlin.seed"),
            resolution: view.heard(dest::PERLIN_RESOLUTION, "perlin.resolution"),
            brightness: view.heard(dest::PERLIN_BRIGHTNESS, "perlin.brightness"),
            ..PerlinSettings::read(&view.params)
        }
    }
    /// Le motif joue le bruit à la place de son pattern.
    pub fn perlin_plays(&self, motif: usize) -> bool {
        let settings = PerlinSettings::read(&self.view.params);
        settings.enabled && settings.motifs[motif]
    }
    pub fn perlin_profile(&self, motif: usize) -> [i32; 16] {
        let settings = self.perlin();
        let mut noise = PerlinNoise::default();
        noise.set_seed(settings.seed);
        let query = settings.query(self.view.params.int(&format!("motif{}.patternType", motif + 1)));
        std::array::from_fn(|step| noise.pattern_value(step as i32, motif, &query))
    }

    pub fn perlin_page(&self, out: &mut Elements, cx: &mut Context<Self>) {
        for (name, id, destination) in CONTROLS {
            let value = self.view.heard(destination, id);
            let place = format!("LFO Tabs / Perlin / {name}");
            out.push(self.slider(&place, id, value as f32, true, colour::GREEN, cx));
            let text = format!("{name}  {value}");
            out.push(self.label(&format!("{place} Label"), text, 11.0, Align::Centre, colour::MUTED));
        }
        for (place, text, id, accent) in [
            ("On", "ON", "perlin.on", colour::GREEN),
            ("M1", "M1", "perlin.m1", colour::CYAN),
            ("M2", "M2", "perlin.m2", colour::ORANGE),
        ] {
            let on = self.view.params.on(id);
            out.push(self.toggle(&format!("LFO Tabs / Perlin / {place}"), text, id, on, true, accent, cx));
        }
        let profiles = [0, 1].map(|motif| {
            let int = |name: &str| self.view.params.int(&format!("motif{}.{name}", motif + 1));
            Profile {
                name: ["M1", "M2"][motif],
                accent: motif_accent(motif),
                values: self.perlin_profile(motif),
                length: int("length").clamp(1, 16) as usize,
                maximum: PATTERN_MAXIMA[int("patternType") as usize],
                enabled: self.perlin_plays(motif),
            }
        });
        let r = self.layout.rect("LFO Tabs / Perlin / Profiles");
        let paint = move |p: &mut Painter| {
            let mut area = p.area().inset(2.0, 2.0);
            let first = area.take_top(area.h / 2.0);
            profiles[0].paint(p, first);
            profiles[1].paint(p, area);
        };
        out.push(drawing(r, paint).into_any_element());
        out.push(self.perlin_field(cx));
    }

    /// Champ de bruit, que la souris fait glisser.
    fn perlin_field(&self, cx: &mut Context<Self>) -> AnyElement {
        let settings = self.perlin();
        let start = (self.view.params.int("perlin.x"), self.view.params.int("perlin.y"));
        let r = self.layout.rect("LFO Tabs / Perlin / Display");
        let paint = move |p: &mut Painter| paint_field(p, &settings);
        self.control("perlin-field", r, cx, paint, move |this, press, _, _| {
            if press.right {
                return;
            }
            this.follow(press, move |this, now: Press| {
                let field = now.local().inset(2.0, 2.0);
                let moved = |start: i32, distance: f32, size: f32| {
                    (start as f32 - distance / size * 1000.0).round().clamp(1.0, 1000.0)
                };
                this.set("perlin.x", moved(start.0, now.at.0 - press.at.0, field.w));
                this.set("perlin.y", moved(start.1, now.at.1 - press.at.1, field.h));
            });
        })
        .cursor_grab()
        .into_any_element()
    }
}

fn paint_field(p: &mut Painter, settings: &PerlinSettings) {
    let field = p.area().inset(2.0, 2.0);
    let mut noise = PerlinNoise::default();
    noise.set_seed(settings.seed);
    let query = settings.query(0);
    let columns = settings.resolution.clamp(10, 80);
    let width = field.w / columns as f32;
    let rows = ((field.h / width).round() as i32).max(5);
    let height = field.h / rows as f32;
    let scale = cell_size(query.zoom);
    // La rangée centrale est celle que lit Motif 1.
    let middle = rows / 2;
    for row in 0..rows {
        for column in 0..columns {
            let x = query.x * 0.005 + column as f32 * scale;
            let y = query.y * 0.005 + (row - middle) as f32 * scale;
            let level = (query.brightness * noise.sample(x, y, query.persistence, query.roughness)).clamp(0.0, 1.0);
            let grey = (level * 255.0) as u32;
            let cell = rect(field.x + column as f32 * width, field.y + row as f32 * height, width + 0.5, height + 0.5);
            p.fill(cell, grey << 16 | grey << 8 | grey);
        }
    }
    let first = field.y + (middle as f32 + 0.5) * height;
    let second = first + motif2_offset(query.spacing, query.zoom, query.resolution) / scale * height;
    p.horizontal(first, field.x, field.right(), colour::CYAN);
    if second <= field.bottom() - 1.0 {
        p.horizontal(second, field.x, field.right(), colour::ORANGE);
    } else {
        // Motif 2 lit plus bas que la zone affichée : pointillés au bord.
        let mut x = field.x;
        while x < field.right() {
            p.fill(rect(x, field.bottom() - 2.0, (field.right() - x).min(6.0), 1.5), colour::ORANGE);
            x += 11.0;
        }
    }
}

impl Profile {
    fn paint(&self, p: &mut Painter, full: Rect) {
        let area = rect(full.x + 33.0, full.y + 3.0, full.w - 34.0, full.h - 6.0);
        let baseline = area.bottom() - 2.0;
        let height = area.h - 4.0;
        let step_width = area.w / self.length as f32;
        for step in 0..=self.length {
            let strength = if step % 4 == 0 { 0.28 } else { 0.13 };
            p.vertical(area.x + step as f32 * step_width, area.y, baseline, alpha(colour::GRID, strength));
        }
        scale_lines(p, area, baseline, height, self.maximum, rect(full.x + 13.0, 0.0, 17.0, 10.0), 7.5);
        let tint = alpha(self.accent, if self.enabled { 0.95 } else { 0.3 });
        let points: Vec<_> = (0..self.length)
            .map(|step| {
                let level = self.values[step] as f32 / self.maximum as f32;
                (area.x + (step as f32 + 0.5) * step_width, baseline - level * height)
            })
            .collect();
        if points.len() > 1 {
            p.polyline(&points, 1.2, tint);
        }
        for (x, y) in points {
            p.disc(x, y, 4.4, tint);
        }
        p.text(self.name, rect(full.x, full.y, 14.0, 12.0), 8.0, true, Align::Left, tint);
    }
}
