//! Interface de NDLR : une fenêtre fixe, dont chaque contrôle est un élément
//! GPUI posé à la place donnée par `ndlr-state` et dessiné sur un `canvas`.

mod bass;
mod dialog;
mod files;
mod harmony;
mod harmony_seq;
mod header;
mod layout;
mod lfo;
mod matrix;
mod menu;
mod motif;
mod pad;
mod pad_timeline;
mod painter;
mod panels;
mod perlin;
mod rhythm;
mod view;
mod widgets;

use std::rc::Rc;
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

use gpui::{
    App, AppContext as _, Context, FocusHandle, InteractiveElement, IntoElement, KeyDownEvent, Modifiers,
    MouseMoveEvent, MouseUpEvent, ParentElement, Pixels, Point, Render, ScrollDelta, Styled, Task, TitlebarOptions,
    Window, WindowBounds, WindowOptions, div, px, rgb, size,
};
use ndlr_engine::processor::Processor;

use crate::midi::{MidiIo, lock};
use crate::settings::Store;

use dialog::Teaching;
use harmony_seq::HarmonySelection;
use layout::Layout;
use menu::Menu;
use painter::{Rect, colour, rect};
use panels::Panels;
use view::View;
use widgets::ValueEdit;

/// Onglets PAD et Harmony Seq, dans `generator_tab` et `lfo_tab`.
const PAD_TAB: usize = 3;
const HARMONY_SEQ_TAB: usize = 4;

const FRAME: Duration = Duration::from_millis(33);
const PORT_SCAN: Duration = Duration::from_secs(2);
const AUTOSAVE: Duration = Duration::from_secs(10);

/// Ce qu'un clic ou un choix de menu fait.
pub type Action = Rc<dyn Fn(&mut Editor, &mut Window, &mut Context<Editor>)>;

/// Position de la souris, relative à un contrôle.
#[derive(Clone, Copy)]
pub struct Press {
    /// Place du contrôle dans la fenêtre.
    pub area: Rect,
    pub at: (f32, f32),
    pub modifiers: Modifiers,
    pub clicks: usize,
    pub right: bool,
    /// Bouton relâché : fin du geste.
    pub released: bool,
}

impl Press {
    /// Contrôle ramené à l'origine, dans le même repère que `at`.
    pub fn local(&self) -> Rect {
        rect(0.0, 0.0, self.area.w, self.area.h)
    }
}

/// Distance de défilement d'un cran, en pixels, sur un trackpad.
const NOTCH: f32 = 8.0;

type Gesture = Box<dyn FnMut(&mut Editor, Press)>;

pub struct Editor {
    processor: Arc<Mutex<Processor>>,
    midi: MidiIo,
    store: Store,
    layout: Layout,
    view: View,
    panels: Panels,
    skips_scope: bool,
    /// Position de la souris à la dernière image.
    mouse: Point<Pixels>,

    generator_tab: usize,
    lfo_tab: usize,
    /// Motif montré par Pattern Editor et Rhythm Editor.
    motif: usize,
    rhythm_step: usize,
    harmony: HarmonySelection,
    /// Notes du dernier aperçu du Pad, dont Voice Leading part.
    pad_notes: Vec<i32>,

    gesture: Option<(Press, Gesture)>,
    /// Défilement de la molette pas encore converti en crans.
    scrolled: f32,
    menu: Option<Menu>,
    value_edit: Option<ValueEdit>,
    teaching: Option<Teaching>,
    focus: FocusHandle,

    last_port_scan: Instant,
    last_save: Instant,
    saved_version: u64,
    /// Modification qui ne passe pas par un paramètre, par exemple une mémoire.
    unsaved: bool,
    _refresh: Task<()>,
}

pub fn open(processor: Arc<Mutex<Processor>>, midi: MidiIo, store: Store, cx: &mut App) -> gpui::Result<()> {
    cx.text_system().add_fonts(vec![include_bytes!("../../../../Resources/SpaceAge.ttf").as_slice().into()])?;
    let options = WindowOptions {
        window_bounds: Some(WindowBounds::centered(None, size(px(layout::WIDTH), px(layout::HEIGHT)), cx)),
        titlebar: Some(TitlebarOptions { title: Some("NDLR".into()), ..Default::default() }),
        is_resizable: false,
        ..Default::default()
    };
    let window =
        cx.open_window(options, move |window, cx| cx.new(|cx| Editor::new(processor, midi, store, window, cx)));
    cx.spawn(async move |cx| match window.await {
        Ok(window) => cx.update(|cx| {
            files::register(window, cx);
            cx.activate(true);
        }),
        Err(error) => {
            eprintln!("NDLR : la fenêtre ne s'ouvre pas : {error}");
            cx.update(|cx| cx.quit());
        }
    })
    .detach();
    cx.on_window_closed(|cx, _| {
        if cx.windows().is_empty() {
            cx.quit();
        }
    })
    .detach();
    Ok(())
}

impl Editor {
    fn new(
        processor: Arc<Mutex<Processor>>,
        midi: MidiIo,
        store: Store,
        window: &mut Window,
        cx: &mut Context<Self>,
    ) -> Self {
        let view = View::read(&lock(&processor));
        let focus = cx.focus_handle();
        focus.focus(window, cx);
        cx.on_app_quit(|this, _| {
            this.midi.shutdown();
            this.save();
            async {}
        })
        .detach();
        let refresh = cx.spawn_in(window, async move |this, cx| {
            loop {
                cx.background_executor().timer(FRAME).await;
                if this.update_in(cx, |this, window, cx| this.tick(window, cx)).is_err() {
                    break;
                }
            }
        });
        Self {
            saved_version: view.params.version(),
            processor,
            midi,
            store,
            layout: Layout::compiled(),
            view,
            panels: Panels::new(cx),
            skips_scope: false,
            mouse: window.mouse_position(),
            generator_tab: 0,
            lfo_tab: 0,
            motif: 0,
            rhythm_step: 0,
            harmony: HarmonySelection::default(),
            pad_notes: Vec::new(),
            gesture: None,
            scrolled: 0.0,
            menu: None,
            value_edit: None,
            teaching: None,
            focus,
            last_port_scan: Instant::now(),
            last_save: Instant::now(),
            unsaved: false,
            _refresh: refresh,
        }
    }

    fn tick(&mut self, window: &mut Window, cx: &mut Context<Self>) {
        let now = Instant::now();
        if now - self.last_port_scan > PORT_SCAN {
            self.last_port_scan = now;
            let was_open = self.midi.is_output_open();
            self.midi.refresh();
            if self.midi.is_output_open() != was_open {
                self.panels.mark(Panels::HEADER);
            }
        }
        self.refresh();
        let changed = self.unsaved || self.view.params.version() != self.saved_version;
        if changed && now - self.last_save > AUTOSAVE {
            self.save();
        }
        let mouse = window.mouse_position();
        if mouse != self.mouse {
            for position in [self.mouse, mouse] {
                self.panels.mark_at(position, &self.layout);
            }
            self.mouse = mouse;
            if self.menu.is_some() || self.teaching.is_some() {
                cx.notify();
            }
        }
        self.panels.redraw(cx);
    }

    fn refresh(&mut self) {
        let view = View::read(&lock(&self.processor));
        let old = std::mem::replace(&mut self.view, view);
        // À l'arrêt, seul le scope bouge : une image sur deux suffit et coûte moitié moins.
        self.skips_scope = !self.skips_scope && !self.view.running;
        self.panels.compare(&old, &self.view, self.lfo_tab < 3 && !self.skips_scope, self.generator_tab == PAD_TAB);
        let notes = std::mem::take(&mut self.pad_notes);
        self.pad_notes.clone_from(&notes);
        self.follow_harmony();
        if self.pad_notes != notes {
            self.panels.mark(Panels::GENERATORS);
            self.panels.mark(Panels::PLAYHEAD);
        }
    }

    fn save(&mut self) {
        self.last_save = Instant::now();
        self.unsaved = false;
        let tree = {
            let processor = lock(&self.processor);
            self.saved_version = processor.params.version();
            processor.save_state()
        };
        if let Err(error) = self.store.save_project(&tree) {
            eprintln!("NDLR : projet non enregistré : {error}");
        }
    }

    /// Agit sur le moteur.
    fn edit<R>(&mut self, change: impl FnOnce(&mut Processor) -> R) -> R {
        self.unsaved = true;
        change(&mut lock(&self.processor))
    }
    fn set(&mut self, id: &str, value: impl Into<f64>) {
        self.edit(|processor| processor.set(id, value));
    }
    /// Après une action : l'affichage n'attend pas la prochaine image.
    fn edited(&mut self, cx: &mut Context<Self>) {
        self.refresh();
        self.panels.mark_all();
        self.panels.redraw(cx);
        cx.notify();
    }

    fn motif_id(&self, name: &str) -> String {
        format!("motif{}.{name}", self.motif + 1)
    }
    fn motif_accent(&self) -> u32 {
        motif_accent(self.motif)
    }

    /// Suit la souris jusqu'au relâchement du bouton, même hors du contrôle.
    fn follow(&mut self, press: Press, gesture: impl FnMut(&mut Editor, Press) + 'static) {
        self.gesture = Some((press, Box::new(gesture)));
    }
    fn move_gesture(&mut self, position: Point<Pixels>, modifiers: Modifiers, released: bool, cx: &mut Context<Self>) {
        let Some((press, mut gesture)) = self.gesture.take() else { return };
        let at = (f32::from(position.x) - press.area.x, f32::from(position.y) - press.area.y);
        gesture(self, Press { at, modifiers, released, ..press });
        if !released {
            self.gesture = Some((press, gesture));
        }
        self.edited(cx);
    }

    /// Crans de molette, positifs vers le haut. Un trackpad envoie de petits
    /// déplacements, cumulés jusqu'à un cran.
    fn notches(&mut self, delta: ScrollDelta) -> i32 {
        let (x, y) = match delta {
            ScrollDelta::Lines(lines) => (lines.x, lines.y),
            ScrollDelta::Pixels(pixels) => (f32::from(pixels.x) / NOTCH, f32::from(pixels.y) / NOTCH),
        };
        self.scrolled += if x.abs() > y.abs() { -x } else { y };
        let notches = self.scrolled.trunc();
        self.scrolled -= notches;
        notches as i32
    }

    fn on_key(&mut self, event: &KeyDownEvent, window: &mut Window, cx: &mut Context<Self>) {
        if self.menu.is_some() {
            if event.keystroke.key == "escape" {
                self.menu = None;
            }
        } else if self.teaching.is_some() {
            self.type_progression(event, window, cx);
        } else if self.value_edit.is_some() {
            self.type_value(event);
        } else if self.harmony.entry.is_some() && event.keystroke.key == "escape" {
            self.harmony.entry = None;
        } else {
            return;
        }
        cx.stop_propagation();
        self.edited(cx);
    }
}

pub fn motif_accent(motif: usize) -> u32 {
    [colour::CYAN, colour::ORANGE][motif]
}

impl Render for Editor {
    fn render(&mut self, _: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        div()
            .id("ndlr")
            .relative()
            .size_full()
            .overflow_hidden()
            .bg(rgb(colour::BACKGROUND))
            .track_focus(&self.focus)
            .on_key_down(cx.listener(Self::on_key))
            .on_mouse_move(cx.listener(|this, event: &MouseMoveEvent, _, cx| {
                // Bouton relâché hors de la fenêtre : le geste est terminé.
                this.move_gesture(event.position, event.modifiers, event.pressed_button.is_none(), cx);
            }))
            .capture_any_mouse_up(cx.listener(|this, event: &MouseUpEvent, _, cx| {
                this.move_gesture(event.position, event.modifiers, true, cx);
            }))
            .children(self.panels.elements())
            .children(self.render_value_edit())
            .children(self.render_menu(cx))
            .children(self.render_teaching(cx))
    }
}
