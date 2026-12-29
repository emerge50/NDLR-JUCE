//! Menu OPTIONS : ports MIDI, ouverture et enregistrement d'un projet.

use std::path::PathBuf;

use gpui::{
    AnyElement, App, Context, IntoElement, KeyBinding, Menu, MenuItem as AppMenuItem, PathPromptOptions, PromptLevel,
    Styled, Window, WindowHandle, actions,
};
use ndlr_engine::processor::Processor;

use crate::midi::{SAMPLE_RATE, lock};
use crate::settings::{read_project, write_project};

use super::Editor;
use super::menu::MenuItem;
use super::painter::{Align, Rect, alpha, colour};

actions!(ndlr, [Quit, OpenProject, SaveProject]);

/// Menus et raccourcis de l'application.
pub fn register(window: WindowHandle<Editor>, cx: &mut App) {
    cx.on_action(|_: &Quit, cx| cx.quit());
    cx.on_action(move |_: &OpenProject, cx| {
        let _ = window.update(cx, |this, window, cx| this.open_project(window, cx));
    });
    cx.on_action(move |_: &SaveProject, cx| {
        let _ = window.update(cx, |this, window, cx| this.save_project_as(window, cx));
    });
    cx.bind_keys([
        KeyBinding::new(if cfg!(target_os = "macos") { "cmd-q" } else { "ctrl-q" }, Quit, None),
        KeyBinding::new(if cfg!(target_os = "macos") { "cmd-o" } else { "ctrl-o" }, OpenProject, None),
        KeyBinding::new(if cfg!(target_os = "macos") { "cmd-s" } else { "ctrl-s" }, SaveProject, None),
    ]);
    cx.set_menus([
        Menu::new("NDLR").items([AppMenuItem::action("Quit NDLR", Quit)]),
        Menu::new("File").items([
            AppMenuItem::action("Open State...", OpenProject),
            AppMenuItem::action("Save State...", SaveProject),
        ]),
    ]);
}

impl Editor {
    pub fn options_button(&self, r: Rect, cx: &mut Context<Self>) -> AnyElement {
        // Sans sortie ouverte, rien ne joue : le bouton le signale.
        let connected = self.midi.is_output_open();
        let accent = if connected { colour::GREEN } else { colour::ORANGE };
        self.control(
            "options",
            r,
            cx,
            move |p| {
                let area = p.area().inset(0.5, 0.5);
                p.round(area, 5.0, alpha(accent, if p.hovers(area) { 0.22 } else { 0.11 }));
                p.outline(area, 5.0, 1.0, alpha(accent, 0.72));
                p.text(if connected { "OPTIONS" } else { "NO MIDI OUT" }, area, 11.0, true, Align::Centre, accent);
            },
            |this, press, window, _| {
                // Les ports branchés depuis la dernière lecture apparaissent aussitôt.
                this.midi.refresh();
                let items = this.options();
                this.open_menu(press.area, colour::GREEN, items, window);
            },
        )
        .cursor_pointer()
        .into_any_element()
    }

    fn options(&self) -> Vec<MenuItem> {
        let settings = &self.midi.settings;
        // Un port choisi mais débranché reste visible, grisé.
        let missing = |saved: &str, available: &[String]| !available.iter().any(|name| name == saved);

        let mut outputs = vec![
            MenuItem::action("None", |this, _, _| this.select_output(None)).ticked(settings.output.is_none()),
            MenuItem::separator(),
        ];
        outputs.extend(self.midi.available_outputs.iter().map(|name| {
            let choice = name.clone();
            MenuItem::action(name.clone(), move |this, _, _| this.select_output(Some(choice.clone())))
                .ticked(settings.output.as_ref() == Some(name))
        }));
        if let Some(name) = settings.output.as_ref().filter(|name| missing(name, &self.midi.available_outputs)) {
            outputs.push(MenuItem::action(name.clone(), |_, _, _| {}).ticked(true).enabled(false));
        }

        let mut inputs: Vec<MenuItem> = self.midi.available_inputs.iter().map(|name| self.input_item(name)).collect();
        for name in settings.inputs.iter().filter(|name| missing(name, &self.midi.available_inputs)) {
            inputs.push(self.input_item(name));
        }
        if inputs.is_empty() {
            inputs.push(MenuItem::action("No MIDI input", |_, _, _| {}).enabled(false));
        }
        vec![
            MenuItem::submenu("MIDI output", outputs),
            MenuItem::submenu("MIDI inputs", inputs),
            MenuItem::separator(),
            MenuItem::action("Save current state...", |this, window, cx| this.save_project_as(window, cx)),
            MenuItem::action("Load a saved state...", |this, window, cx| this.open_project(window, cx)),
            MenuItem::separator(),
            MenuItem::action("Reset to default state...", |this, window, cx| this.confirm_reset(window, cx)),
        ]
    }
    fn input_item(&self, name: &str) -> MenuItem {
        let choice = name.to_string();
        MenuItem::action(choice.clone(), move |this, _, _| {
            this.midi.toggle_input(&choice);
            this.save_midi();
        })
        .ticked(self.midi.settings.inputs.iter().any(|input| input == name))
    }
    fn select_output(&mut self, name: Option<String>) {
        self.midi.select_output(name);
        self.save_midi();
    }
    fn save_midi(&self) {
        if let Err(error) = self.store.save_midi(&self.midi.settings) {
            eprintln!("NDLR : réglages MIDI non enregistrés : {error}");
        }
    }

    fn save_project_as(&mut self, window: &mut Window, cx: &mut Context<Self>) {
        self.choose_new_file("NDLR state", window, cx, |this, path, window, cx| {
            let tree = lock(&this.processor).save_state();
            if write_project(&path, &tree).is_err() {
                this.warn("NDLR", "The state could not be saved.", window, cx);
            }
        });
    }
    fn open_project(&mut self, window: &mut Window, cx: &mut Context<Self>) {
        self.choose_file(window, cx, |this, path, window, cx| match read_project(&path) {
            Some(tree) => {
                this.edit(|processor| processor.load_state(tree));
                this.project_changed();
            }
            None => this.warn("NDLR", "This file is not an NDLR state. Nothing was changed.", window, cx),
        });
    }
    fn confirm_reset(&mut self, window: &mut Window, cx: &mut Context<Self>) {
        let answer = window.prompt(
            PromptLevel::Warning,
            "Reset to default state?",
            Some("All settings and saved patterns of the current project will be lost."),
            &["Reset", "Cancel"],
            cx,
        );
        cx.spawn(async move |this, cx| {
            if answer.await == Ok(0) {
                let _ = this.update(cx, |this, cx| {
                    let tree = Processor::new(SAMPLE_RATE).save_state();
                    this.edit(|processor| processor.load_state(tree));
                    this.project_changed();
                    this.edited(cx);
                });
            }
        })
        .detach();
    }
    fn project_changed(&mut self) {
        self.harmony = Default::default();
        self.pad_notes.clear();
        self.value_edit = None;
    }

    pub fn warn(&self, title: &str, text: &str, window: &mut Window, cx: &mut Context<Self>) {
        drop(window.prompt(PromptLevel::Warning, title, Some(text), &["OK"], cx));
    }

    pub fn choose_file(
        &self,
        window: &Window,
        cx: &mut Context<Self>,
        chosen: impl FnOnce(&mut Editor, PathBuf, &mut Window, &mut Context<Editor>) + 'static,
    ) {
        let options = PathPromptOptions { files: true, directories: false, multiple: false, prompt: None };
        let answer = cx.prompt_for_paths(options);
        cx.spawn_in(window, async move |this, cx| {
            if let Ok(Ok(Some(paths))) = answer.await
                && let Some(path) = paths.into_iter().next()
            {
                let _ = this.update_in(cx, |this, window, cx| {
                    chosen(this, path, window, cx);
                    this.edited(cx);
                });
            }
        })
        .detach();
    }
    pub fn choose_new_file(
        &self,
        name: &str,
        window: &Window,
        cx: &mut Context<Self>,
        chosen: impl FnOnce(&mut Editor, PathBuf, &mut Window, &mut Context<Editor>) + 'static,
    ) {
        let folder = std::env::var_os("HOME").map(PathBuf::from).unwrap_or_default().join("Documents");
        let answer = cx.prompt_for_new_path(&folder, Some(name));
        cx.spawn_in(window, async move |this, cx| {
            if let Ok(Ok(Some(path))) = answer.await {
                let _ = this.update_in(cx, |this, window, cx| {
                    chosen(this, path, window, cx);
                    this.edited(cx);
                });
            }
        })
        .detach();
    }
}
