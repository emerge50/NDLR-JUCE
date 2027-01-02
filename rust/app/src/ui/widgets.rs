//! Contrôles de base : libellés, cases, menus, valeurs, curseurs, boutons.

use std::rc::Rc;

use gpui::{
    AnyElement, Context, CursorStyle, Div, ElementId, InteractiveElement, IntoElement, KeyDownEvent, MouseButton,
    MouseDownEvent, ParentElement, ScrollEvent, Stateful, Styled, Window, canvas, div, px,
};
use ndlr_engine::params;
use ndlr_engine::sequencer::PAGE_STEPS;

use super::menu::MenuItem;
use super::painter::{Align, Painter, Rect, alpha, brighter, colour, mix, rect};
use super::{Editor, Press};

pub type Elements = Vec<AnyElement>;

/// Boutons [-] et [+] des valeurs numériques.
const STEP_BUTTON: f32 = 20.0;
/// Marge des curseurs, pour que le bouton rond reste dans le contrôle.
const THUMB: f32 = 6.0;
/// Course verticale qui parcourt toute l'étendue d'une valeur.
const DRAG_RANGE: f32 = 160.0;

/// Dessin posé dans la fenêtre, sans interaction.
pub fn drawing(r: Rect, paint: impl FnOnce(&mut Painter) + 'static) -> Div {
    place(div(), r).child(surface(false, paint))
}

fn place<E: Styled>(element: E, r: Rect) -> E {
    element.absolute().left(px(r.x)).top(px(r.y)).w(px(r.w)).h(px(r.h))
}
fn surface(hoverable: bool, paint: impl FnOnce(&mut Painter) + 'static) -> impl IntoElement {
    canvas(|_, _, _| (), move |bounds, (), window, cx| paint(&mut Painter::new(bounds, hoverable, window, cx)))
        .size_full()
}

/// Valeur numérique réglée par [-] et [+], en glissant ou au clavier.
pub struct Knob {
    pub id: String,
    pub value: f32,
    pub text: String,
    /// Rapport entre la valeur saisie au clavier et celle du paramètre.
    pub typed_scale: f32,
    pub accent: u32,
    pub enabled: bool,
}

/// Saisie au clavier d'une valeur.
pub struct ValueEdit {
    area: Rect,
    accent: u32,
    id: String,
    scale: f32,
    text: String,
    /// Le premier caractère tapé remplace la valeur affichée.
    selected: bool,
}

/// Part de la course d'un curseur parcourue par un cran de molette.
const WHEEL_STEP: f32 = 0.006;

/// Dessin d'un bouton de mise en marche.
#[derive(Clone, Copy, PartialEq, Eq)]
pub enum StartFace {
    /// Triangle, puis carré.
    Icon,
    /// START, puis STOP.
    Words,
}

#[derive(Clone, Copy, PartialEq, Eq)]
pub enum ButtonStyle {
    /// Action immédiate : SAVE, LIKE...
    Action,
    /// Choix parmi plusieurs boutons accolés.
    Choice { selected: bool, first: bool, last: bool },
}

impl Editor {
    /// Contrôle cliquable. `on_press` reçoit la position dans le contrôle.
    pub fn control(
        &self,
        id: impl Into<ElementId>,
        r: Rect,
        cx: &mut Context<Self>,
        paint: impl FnOnce(&mut Painter) + 'static,
        on_press: impl Fn(&mut Editor, Press, &mut Window, &mut Context<Editor>) + 'static,
    ) -> Stateful<Div> {
        let hoverable = self.menu.is_none() && self.teaching.is_none();
        let press = Rc::new(on_press);
        let listener = |right: bool| {
            let press = press.clone();
            move |this: &mut Editor, event: &MouseDownEvent, window: &mut Window, cx: &mut Context<Editor>| {
                this.commit_value();
                let at = (f32::from(event.position.x) - r.x, f32::from(event.position.y) - r.y);
                let (modifiers, clicks) = (event.modifiers, event.click_count);
                press(this, Press { area: r, at, modifiers, clicks, right, released: false }, window, cx);
                this.edited(cx);
            }
        };
        place(div().id(id), r)
            .on_mouse_down(MouseButton::Left, cx.listener(listener(false)))
            .on_mouse_down(MouseButton::Right, cx.listener(listener(true)))
            .child(surface(hoverable, paint))
    }

    pub fn panel(&self, r: Rect, title: &'static str, accent: u32) -> AnyElement {
        drawing(r, move |p| {
            let area = p.area().inset(1.0, 1.0);
            p.round(area, 10.0, colour::PANEL);
            p.outline(area, 10.0, 1.5, alpha(accent, 0.30));
            p.segment(rect(area.x, area.y, 5.0, area.h), 2.5, true, true, accent);
            p.text(title, rect(17.0, 6.0, p.width - 26.0, 26.0), 18.0, true, Align::Left, accent);
        })
        .into_any_element()
    }

    pub fn label(&self, place: &str, text: impl Into<String>, height: f32, align: Align, tint: u32) -> AnyElement {
        let text = text.into();
        drawing(self.layout.rect(place), move |p| {
            // Marges des libellés JUCE.
            p.text(&text, p.area().inset(4.0, 0.0), height, true, align, tint)
        })
        .into_any_element()
    }

    pub fn toggle(
        &self,
        place: &str,
        text: &str,
        id: &str,
        on: bool,
        enabled: bool,
        accent: u32,
        cx: &mut Context<Self>,
    ) -> AnyElement {
        let (text, id) = (text.to_string(), id.to_string());
        let paint = move |p: &mut Painter| {
            let fade = if enabled { 1.0 } else { 0.4 };
            let side =
                if text.is_empty() { (p.height - 4.0).clamp(10.0, 16.0) } else { (p.height - 6.0).clamp(12.0, 18.0) };
            let x = if text.is_empty() { (p.width - side) / 2.0 } else { 4.0 };
            let tick = rect(x, (p.height - side) / 2.0, side, side);
            let lit = if p.hovers(p.area()) && enabled { 0.08 } else { 0.0 };
            p.round(tick, 3.0, alpha(accent, (if on { 0.20 } else { 0.06 } + lit) * fade));
            p.outline(tick, 3.0, 1.2, alpha(accent, if on { 1.0 } else { 0.30 } * fade));
            if on {
                let at = |x: f32, y: f32| (tick.x + tick.w * x, tick.y + tick.h * y);
                p.polyline(&[at(0.24, 0.52), at(0.43, 0.71), at(0.78, 0.30)], 2.0, alpha(accent, fade));
            }
            let left = tick.right() + 6.0;
            let tint = alpha(accent, if on { 1.0 } else { 0.30 } * fade);
            p.text(&text, rect(left, 0.0, p.width - left, p.height), 13.0, true, Align::Left, tint);
        };
        self.control(place.to_string(), self.layout.rect(place), cx, paint, move |this, _, _, _| {
            if enabled {
                let on = this.view.params.on(&id);
                this.set(&id, if on { 0.0 } else { 1.0 });
            }
        })
        .cursor(pointer(enabled))
        .into_any_element()
    }

    /// Bouton qui met `id` en marche ou l'arrête. Il annonce l'effet du clic (`on` :
    /// arrêter) ; `lit` l'allume, car une modulation peut couper un module en marche.
    pub fn start_button(
        &self,
        place: &str,
        face: StartFace,
        id: &str,
        (on, lit): (bool, bool),
        enabled: bool,
        accent: u32,
        cx: &mut Context<Self>,
    ) -> AnyElement {
        let id = id.to_string();
        let paint = move |p: &mut Painter| {
            let fade = if enabled { 1.0 } else { 0.4 };
            let hovered = enabled && p.hovers(p.area());
            let area = p.area().inset(0.0, 0.5);
            let words = face == StartFace::Words;
            let tint = if lit {
                p.round(area, 6.0, alpha(brighter(accent, if hovered { 0.25 } else { 0.1 }), fade));
                if words {
                    p.outline(area.inset(0.75, 0.75), 5.25, 1.5, alpha(brighter(accent, 0.65), fade));
                }
                alpha(colour::BACKGROUND, 1.0)
            } else {
                p.round(area, 6.0, alpha(accent, if hovered { 0.24 } else { 0.12 } * fade));
                if words {
                    p.outline(area.inset(0.75, 0.75), 5.25, 1.5, alpha(brighter(accent, 0.15), fade));
                } else {
                    p.outline(area, 6.0, 1.2, alpha(accent, 0.6 * fade));
                }
                alpha(accent, fade)
            };
            let (x, y) = area.centre();
            match face {
                StartFace::Words => p.text(if on { "STOP" } else { "START" }, area, 13.0, true, Align::Centre, tint),
                StartFace::Icon if on => p.round(Rect::centred(x, y, 12.0, 12.0), 1.0, tint),
                // Le centre de gravité du triangle est au centre du bouton.
                StartFace::Icon => p.polygon(&[(x - 4.0, y - 7.0), (x + 8.0, y), (x - 4.0, y + 7.0)], tint),
            }
        };
        self.control(place.to_string(), self.layout.rect(place), cx, paint, move |this, _, _, _| {
            if enabled {
                let on = this.view.params.on(&id);
                this.set(&id, if on { 0.0 } else { 1.0 });
            }
        })
        .cursor(pointer(enabled))
        .into_any_element()
    }

    /// Menu déroulant fermé ; `items` décrit son contenu à l'ouverture.
    pub fn combo(
        &self,
        place: &str,
        text: impl Into<String>,
        accent: u32,
        enabled: bool,
        cx: &mut Context<Self>,
        items: impl Fn(&Editor) -> Vec<MenuItem> + 'static,
    ) -> AnyElement {
        self.combo_in(self.layout.rect(place), place, text, accent, enabled, cx, items)
    }
    pub fn combo_in(
        &self,
        r: Rect,
        place: &str,
        text: impl Into<String>,
        accent: u32,
        enabled: bool,
        cx: &mut Context<Self>,
        items: impl Fn(&Editor) -> Vec<MenuItem> + 'static,
    ) -> AnyElement {
        let text = text.into();
        let paint = move |p: &mut Painter| {
            let fade = if enabled { 1.0 } else { 0.4 };
            let area = p.area().inset(0.5, 0.5);
            p.round(area, 2.0, colour::FIELD);
            p.outline(area, 2.0, 1.0, alpha(accent, 0.55 * fade));
            // Les menus les plus étroits gardent la place de leur nombre.
            let compact = p.width <= 52.0;
            let side = if compact { 13.0 } else { (p.height - 4.0).min(17.0) };
            let arrow = rect(p.width - side - 2.0, (p.height - side) / 2.0, side, side);
            let lit = if p.hovers(p.area()) && enabled { 0.68 } else { 0.5 };
            p.round(arrow, 2.5, alpha(accent, lit * fade));
            p.outline(arrow, 2.5, 1.0, alpha(accent, 0.8 * fade));
            let ((x, y), half) = (arrow.centre(), (side * 0.23).max(2.5));
            p.polygon(&[(x - half, y - 1.5), (x + half, y - 1.5), (x, y + 2.5)], alpha(colour::BACKGROUND, 0.9));
            let space = if compact { 15.0 } else { (p.height + 3.0).min(22.0) };
            let field = rect(8.0, 0.0, p.width - space - 11.0, p.height);
            p.text(&text, field, 16.0, false, Align::Left, alpha(accent, fade));
        };
        self.control(place.to_string(), r, cx, paint, move |this, press, window, _| {
            if enabled {
                let items = items(this);
                this.open_menu(press.area, accent, items, window);
            }
        })
        .cursor(pointer(enabled))
        .into_any_element()
    }

    /// Menu qui écrit directement un paramètre. `first` est la valeur du premier
    /// choix, `value` celle qui est affichée.
    pub fn param_combo(
        &self,
        place: &str,
        id: &str,
        value: i32,
        first: i32,
        names: &[&str],
        accent: u32,
        enabled: bool,
        cx: &mut Context<Self>,
    ) -> AnyElement {
        self.param_combo_in(self.layout.rect(place), place, id, value, first, names, accent, enabled, cx)
    }
    pub fn param_combo_in(
        &self,
        r: Rect,
        place: &str,
        id: &str,
        value: i32,
        first: i32,
        names: &[&str],
        accent: u32,
        enabled: bool,
        cx: &mut Context<Self>,
    ) -> AnyElement {
        let names: Vec<String> = names.iter().map(|name| name.to_string()).collect();
        let text = usize::try_from(value - first).ok().and_then(|index| names.get(index)).cloned().unwrap_or_default();
        let id = id.to_string();
        self.combo_in(r, place, text, accent, enabled, cx, move |_| {
            let entry = |(index, name): (usize, &String)| {
                let (id, choice) = (id.clone(), first + index as i32);
                MenuItem::action(name.clone(), move |this, _, _| this.set(&id, choice)).ticked(choice == value)
            };
            names.iter().enumerate().map(entry).collect()
        })
    }
    pub fn channel_combo(&self, place: &str, id: &str, first: i32, accent: u32, cx: &mut Context<Self>) -> AnyElement {
        self.number_combo(place, id, first, 1, 16, accent, cx)
    }
    /// Menu de nombres ; `first` est la valeur du paramètre pour `lowest`.
    pub fn number_combo(
        &self,
        place: &str,
        id: &str,
        first: i32,
        lowest: i32,
        count: i32,
        accent: u32,
        cx: &mut Context<Self>,
    ) -> AnyElement {
        let names: Vec<String> = (lowest..lowest + count).map(|number| number.to_string()).collect();
        let names: Vec<&str> = names.iter().map(String::as_str).collect();
        self.param_combo(place, id, self.view.params.int(id), first, &names, accent, true, cx)
    }

    pub fn whole_knob(&self, id: &str, value: i32, accent: u32) -> Knob {
        Knob { id: id.into(), value: value as f32, text: value.to_string(), typed_scale: 1.0, accent, enabled: true }
    }
    pub fn param_knob(&self, id: &str, accent: u32) -> Knob {
        self.whole_knob(id, self.view.params.int(id), accent)
    }

    pub fn knob(&self, place: &str, knob: Knob, cx: &mut Context<Self>) -> AnyElement {
        // Même hauteur partout, centrée dans la place prévue.
        let mut r = self.layout.rect(place);
        r = rect(r.x, r.y + ((r.h - STEP_BUTTON) / 2.0).floor(), r.w, STEP_BUTTON);
        let Knob { id, value, text, typed_scale, accent, enabled } = knob;
        let field = rect(STEP_BUTTON, 0.0, r.w - 2.0 * STEP_BUTTON, r.h);
        let shown = text.clone();
        let paint = move |p: &mut Painter| {
            let fade = if enabled { 1.0 } else { 0.38 };
            for (x, plus) in [(0.0, false), (p.width - STEP_BUTTON, true)] {
                let button = rect(x, 0.0, STEP_BUTTON, p.height).inset(0.5, 0.5);
                let hovered = enabled && p.hovers(button);
                p.round(button, 3.0, alpha(accent, if hovered { 0.22 } else { 0.11 } * fade));
                p.outline(button, 3.0, 1.0, alpha(accent, if hovered { 0.95 } else { 0.72 } * fade));
                let ((x, y), half) = (button.centre(), button.w * 0.24);
                p.fill(Rect::centred(x, y, 2.0 * half, 1.6), alpha(accent, fade));
                if plus {
                    p.fill(Rect::centred(x, y, 1.6, 2.0 * half), alpha(accent, fade));
                }
            }
            p.fill(field, colour::FIELD);
            p.outline(field.inset(0.5, 0.5), 0.0, 1.0, colour::EDGE);
            p.text(&shown, field.inset(2.0, 0.0), 15.0, false, Align::Centre, alpha(accent, fade));
        };
        self.control(place.to_string(), r, cx, paint, move |this, press, _, _| {
            if !enabled || press.right {
                return;
            }
            let Some(def) = params::find(&id) else { return };
            let direction = if press.at.0 < STEP_BUTTON {
                -1.0
            } else if press.at.0 >= r.w - STEP_BUTTON {
                1.0
            } else {
                let (id, text) = (id.clone(), text.clone());
                let mut dragged = false;
                this.follow(press, move |this, now| {
                    let distance = press.at.1 - now.at.1;
                    dragged |= distance.abs() >= 3.0;
                    if dragged {
                        let range = if now.modifiers.shift { 4.0 * DRAG_RANGE } else { DRAG_RANGE };
                        this.set(&id, value + distance / range * (def.max - def.min));
                    } else if now.released {
                        this.value_edit = Some(ValueEdit {
                            area: field.offset(r.x, r.y),
                            accent,
                            id: id.clone(),
                            scale: typed_scale,
                            text: text.trim_end_matches(|c: char| !c.is_ascii_digit()).into(),
                            selected: true,
                        });
                    }
                });
                return;
            };
            let current = this.view.params.get(&id);
            this.set(&id, current + direction * def.step);
        })
        .cursor(CursorStyle::ResizeUpDown)
        .into_any_element()
    }

    /// Curseur horizontal entre les limites du paramètre.
    pub fn slider(
        &self,
        place: &str,
        id: &str,
        value: f32,
        enabled: bool,
        accent: u32,
        cx: &mut Context<Self>,
    ) -> AnyElement {
        let Some(def) = params::find(id) else { panic!("paramètre inconnu : {id}") };
        // STEPS va plus loin dans Chords Sequencer que dans Harmonic Engine 2.
        let short = id == "harmonySeq.steps" && self.view.sequencer.use_harmonic_engine;
        let max = if short { PAGE_STEPS as f32 } else { def.max };
        let skew = if id.ends_with(".rate") { RATE_SKEW } else { 1.0 };
        // Pendant le geste, le bouton suit la souris et non la modulation.
        let value = if self.gesture.is_some() { self.view.params.get(id) } else { value };
        let position = ((value - def.min) / (max - def.min)).clamp(0.0, 1.0).powf(skew);
        let paint = move |p: &mut Painter| {
            let fade = if enabled { 1.0 } else { 0.35 };
            let (left, right, y) = (THUMB, p.width - THUMB, (p.height / 2.0).round());
            let x = left + (right - left) * position;
            p.round(rect(left, y - 1.0, right - left, 2.0), 1.0, alpha(colour::EDGE, fade));
            p.round(rect(left, y - 1.5, x - left, 3.0), 1.5, alpha(accent, 0.75 * fade));
            p.disc(x, y, 10.0, mix(colour::PANEL, accent, fade));
        };
        let id = id.to_string();
        let scrolled_id = id.clone();
        self.control(place.to_string(), self.layout.rect(place), cx, paint, move |this, press, _, _| {
            if !enabled || press.right {
                return;
            }
            let id = id.clone();
            let apply = move |this: &mut Editor, now: Press| {
                let position = ((now.at.0 - THUMB) / (now.area.w - 2.0 * THUMB)).clamp(0.0, 1.0).powf(1.0 / skew);
                this.set(&id, def.min + (max - def.min) * position);
            };
            apply(this, press);
            this.follow(press, apply);
        })
        .on_scroll(cx.listener(move |this, event: &ScrollEvent, _, cx| {
            let notches = this.notches(event.delta) as f32;
            if !enabled || notches == 0.0 || this.gesture.is_some() {
                return;
            }
            // Réglage fin : un cran vaut au moins un pas du paramètre.
            let value = this.view.params.get(&scrolled_id).min(max);
            let position = ((value - def.min) / (max - def.min)).powf(skew) + notches * WHEEL_STEP;
            let target = def.min + (max - def.min) * position.clamp(0.0, 1.0).powf(1.0 / skew);
            let change = (target - value).abs().max(def.step * notches.abs());
            this.set(&scrolled_id, (value + change * notches.signum()).min(max));
            this.edited(cx);
        }))
        .cursor(pointer(enabled))
        .into_any_element()
    }

    pub fn button(
        &self,
        place: &str,
        text: &str,
        height: f32,
        style: ButtonStyle,
        enabled: bool,
        accent: u32,
        cx: &mut Context<Self>,
        on_click: impl Fn(&mut Editor, Press, &mut Window, &mut Context<Editor>) + 'static,
    ) -> AnyElement {
        let text = text.to_string();
        let paint = move |p: &mut Painter| {
            let fade = if enabled { 1.0 } else { 0.4 };
            let hovered = enabled && p.hovers(p.area());
            let (on, first, last) = match style {
                ButtonStyle::Action => (true, true, true),
                ButtonStyle::Choice { selected, first, last } => (selected, first, last),
            };
            let area = p.area().inset(0.0, 0.5);
            let fill = if on { brighter(accent, if hovered { 0.25 } else { 0.1 }) } else { accent };
            let strength = if on {
                1.0
            } else if hovered {
                0.40
            } else {
                0.30
            };
            p.segment(area, 6.0, first, last, alpha(fill, strength * fade));
            if !first {
                p.fill(rect(0.0, area.y, 1.0, area.h), colour::EDGE);
            }
            let tint = if on { alpha(colour::BACKGROUND, 1.0) } else { alpha(accent, 0.45) };
            p.text(&text, area.inset(4.0, 0.0), height, height < 14.0, Align::Centre, tint);
        };
        self.control(place.to_string(), self.layout.rect(place), cx, paint, move |this, press, window, cx| {
            if enabled {
                on_click(this, press, window, cx);
            }
        })
        .cursor(pointer(enabled))
        .into_any_element()
    }

    /// Boutons accolés qui choisissent la valeur d'un paramètre.
    pub fn choices(
        &self,
        places: &[(&str, &str)],
        id: &str,
        accent: u32,
        height: f32,
        out: &mut Elements,
        cx: &mut Context<Self>,
    ) {
        let current = self.view.params.int(id);
        for (index, (place, text)) in places.iter().enumerate() {
            let choice = index as i32;
            let style =
                ButtonStyle::Choice { selected: choice == current, first: index == 0, last: index + 1 == places.len() };
            let id = id.to_string();
            out.push(
                self.button(place, text, height, style, true, accent, cx, move |this, _, _, _| this.set(&id, choice)),
            );
        }
    }

    /// Onglet ; `selected` est celui dont la page est visible.
    pub fn tab(
        &self,
        place: &str,
        text: &'static str,
        selected: bool,
        accent: u32,
        cx: &mut Context<Self>,
        on_click: impl Fn(&mut Editor) + 'static,
    ) -> AnyElement {
        let paint = move |p: &mut Painter| {
            let area = p.area().inset(1.0, 1.0);
            let lit = if selected {
                0.16
            } else if p.hovers(area) {
                0.09
            } else {
                0.0
            };
            p.round(area, 5.0, mix(colour::PANEL, accent, lit));
            p.outline(area, 5.0, if selected { 1.6 } else { 1.0 }, alpha(accent, if selected { 0.95 } else { 0.30 }));
            if selected {
                p.round(rect(area.x + 5.0, area.bottom() - 3.0, area.w - 10.0, 3.0), 1.5, accent);
            }
            let tint = alpha(accent, if selected { 1.0 } else { 0.30 });
            p.text(text, p.area().inset(5.0, 2.0), 18.0, true, Align::Centre, tint);
        };
        self.control(place.to_string(), self.layout.rect(place), cx, paint, move |this, _, _, _| on_click(this))
            .cursor_pointer()
            .into_any_element()
    }
    /// Cadre de la page sous une barre d'onglets.
    pub fn page(&self, tabs: &str) -> AnyElement {
        let mut r = self.layout.rect(tabs);
        r.take_top(super::layout::TAB_BAR);
        drawing(r, |p| {
            p.fill(p.area(), colour::PANEL);
            p.outline(p.area().inset(0.5, 0.5), 0.0, 1.0, colour::EDGE);
        })
        .into_any_element()
    }

    /// Menu « Save to » : chaque emplacement utilisateur, avec son contenu.
    pub fn save_menu(
        &mut self,
        press: Press,
        slots: Vec<(i32, String)>,
        accent: u32,
        window: &mut Window,
        save: impl Fn(&mut Editor, i32) + 'static,
    ) {
        let save = Rc::new(save);
        let mut items = vec![MenuItem::header("Save to")];
        items.extend(slots.into_iter().map(|(slot, text)| {
            let save = save.clone();
            MenuItem::action(text, move |this, _, _| save(this, slot))
        }));
        self.open_menu(press.area, accent, items, window);
    }

    /// Valeur d'un curseur, écrite dans `r`. Un clic ouvre la saisie au clavier dans
    /// `field`, pour les valeurs précises.
    pub fn typed_value(
        &self,
        place: &str,
        r: Rect,
        field: Rect,
        id: &str,
        text: String,
        accent: u32,
        cx: &mut Context<Self>,
    ) -> AnyElement {
        let paint = move |p: &mut Painter| {
            let tint = if p.hovers(p.area()) { colour::TEXT } else { colour::MUTED };
            p.text(&text, p.area(), 10.5, true, Align::Centre, tint);
        };
        let id = id.to_string();
        self.control(format!("{place} Value"), r, cx, paint, move |this, press, _, _| {
            if !press.right {
                this.open_value_edit(field, &id, accent);
            }
        })
        .cursor_text()
        .into_any_element()
    }

    /// Ouvre la saisie au clavier du paramètre `id`, dans `area`.
    pub fn open_value_edit(&mut self, area: Rect, id: &str, accent: u32) {
        let text = self.view.params.int(id).to_string();
        self.value_edit = Some(ValueEdit { area, accent, id: id.into(), scale: 1.0, text, selected: true });
    }
    /// Applique la saisie en cours, s'il y en a une.
    pub fn commit_value(&mut self) {
        let Some(edit) = self.value_edit.take() else { return };
        if !edit.selected
            && let Ok(value) = edit.text.replace(',', ".").parse::<f32>()
        {
            self.set(&edit.id, value / edit.scale);
        }
    }
    pub fn type_value(&mut self, event: &KeyDownEvent) {
        let Some(edit) = &mut self.value_edit else { return };
        match event.keystroke.key.as_str() {
            "enter" | "tab" => self.commit_value(),
            "escape" => self.value_edit = None,
            "backspace" | "delete" => {
                if std::mem::take(&mut edit.selected) {
                    edit.text.clear();
                }
                edit.text.pop();
            }
            _ => {
                let typed = event.keystroke.key_char.as_deref().unwrap_or_default();
                let accepted: String = typed.chars().filter(|c| c.is_ascii_digit() || ".,-".contains(*c)).collect();
                if !accepted.is_empty() && edit.text.len() < 8 {
                    if std::mem::take(&mut edit.selected) {
                        edit.text.clear();
                    }
                    edit.text.push_str(&accepted);
                }
            }
        }
    }
    pub fn render_value_edit(&self) -> Option<AnyElement> {
        let edit = self.value_edit.as_ref()?;
        let (text, selected, accent) = (edit.text.clone(), edit.selected, edit.accent);
        let paint = move |p: &mut Painter| text_field(p, p.area(), &text, selected, Align::Centre, accent);
        Some(drawing(edit.area, paint).into_any_element())
    }
}

/// Champ de saisie : texte sélectionné, ou curseur à la fin.
pub fn text_field(p: &mut Painter, r: Rect, text: &str, selected: bool, align: Align, accent: u32) {
    p.fill(r, colour::FIELD);
    p.outline(r.inset(0.5, 0.5), 0.0, 1.0, accent);
    let inner = r.inset(5.0, 0.0);
    let width = p.text_width(text, 15.0, false).min(inner.w);
    let left = if align == Align::Centre { inner.x + (inner.w - width) / 2.0 } else { inner.x };
    if selected {
        p.fill(rect(left - 1.0, r.y + 3.0, width + 2.0, r.h - 6.0), alpha(accent, 0.35));
    } else {
        p.fill(rect(left + width + 1.0, r.y + 3.0, 1.0, r.h - 6.0), accent);
    }
    p.text(text, inner, 15.0, false, align, accent);
}

/// Plus de précision pour les LFO lents.
const RATE_SKEW: f32 = 0.5;

fn pointer(enabled: bool) -> CursorStyle {
    if enabled { CursorStyle::PointingHand } else { CursorStyle::Arrow }
}

/// « [USED] User 3 * » : emplacement rempli, contenu modifié depuis.
pub fn slot_text(slot: i32, used: bool, edited: bool) -> String {
    format!("[{}] User {slot}{}", if used { "USED" } else { "----" }, if edited { " *" } else { "" })
}

impl Editor {
    /// Bouton plein, à texte blanc.
    pub fn solid_button(
        &self,
        place: &str,
        text: &'static str,
        fill: u32,
        cx: &mut Context<Self>,
        on_click: impl Fn(&mut Editor) + 'static,
    ) -> AnyElement {
        let paint = move |p: &mut Painter| {
            let area = p.area().inset(0.5, 0.5);
            p.round(area, 6.0, brighter(fill, if p.hovers(area) { 0.25 } else { 0.1 }));
            p.outline(area, 6.0, 1.0, colour::EDGE);
            p.text(text, area.inset(4.0, 0.0), 15.0, false, Align::Centre, colour::WHITE);
        };
        self.control(place.to_string(), self.layout.rect(place), cx, paint, move |this, _, _, _| on_click(this))
            .cursor_pointer()
            .into_any_element()
    }
}
