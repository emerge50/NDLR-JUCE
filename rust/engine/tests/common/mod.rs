//! Lecture des traces de référence.
#![allow(dead_code)]

use ndlr_engine::midi::{MidiBuffer, MidiMessage};

pub const RATE: f64 = 48000.0;

pub fn trace(name: &str) -> String {
    let path = std::env::var("NDLR_TRACE")
        .map(|folder| format!("{folder}/{name}"))
        .unwrap_or_else(|_| format!("{}/tests/reference/{name}", env!("CARGO_MANIFEST_DIR")));
    std::fs::read_to_string(&path).unwrap_or_else(|error| panic!("{path} : {error}"))
}

pub fn array<const N: usize>(values: &[i32], at: usize) -> [i32; N] {
    values[at..at + N].try_into().unwrap()
}

pub fn ints(text: &str) -> Vec<i32> {
    text.split_whitespace().filter_map(|word| word.parse().ok()).collect()
}

/// Message écrit en hexadécimal.
pub fn message(hex: &str) -> MidiMessage {
    let bytes: Vec<u8> = (0..hex.len()).step_by(2).map(|i| u8::from_str_radix(&hex[i..i + 2], 16).unwrap()).collect();
    MidiMessage::new(&bytes).unwrap()
}

pub fn event_text(midi: &MidiBuffer) -> Vec<String> {
    midi.iter()
        .map(|event| {
            let bytes: String = event.message.bytes().iter().map(|byte| format!("{byte:02x}")).collect();
            format!("e {} {bytes}", event.offset)
        })
        .collect()
}
