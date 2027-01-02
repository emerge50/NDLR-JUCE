//! Place de chaque contrôle, lue dans `ndlr-state` comme dans la version JUCE.

use std::collections::HashMap;

use ndlr_engine::state;

use super::painter::{Rect, rect};

pub const WIDTH: f32 = 1200.0;
pub const HEIGHT: f32 = 850.0;
pub const TAB_BAR: f32 = 38.0;

/// Les pages d'onglets commencent sous la barre, dans une bordure de 3 points.
const PAGE_ORIGIN: (f32, f32) = (3.0, TAB_BAR + 2.0);

/// Places de Bass propres à la version Rust : la version JUCE, qui lit aussi
/// `ndlr-state`, garde TYPE et n'a pas LENGTH. Les trois lignes et la grille sont à
/// égale distance, les commandes forment deux colonnes de mêmes bords, et les
/// boutons de POSITION et de SOURCE sont exactement superposés.
const BASS: [(&str, [f32; 4]); 22] = [
    ("Drone / Pattern Slot", [84.0, 8.0, 192.0, 24.0]),
    ("Drone / Pattern Save", [284.0, 8.0, 64.0, 24.0]),
    ("Drone / MIDI Label", [356.0, 8.0, 60.0, 24.0]),
    ("Drone / MIDI Channel", [416.0, 8.0, 112.0, 24.0]),
    ("Drone / Position Label", [9.0, 44.0, 72.0, 24.0]),
    ("Drone / Position / 1", [84.0, 44.0, 66.0, 24.0]),
    ("Drone / Position / 2", [150.0, 44.0, 66.0, 24.0]),
    ("Drone / Position / 3", [216.0, 44.0, 66.0, 24.0]),
    ("Drone / Position / 4", [282.0, 44.0, 66.0, 24.0]),
    ("Drone / Length Label", [356.0, 44.0, 60.0, 24.0]),
    ("Drone / Length / 16", [416.0, 44.0, 28.0, 24.0]),
    ("Drone / Length / 32", [444.0, 44.0, 28.0, 24.0]),
    ("Drone / Length / 48", [472.0, 44.0, 28.0, 24.0]),
    ("Drone / Length / 64", [500.0, 44.0, 28.0, 24.0]),
    ("Drone / Source Label", [9.0, 80.0, 72.0, 24.0]),
    ("Drone / Source / Key", [84.0, 80.0, 66.0, 24.0]),
    ("Drone / Source / Chord", [150.0, 80.0, 66.0, 24.0]),
    ("Drone / Source / Scale", [216.0, 80.0, 66.0, 24.0]),
    ("Drone / Source / Chromatic", [282.0, 80.0, 66.0, 24.0]),
    ("Drone / Division Label", [356.0, 80.0, 60.0, 24.0]),
    ("Drone / Division", [416.0, 80.0, 112.0, 24.0]),
    ("Drone / Pattern Grid", [8.0, 116.0, 520.0, 292.0]),
];

/// START / STOP, à la même distance du bord gauche dans tous les modules. Celle de Pad
/// sert de modèle : le bouton est à 7 points du filet coloré (qui finit à 6) comme du
/// bouton VOICE LEADING (qui commence à 84). HOLD et LOOP, à côté, se décalent.
const START: [(&str, [f32; 4]); 7] = [
    ("Motif 1 / On", [13.0, 8.0, 64.0, 24.0]),
    ("Motif 2 / On", [13.0, 8.0, 64.0, 24.0]),
    ("Drone / On", [13.0, 8.0, 64.0, 24.0]),
    ("Pad / On", [13.0, 8.0, 64.0, 24.0]),
    ("LFO Tabs / Harmony Seq / On", [13.0, 20.0, 64.0, 24.0]),
    ("LFO Tabs / Harmony Seq / Hold", [80.0, 20.0, 60.0, 24.0]),
    ("LFO Tabs / Harmony Seq / HE2 LOOP", [147.0, 22.0, 60.0, 20.0]),
];

/// VOICE LEADING et LEGATO, propre à la version Rust, forment un bouton double à droite
/// de START. VELOCITY se décale et son curseur raccourcit. Les styles de jeu et leur
/// timeline occupent le bas, aux mêmes intervalles que les lignes du dessus.
const PAD: [(&str, [f32; 4]); 13] = [
    ("Pad / Voice Leading", [84.0, 8.0, 96.0, 24.0]),
    ("Pad / Legato", [180.0, 8.0, 60.0, 24.0]),
    ("Pad / Velocity Label", [244.0, 8.0, 98.0, 24.0]),
    ("Pad / Velocity", [342.0, 10.0, 66.0, 20.0]),
    ("Pad / Style Label", [8.0, 184.0, 60.0, 24.0]),
    ("Pad / Style", [8.0, 208.0, 176.0, 24.0]),
    ("Pad / Speed Label", [192.0, 184.0, 60.0, 24.0]),
    ("Pad / Speed / 1", [192.0, 208.0, 40.0, 24.0]),
    ("Pad / Speed / 2", [232.0, 208.0, 40.0, 24.0]),
    ("Pad / Speed / 3", [272.0, 208.0, 40.0, 24.0]),
    ("Pad / Dynamics Label", [320.0, 184.0, 120.0, 24.0]),
    ("Pad / Dynamics", [320.0, 210.0, 208.0, 20.0]),
    ("Pad / Timeline", [8.0, 244.0, 520.0, 164.0]),
];

/// Chords Sequencer, seul à avoir des emplacements User et plusieurs pages de pas :
/// ils prennent la place de PULSES et ROT, propres à Harmonic Engine 2. COPY, PASTE et
/// CLEAR laissent sa largeur à START / STOP.
const CHORDS: [(&str, [f32; 4]); 10] = [
    ("LFO Tabs / Harmony Seq / Step COPY", [84.0, 20.0, 102.0, 24.0]),
    ("LFO Tabs / Harmony Seq / Step PASTE", [190.0, 20.0, 102.0, 24.0]),
    ("LFO Tabs / Harmony Seq / Step CLEAR", [296.0, 20.0, 102.0, 24.0]),
    ("LFO Tabs / Harmony Seq / Slot", [288.0, 49.0, 174.0, 22.0]),
    ("LFO Tabs / Harmony Seq / Save", [470.0, 49.0, 60.0, 22.0]),
    ("LFO Tabs / Harmony Seq / Page 1", [288.0, 76.0, 60.5, 20.0]),
    ("LFO Tabs / Harmony Seq / Page 2", [348.5, 76.0, 60.5, 20.0]),
    ("LFO Tabs / Harmony Seq / Page 3", [409.0, 76.0, 60.5, 20.0]),
    ("LFO Tabs / Harmony Seq / Page 4", [469.5, 76.0, 60.5, 20.0]),
    ("LFO Tabs / Harmony Seq / Step Grid", [8.0, 102.0, 522.0, 122.0]),
];

pub struct Layout {
    rects: HashMap<String, Rect>,
}

/// Élément dont `id` utilise le repère.
enum Parent {
    Window,
    Panel(&'static str),
    Page(&'static str),
    PanelInPage(&'static str, &'static str),
}

fn parent(id: &str) -> Parent {
    const GENERATORS: &str = "Generator Tabs";
    for panel in ["Motif 1", "Motif 2", "Pattern Editor", "Drone", "Pad"] {
        if id == panel {
            return Parent::Page(GENERATORS);
        }
    }
    let Some((group, _)) = id.split_once(" / ") else { return Parent::Window };
    match group {
        "Harmony" => Parent::Panel("Harmony"),
        "Rhythm" => Parent::Panel("Rhythm Editor"),
        "Matrix 2" | "Matrix 3" => Parent::Panel("Mod Matrix 3"),
        "Motif 1" => Parent::PanelInPage("Motif 1", GENERATORS),
        "Motif 2" => Parent::PanelInPage("Motif 2", GENERATORS),
        "Pattern" => Parent::PanelInPage("Pattern Editor", GENERATORS),
        "Drone" => Parent::PanelInPage("Drone", GENERATORS),
        "Pad" => Parent::PanelInPage("Pad", GENERATORS),
        "LFO Tabs" if !id.starts_with("LFO Tabs / Tab ") => Parent::Page("LFO Tabs"),
        "LFO Tabs" => Parent::Panel("LFO Tabs"),
        "Generator Tabs" => Parent::Panel(GENERATORS),
        _ => Parent::Window,
    }
}

impl Layout {
    pub fn compiled() -> Self {
        let tree = state::parse(include_bytes!("../../../../ndlr-state")).expect("ndlr-state illisible");
        let items = tree.child("UILayout").expect("ndlr-state sans UILayout");
        let rects = items
            .children
            .iter()
            .filter_map(|item| {
                let number = |name: &str| item.number(name);
                Some((item.get("id")?.to_string(), rect(number("x")?, number("y")?, number("w")?, number("h")?)))
            })
            .chain(
                BASS.iter()
                    .chain(&PAD)
                    .chain(&START)
                    .chain(&CHORDS)
                    .map(|&(id, [x, y, w, h])| (id.to_string(), rect(x, y, w, h))),
            )
            .collect();
        Self { rects }
    }

    fn local(&self, id: &str) -> Rect {
        *self.rects.get(id).unwrap_or_else(|| panic!("« {id} » manque dans ndlr-state"))
    }

    /// Place de `id` dans la fenêtre.
    pub fn rect(&self, id: &str) -> Rect {
        let page = |tabs: &str| {
            let tabs = self.local(tabs);
            (tabs.x + PAGE_ORIGIN.0, tabs.y + PAGE_ORIGIN.1)
        };
        let (x, y) = match parent(id) {
            Parent::Window => (0.0, 0.0),
            Parent::Panel(panel) => (self.local(panel).x, self.local(panel).y),
            Parent::Page(tabs) => page(tabs),
            Parent::PanelInPage(panel, tabs) => {
                let (panel, page) = (self.local(panel), page(tabs));
                (panel.x + page.0, panel.y + page.1)
            }
        };
        self.local(id).offset(x, y)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn every_control_is_inside_the_window() {
        let layout = Layout::compiled();
        for id in layout.rects.keys() {
            let r = layout.rect(id);
            assert!(r.x >= 0.0 && r.y >= 0.0 && r.right() <= WIDTH && r.bottom() <= HEIGHT, "{id} : {r:?}");
        }
    }

    #[test]
    fn start_buttons_share_the_same_place() {
        let layout = Layout::compiled();
        let pad = layout.local("Pad / On");
        // Filet du panneau à gauche, VOICE LEADING à droite.
        assert_eq!(pad.x - 6.0, layout.local("Pad / Voice Leading").x - pad.right());
        for module in ["Motif 1", "Motif 2", "Drone", "LFO Tabs / Harmony Seq"] {
            let button = layout.local(&format!("{module} / On"));
            assert_eq!((button.x, button.w, button.h), (pad.x, pad.w, pad.h), "{module}");
        }
    }
}
