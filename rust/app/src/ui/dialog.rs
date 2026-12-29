//! Mémoire de Harmonic Engine 2 : apprentissage d'une progression et profils.

use gpui::{
    AnyElement, Context, InteractiveElement, IntoElement, KeyDownEvent, MouseButton, ParentElement, Styled, Window,
    div, px, rgba,
};
use ndlr_engine::harmonic;

use crate::midi::lock;

use super::Editor;
use super::layout::{HEIGHT, WIDTH};
use super::menu::MenuItem;
use super::painter::{Align, Painter, Rect, alpha, colour, rect};
use super::widgets::{drawing, text_field};

/// Saisie d'une progression à apprendre.
pub struct Teaching {
    text: String,
    /// 0 majeur, 1 mineur.
    mode: usize,
}

const BOX: Rect = rect((WIDTH - 620.0) / 2.0, (HEIGHT - 236.0) / 2.0, 620.0, 236.0);
const FIELD: Rect = rect(BOX.x + 20.0, BOX.y + 134.0, BOX.w - 40.0, 28.0);
const MODES: [(&str, Rect); 2] = [
    ("Major", rect(BOX.x + 20.0, BOX.y + 186.0, 90.0, 30.0)),
    ("Minor", rect(BOX.x + 114.0, BOX.y + 186.0, 90.0, 30.0)),
];
const CANCEL: Rect = rect(BOX.x + BOX.w - 220.0, BOX.y + 186.0, 96.0, 30.0);
const TEACH: Rect = rect(BOX.x + BOX.w - 116.0, BOX.y + 186.0, 96.0, 30.0);

fn degrees(mode: usize) -> String {
    harmonic::pool(mode).iter().map(|degree| degree.id).collect::<Vec<_>>().join("  ")
}

impl Editor {
    pub fn memory_items(&self) -> Vec<MenuItem> {
        let count = self.view.learned;
        vec![
            MenuItem::header(format!("{count} learned transition{}", if count == 1 { "" } else { "s" })),
            MenuItem::action("Teach a progression...", |this, _, _| {
                this.teaching = Some(Teaching { text: String::new(), mode: this.harmony.mode })
            }),
            MenuItem::separator(),
            MenuItem::action("Load profile (JSON)...", |this, window, cx| {
                this.choose_file(window, cx, |this, path, window, cx| {
                    let json = std::fs::read_to_string(path).unwrap_or_default();
                    if !this.edit(|processor| processor.load_harmonic_profile(&json)) {
                        let text = "This file is not a valid Harmonic Engine profile. The memory was not changed.";
                        this.warn("Harmonic Engine 2", text, window, cx);
                    }
                })
            }),
            MenuItem::action("Save profile (JSON)...", |this, window, cx| {
                this.choose_new_file("NDLR harmonic profile.json", window, cx, |this, path, window, cx| {
                    let json = lock(&this.processor).engine.progression.memory.to_json();
                    if std::fs::write(path, json).is_err() {
                        this.warn("Harmonic Engine 2", "The profile could not be saved.", window, cx);
                    }
                })
            })
            .enabled(count > 0),
            MenuItem::separator(),
            MenuItem::action("Clear memory", |this, _, _| this.edit(|processor| processor.clear_harmonic_memory()))
                .enabled(count > 0),
        ]
    }

    pub fn type_progression(&mut self, event: &KeyDownEvent, window: &mut Window, cx: &mut Context<Self>) {
        let Some(teaching) = &mut self.teaching else { return };
        let key = &event.keystroke;
        match key.key.as_str() {
            "enter" => self.teach(window, cx),
            "escape" => self.teaching = None,
            "backspace" => drop(teaching.text.pop()),
            "v" if key.modifiers.secondary(cx) => {
                let pasted = cx.read_from_clipboard().and_then(|item| item.text()).unwrap_or_default();
                teaching.text.extend(pasted.chars().map(|c| if c.is_control() { ' ' } else { c }));
            }
            _ if !key.modifiers.secondary(cx) => {
                let typed = key.key_char.as_deref().unwrap_or_default();
                teaching.text.extend(typed.chars().filter(|c| !c.is_control()));
            }
            _ => {}
        }
    }

    fn teach(&mut self, window: &mut Window, cx: &mut Context<Self>) {
        let Some(teaching) = self.teaching.take() else { return };
        if !self.edit(|processor| processor.teach_harmonic_progression(&teaching.text, teaching.mode)) {
            let text = "Nothing was learned: use at least two degrees of the chosen mode, with the exact spelling.";
            self.warn("Teach a progression", text, window, cx);
            // Le texte reste là pour être corrigé.
            self.teaching = Some(teaching);
        }
    }

    pub fn render_teaching(&self, cx: &mut Context<Self>) -> Option<AnyElement> {
        let teaching = self.teaching.as_ref()?;
        let (text, green) = (teaching.text.clone(), colour::GREEN);
        let paint = move |p: &mut Painter| {
            let area = p.area().inset(1.0, 1.0);
            p.round(area, 10.0, colour::PANEL);
            p.outline(area, 10.0, 1.5, alpha(green, 0.55));
            let mut content = area.inset(20.0, 12.0);
            p.text("TEACH A PROGRESSION", content.take_top(28.0), 18.0, true, Align::Left, green);
            for line in [
                "Degrees separated by spaces, for example: I vi ii V I".to_string(),
                format!("Major: {}", degrees(0)),
                format!("Minor: {}", degrees(1)),
            ] {
                p.text(&line, content.take_top(26.0), 14.0, false, Align::Left, colour::TEXT);
            }
            text_field(p, FIELD.offset(-BOX.x, -BOX.y), &text, false, Align::Left, green);
        };
        let button = |id: &'static str, text: &'static str, r: Rect, lit: bool| {
            let paint = move |p: &mut Painter| {
                p.round(p.area(), 6.0, alpha(green, if lit { 1.0 } else { 0.22 }));
                p.text(text, p.area(), 15.0, false, Align::Centre, if lit { colour::BACKGROUND } else { green });
            };
            drawing(r, paint).id(id).cursor_pointer()
        };
        let modes = MODES.iter().enumerate().map(|(mode, (text, r))| {
            button(text, text, *r, mode == teaching.mode).on_mouse_down(
                MouseButton::Left,
                cx.listener(move |this, _, _, cx| {
                    if let Some(teaching) = &mut this.teaching {
                        teaching.mode = mode;
                    }
                    this.edited(cx);
                }),
            )
        });
        let cancel = button("cancel", "Cancel", CANCEL, false).on_mouse_down(
            MouseButton::Left,
            cx.listener(|this, _, _, cx| {
                this.teaching = None;
                this.edited(cx);
            }),
        );
        let teach = button("teach", "Teach", TEACH, true)
            .on_mouse_down(MouseButton::Left, cx.listener(|this, _, window, cx| this.teach(window, cx)));
        Some(
            div()
                .id("teaching")
                .absolute()
                .size_full()
                .w(px(WIDTH))
                .occlude()
                .bg(rgba(0x000000a0))
                .child(drawing(BOX, paint))
                .children(modes)
                .child(cancel)
                .child(teach)
                .into_any_element(),
        )
    }
}
