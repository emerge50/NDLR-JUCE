//! Panneaux de la fenêtre. GPUI garde le dessin d'un panneau d'une image à
//! l'autre : seuls ceux dont le contenu a changé sont redessinés.

use gpui::{
    AnyElement, AppContext as _, Context, Entity, IntoElement, ParentElement, Pixels, Point, Render, StyleRefinement,
    Styled, WeakEntity, Window, div,
};

use super::Editor;
use super::layout::Layout;
use super::view::View;
use super::widgets::Elements;

type Draw = fn(&Editor, &mut Elements, &mut Context<Editor>);

/// Panneaux, du fond vers l'avant.
const DRAWS: [Draw; Panels::COUNT] = [
    Editor::header,
    Editor::harmony_panel,
    Editor::rhythm_panel,
    Editor::matrix_panel,
    Editor::generator_tabs,
    Editor::lfo_tabs,
    Editor::lfo_scope,
    Editor::pad_playhead,
];

pub struct Panel {
    editor: WeakEntity<Editor>,
    draw: Draw,
}

impl Render for Panel {
    fn render(&mut self, _: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        let mut controls = Elements::with_capacity(64);
        // L'éditeur n'est absent qu'à la fermeture de la fenêtre.
        let _ = self.editor.update(cx, |editor, cx| (self.draw)(editor, &mut controls, cx));
        div().relative().size_full().children(controls)
    }
}

pub struct Panels {
    entities: [Entity<Panel>; Self::COUNT],
    stale: [bool; Self::COUNT],
}

impl Panels {
    const COUNT: usize = 8;
    pub const HEADER: usize = 0;
    const HARMONY: usize = 1;
    const RHYTHM: usize = 2;
    const MATRIX: usize = 3;
    pub const GENERATORS: usize = 4;
    const LFO: usize = 5;
    const SCOPE: usize = 6;
    pub const PLAYHEAD: usize = 7;

    pub fn new(cx: &mut Context<Editor>) -> Self {
        let editor = cx.weak_entity();
        Self {
            entities: DRAWS.map(|draw| cx.new(|_| Panel { editor: editor.clone(), draw })),
            stale: [false; Self::COUNT],
        }
    }

    pub fn elements(&self) -> impl Iterator<Item = AnyElement> + use<> {
        let style = StyleRefinement::default().absolute().top_0().left_0().size_full();
        self.entities.clone().into_iter().map(move |panel| panel.cached(style.clone()).into_any_element())
    }

    pub fn mark(&mut self, panel: usize) {
        self.stale[panel] = true;
    }
    pub fn mark_all(&mut self) {
        self.stale = [true; Self::COUNT];
    }
    /// Fait redessiner les panneaux marqués.
    pub fn redraw(&mut self, cx: &mut Context<Editor>) {
        for (panel, stale) in self.entities.iter().zip(&mut self.stale) {
            if std::mem::take(stale) {
                panel.update(cx, |_, cx| cx.notify());
            }
        }
    }

    /// Marque les panneaux dont le contenu diffère entre deux images.
    pub fn compare(&mut self, old: &View, new: &View, scope_is_shown: bool, pad_is_shown: bool) {
        if old.settings_differ(new) {
            self.mark_all();
            return;
        }
        if old.harmony_differs(new) {
            for panel in [Self::HARMONY, Self::GENERATORS, Self::LFO] {
                self.mark(panel);
            }
        }
        if old.parts_differ(new) {
            for panel in [Self::RHYTHM, Self::GENERATORS, Self::LFO] {
                self.mark(panel);
            }
        }
        if old.steps() != new.steps() {
            for panel in [Self::HEADER, Self::RHYTHM, Self::GENERATORS] {
                self.mark(panel);
            }
        }
        if old.position != new.position {
            self.mark(Self::HEADER);
        }
        if old.sequencer_step != new.sequencer_step {
            self.mark(Self::LFO);
        }
        if scope_is_shown && old.lfo != new.lfo {
            self.mark(Self::SCOPE);
        }
        if pad_is_shown && old.ppq != new.ppq {
            self.mark(Self::PLAYHEAD);
        }
    }

    /// Marque le panneau sous la souris, dont un bouton peut s'éclairer.
    pub fn mark_at(&mut self, position: Point<Pixels>, layout: &Layout) {
        let (x, y) = (f32::from(position.x), f32::from(position.y));
        self.mark(if y < layout.rect("Harmony").y {
            Self::HEADER
        } else if x >= layout.rect("Generator Tabs").x {
            if y < layout.rect("LFO Tabs").y { Self::GENERATORS } else { Self::LFO }
        } else if y >= layout.rect("Mod Matrix 3").y {
            Self::MATRIX
        } else if x >= layout.rect("Rhythm Editor").x {
            Self::RHYTHM
        } else {
            Self::HARMONY
        });
    }
}
