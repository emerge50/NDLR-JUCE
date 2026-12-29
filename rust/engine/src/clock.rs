//! Horloge MIDI (24 par noire) : suivi d'une horloge externe, émission de
//! l'horloge interne.

use crate::midi::{MidiBuffer, MidiMessage};

const CLOCKS_PER_QUARTER: f64 = 24.0;

/// État de l'horloge externe au début du bloc traité.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct ExternalState {
    pub detected: bool,
    pub running: bool,
    pub started_this_block: bool,
    pub stopped_this_block: bool,
    pub ppq: f64,
    pub bpm: f64,
}

/// Transport au début d'un bloc, pour l'horloge émise.
#[derive(Clone, Copy, Debug)]
pub struct OutputState {
    pub enabled: bool,
    pub playing: bool,
    pub bpm: f64,
}

#[derive(Clone, Debug)]
struct Input {
    running: bool,
    detected: bool,
    auto_start_armed: bool,
    waiting_for_first_clock: bool,
    bpm: f64,
    anchor_ppq: f64,
    anchor_sample: i64,
    previous_clock: Option<i64>,
    last_clock: Option<i64>,
}

impl Input {
    fn new(anchor_sample: i64) -> Self {
        Self {
            running: false,
            detected: false,
            auto_start_armed: true,
            waiting_for_first_clock: true,
            bpm: 120.0,
            anchor_ppq: 0.0,
            anchor_sample,
            previous_clock: None,
            last_clock: None,
        }
    }
    fn ppq_at(&self, sample: i64, sample_rate: f64) -> f64 {
        if !self.running || self.last_clock.is_none() {
            return self.anchor_ppq;
        }
        self.anchor_ppq + (sample - self.anchor_sample) as f64 * self.bpm / (60.0 * sample_rate)
    }
    fn timeout(&self, sample_rate: f64) -> i64 {
        let interval = match (self.previous_clock, self.last_clock) {
            (Some(previous), Some(last)) if last > previous => last - previous,
            _ => (sample_rate * 60.0 / (self.bpm * CLOCKS_PER_QUARTER)) as i64,
        };
        (sample_rate as i64).max(interval * 6)
    }
}

#[derive(Clone, Debug)]
pub struct MidiClockTransport {
    sample_rate: f64,
    cursor: i64,
    input_enabled: bool,
    input: Input,

    output_enabled: bool,
    output_playing: bool,
    output_ppq: f64,
    last_output_clock: i64,
}

impl MidiClockTransport {
    pub fn new(sample_rate: f64) -> Self {
        Self {
            sample_rate,
            cursor: 0,
            input_enabled: false,
            input: Input::new(0),
            output_enabled: false,
            output_playing: false,
            output_ppq: 0.0,
            last_output_clock: i64::MIN,
        }
    }

    pub fn process_input(&mut self, messages: &MidiBuffer, num_samples: i32, enabled: bool) -> ExternalState {
        let block_start = self.cursor;
        let block_end = block_start + num_samples.max(0) as i64;
        if enabled != self.input_enabled {
            self.input = Input::new(block_start);
            self.input_enabled = enabled;
        }
        self.cursor = block_end;
        if !enabled {
            return ExternalState { bpm: 120.0, ..Default::default() };
        }

        let rate = self.sample_rate;
        let input = &mut self.input;
        let mut state = ExternalState::default();
        let mut block_ppq = input.ppq_at(block_start, rate);
        let mut received_clock = false;

        for event in messages {
            let message = event.message;
            let offset = event.offset.clamp(0, (num_samples - 1).max(0));
            let sample = block_start + offset as i64;

            if message.is_song_position() {
                input.anchor_ppq = message.value14() as f64 / 4.0;
                input.anchor_sample = sample;
                block_ppq = input.anchor_ppq;
                input.waiting_for_first_clock = true;
            } else if message.is_start() {
                input.running = true;
                input.auto_start_armed = false;
                input.waiting_for_first_clock = true;
                input.anchor_ppq = 0.0;
                input.anchor_sample = sample;
                input.previous_clock = None;
                input.last_clock = None;
                block_ppq = 0.0;
                state.started_this_block = true;
            } else if message.is_continue() {
                state.started_this_block |= !input.running;
                input.running = true;
                input.auto_start_armed = false;
                input.waiting_for_first_clock = true;
                input.anchor_sample = sample;
                block_ppq = input.anchor_ppq;
            } else if message.is_stop() {
                state.stopped_this_block |= input.running;
                input.anchor_ppq = input.ppq_at(sample, rate);
                input.anchor_sample = sample;
                input.running = false;
                block_ppq = input.anchor_ppq;
            } else if message.is_clock() {
                received_clock = true;
                input.detected = true;
                if input.auto_start_armed {
                    input.running = true;
                    input.auto_start_armed = false;
                    input.waiting_for_first_clock = true;
                    input.anchor_ppq = 0.0;
                    state.started_this_block = true;
                }
                if let Some(last) = input.last_clock {
                    let interval = (sample - last) as f64;
                    if (5.0..=200.0).contains(&(1000.0 * interval / rate)) {
                        let measured = 60.0 * rate / (interval * CLOCKS_PER_QUARTER);
                        let bpm =
                            if input.previous_clock.is_none() { measured } else { input.bpm * 0.75 + measured * 0.25 };
                        input.bpm = bpm.clamp(10.0, 300.0);
                    }
                }
                if input.waiting_for_first_clock {
                    input.waiting_for_first_clock = false;
                } else {
                    input.anchor_ppq += 1.0 / CLOCKS_PER_QUARTER;
                }
                input.previous_clock = input.last_clock;
                input.last_clock = Some(sample);
                input.anchor_sample = sample;
                if input.running {
                    block_ppq = (input.anchor_ppq - offset as f64 * input.bpm / (60.0 * rate)).max(0.0);
                }
            }
        }

        // Plus d'horloge depuis longtemps : la source est coupée.
        if let Some(last) = input.last_clock.filter(|last| block_end - last > input.timeout(rate)) {
            if input.running && !received_clock {
                input.anchor_ppq = input.ppq_at(last + input.timeout(rate), rate);
                input.anchor_sample = block_end;
                input.running = false;
                state.stopped_this_block = true;
            }
            input.detected = false;
        }

        state.detected = input.detected;
        state.running = input.running;
        state.ppq = block_ppq;
        state.bpm = input.bpm;
        state
    }

    /// Ajoute l'horloge interne du bloc à `output`.
    pub fn append_output(&mut self, output: &mut MidiBuffer, num_samples: i32, state: OutputState) {
        if !state.enabled {
            if self.output_enabled && self.output_playing {
                output.add(MidiMessage::stop(), 0);
            }
            self.output_enabled = false;
            self.output_playing = false;
            self.last_output_clock = i64::MIN;
            return;
        }

        if !self.output_enabled {
            self.output_playing = false;
            self.last_output_clock = i64::MIN;
        }
        self.output_enabled = true;
        let started = state.playing && !self.output_playing;
        let stopped = !state.playing && self.output_playing;
        self.output_playing = state.playing;

        if stopped {
            output.add(MidiMessage::stop(), 0);
        }
        if started {
            // L'horloge émise compte depuis son propre départ.
            self.output_ppq = 0.0;
            self.last_output_clock = i64::MIN;
            output.add(MidiMessage::start(), 0);
        }
        if state.playing && num_samples > 0 {
            let samples_per_quarter = self.sample_rate * 60.0 / state.bpm.clamp(10.0, 300.0);
            let start_ppq = self.output_ppq;
            let end_ppq = start_ppq + num_samples as f64 / samples_per_quarter;
            // L'horloge juste avant la limite du bloc est réexaminée : sa position
            // idéale a pu être arrondie au-delà du bloc précédent.
            let first = (start_ppq * CLOCKS_PER_QUARTER).floor() as i64;
            let end = (end_ppq * CLOCKS_PER_QUARTER - 1.0e-9).ceil() as i64;
            for clock in first..end {
                if clock <= self.last_output_clock {
                    continue;
                }
                let ppq = clock as f64 / CLOCKS_PER_QUARTER;
                let offset = crate::util::round_f64((ppq - start_ppq) * samples_per_quarter);
                if (0..num_samples).contains(&offset) {
                    output.add(MidiMessage::clock(), offset);
                    self.last_output_clock = clock;
                }
            }
            self.output_ppq = end_ppq;
        }
    }
}
