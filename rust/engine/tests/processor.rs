//! Rejoue des traces enregistrées avec le processeur C++ d'origine : paramètres,
//! entrée MIDI, modulation et anciens projets. Voir `tests/reference/README.md`.

mod common;

use common::{event_text, ints, message, trace};
use ndlr_engine::midi::{MidiBuffer, MidiMessage};
use ndlr_engine::params::Params;
use ndlr_engine::processor::Processor;
use ndlr_engine::sequencer::{EMPTY_STEP, MAX_STEPS, PAGE_STEPS};
use ndlr_engine::state::{self, Tree};

/// Blocs, par numéro de ligne, où la version Rust s'écarte volontairement de la version
/// C++ : la longueur de la Bass change pendant une note, l'horloge externe recule d'une
/// fraction de top, ou l'accord du Pad change pendant un strum. Voir `tests/reference/README.md`.
const DIFFERENT_BLOCKS: &[usize] = &[1644, 6564, 6791, 6800, 6807, 10969, 11021, 11088, 22533, 25558, 30813];

/// La version JUCE n'a que 16 pas ; les suivants sont vides.
fn first_steps(codes: &[i32]) -> [i32; MAX_STEPS] {
    assert_eq!(codes.len(), 16);
    std::array::from_fn(|step| codes.get(step).copied().unwrap_or(EMPTY_STEP))
}

#[test]
fn processor_matches_the_cpp_version() {
    let text = trace("processor.txt");
    let mut lines = text.lines().enumerate().peekable();
    let mut processor = Processor::new(common::RATE);
    let mut input = MidiBuffer::default();
    let mut output = MidiBuffer::default();
    let mut scenario = "";
    let (mut blocks, mut events) = (0, 0);
    while let Some((number, line)) = lines.next() {
        let (kind, rest) = line.split_at(1);
        let rest = rest.trim_start();
        let fields: Vec<&str> = rest.split_whitespace().collect();
        let context = || format!("scénario {scenario}, ligne {} : {line}", number + 1);
        match kind {
            "n" => {
                scenario = rest;
                processor = Processor::new(common::RATE);
            }
            "s" => {
                let value: f32 = fields[1].parse().unwrap();
                processor.set(fields[0], value);
                assert_eq!(processor.params.get(fields[0]), value, "{}", context());
            }
            "w" => processor.save_rhythm(ints(rest)[0] as usize, ints(rest)[1]),
            "a" => processor.request_panic(),
            "h" => processor.set_harmony_steps(first_steps(&ints(rest))),
            "g" => processor.set_degree(ints(rest)[0], ints(rest)[1]),
            "r" => assert_eq!(processor.rate_harmonic_transition(fields[0] == "1"), fields[1] == "1", "{}", context()),
            "i" => input.add(message(fields[1]), fields[0].parse().unwrap()),
            "b" => {
                processor.process_block(&input, &mut output, ints(rest)[0]);
                input.clear();
                let mut expected = Vec::new();
                while let Some((_, line)) = lines.next_if(|(_, line)| line.starts_with('e')) {
                    expected.push(line.to_string());
                }
                let same = event_text(&output) == expected;
                assert_eq!(same, !DIFFERENT_BLOCKS.contains(&(number + 1)), "{}", context());
                blocks += 1;
                events += expected.len();
            }
            "d" => {
                let shown: Vec<String> = (1..ndlr_engine::processor::destination::MIDI_CC)
                    .filter_map(|destination| Some(format!("{destination}:{}", processor.modulated(destination)?)))
                    .collect();
                assert_eq!(shown.join(" "), rest, "{}", context());
            }
            "l" => {
                let lfo: usize = fields[0].parse().unwrap();
                let preview = processor.lfo_preview();
                let level = preview.level(lfo, fields[1].parse().unwrap(), fields[2] == "1");
                for (value, expected) in [(level, fields[3]), (preview.states[lfo].level, fields[4])] {
                    let expected: f32 = expected.parse().unwrap();
                    assert!((value - expected).abs() < 1.0e-4, "{value} au lieu de {expected}, {}", context());
                }
            }
            _ => panic!("{}", context()),
        }
    }
    println!("{blocks} blocs, {events} événements");
    assert!(blocks > 1000 && events > 1000);
}

#[test]
fn old_projects_open_like_in_the_cpp_version() {
    let text = trace("projects.txt");
    let mut project = "";
    let mut expected = Params::default();
    let mut processor = Processor::new(common::RATE);
    let mut memories = Vec::new();
    let mut count = 0;
    for line in text.lines() {
        let (kind, rest) = line.split_at(1);
        let rest = rest.trim_start();
        match kind {
            "n" => project = rest,
            "x" => {
                expected = Params::default();
                memories.clear();
                processor = Processor::new(common::RATE);
                processor.load_state(Tree::from_xml(rest).unwrap());
            }
            "v" => {
                let (id, value) = rest.split_once(' ').unwrap();
                expected.set(id, value.parse().unwrap());
            }
            "m" => {
                let v = ints(rest);
                let memory = processor.rhythm_memory(v[0]).unwrap_or_else(|| panic!("projet {project} : {line}"));
                assert_eq!((memory.length, memory.state[2]), (v[1], v[2]), "projet {project} : {line}");
                memories.push(v[0]);
            }
            "u" => {
                let (name, values) = rest.split_once(' ').unwrap();
                let saved = processor.save_state();
                let memory = saved.child("DronePatternMemories").unwrap().child(name).unwrap();
                let mut found = vec![memory.int("source", 1)];
                for step in 1..=16 {
                    found
                        .extend(["state", "extension", "modifier"].map(|name| memory.int(&format!("{name}{step}"), 0)));
                }
                assert_eq!(found, ints(values), "projet {project} : {name}");
            }
            _ => {
                for ((id, value), (_, expected)) in processor.params.iter().zip(expected.iter()) {
                    // Le générateur omet les valeurs égales à la valeur initiale à 10⁻⁶ près.
                    assert!((value - expected).abs() < 1.0e-5, "projet {project} : {id} = {value} et non {expected}");
                }
                let used: Vec<i32> = (1..=40).filter(|&slot| processor.rhythm_memory(slot).is_some()).collect();
                assert_eq!(used, memories, "projet {project}");
                count += 1;
            }
        }
    }
    println!("{count} projets");
    assert!(count > 0);
}

/// Un projet enregistré se relit à l'identique, dans les deux formats.
#[test]
fn projects_survive_a_round_trip() {
    let data = std::fs::read(format!("{}/../../ndlr-state", env!("CARGO_MANIFEST_DIR"))).unwrap();
    let mut processor = Processor::new(common::RATE);
    processor.load_state(state::parse(&data).expect("ndlr-state est lisible"));
    assert_eq!(processor.params.get("transport.tempo"), 60.0);

    processor.set("transport.tempo", 98.6);
    processor.set_harmony_steps(std::array::from_fn(|step| if step == 3 { 2048 } else { -1 }));
    processor.save_rhythm(1, 12);
    processor.save_bass_pattern(4);
    assert!(processor.teach_harmonic_progression("I IV V I", 0));
    let saved = processor.save_state();
    assert!(saved.child("UILayout").is_some());

    for data in [state::to_binary(&saved), saved.to_xml().into_bytes()] {
        let mut copy = Processor::new(common::RATE);
        copy.load_state(state::parse(&data).unwrap());
        assert_eq!(copy.save_state(), saved);
        assert_eq!(copy.harmony_steps(), processor.harmony_steps());
        assert_eq!(copy.engine.progression.memory.count(), processor.engine.progression.memory.count());
        assert!(copy.rhythm_memory(12).is_some() && copy.is_bass_slot_used(4));
    }
}

#[test]
fn invalid_projects_are_refused() {
    for data in [&b""[..], b"VC2!", b"VC2!\xff\xff\xff\xffx", b"<Autre/>", b"<NDLRState>", &[0xff; 40]] {
        assert!(state::parse(data).is_none());
    }
}

#[test]
fn editing_a_pattern_keeps_the_original_until_it_is_saved() {
    use ndlr_engine::memories::{is_editing_pattern, read_pattern};
    let mut processor = Processor::new(common::RATE);
    let factory = read_pattern(&processor.params, 0, 0, false);
    processor.edit_pattern_step(0, 2, 17);
    assert!(is_editing_pattern(&processor.params, 0, 0));
    assert_eq!(read_pattern(&processor.params, 0, 0, true).steps[2], 17);
    assert_eq!(read_pattern(&processor.params, 0, 0, false), factory);

    processor.save_pattern(0, 25);
    assert_eq!(processor.params.int("motif1.pattern"), 25);
    assert!(!is_editing_pattern(&processor.params, 0, 25));
    assert_eq!(read_pattern(&processor.params, 1, 25, false).steps[2], 17);

    processor.edit_pattern_gate(0, 5, 20);
    assert_eq!(read_pattern(&processor.params, 0, 25, false).gates[5], 102);
    assert_eq!(read_pattern(&processor.params, 0, 25, true).gates[5], 20);
}

#[test]
fn slots_load_what_was_saved() {
    let mut processor = Processor::new(common::RATE);
    processor.set("motif1.rhythmState3", 0);
    assert!(processor.is_rhythm_edited(0));
    processor.save_rhythm(0, 7);
    assert!(!processor.is_rhythm_edited(0));
    processor.load_rhythm(0, 8);
    assert_eq!(processor.params.int("motif1.rhythmState3"), 1);
    processor.load_rhythm(1, 7);
    assert_eq!(processor.params.int("motif2.rhythmState3"), 0);

    processor.set("drone.patternState5", 1);
    assert!(processor.is_bass_pattern_edited());
    processor.save_bass_pattern(2);
    processor.load_bass_pattern(1);
    assert_eq!(processor.params.int("drone.patternState5"), 0);
    processor.load_bass_pattern(2);
    assert_eq!(processor.params.int("drone.patternState5"), 1);
    assert!(!processor.is_bass_pattern_edited());
}

/// Le rythme euclidien affiché reste le même en passant au rythme libre.
#[test]
fn leaving_the_euclidean_mode_keeps_the_visible_steps() {
    use ndlr_engine::memories::rhythm_base_step;
    let mut processor = Processor::new(common::RATE);
    processor.set("motif1.rhythmMode", 1);
    processor.set("motif1.rhythmLength", 11);
    processor.set("motif1.euclideanPulses", 4);
    processor.set("motif1.rotation", 3);
    let rotation = rhythm_base_step(&processor.params, 0, 0);
    let shown = ndlr_engine::rhythm::euclidean(11, 4, rotation);
    processor.set_rhythm_mode(0, 0);
    for step in 0..11 {
        let base = rhythm_base_step(&processor.params, 0, step);
        assert_eq!(processor.params.int(&format!("motif1.rhythmState{}", base + 1)), shown[step as usize]);
    }
}

/// LENGTH va jusqu'à 64 pas ; un projet ou un emplacement de 16 pas garde les siens.
#[test]
fn a_bass_pattern_can_have_64_steps() {
    let mut processor = Processor::new(common::RATE);
    processor.set("drone.patternLength", 64);
    processor.set("drone.patternState64", 1);
    processor.set("drone.patternExtension17", 40);
    processor.save_bass_pattern(3);
    processor.load_bass_pattern(1);
    assert_eq!(processor.params.int("drone.patternLength"), 16);
    assert_eq!(processor.params.int("drone.patternState64"), 0);
    processor.load_bass_pattern(3);
    assert_eq!(processor.params.int("drone.patternLength"), 64);
    assert_eq!(processor.params.int("drone.patternState64"), 1);
    assert_eq!(processor.params.int("drone.patternExtension17"), 40);

    // Emplacement enregistré par une version limitée à 16 pas.
    let mut saved = processor.save_state();
    let memory = saved.child_mut("DronePatternMemories").unwrap().child_mut("User3").unwrap();
    memory.attributes.retain(|(name, _)| {
        name.trim_start_matches(|c: char| c.is_alphabetic()).parse::<i32>().map_or(true, |step| step <= 16)
    });
    memory.set("patternLength", 16);
    processor.load_state(saved);
    processor.load_bass_pattern(3);
    assert_eq!(processor.params.int("drone.patternLength"), 16);
    assert_eq!(processor.params.int("drone.patternState64"), 0);
}

/// Degré seul, en Diatonic : 128 + degré.
fn chord_steps(chords: &[(usize, i32)]) -> [i32; MAX_STEPS] {
    let mut steps = [EMPTY_STEP; MAX_STEPS];
    for &(step, degree) in chords {
        steps[step - 1] = 128 + degree;
    }
    steps
}

/// Les 64 pas sont joués dans l'ordre, puis la séquence reprend au début.
#[test]
fn every_step_of_a_long_chord_sequence_plays() {
    for length in [16, 17, 64] {
        let mut processor = Processor::new(common::RATE);
        processor.set("harmonySeq.on", 1);
        processor.set("harmonySeq.steps", length);
        processor.set_harmony_steps(std::array::from_fn(|step| 128 + step as i32 % 7));
        processor.set("transport.play", 1);
        let (input, mut output) = (MidiBuffer::default(), MidiBuffer::default());
        // Un bloc = une mesure = un pas : 48 kHz, 120 BPM.
        for bar in 0..2 * length {
            processor.process_block(&input, &mut output, 96000);
            let step = bar % length;
            assert_eq!(processor.engine.progression.step(), step, "{length} pas, mesure {bar}");
            assert_eq!(processor.params.int("harmony.degree") - 1, step % 7, "{length} pas, mesure {bar}");
        }
    }
}

/// STEPS est commun aux deux modes : au-delà de 16, Harmonic Engine 2 joue 16 pas.
#[test]
fn harmonic_engine_stays_on_16_steps() {
    let play = |steps: i32| {
        let mut processor = Processor::new(common::RATE);
        processor.set("harmonySeq.on", 1);
        processor.set("harmonySeq.algorithm", 1);
        processor.set("harmonySeq.steps", steps);
        processor.set("harmonySeq.pulses", 5);
        processor.set("transport.play", 1);
        let (input, mut output) = (MidiBuffer::default(), MidiBuffer::default());
        let mut played = Vec::new();
        for _ in 0..40 {
            processor.process_block(&input, &mut output, 96000);
            played.push((processor.engine.progression.step(), processor.engine.progression.engine_chord()));
        }
        played
    };
    assert_eq!(play(64), play(16));
}

#[test]
fn chord_sequence_slots_load_what_was_saved() {
    let mut processor = Processor::new(common::RATE);
    assert!(!processor.is_chord_sequence_edited());
    let chords = chord_steps(&[(1, 0), (16, 3), (17, 4), (64, 6)]);
    processor.set("harmonySeq.steps", 64);
    processor.set("harmonySeq.bars", 2);
    processor.set_harmony_steps(chords);
    assert!(processor.is_chord_sequence_edited());
    processor.save_chord_sequence(5);
    assert!(processor.is_chord_slot_used(5) && !processor.is_chord_slot_used(1));
    assert!(!processor.is_chord_sequence_edited());

    // Un emplacement vide redonne quatre pas vides.
    processor.load_chord_sequence(1);
    assert_eq!(processor.params.int("harmonySeq.steps"), 4);
    assert_eq!(processor.harmony_steps(), [EMPTY_STEP; MAX_STEPS]);
    assert!(!processor.is_chord_sequence_edited());

    // Les emplacements font partie du projet enregistré.
    let saved = state::parse(&state::to_binary(&processor.save_state())).unwrap();
    let mut copy = Processor::new(common::RATE);
    copy.load_state(saved);
    copy.load_chord_sequence(5);
    assert_eq!(copy.params.int("harmonySeq.slot"), 5);
    assert_eq!(copy.params.int("harmonySeq.steps"), 64);
    assert_eq!(copy.params.int("harmonySeq.bars"), 2);
    assert_eq!(copy.harmony_steps(), chords);
}

/// La version JUCE refuse une suite qui n'a pas exactement 16 accords.
#[test]
fn the_first_16_chords_stay_readable_by_the_cpp_version() {
    let mut processor = Processor::new(common::RATE);
    let chords = chord_steps(&[(2, 1), (16, 3), (40, 5)]);
    processor.set_harmony_steps(chords);
    let saved = processor.save_state();
    let codes = ints(saved.get("harmonyStepChords").unwrap());
    assert_eq!(codes, chords[..PAGE_STEPS]);

    let mut copy = Processor::new(common::RATE);
    copy.load_state(saved.clone());
    assert_eq!(copy.harmony_steps(), chords);

    // Projet de 16 pas.
    let mut old = saved;
    old.remove("harmonyStepChordsNext");
    copy.load_state(old);
    assert_eq!(copy.harmony_steps(), chord_steps(&[(2, 1), (16, 3)]));
}

/// Pas de doubles croches sur lesquels la Bass attaque, pendant deux tours.
fn bass_attacks(length: i32) -> Vec<i32> {
    let mut processor = Processor::new(common::RATE);
    processor.set("motif1.on", 0);
    processor.set("drone.on", 1);
    processor.set("drone.type", 0);
    processor.set("drone.division", 13);
    processor.set("drone.patternLength", length);
    for step in [1, 17, 41, 64] {
        processor.set(&format!("drone.patternState{step}"), 1);
        processor.set(&format!("drone.patternExtension{step}"), 0);
    }
    processor.set("transport.play", 1);
    let (input, mut output) = (MidiBuffer::default(), MidiBuffer::default());
    // Un bloc = un pas : 48 kHz, 120 BPM.
    (0..2 * length)
        .filter(|step| {
            processor.process_block(&input, &mut output, 6000);
            assert_eq!(processor.engine.bass().pattern_step(), step % length);
            output.iter().any(|event| event.message.is_note_on())
        })
        .collect()
}

#[test]
fn every_step_of_a_long_bass_pattern_plays() {
    assert_eq!(bass_attacks(16), [0, 16]);
    assert_eq!(bass_attacks(32), [0, 16, 32, 48]);
    assert_eq!(bass_attacks(48), [0, 16, 40, 48, 64, 88]);
    assert_eq!(bass_attacks(64), [0, 16, 40, 63, 64, 80, 104, 127]);
}

/// Un projet de 16 pas dont la longueur est modulée ne change pas de son.
#[test]
fn modulation_stays_on_the_chosen_bass_bars() {
    use ndlr_engine::processor::destination::BASS_LENGTH;
    for (length, longest) in [(5, 16), (16, 16), (17, 32), (64, 64)] {
        let mut processor = Processor::new(common::RATE);
        processor.set("drone.patternLength", length);
        processor.set("mod.slot1.on", 1);
        processor.set("mod.slot1.source", 6);
        processor.set("mod.slot1.destination", BASS_LENGTH);
        processor.set("mod.slot1.amount", 100);
        let mut input = MidiBuffer::default();
        input.add(MidiMessage::controller(1, 1, 127), 0);
        processor.process_block(&input, &mut MidiBuffer::default(), 64);
        assert_eq!(processor.modulated(BASS_LENGTH), Some(longest), "LENGTH {length}");
    }
}

/// Attaques d'un module calé sur une horloge MIDI externe irrégulière, en doubles
/// croches. L'horloge a jusqu'à `jitter` échantillons de retard, à 120 BPM.
fn attacks_on_a_jittery_clock(settings: &[(&str, i32)], jitter: i32) -> Vec<i32> {
    let mut processor = Processor::new(common::RATE);
    for module in ["motif1.on", "motif2.on", "pad.on", "drone.on"] {
        processor.set(module, 0);
    }
    processor.set("transport.clockSource", 1);
    for &(name, value) in settings {
        processor.set(name, value);
    }
    let mut random = 1u32;
    let mut next = |limit: i32| {
        random ^= random << 13;
        random ^= random >> 17;
        random ^= random << 5;
        (random % (limit + 1) as u32) as i32
    };
    let clocks: Vec<i32> = (0..6 * 64).map(|clock| clock * 1000 + next(jitter)).collect();
    let (mut input, mut output) = (MidiBuffer::default(), MidiBuffer::default());
    let mut attacks = Vec::new();
    // Blocs d'une milliseconde, comme dans l'application.
    for start in (0..64 * 6000 - 3000).step_by(48) {
        input.clear();
        for clock in clocks.iter().filter(|clock| (start..start + 48).contains(*clock)) {
            input.add(MidiMessage::clock(), clock - start);
        }
        processor.process_block(&input, &mut output, 48);
        for event in output.iter().filter(|event| event.message.is_note_on()) {
            attacks.push((start + event.offset + 3000) / 6000);
        }
    }
    attacks
}

/// Un léger recul de l'horloge ne rejoue ni la note longue ni le pas suivant.
#[test]
fn a_jittery_clock_plays_each_note_once() {
    let bass = [("drone.on", 1), ("drone.type", 0), ("drone.division", 13), ("drone.patternExtension1", 2)];
    let motif = [("motif1.on", 1), ("motif1.division", 13), ("motif1.rhythmLength", 4)];
    for jitter in [0, 20, 50, 150] {
        assert_eq!(attacks_on_a_jittery_clock(&bass, jitter), [0, 16, 32, 48], "Bass, {jitter} échantillons");
        let every_step: Vec<i32> = (0..64).collect();
        assert_eq!(attacks_on_a_jittery_clock(&motif, jitter), every_step, "Motif, {jitter} échantillons");
    }
}

/// Moduler la longueur de la Bass ne rejoue pas la note en cours.
#[test]
fn modulating_the_bass_length_plays_a_held_note_once() {
    use ndlr_engine::processor::destination::BASS_LENGTH;
    for length in [16, 32, 48, 64] {
        let mut processor = Processor::new(common::RATE);
        let settings = [("motif1.on", 0), ("drone.on", 1), ("drone.type", 0), ("drone.patternExtension1", 6)];
        let modulation = [("source", 1), ("destination", BASS_LENGTH), ("amount", 100), ("low", 50), ("on", 1)];
        for (name, value) in settings {
            processor.set(name, value);
        }
        for (name, value) in modulation {
            processor.set(&format!("mod.slot1.{name}"), value);
        }
        processor.set("drone.patternLength", length);
        processor.set("transport.play", 1);
        let (input, mut output) = (MidiBuffer::default(), MidiBuffer::default());
        // Sept noires à 120 BPM : la durée de la note.
        let attacks: usize = (0..7 * 500)
            .map(|_| {
                processor.process_block(&input, &mut output, 48);
                output.iter().filter(|event| event.message.is_note_on()).count()
            })
            .sum();
        assert_eq!(attacks, 1, "LENGTH {length}");
    }
}

/// Pad seul, en lecture, sur l'accord de do majeur (C E G).
fn pad_playing(settings: &[(&str, i32)]) -> Processor {
    let mut processor = Processor::new(common::RATE);
    for (name, value) in [("motif1.on", 0), ("pad.on", 1), ("transport.play", 1)] {
        processor.set(name, value);
    }
    for &(name, value) in settings {
        processor.set(name, value);
    }
    processor
}

/// Notes jouées (+) et arrêtées (-) pendant des blocs d'une milliseconde, dans l'ordre.
fn played(processor: &mut Processor, input: &MidiBuffer, milliseconds: i32) -> Vec<String> {
    let (silence, mut output) = (MidiBuffer::default(), MidiBuffer::default());
    let mut notes = Vec::new();
    for block in 0..milliseconds {
        processor.process_block(if block == 0 { input } else { &silence }, &mut output, 48);
        for message in output.iter().map(|event| event.message) {
            if message.is_note_on() || message.is_note_off() {
                notes.push(format!("{}{}", if message.is_note_on() { '+' } else { '-' }, message.data1()));
            }
        }
    }
    notes
}

/// Accord de do majeur, puis de la mineur au 2e renversement : le mi est commun.
#[test]
fn legato_holds_the_notes_shared_by_two_chords() {
    let none = MidiBuffer::default();
    let change = |legato: i32| {
        let mut processor = pad_playing(&[("pad.legato", legato), ("pad.voiceLeading", 1)]);
        let first = played(&mut processor, &none, 10);
        processor.set_degree(5, -1);
        (first, played(&mut processor, &none, 10))
    };
    let (first, second) = change(0);
    assert_eq!(first, ["+48", "+52", "+55"]);
    assert_eq!(second, ["-48", "-52", "-55", "+52", "+57", "+60"]);
    let (first, second) = change(1);
    assert_eq!(first, ["+48", "+52", "+55"]);
    assert_eq!(second, ["+57", "+60", "-48", "-55"]);
}

/// Rejouer le même accord, changer la vélocité ou activer LEGATO ne relance rien ;
/// changer de canal déplace tout l'accord, et STOP arrête toutes les notes.
#[test]
fn legato_replays_only_what_changes() {
    let none = MidiBuffer::default();
    let mut processor = pad_playing(&[]);
    played(&mut processor, &none, 10);
    processor.set("pad.legato", 1);
    assert!(played(&mut processor, &none, 10).is_empty());
    let mut same_degree = MidiBuffer::default();
    same_degree.add(MidiMessage::note_on(15, 60, 100), 0);
    assert!(played(&mut processor, &same_degree, 10).is_empty());
    processor.set("pad.velocity", 40);
    assert!(played(&mut processor, &none, 10).is_empty());
    processor.set("pad.channel", 5);
    assert_eq!(played(&mut processor, &none, 10), ["-48", "-52", "-55", "+48", "+52", "+55"]);
    processor.set("pad.legato", 0);
    assert!(played(&mut processor, &none, 10).is_empty());
    processor.set("transport.play", 0);
    assert_eq!(played(&mut processor, &none, 10), ["-48", "-52", "-55"]);
}

/// Avec STRUM, les notes communes restent tenues et les nouvelles sont égrenées, y
/// compris quand l'accord change avant la fin du strum précédent.
#[test]
fn legato_strums_the_new_notes() {
    let none = MidiBuffer::default();
    // Une double croche à 120 BPM : 125 ms entre deux notes.
    let mut processor = pad_playing(&[("pad.legato", 1), ("pad.strum", 1), ("pad.strumDivision", 13)]);
    assert_eq!(played(&mut processor, &none, 300), ["+48", "+52", "+55"]);
    processor.set_degree(4, -1);
    assert_eq!(played(&mut processor, &none, 100), ["+59", "-48", "-52"]);
    assert_eq!(played(&mut processor, &none, 300), ["+62"]);
    processor.set_degree(0, -1);
    assert_eq!(played(&mut processor, &none, 10), ["+48", "-59", "-62"]);
    processor.set_degree(4, -1);
    assert_eq!(played(&mut processor, &none, 300), ["+59", "-48", "+62"]);
}

/// Changer d'accord juste avant une note du strum ne laisse aucune note tenue.
#[test]
fn a_chord_change_during_a_strum_leaves_no_stuck_note() {
    for legato in [0, 1] {
        for delay in 1..130 {
            let none = MidiBuffer::default();
            let settings = [("pad.legato", legato), ("pad.strum", 1), ("pad.strumDivision", 13)];
            let mut processor = pad_playing(&settings);
            let mut notes = Vec::new();
            let mut output = MidiBuffer::default();
            let mut run = |processor: &mut Processor, samples: i32| {
                processor.process_block(&none, &mut output, samples);
                notes.extend(output.iter().map(|event| event.message));
            };
            (0..delay).for_each(|_| run(&mut processor, 50));
            processor.set_degree(1, -1);
            run(&mut processor, 6100);
            processor.set("transport.play", 0);
            run(&mut processor, 50);
            let held = |note| {
                notes
                    .iter()
                    .filter(|m| m.data1() == note)
                    .fold(false, |held, m| m.is_note_on() || held && !m.is_note_off())
            };
            assert!(!(0..128).any(held), "LEGATO {legato}, accord changé après {delay} blocs");
        }
    }
}

/// Un pas saisi au clavier fait jouer au Pad ses notes exactes, sans voicing.
#[test]
fn a_step_entered_on_the_keyboard_plays_its_notes() {
    use ndlr_engine::chords::HarmonySettings;
    use ndlr_engine::sequencer::note_set;
    let notes = [45, 60, 64, 79];
    let code = HarmonySettings::default().closest_chord(note_set(&notes)).encode();
    let mut set = [0; MAX_STEPS];
    set[0] = note_set(&notes);
    set[1] = note_set(&[61]);
    for (register, shift) in [(2, 0), (3, 12)] {
        let mut processor = Processor::new(common::RATE);
        for (id, value) in [
            ("motif1.on", 0),
            ("motif2.on", 0),
            ("drone.on", 0),
            ("pad.on", 1),
            ("pad.voicing", 3),
            ("pad.inversionMode", 1),
            ("pad.voiceLeading", 1),
            ("pad.register", register),
            ("harmonySeq.on", 1),
            ("transport.play", 1),
        ] {
            processor.set(id, value);
        }
        processor.set_harmony_chords(chord_steps(&[(1, code - 128)]), set);
        // Un pas vide n'a pas de notes.
        assert_eq!(processor.harmony_notes()[1], 0);
        let mut output = MidiBuffer::default();
        processor.process_block(&MidiBuffer::default(), &mut output, 64);
        let mut played: Vec<i32> =
            output.iter().filter(|e| e.message.is_note_on()).map(|e| e.message.data1()).collect();
        played.sort_unstable();
        assert_eq!(played, notes.map(|note| note + shift));
    }
}

#[test]
fn notes_entered_on_the_keyboard_are_saved() {
    use ndlr_engine::sequencer::note_set;
    let mut processor = Processor::new(common::RATE);
    let chords = chord_steps(&[(1, 0), (41, 2), (42, 3)]);
    let mut notes = [0; MAX_STEPS];
    notes[0] = note_set(&[0, 48, 127]);
    notes[40] = note_set(&[50, 53]);
    processor.set_harmony_chords(chords, notes);
    processor.save_chord_sequence(3);
    assert!(!processor.is_chord_sequence_edited());

    let saved = state::parse(&state::to_binary(&processor.save_state())).unwrap();
    let mut copy = Processor::new(common::RATE);
    copy.load_state(saved.clone());
    assert_eq!((copy.harmony_steps(), copy.harmony_notes()), (chords, notes));
    copy.set_harmony_steps(chords);
    assert!(copy.is_chord_sequence_edited() && copy.save_state().get("harmonyStepNotes").is_none());
    copy.load_chord_sequence(3);
    assert_eq!(copy.harmony_notes(), notes);

    // Pas 1 changé par la version JUCE, qui ne connaît pas ces notes.
    let mut changed = saved;
    let codes = changed.get("harmonyStepChords").unwrap().replacen("128", "129", 1);
    changed.set("harmonyStepChords", codes);
    copy.load_state(changed);
    notes[0] = 0;
    assert_eq!(copy.harmony_notes(), notes);
}

#[test]
fn notes_entered_on_the_keyboard_are_named() {
    use ndlr_engine::chords::HarmonySettings;
    use ndlr_engine::sequencer::{PanelChord, note_set};
    let panel = HarmonySettings::default();
    for (notes, name, degree) in [
        (&[48, 52, 55][..], "C", 0),
        (&[52, 55, 60], "C/E", 0),
        (&[45, 48, 52, 55], "Am7", 5),
        (&[48, 52, 55, 57], "C6", 0),
        (&[43, 53, 59], "G7", 4),
        (&[50, 53, 57, 60, 64], "Dm9", 1),
        (&[48], "C", 0),
        (&[48, 52], "C + E", 0),
        (&[48, 49, 50], "C Db D", 0),
    ] {
        let chord = panel.closest_chord(note_set(notes));
        assert!(PanelChord::decode(chord.encode()).is_some());
        let mut harmony = panel;
        harmony.apply_step(chord.encode(), note_set(notes));
        assert_eq!(harmony.chord_name(), name, "{notes:?}");
        assert_eq!(chord.degree, degree, "{notes:?}");
    }
}

/// Notes du Pad jouées (+) et arrêtées (-) avec leur instant, en doubles croches, et la
/// vélocité des attaques. Blocs d'une milliseconde à 125 BPM : 120 par double croche.
fn timed(processor: &mut Processor, sixteenths: i32) -> Vec<(f64, String)> {
    let mut output = MidiBuffer::default();
    let mut notes = Vec::new();
    for block in 0..sixteenths * 120 {
        processor.process_block(&MidiBuffer::default(), &mut output, 48);
        for event in output.iter() {
            let (message, at) = (event.message, block as f64 * 48.0 + event.offset as f64);
            let at = (at / 5760.0 * 100.0).round() / 100.0;
            if message.is_note_on() {
                notes.push((at, format!("+{} {}", message.data1(), message.data2())));
            } else if message.is_note_off() {
                notes.push((at, format!("-{}", message.data1())));
            }
        }
    }
    notes
}

fn at(events: &[(f64, &str)]) -> Vec<(f64, String)> {
    events.iter().map(|&(at, event)| (at, event.to_string())).collect()
}

const BASS_CHORD: i32 = 3;
const BROKEN: i32 = 4;
const SYNCOPATED: i32 = 6;

fn styled(style: i32, settings: &[(&str, i32)]) -> Processor {
    let mut processor = pad_playing(&[("transport.tempo", 125), ("pad.style", style)]);
    for &(name, value) in settings {
        processor.set(name, value);
    }
    processor
}

/// Basse, puis reste de l'accord, aux bons temps et avec les accents du style.
#[test]
fn a_pad_style_plays_the_chord_in_rhythm() {
    let expected = at(&[
        (0.0, "+48 100"),
        (3.75, "-48"),
        (4.0, "+52 79"),
        (4.0, "+55 79"),
        (6.5, "-52"),
        (6.5, "-55"),
        (8.0, "+48 94"),
        (11.75, "-48"),
        (12.0, "+52 85"),
        (12.0, "+55 85"),
        (14.5, "-52"),
        (14.5, "-55"),
        (16.0, "+48 100"),
    ]);
    assert_eq!(timed(&mut styled(BASS_CHORD, &[]), 17), expected);
    // SPEED double ou divise le tempo.
    let fast = timed(&mut styled(BASS_CHORD, &[("pad.speed", 2)]), 3);
    assert_eq!(fast, at(&[(0.0, "+48 100"), (1.88, "-48"), (2.0, "+52 79"), (2.0, "+55 79")]));
    let slow = timed(&mut styled(BASS_CHORD, &[("pad.speed", 0)]), 9);
    assert_eq!(slow, at(&[(0.0, "+48 100"), (7.5, "-48"), (8.0, "+52 79"), (8.0, "+55 79")]));
}

/// LEGATO prolonge chaque note jusqu'à l'attaque suivante, et STRUM étale les accords.
#[test]
fn legato_and_strum_apply_to_a_pad_style() {
    let legato = timed(&mut styled(BASS_CHORD, &[("pad.legato", 1)]), 9);
    let expected =
        [(0.0, "+48 100"), (4.0, "+52 79"), (4.0, "+55 79"), (4.0, "-48"), (8.0, "+48 94"), (8.0, "-52"), (8.0, "-55")];
    assert_eq!(legato, at(&expected));
    // Triple croche entre les notes.
    let strum = timed(&mut styled(BASS_CHORD, &[("pad.strum", 1), ("pad.strumDivision", 16)]), 7);
    let expected = [(0.0, "+48 100"), (3.75, "-48"), (4.0, "+52 79"), (4.5, "+55 79"), (6.5, "-52"), (6.5, "-55")];
    assert_eq!(strum, at(&expected));
}

/// Un nouvel accord reprend le rythme où il en est ; rejouer le même ne change rien.
#[test]
fn a_chord_change_keeps_the_rhythm_of_a_pad_style() {
    for (legato, expected) in [
        (0, vec![(5.0, "-48"), (5.0, "-52"), (5.0, "-55"), (5.0, "+57 100"), (5.0, "+60 79"), (5.0, "+64 85")]),
        (1, vec![(5.0, "+57 100"), (5.0, "+60 79"), (5.0, "+64 85"), (5.0, "-48"), (5.0, "-52"), (5.0, "-55")]),
    ] {
        let mut processor = styled(BROKEN, &[("pad.legato", legato)]);
        timed(&mut processor, 5);
        processor.set_degree(5, -1);
        let change: Vec<_> = timed(&mut processor, 1).into_iter().map(|(at, event)| (at + 5.0, event)).collect();
        assert_eq!(change, at(&expected), "LEGATO {legato}");
        timed(&mut processor, 1);
        let mut same_degree = MidiBuffer::default();
        same_degree.add(MidiMessage::note_on(15, 69, 100), 0);
        assert!(played(&mut processor, &same_degree, 10).is_empty());
    }
}

/// Changer les réglages en jouant, puis arrêter, ne laisse aucune note tenue.
#[test]
fn a_pad_style_leaves_no_stuck_note() {
    let mut processor = styled(0, &[]);
    let mut held = [0; 128];
    let changes = [
        ("pad.style", 4),
        ("pad.strum", 1),
        ("pad.legato", 1),
        ("pad.style", 6),
        ("pad.voicing", 1),
        ("pad.speed", 2),
        ("pad.channel", 3),
        ("pad.style", 0),
        ("pad.strumDivision", 7),
        ("pad.style", 7),
        ("pad.voiceLeading", 1),
        ("harmony.degree", 4),
        ("pad.legato", 0),
        ("pad.style", 5),
        ("pad.register", 3),
        ("pad.on", 0),
    ];
    for (name, value) in changes {
        processor.set(name, value);
        for (_, event) in timed(&mut processor, 7) {
            let note: usize = event[1..].split(' ').next().unwrap().parse().unwrap();
            held[note] += if event.starts_with('+') { 1 } else { -1 };
            assert!(held[note] >= 0, "{name} {value}");
        }
    }
    assert_eq!(held, [0; 128]);
}

/// Une horloge MIDI externe irrégulière ne double et ne saute aucune attaque.
#[test]
fn a_jittery_clock_plays_each_attack_of_a_pad_style_once() {
    let settings = [("pad.on", 1), ("pad.style", SYNCOPATED)];
    let steady = attacks_on_a_jittery_clock(&settings, 0);
    assert!(!steady.is_empty());
    assert_eq!(attacks_on_a_jittery_clock(&settings, 90), steady);
}

/// Modulé, le style suit l'ordre du menu et ne change qu'au début d'un temps.
#[test]
fn the_modulation_changes_the_pad_style_on_the_beat() {
    use ndlr_engine::pad_style::{STYLE_COUNT, menu_position, style_at};
    use ndlr_engine::processor::destination::PAD_STYLE;
    let last = STYLE_COUNT as i32 - 1;
    assert_eq!((style_at(0), menu_position(style_at(last))), (0, last));

    let slot = [("mod.slot1.on", 1), ("mod.slot1.source", 6), ("mod.slot1.destination", PAD_STYLE)];
    let mut processor = styled(0, &slot);
    processor.set("mod.slot1.amount", 100);
    let send = |processor: &mut Processor, value: i32| {
        let mut input = MidiBuffer::default();
        input.add(MidiMessage::controller(1, 1, value), 0);
        played(processor, &input, 1);
        processor.modulated(PAD_STYLE).unwrap()
    };
    assert_eq!(send(&mut processor, 0), 0);
    // Un temps dure 480 ms à 125 BPM.
    assert_eq!(send(&mut processor, 127), 0);
    played(&mut processor, &MidiBuffer::default(), 477);
    assert_eq!(processor.modulated(PAD_STYLE), Some(0));
    played(&mut processor, &MidiBuffer::default(), 2);
    assert_eq!(processor.modulated(PAD_STYLE), Some(style_at(last)));
    // À l'arrêt, le choix est immédiat.
    processor.set("transport.play", 0);
    assert_eq!(send(&mut processor, 0), 0);
}
