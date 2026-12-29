//! Messages MIDI courts, et file d'événements ordonnés dans un bloc.

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct MidiMessage {
    bytes: [u8; 3],
    len: u8,
}

impl MidiMessage {
    pub fn new(data: &[u8]) -> Option<Self> {
        if data.is_empty() || data.len() > 3 || data[0] < 0x80 {
            return None;
        }
        let mut bytes = [0; 3];
        bytes[..data.len()].copy_from_slice(data);
        Some(Self { bytes, len: data.len() as u8 })
    }
    fn channel_message(status: u8, channel: i32, a: i32, b: i32) -> Self {
        let channel = channel.clamp(1, 16) as u8 - 1;
        Self { bytes: [status | channel, a.clamp(0, 127) as u8, b.clamp(0, 127) as u8], len: 3 }
    }
    fn realtime(status: u8) -> Self {
        Self { bytes: [status, 0, 0], len: 1 }
    }
    pub fn note_on(channel: i32, note: i32, velocity: i32) -> Self {
        Self::channel_message(0x90, channel, note, velocity)
    }
    pub fn note_off(channel: i32, note: i32) -> Self {
        Self::channel_message(0x80, channel, note, 0)
    }
    pub fn controller(channel: i32, number: i32, value: i32) -> Self {
        Self::channel_message(0xb0, channel, number, value)
    }
    pub fn all_notes_off(channel: i32) -> Self {
        Self::controller(channel, 123, 0)
    }
    /// `position` : 0..16383, 8192 au centre.
    pub fn pitch_wheel(channel: i32, position: i32) -> Self {
        let position = position.clamp(0, 16383);
        Self::channel_message(0xe0, channel, position & 127, position >> 7)
    }
    pub fn clock() -> Self {
        Self::realtime(0xf8)
    }
    pub fn start() -> Self {
        Self::realtime(0xfa)
    }
    pub fn continue_() -> Self {
        Self::realtime(0xfb)
    }
    pub fn stop() -> Self {
        Self::realtime(0xfc)
    }
    /// `beat` : position en doubles croches.
    pub fn song_position(beat: i32) -> Self {
        let beat = beat.clamp(0, 16383);
        Self { bytes: [0xf2, (beat & 127) as u8, (beat >> 7) as u8], len: 3 }
    }

    pub fn bytes(&self) -> &[u8] {
        &self.bytes[..self.len as usize]
    }
    fn is_status(&self, status: u8) -> bool {
        self.bytes[0] & 0xf0 == status && self.bytes[0] < 0xf0
    }
    /// 1..16, ou 0 pour un message système.
    pub fn channel(&self) -> i32 {
        if self.bytes[0] >= 0xf0 { 0 } else { (self.bytes[0] & 15) as i32 + 1 }
    }
    pub fn is_note_on(&self) -> bool {
        self.is_status(0x90) && self.bytes[2] > 0
    }
    pub fn is_note_off(&self) -> bool {
        self.is_status(0x80) || (self.is_status(0x90) && self.bytes[2] == 0)
    }
    pub fn is_controller(&self) -> bool {
        self.is_status(0xb0)
    }
    pub fn is_pitch_wheel(&self) -> bool {
        self.is_status(0xe0)
    }
    pub fn is_channel_pressure(&self) -> bool {
        self.is_status(0xd0)
    }
    pub fn is_aftertouch(&self) -> bool {
        self.is_status(0xa0)
    }
    pub fn data1(&self) -> i32 {
        self.bytes[1] as i32
    }
    pub fn data2(&self) -> i32 {
        self.bytes[2] as i32
    }
    /// Valeur sur 14 bits (pitch bend, position dans le morceau).
    pub fn value14(&self) -> i32 {
        self.data1() | (self.data2() << 7)
    }
    pub fn is_clock(&self) -> bool {
        self.bytes[0] == 0xf8
    }
    pub fn is_start(&self) -> bool {
        self.bytes[0] == 0xfa
    }
    pub fn is_continue(&self) -> bool {
        self.bytes[0] == 0xfb
    }
    pub fn is_stop(&self) -> bool {
        self.bytes[0] == 0xfc
    }
    pub fn is_song_position(&self) -> bool {
        self.bytes[0] == 0xf2
    }
    pub fn is_realtime_transport(&self) -> bool {
        self.is_clock() || self.is_start() || self.is_continue() || self.is_stop() || self.is_song_position()
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct MidiEvent {
    /// Position dans le bloc, en échantillons.
    pub offset: i32,
    pub message: MidiMessage,
}

/// Événements d'un bloc, triés par position ; à égalité, dans l'ordre d'ajout.
#[derive(Clone, Debug, Default)]
pub struct MidiBuffer {
    events: Vec<MidiEvent>,
}

impl MidiBuffer {
    pub fn add(&mut self, message: MidiMessage, offset: i32) {
        let at = self.events.partition_point(|event| event.offset <= offset);
        self.events.insert(at, MidiEvent { offset, message });
    }
    pub fn clear(&mut self) {
        self.events.clear();
    }
    pub fn is_empty(&self) -> bool {
        self.events.is_empty()
    }
    pub fn len(&self) -> usize {
        self.events.len()
    }
    pub fn iter(&self) -> std::slice::Iter<'_, MidiEvent> {
        self.events.iter()
    }
}

impl<'a> IntoIterator for &'a MidiBuffer {
    type Item = &'a MidiEvent;
    type IntoIter = std::slice::Iter<'a, MidiEvent>;
    fn into_iter(self) -> Self::IntoIter {
        self.iter()
    }
}

/// Port dédié à l'entrée de NDLR, par exemple « Gestionnaire IAC NDLR Midi IN ».
pub fn is_ndlr_input(name: &str) -> bool {
    let name = name.to_lowercase();
    name.contains("ndlr") && name.trim_end().ends_with(" in")
}

/// Un bus IAC porte le même nom des deux côtés et renvoie ce qu'il reçoit : la
/// sortie de NDLR reviendrait dans son entrée.
pub fn loops_back(input: &str, output: Option<&str>) -> bool {
    input.contains("IAC") && output == Some(input)
}

/// Entrées à ouvrir au démarrage : le port NDLR IN s'il existe, sinon celles
/// enregistrées. Le bus IAC déjà utilisé comme sortie est toujours retiré.
pub fn startup_inputs(saved: &[String], available: &[String], output: Option<&str>) -> Vec<String> {
    if let Some(port) = available.iter().find(|name| is_ndlr_input(name) && !loops_back(name, output)) {
        return vec![port.clone()];
    }
    saved
        .iter()
        .filter(|name| available.contains(name) && !loops_back(name, output))
        .cloned()
        .collect()
}
