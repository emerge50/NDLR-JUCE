//! Dessin sur un `canvas` GPUI, en coordonnées locales au contrôle.

use std::f32::consts::TAU;

use gpui::{
    App, BorderStyle, Bounds, FontWeight, Hsla, PathBuilder, Pixels, Point, ShapedLine, SharedString, TextAlign,
    TextRun, Window, font, point, px, quad, rgb, size, transparent_black,
};

/// Couleurs de l'interface.
pub mod colour {
    pub const BACKGROUND: u32 = 0x0d1415;
    pub const PANEL: u32 = 0x121f20;
    pub const EDGE: u32 = 0x244043;
    pub const FIELD: u32 = 0x091011;
    pub const CYAN: u32 = 0x00a6ff;
    pub const GREEN: u32 = 0x00e66f;
    pub const ORANGE: u32 = 0xee8451;
    pub const TEXT: u32 = 0xecf8f8;
    pub const MUTED: u32 = 0x789092;
    pub const GRID: u32 = 0x527078;
    pub const YELLOW: u32 = 0xffff00;
    pub const WHITE: u32 = 0xffffff;
}

/// Couleur avec transparence.
pub fn alpha(colour: u32, alpha: f32) -> Hsla {
    Hsla::from(rgb(colour)).alpha(alpha)
}
/// Rapproche une couleur du blanc, comme `Colour::brighter` de JUCE.
pub fn brighter(colour: u32, amount: f32) -> u32 {
    let keep = 1.0 / (1.0 + amount);
    let channel = |shift: u32| (255.0 - keep * (255.0 - (colour >> shift & 0xff) as f32)) as u32;
    channel(16) << 16 | channel(8) << 8 | channel(0)
}
/// Mélange `amount` de `b` dans `a`.
pub fn mix(a: u32, b: u32, amount: f32) -> u32 {
    let channel = |shift: u32| {
        let (a, b) = ((a >> shift & 0xff) as f32, (b >> shift & 0xff) as f32);
        (a + (b - a) * amount).round() as u32
    };
    channel(16) << 16 | channel(8) << 8 | channel(0)
}

/// Une couleur opaque ou déjà transparente.
pub trait Paint {
    fn hsla(self) -> Hsla;
}
impl Paint for u32 {
    fn hsla(self) -> Hsla {
        rgb(self).into()
    }
}
impl Paint for Hsla {
    fn hsla(self) -> Hsla {
        self
    }
}

#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Rect {
    pub x: f32,
    pub y: f32,
    pub w: f32,
    pub h: f32,
}

pub const fn rect(x: f32, y: f32, w: f32, h: f32) -> Rect {
    Rect { x, y, w, h }
}

impl Rect {
    pub fn centred(x: f32, y: f32, w: f32, h: f32) -> Self {
        rect(x - w / 2.0, y - h / 2.0, w, h)
    }
    pub fn right(&self) -> f32 {
        self.x + self.w
    }
    pub fn bottom(&self) -> f32 {
        self.y + self.h
    }
    pub fn centre(&self) -> (f32, f32) {
        (self.x + self.w / 2.0, self.y + self.h / 2.0)
    }
    pub fn inset(&self, x: f32, y: f32) -> Self {
        rect(self.x + x, self.y + y, (self.w - 2.0 * x).max(0.0), (self.h - 2.0 * y).max(0.0))
    }
    pub fn offset(&self, x: f32, y: f32) -> Self {
        rect(self.x + x, self.y + y, self.w, self.h)
    }
    pub fn contains(&self, (x, y): (f32, f32)) -> bool {
        x >= self.x && x < self.right() && y >= self.y && y < self.bottom()
    }
    /// Retire et renvoie une bande en haut.
    pub fn take_top(&mut self, height: f32) -> Self {
        let height = height.clamp(0.0, self.h);
        let taken = rect(self.x, self.y, self.w, height);
        self.y += height;
        self.h -= height;
        taken
    }
    pub fn take_bottom(&mut self, height: f32) -> Self {
        let height = height.clamp(0.0, self.h);
        self.h -= height;
        rect(self.x, self.bottom(), self.w, height)
    }
}

#[derive(Clone, Copy, PartialEq, Eq)]
pub enum Align {
    Left,
    Centre,
    Right,
}

/// Taille de texte exprimée comme dans JUCE : hauteur de ligne, pas cadratin.
const EM: f32 = 0.85;
/// En dessous, le texte est coupé plutôt que rétréci.
const MINIMUM_SCALE: f32 = 0.7;

pub struct Painter<'a> {
    pub window: &'a mut Window,
    pub cx: &'a mut App,
    origin: Point<Pixels>,
    pub width: f32,
    pub height: f32,
    /// Souris dans le contrôle, s'il peut réagir au survol.
    pub mouse: Option<(f32, f32)>,
}

impl<'a> Painter<'a> {
    pub fn new(bounds: Bounds<Pixels>, hoverable: bool, window: &'a mut Window, cx: &'a mut App) -> Self {
        let mouse = window.mouse_position();
        let mouse = (hoverable && bounds.contains(&mouse))
            .then(|| (f32::from(mouse.x - bounds.origin.x), f32::from(mouse.y - bounds.origin.y)));
        Self {
            origin: bounds.origin,
            width: bounds.size.width.into(),
            height: bounds.size.height.into(),
            window,
            cx,
            mouse,
        }
    }
    pub fn area(&self) -> Rect {
        rect(0.0, 0.0, self.width, self.height)
    }
    pub fn hovers(&self, area: Rect) -> bool {
        self.mouse.is_some_and(|mouse| area.contains(mouse))
    }
    fn at(&self, x: f32, y: f32) -> Point<Pixels> {
        self.origin + point(px(x), px(y))
    }
    fn bounds(&self, r: Rect) -> Bounds<Pixels> {
        Bounds { origin: self.at(r.x, r.y), size: size(px(r.w), px(r.h)) }
    }

    fn quad(&mut self, r: Rect, radius: f32, fill: Hsla, border: f32, edge: Hsla) {
        let radius = radius.min(r.w / 2.0).min(r.h / 2.0).max(0.0);
        self.window.paint_quad(quad(self.bounds(r), px(radius), fill, px(border), edge, BorderStyle::Solid));
    }
    pub fn fill(&mut self, r: Rect, colour: impl Paint) {
        self.quad(r, 0.0, colour.hsla(), 0.0, transparent_black());
    }
    pub fn round(&mut self, r: Rect, radius: f32, colour: impl Paint) {
        self.quad(r, radius, colour.hsla(), 0.0, transparent_black());
    }
    /// Contour centré sur le bord de `r`, comme `drawRoundedRectangle`.
    pub fn outline(&mut self, r: Rect, radius: f32, width: f32, colour: impl Paint) {
        let half = width / 2.0;
        self.quad(r.inset(-half, -half), radius + half, transparent_black(), width, colour.hsla());
    }
    /// Coins gauches et droits réglables, pour les boutons accolés.
    pub fn segment(&mut self, r: Rect, radius: f32, left: bool, right: bool, colour: impl Paint) {
        let mut shape = quad(self.bounds(r), px(0.0), colour.hsla(), px(0.0), transparent_black(), BorderStyle::Solid);
        let (left, right) = (px(if left { radius } else { 0.0 }), px(if right { radius } else { 0.0 }));
        shape.corner_radii.top_left = left;
        shape.corner_radii.bottom_left = left;
        shape.corner_radii.top_right = right;
        shape.corner_radii.bottom_right = right;
        self.window.paint_quad(shape);
    }
    pub fn disc(&mut self, x: f32, y: f32, diameter: f32, colour: impl Paint) {
        self.round(Rect::centred(x, y, diameter, diameter), diameter / 2.0, colour);
    }
    pub fn circle(&mut self, x: f32, y: f32, diameter: f32, width: f32, colour: impl Paint) {
        self.outline(Rect::centred(x, y, diameter, diameter), diameter / 2.0, width, colour);
    }
    /// Lignes d'un pixel, alignées comme `drawHorizontalLine`.
    pub fn horizontal(&mut self, y: f32, from: f32, to: f32, colour: impl Paint) {
        self.fill(rect(from, y.round(), to - from, 1.0), colour);
    }
    pub fn vertical(&mut self, x: f32, from: f32, to: f32, colour: impl Paint) {
        self.fill(rect(x.round(), from, 1.0, to - from), colour);
    }
    pub fn line(&mut self, from: (f32, f32), to: (f32, f32), width: f32, colour: impl Paint) {
        self.polyline(&[from, to], width, colour);
    }
    pub fn polyline(&mut self, points: &[(f32, f32)], width: f32, colour: impl Paint) {
        self.path(PathBuilder::stroke(px(width)), points, false, colour);
    }
    pub fn polygon(&mut self, points: &[(f32, f32)], colour: impl Paint) {
        self.path(PathBuilder::fill(), points, true, colour);
    }
    fn path(&mut self, mut builder: PathBuilder, points: &[(f32, f32)], close: bool, colour: impl Paint) {
        let Some((first, rest)) = points.split_first() else { return };
        builder.move_to(self.at(first.0, first.1));
        for &(x, y) in rest {
            builder.line_to(self.at(x, y));
        }
        if close {
            builder.close();
        }
        if let Ok(path) = builder.build() {
            self.window.paint_path(path, colour.hsla());
        }
    }

    fn shape(&self, text: &str, em: f32, bold: bool, family: &'static str, colour: Hsla) -> ShapedLine {
        shape(text, em, bold, family, colour, self.window)
    }
    fn paint_line(&mut self, line: &ShapedLine, r: Rect, align: Align) {
        let width = f32::from(line.width());
        let x = match align {
            Align::Left => r.x,
            Align::Centre => r.x + (r.w - width) / 2.0,
            Align::Right => r.right() - width,
        };
        let origin = self.at(x, r.y);
        let _ = line.paint(origin, px(r.h), TextAlign::Left, None, self.window, self.cx);
    }

    pub fn text_width(&mut self, text: &str, height: f32, bold: bool) -> f32 {
        Self::measure(text, height, bold, self.window)
    }
    /// Largeur d'un texte avant même de le dessiner.
    pub fn measure(text: &str, height: f32, bold: bool, window: &Window) -> f32 {
        shape(text, height * EM, bold, FAMILY, transparent_black(), window).width().into()
    }
    /// Texte sur une ligne, rétréci puis coupé s'il dépasse.
    pub fn text(&mut self, text: &str, r: Rect, height: f32, bold: bool, align: Align, colour: impl Paint) {
        if text.is_empty() || r.w <= 0.0 {
            return;
        }
        let colour = colour.hsla();
        let mut line = self.shape(text, height * EM, bold, FAMILY, colour);
        let width = f32::from(line.width());
        if width > r.w {
            let em = height * EM * (r.w / width).max(MINIMUM_SCALE);
            line = self.shape(text, em, bold, FAMILY, colour);
            let mut shown = text.to_string();
            while f32::from(line.width()) > r.w + 0.5 && shown.pop().is_some() {
                line = self.shape(&format!("{}…", shown.trim_end()), em, bold, FAMILY, colour);
            }
        }
        self.paint_line(&line, r, align);
    }
    /// Texte centré sur plusieurs lignes, coupé aux espaces.
    pub fn paragraph(&mut self, text: &str, r: Rect, height: f32, colour: impl Paint) {
        let colour = colour.hsla();
        let mut lines = vec![String::new()];
        for word in text.split_whitespace() {
            let last = lines.last_mut().unwrap();
            let longer = if last.is_empty() { word.to_string() } else { format!("{last} {word}") };
            if last.is_empty() || f32::from(self.shape(&longer, height * EM, false, FAMILY, colour).width()) <= r.w {
                *last = longer;
            } else {
                lines.push(word.into());
            }
        }
        let mut area = Rect::centred(r.centre().0, r.centre().1, r.w, height * lines.len() as f32);
        for line in lines {
            let row = area.take_top(height);
            self.text(&line, row, height, false, Align::Centre, colour);
        }
    }
    pub fn title(&mut self, text: &str, r: Rect, colour: u32) {
        let line = self.shape(text, r.h * 0.74, false, TITLE_FAMILY, colour.hsla());
        self.paint_line(&line, r, Align::Left);
    }
    /// Nom d'accord aussi grand que possible ; les altérations entre parenthèses
    /// passent sur une seconde ligne si cela permet de l'agrandir.
    pub fn chord_name(&mut self, name: &str, r: Rect, largest: f32, colour: impl Paint) {
        let fitted = |painter: &mut Self, lines: &[&str]| {
            let widest = lines.iter().map(|line| painter.text_width(line, largest, true)).fold(1.0, f32::max);
            largest.min(largest * (r.w - 1.0) / widest).min(r.h / lines.len() as f32)
        };
        let mut lines = vec![name];
        let mut height = fitted(self, &lines);
        if let Some(bracket) = name.find('(').filter(|&at| at > 0) {
            let split = vec![&name[..bracket], &name[bracket..]];
            let larger = fitted(self, &split);
            if larger > height {
                (lines, height) = (split, larger);
            }
        }
        let colour = colour.hsla();
        let mut area = Rect::centred(r.centre().0, r.centre().1, r.w, height * lines.len() as f32);
        for line in lines {
            let row = area.take_top(height);
            let line = self.shape(line, height * EM, true, FAMILY, colour);
            self.paint_line(&line, row, Align::Centre);
        }
    }
}

fn shape(text: &str, em: f32, bold: bool, family: &'static str, colour: Hsla, window: &Window) -> ShapedLine {
    let text: SharedString = text.replace('\n', " ").into();
    let mut font = font(family);
    if bold {
        font.weight = FontWeight::BOLD;
    }
    let run =
        TextRun { len: text.len(), font, color: colour, background_color: None, underline: None, strikethrough: None };
    window.text_system().shape_line(text, px(em), &[run], None)
}

const FAMILY: &str = if cfg!(target_os = "macos") { "Lucida Grande" } else { "DejaVu Sans" };
const TITLE_FAMILY: &str = "Space Age";

/// Portion d'anneau ; les angles partent de midi, dans le sens horaire.
pub fn ring_sector((x, y): (f32, f32), inner: f32, outer: f32, from: f32, to: f32) -> Vec<(f32, f32)> {
    let steps = ((to - from).abs() / TAU * 120.0).ceil().max(2.0) as usize;
    let arc = |radius: f32, step: usize| {
        let angle = from + (to - from) * step as f32 / steps as f32;
        (x + angle.sin() * radius, y - angle.cos() * radius)
    };
    (0..=steps).map(|step| arc(outer, step)).chain((0..=steps).rev().map(|step| arc(inner, step))).collect()
}
