//! Rejoue des traces enregistrées avec le moteur C++ d'origine et exige les mêmes
//! événements MIDI. Voir `tests/reference/README.md`.
//!
//! `NDLR_TRACE=/chemin cargo test` compare une autre trace.

use ndlr_engine::bass::BassSettings;
use ndlr_engine::chords::{HarmonySettings, PadSettings};
use ndlr_engine::clock::{MidiClockTransport, OutputState};
use ndlr_engine::midi::{MidiBuffer, MidiMessage};
use ndlr_engine::motif::MotifSettings;
use ndlr_engine::perlin::{PatternQuery, PerlinNoise};
use ndlr_engine::{NdlrEngine, Transport, harmonic, sequencer, timing};

const RATE: f64 = 48000.0;

fn trace(name: &str) -> String {
    let path = std::env::var("NDLR_TRACE")
        .map(|folder| format!("{folder}/{name}"))
        .unwrap_or_else(|_| format!("{}/tests/reference/{name}", env!("CARGO_MANIFEST_DIR")));
    std::fs::read_to_string(&path).unwrap_or_else(|error| panic!("{path} : {error}"))
}

fn array<const N: usize>(values: &[i32], at: usize) -> [i32; N] {
    values[at..at + N].try_into().unwrap()
}

fn motif(v: &[i32]) -> MotifSettings {
    MotifSettings {
        enabled: v[0] != 0,
        division: v[1],
        length: v[2],
        variation: v[3],
        velocity: v[4],
        midi_channel: v[5],
        pattern: v[6],
        pattern_amplitude: v[7],
        pattern_type: v[8],
        position: v[9],
        rhythm_length: v[10],
        ratchet_velocity_mode: v[11],
        rhythm_mode: v[12],
        euclidean_pulses: v[13],
        rotation: v[14],
        custom_pattern: v[15] != 0,
        custom_pattern_source: v[16],
        humanize: v[17],
        accent: v[18],
        rhythm_state: array(v, 20),
        rhythm_velocity: array(v, 52),
        rhythm_ratchet: array(v, 84),
        pattern_steps: array(v, 116),
        pattern_gates: array(v, 132),
    }
}

fn sequencer(v: &[i32]) -> sequencer::Settings {
    sequencer::Settings {
        enabled: v[12] != 0,
        hold: v[13] != 0,
        grid_bars: v[14],
        steps: v[15],
        pulses: v[16],
        rotation: v[17],
        manual_step: v[18],
        use_harmonic_engine: v[19] != 0,
        seed: v[20],
        harmonic_loop: v[21],
        harmonic: harmonic::Settings {
            tension: v[22],
            chromaticism: v[23],
            complexity: v[24],
            predictability: v[25],
            voice_leading: v[26],
            adaptation: v[27],
            diversity: v[28],
            influence: v[29],
            phrase: v[30],
        },
        chords: array(v, 33),
    }
}

fn harmony(v: &[i32]) -> HarmonySettings {
    HarmonySettings {
        root: v[0],
        scale: v[1],
        degree: v[2],
        chord_type: v[3],
        trigger_counter: v[4],
        colour_mode: v[5],
        chromatic_type: v[6],
        play_eleventh: v[7] != 0,
        engine_chord: -1,
    }
}

fn bass(v: &[i32]) -> BassSettings {
    BassSettings {
        enabled: v[0] != 0,
        position: v[1],
        kind: v[2],
        source: v[3],
        division: v[4],
        pattern_length: v[5],
        velocity: v[6],
        midi_channel: v[7],
        pattern_state: array(v, 10),
        pattern_velocity: array(v, 26),
        pattern_gate: array(v, 42),
        pattern_extension: array(v, 58),
        pattern_modifier: array(v, 74),
    }
}

fn pad(v: &[i32]) -> PadSettings {
    PadSettings {
        enabled: v[0] != 0,
        voicing: v[1],
        inversion: v[2],
        register_octaves: v[3],
        velocity: v[4],
        midi_channel: v[5],
        strum: v[6] != 0,
        strum_division: v[7],
        group: v[8] != 0,
        voice_leading: v[9] != 0,
    }
}

fn event_text(midi: &MidiBuffer) -> Vec<String> {
    midi.iter()
        .map(|event| {
            let bytes: String = event.message.bytes().iter().map(|byte| format!("{byte:02x}")).collect();
            format!("e {} {bytes}", event.offset)
        })
        .collect()
}

fn ints(text: &str) -> Vec<i32> {
    text.split_whitespace().filter_map(|word| word.parse().ok()).collect()
}

#[test]
fn engine_matches_the_cpp_version() {
    let text = trace("engine.txt");
    let mut lines = text.lines().enumerate().peekable();
    let mut values = [0; 460];
    let mut engine = NdlrEngine::new(RATE);
    let mut external_ppq = 0.0;
    let mut scenario = "";
    let mut blocks = 0;
    let mut events = 0;
    while let Some((number, line)) = lines.next() {
        let (kind, rest) = line.split_at(1);
        let rest = rest.trim_start();
        let context = || format!("scénario {scenario}, ligne {} : {line}", number + 1);
        match kind {
            "n" => {
                scenario = rest;
                values = [0; 460];
                engine = NdlrEngine::new(RATE);
                external_ppq = 0.0;
            }
            "s" => {
                let v = ints(rest);
                values[v[0] as usize] = v[1];
            }
            "x" => external_ppq = ints(rest)[0] as f64 / 4.0,
            "r" => assert_eq!(engine.progression.rate_transition(1.0, 0.3, 0.01), rest == "1", "{}", context()),
            "k" => assert_eq!(engine.progression.memory.count(), ints(rest)[0] as usize, "{}", context()),
            "b" => {
                let v = ints(rest);
                let (samples, external) = (v[0], v[1] != 0);
                let (playing, tempo) = (values[8] != 0, values[9] as f64 / 10.0);
                let transport = if external {
                    Transport::External { playing, tempo, ppq: external_ppq }
                } else {
                    Transport::Internal { playing, tempo }
                };
                engine.progression.settings = sequencer(&values);
                engine.progression.input_degree = values[31];
                engine.progression.manual_changes = values[32];
                let mut midi = MidiBuffer::default();
                engine.process(
                    &mut midi,
                    samples,
                    transport,
                    &harmony(&values),
                    [&motif(&values[50..]), &motif(&values[200..])],
                    &bass(&values[350..]),
                    &pad(&values[440..]),
                );
                if external && playing {
                    external_ppq += samples as f64 * tempo / (60.0 * RATE);
                }
                let mut expected = Vec::new();
                while let Some((_, line)) = lines.next_if(|(_, line)| line.starts_with('e')) {
                    expected.push(line.to_string());
                }
                assert_eq!(event_text(&midi), expected, "{}", context());
                blocks += 1;
                events += expected.len();
            }
            "p" => {
                let p = &engine.progression;
                let mut state = vec![
                    p.step(),
                    p.sounding_step(),
                    p.engine_chord(),
                    p.loop_position(),
                    engine.motif(0).pattern_step(),
                    engine.bass().pattern_step(),
                ];
                state.extend(p.preview());
                assert_eq!(state, ints(rest), "{}", context());
            }
            "c" => {
                let (code, name) = rest.split_once(' ').unwrap();
                let mut settings = harmony(&values);
                settings.apply_step_chord(code.parse().unwrap());
                assert_eq!(settings.chord_name(), name, "{}", context());
            }
            _ => panic!("{}", context()),
        }
    }
    println!("{blocks} blocs, {events} événements");
    assert!(blocks > 1000 && events > 1000);
}

#[test]
fn midi_clock_matches_the_cpp_version() {
    let text = trace("clock.txt");
    let mut lines = text.lines().enumerate().peekable();
    let mut clock = MidiClockTransport::new(RATE);
    let mut input = MidiBuffer::default();
    while let Some((number, line)) = lines.next() {
        let fields: Vec<&str> = line.split_whitespace().skip(1).collect();
        match &line[..1] {
            "n" => clock = MidiClockTransport::new(RATE),
            "i" => {
                let bytes: Vec<u8> =
                    (0..fields[1].len()).step_by(2).map(|i| u8::from_str_radix(&fields[1][i..i + 2], 16).unwrap()).collect();
                input.add(MidiMessage::new(&bytes).unwrap(), fields[0].parse().unwrap());
            }
            "t" => {
                let state = clock.process_input(&input, 512, fields[0] == "1");
                input.clear();
                let flags = [state.detected, state.running, state.started_this_block, state.stopped_this_block];
                let expected: Vec<bool> = fields[1..5].iter().map(|field| *field == "1").collect();
                assert_eq!(flags.to_vec(), expected, "ligne {}", number + 1);
                assert_eq!(format!("{:.9} {:.9}", state.ppq, state.bpm), fields[5..].join(" "), "ligne {}", number + 1);
            }
            "o" => {
                let mut output = MidiBuffer::default();
                let state = OutputState {
                    enabled: fields[0] == "1",
                    playing: fields[1] == "1",
                    bpm: fields[2].parse().unwrap(),
                };
                clock.append_output(&mut output, 512, state);
                let mut expected = Vec::new();
                while let Some((_, line)) = lines.next_if(|(_, line)| line.starts_with('e')) {
                    expected.push(line.to_string());
                }
                assert_eq!(event_text(&output), expected, "ligne {}", number + 1);
            }
            _ => panic!("ligne {}", number + 1),
        }
    }
}

#[test]
fn noise_matches_the_cpp_version() {
    let mut noise = PerlinNoise::default();
    for line in trace("noise.txt").lines() {
        let fields: Vec<&str> = line.split_whitespace().skip(1).collect();
        if line.starts_with('p') {
            let v = ints(&line[1..]);
            noise.set_seed(v[0]);
            let query = PatternQuery {
                maximum: v[3],
                x: v[4] as f32,
                y: v[5] as f32,
                zoom: v[6] as f32,
                resolution: v[7] as f32,
                spacing: v[8] as f32,
                roughness: 1.0 + v[9] as f32 * 0.035,
                persistence: 0.2 + v[10] as f32 * 0.0055,
                brightness: v[11] as f32 / 100.0,
            };
            assert_eq!(noise.pattern_value(v[1], v[2] as usize, &query), v[12], "{line}");
        } else {
            let (cycle, lfo) = (fields[0].parse().unwrap(), fields[1].parse().unwrap());
            assert_eq!(timing::random_value(cycle, lfo), fields[3].parse::<f32>().unwrap(), "{line}");
            assert_eq!(timing::probability_gate(cycle, lfo, fields[2].parse().unwrap()), fields[4] == "1", "{line}");
        }
    }
}
