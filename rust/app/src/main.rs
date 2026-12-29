//! NDLR en Rust : générateur de motifs MIDI, interface GPUI.

mod midi;
mod settings;
mod ui;

use std::sync::{Arc, Mutex};

use ndlr_engine::processor::Processor;

use midi::{MidiIo, SAMPLE_RATE};
use settings::Store;

fn main() {
    gpui_platform::application().run(|cx| {
        let store = Store::open();
        let mut processor = Processor::new(SAMPLE_RATE);
        if let Some(project) = store.project() {
            processor.load_state(project);
        }
        let processor = Arc::new(Mutex::new(processor));
        let midi = MidiIo::new(processor.clone(), store.midi());
        if let Err(error) = ui::open(processor, midi, store, cx) {
            eprintln!("NDLR : police illisible : {error}");
            cx.quit();
        }
    });
}
