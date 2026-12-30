//! Bass (ex-Drone) : pattern de 64 pas au plus, transpositions, slides, accords, strums
//! et divisions de pas.

use crate::chords::HarmonySettings;
use crate::drone;
use crate::midi::{MidiBuffer, MidiMessage};
use crate::output::{Block, CLOCK_JITTER, NoteOutput};
use crate::util::{round_f32, round_f64};
use crate::{PPQN, division_ticks};

/// Index sauvegardé (`drone.source`). Key et Chromatic jouent la transposition
/// telle quelle, depuis la tonique ou la fondamentale de l'accord. Chord et Scale
/// ramènent chaque note à la plus proche de l'accord ou de la gamme.
pub const SOURCE_KEY: i32 = 0;
pub const SOURCE_CHORD: i32 = 1;
pub const SOURCE_SCALE: i32 = 2;
pub const SOURCE_CHROMATIC: i32 = 3;

/// Le pattern compte 1 à 4 mesures de 16 pas : LENGTH vaut 16, 32, 48 ou 64.
pub const BAR_STEPS: usize = 16;
pub const MAX_STEPS: usize = 4 * BAR_STEPS;

/// Mesures de 16 pas qui contiennent un pattern de `length` pas.
pub fn bars(length: i32) -> usize {
    (length.clamp(1, MAX_STEPS as i32) as usize).div_ceil(BAR_STEPS)
}

const SLIDE_POINTS: i32 = 16;

#[derive(Clone, Debug, PartialEq)]
pub struct BassSettings {
    pub enabled: bool,
    pub position: i32,
    pub kind: i32,
    pub source: i32,
    pub division: i32,
    pub pattern_length: i32,
    pub velocity: i32,
    pub midi_channel: i32,
    /// 1 = le pas joue.
    pub pattern_state: [i32; MAX_STEPS],
    pub pattern_velocity: [i32; MAX_STEPS],
    pub pattern_gate: [i32; MAX_STEPS],
    pub pattern_extension: [i32; MAX_STEPS],
    pub pattern_modifier: [i32; MAX_STEPS],
}

impl Default for BassSettings {
    fn default() -> Self {
        let mut pattern_state = [2; MAX_STEPS];
        pattern_state[0] = 1;
        Self {
            enabled: false,
            position: 1,
            kind: 1,
            source: SOURCE_CHORD,
            division: 7,
            pattern_length: 16,
            velocity: 90,
            midi_channel: 2,
            pattern_state,
            pattern_velocity: [90; MAX_STEPS],
            pattern_gate: [127; MAX_STEPS],
            pattern_extension: [0; MAX_STEPS],
            pattern_modifier: [0; MAX_STEPS],
        }
    }
}

/// Notes que la Bass peut jouer avec l'accord et les réglages courants.
struct NoteSource {
    /// Notes de TYPE (fondamentale, octave, quinte), avant transposition.
    voices: Vec<i32>,
    /// Notes de l'accord dans l'octave de la fondamentale.
    chord: Vec<i32>,
    /// Classes permises par SOURCE ; aucune limite pour Key et Chromatic.
    allowed: Option<[bool; 12]>,
}

impl NoteSource {
    fn new(harmony: &HarmonySettings, settings: &BassSettings, source: i32) -> Self {
        let tones = harmony.chord_tones();
        let octave = 12 * (settings.position.clamp(0, 3) + 2);
        let base = octave + if source == SOURCE_KEY { harmony.key_class() } else { tones.root_class };
        let voices = match settings.kind {
            1 => vec![base, base + 12],
            2 => vec![base, base + 7],
            kind if kind >= 3 => vec![base, base + 7, base + 12],
            _ => vec![base],
        };
        let mut classes = tones.classes();
        let chord_base = octave + tones.root_class;
        let chord = (chord_base..chord_base + 12).filter(|note| classes[(note % 12) as usize]).collect();
        // La gamme garde aussi les notes de l'accord : un accord emprunté conserve
        // ainsi sa fondamentale et sa quinte.
        if source == SOURCE_SCALE {
            let (scale, root) = harmony.source_scale(&tones);
            for interval in scale.intervals() {
                classes[((root + interval) % 12) as usize] = true;
            }
        }
        let limited = source == SOURCE_CHORD || source == SOURCE_SCALE;
        Self { voices, chord, allowed: limited.then_some(classes) }
    }

    /// Note permise la plus proche ; à égale distance, dans le sens de la
    /// transposition.
    fn nearest(&self, note: i32, transpose: i32) -> i32 {
        let Some(allowed) = self.allowed else { return note };
        let direction = if transpose < 0 { -1 } else { 1 };
        (0..=6)
            .flat_map(|distance| [note + direction * distance, note - direction * distance])
            .find(|note| (0..=127).contains(note) && allowed[(note % 12) as usize])
            .unwrap_or(note)
    }

    fn notes(&self, modifier: i32) -> Vec<i32> {
        use drone::Family;
        if !matches!(drone::family(modifier), Family::Chords | Family::HiLow | Family::Strum) {
            let transpose = drone::transpose_of(modifier);
            let mut notes = Vec::with_capacity(3);
            for voice in &self.voices {
                let note = self.nearest((voice + transpose).clamp(0, 127), transpose);
                // Deux voix ramenées à la même note ne la jouent qu'une fois.
                if !notes.contains(&note) {
                    notes.push(note);
                }
            }
            return notes;
        }

        let mut notes = self.chord.clone();
        if modifier == drone::CHORD_VOICING_1 || modifier == drone::CHORD_VOICING_2 {
            let first = (modifier - drone::CHORD_VOICING_1) as usize;
            notes = notes.into_iter().skip(first).step_by(2).collect();
        }
        if notes.is_empty() {
            return notes;
        }
        let inversion = if drone::is_inverted_strum(modifier) { 1 } else { drone::chord_inversion_of(modifier) };
        let rotation = (inversion.unsigned_abs() as usize).min(notes.len());
        let count = notes.len();
        if inversion > 0 {
            for note in &mut notes[..rotation] {
                *note += 12;
            }
            notes.rotate_left(rotation);
        } else if inversion < 0 {
            for note in &mut notes[count - rotation..] {
                *note -= 12;
            }
            notes.rotate_right(rotation);
        }

        if modifier == drone::LOWEST {
            notes.truncate(1);
        } else if modifier == drone::HIGHEST {
            notes.drain(..count - 1);
        }
        if drone::is_strum(modifier) {
            let emphasis = count.div_ceil(2);
            match modifier {
                drone::DOWN_LOW | drone::DOWN_INVERTED_LOW => notes.truncate(emphasis),
                drone::DOWN_HIGH | drone::DOWN_INVERTED_HIGH | drone::UP_HIGH | drone::UP_INVERTED_HIGH => {
                    notes.drain(..count - emphasis);
                }
                _ => {}
            }
            if drone::is_upstroke(modifier) {
                notes.reverse();
            }
        }
        notes
    }
}

/// Vélocité d'une sous-frappe : les divisions Rise montent, les Fall descendent.
fn divider_velocity(modifier: i32, velocity: i32, hit: i32) -> i32 {
    let total = drone::divider_of(modifier);
    let part = if drone::divider_rises(modifier) {
        hit + 1
    } else if drone::divider_falls(modifier) {
        total - hit
    } else {
        return velocity;
    };
    round_f32(velocity as f32 * part as f32 / total as f32).clamp(1, 127)
}

#[derive(Clone)]
struct Ratchet {
    notes: Vec<i32>,
    modifier: i32,
    velocity: i32,
    gate: i32,
    hit: i32,
    pending: i32,
    next_ppq: f64,
    interval: f64,
}

/// Notes d'un strum qui restent à jouer.
struct Strum {
    notes: std::vec::IntoIter<i32>,
    velocity: i32,
    next_ppq: f64,
    interval: f64,
}

struct Slide {
    target: i32,
    event: i32,
    next_ppq: f64,
    interval: f64,
}

pub struct BassPlayer {
    notes: Vec<i32>,
    channel: i32,
    off_ppq: Option<f64>,
    ratchet: Option<Ratchet>,
    strum: Option<Strum>,
    slide: Option<Slide>,
    pitch_bend_active: bool,
    active_step: i32,
    last_boundary: Option<i64>,
    last_division: i32,
    last_source: i32,
    last_harmony: (i32, i32),
    pattern_step: i32,
}

impl Default for BassPlayer {
    fn default() -> Self {
        Self {
            notes: Vec::new(),
            channel: 2,
            off_ppq: None,
            ratchet: None,
            strum: None,
            slide: None,
            pitch_bend_active: false,
            active_step: 0,
            last_boundary: None,
            last_division: -1,
            last_source: -1,
            last_harmony: (-1, -1),
            pattern_step: -1,
        }
    }
}

/// Contexte d'un bloc, partagé par toutes les étapes.
struct Context<'a> {
    midi: &'a mut MidiBuffer,
    out: &'a mut NoteOutput,
    block: &'a Block,
    settings: &'a BassSettings,
    source: NoteSource,
    channel: i32,
    length: i32,
    /// Durée d'un pas, en noires.
    grid: f64,
}

impl Context<'_> {
    fn step(&self, boundary: i64) -> i32 {
        boundary.rem_euclid(self.length as i64) as i32
    }
    fn modifier(&self, step: i32) -> i32 {
        self.settings.pattern_modifier[step as usize].clamp(0, drone::COUNT - 1)
    }
    fn velocity(&self, step: i32) -> i32 {
        let step_velocity = self.settings.pattern_velocity[step as usize].clamp(1, 127);
        round_f32(step_velocity as f32 * self.settings.velocity.clamp(1, 127) as f32 / 127.0).clamp(1, 127)
    }
}

/// Vrai si l'instant est atteint avant `limit` (compris ou non).
fn due(ppq: f64, limit: f64, inclusive: bool) -> bool {
    if inclusive { ppq <= limit + 1.0e-12 } else { ppq < limit - 1.0e-12 }
}

impl BassPlayer {
    /// Dernier pas atteint, -1 à l'arrêt.
    pub fn pattern_step(&self) -> i32 {
        self.pattern_step
    }

    fn stop(&mut self, midi: &mut MidiBuffer, out: &mut NoteOutput, offset: i32) {
        for note in self.notes.drain(..) {
            out.note_off(midi, self.channel, note, offset);
        }
        if std::mem::take(&mut self.pitch_bend_active) {
            midi.add(MidiMessage::pitch_wheel(self.channel, 8192), offset);
        }
        self.off_ppq = None;
        self.strum = None;
        self.slide = None;
    }

    fn add_note(&mut self, c: &mut Context, note: i32, velocity: i32, offset: i32) {
        self.notes.push(note);
        c.out.note_on(c.midi, self.channel, note, velocity, offset);
    }

    fn fire(&mut self, c: &mut Context, notes: &[i32], velocity: i32, offset: i32) {
        self.stop(c.midi, c.out, offset);
        self.channel = c.channel;
        for &note in notes {
            self.add_note(c, note, velocity, offset);
        }
    }

    pub fn process(
        &mut self,
        midi: &mut MidiBuffer,
        out: &mut NoteOutput,
        block: &Block,
        harmony: &HarmonySettings,
        settings: &BassSettings,
        retrigger: bool,
    ) {
        if !block.playing || !settings.enabled {
            self.stop(midi, out, 0);
            *self = Self { channel: self.channel, ..Self::default() };
            return;
        }

        let source = settings.source.clamp(SOURCE_KEY, SOURCE_CHROMATIC);
        let division = settings.division.clamp(0, 20);
        let length = settings.pattern_length.clamp(1, MAX_STEPS as i32);
        let grid = division_ticks(division) as f64 / PPQN as f64;
        let mut context = Context {
            midi,
            out,
            block,
            settings,
            source: NoteSource::new(harmony, settings, source),
            channel: settings.midi_channel.clamp(1, 16),
            length,
            grid,
        };
        let c = &mut context;

        // Seule DIV change la place des pas. Une nouvelle longueur, par exemple modulée,
        // compte à partir du pas suivant : la note en cours continue sans être rejouée.
        if self.last_boundary.is_some() && division != self.last_division {
            self.stop(c.midi, c.out, 0);
            self.last_boundary = None;
            self.ratchet = None;
        }
        self.off_before(c, block.start_ppq, true);

        // Un nouvel accord (tonalité, degré, déclenchement MIDI) relance la Bass. La
        // gamme et la couleur ne la relancent que si elles changent ses notes : une
        // modulation de Colors ou de Scales, appliquée au bloc suivant le pas, la
        // ferait sinon sonner deux fois.
        let current = (harmony.root, harmony.degree);
        let harmony_changed = retrigger || current != self.last_harmony;
        let mut boundary = (block.start_ppq / grid + 1.0e-9).floor() as i64;
        // Une horloge externe irrégulière peut reculer un peu juste après un pas : sans
        // cela, le pas précédent rejouerait sa note, puis celui-ci la sienne.
        if let Some(last) = self.last_boundary
            && boundary < last
            && last as f64 * grid - block.start_ppq < CLOCK_JITTER
        {
            boundary = last;
        }
        if self.last_boundary != Some(boundary) {
            self.start_step(c, boundary, 0);
            self.last_boundary = Some(boundary);
        } else {
            self.pattern_step = c.step(boundary);
            self.refresh_notes(c, harmony_changed || source != self.last_source);
        }

        let mut next = boundary + 1;
        while block.contains(next as f64 * grid) {
            let ppq = next as f64 * grid;
            self.events_before(c, ppq);
            self.off_before(c, ppq, true);
            self.start_step(c, next, block.offset(ppq));
            self.last_boundary = Some(next);
            next += 1;
        }
        self.events_before(c, block.end_ppq);
        self.off_before(c, block.end_ppq, false);

        self.last_division = division;
        self.last_source = source;
        self.last_harmony = current;
    }

    fn start_step(&mut self, c: &mut Context, boundary: i64, offset: i32) {
        let boundary_ppq = boundary as f64 * c.grid;
        let step = c.step(boundary);
        self.pattern_step = step;
        self.ratchet = None;
        if c.settings.pattern_state[step as usize] != 1 {
            return;
        }
        let modifier = c.modifier(step);
        let notes = c.source.notes(modifier);
        if notes.is_empty() {
            return;
        }

        let gate = c.settings.pattern_gate[step as usize].clamp(5, 127);
        let divider = drone::divider_of(modifier);
        let extension =
            if divider > 1 { 0 } else { c.settings.pattern_extension[step as usize].clamp(0, c.length - step - 1) };
        let interval = c.grid / divider as f64;
        let start = c.block.start_ppq;
        let trigger = boundary_ppq.max(start);
        let off = trigger + interval * (extension as f64 + gate as f64 / 127.0);
        if off <= start + 1.0e-12 {
            return;
        }

        let velocity = c.velocity(step);
        let attack = divider_velocity(modifier, velocity, 0);
        if drone::is_strum(modifier) {
            let interval = (off - trigger) / notes.len() as f64;
            self.fire(c, &notes[..1], attack, offset);
            let mut notes = notes.clone().into_iter();
            notes.next();
            self.strum = Some(Strum { notes, velocity: attack, next_ppq: trigger + interval, interval });
        } else {
            self.fire(c, &notes, attack, offset);
        }
        if drone::is_slide(modifier) {
            // Le pitch bend déplace toutes les voix : la fondamentale fixe l'arrivée.
            let slide = drone::slide_of(modifier);
            let base = c.source.voices[0];
            let semitones = c.source.nearest(base + slide, slide) - base;
            let range = if semitones > 0 { 8191.0 } else { 8192.0 };
            let interval = c.grid * 0.75 / SLIDE_POINTS as f64;
            self.pitch_bend_active = true;
            self.slide = Some(Slide {
                target: round_f64(8192.0 + semitones as f64 / 24.0 * range).clamp(0, 16383),
                event: 1,
                next_ppq: boundary_ppq + interval,
                interval,
            });
            c.midi.add(MidiMessage::pitch_wheel(self.channel, 8192), offset);
        }
        self.active_step = step;
        self.off_ppq = Some(off);

        if divider > 1 {
            let mut ratchet = Ratchet {
                notes,
                modifier,
                velocity,
                gate,
                hit: 1,
                pending: divider - 1,
                next_ppq: boundary_ppq + interval,
                interval,
            };
            while ratchet.pending > 0 && ratchet.next_ppq <= start + 1.0e-12 {
                ratchet.pending -= 1;
                ratchet.next_ppq += interval;
            }
            self.ratchet = Some(ratchet);
        }
    }

    /// Rejoue le pas en cours si ses notes ont changé pendant qu'il sonne.
    fn refresh_notes(&mut self, c: &mut Context, changed: bool) {
        let step = self.active_step;
        let modifier = c.modifier(step);
        let notes = c.source.notes(modifier);
        let strum_starting =
            drone::is_strum(modifier) && self.strum.as_ref().is_some_and(|strum| !strum.notes.as_slice().is_empty());
        let voicing_changed = !strum_starting && (notes != self.notes || c.channel != self.channel);
        if self.notes.is_empty() || !(changed || voicing_changed) {
            return;
        }
        let off = self.off_ppq;
        self.fire(c, &notes, c.velocity(step), 0);
        self.off_ppq = off;
        if let Some(ratchet) = &mut self.ratchet {
            ratchet.notes = notes;
        }
    }

    fn off_before(&mut self, c: &mut Context, limit: f64, inclusive: bool) {
        if let Some(off) = self.off_ppq.filter(|off| due(*off, limit, inclusive)) {
            self.stop(c.midi, c.out, c.block.offset(off));
        }
    }

    /// Strums, slides et sous-frappes qui tombent avant `limit`.
    fn events_before(&mut self, c: &mut Context, limit: f64) {
        while let Some(strum) = self.strum.as_mut().filter(|strum| due(strum.next_ppq, limit, false)) {
            let Some(note) = strum.notes.next() else { break };
            let (velocity, offset) = (strum.velocity, c.block.offset(strum.next_ppq));
            strum.next_ppq += strum.interval;
            self.add_note(c, note, velocity, offset);
        }
        while let Some(slide) =
            self.slide.as_mut().filter(|slide| slide.event <= SLIDE_POINTS && due(slide.next_ppq, limit, false))
        {
            let value = 8192.0 + (slide.target - 8192) as f64 * slide.event as f64 / SLIDE_POINTS as f64;
            c.midi.add(MidiMessage::pitch_wheel(self.channel, round_f64(value)), c.block.offset(slide.next_ppq));
            slide.event += 1;
            slide.next_ppq += slide.interval;
        }
        while let Some(mut ratchet) =
            self.ratchet.take_if(|ratchet| ratchet.pending > 0 && due(ratchet.next_ppq, limit, false))
        {
            self.off_before(c, ratchet.next_ppq, true);
            let velocity = divider_velocity(ratchet.modifier, ratchet.velocity, ratchet.hit);
            self.fire(c, &ratchet.notes, velocity, c.block.offset(ratchet.next_ppq));
            self.off_ppq = Some(ratchet.next_ppq + ratchet.interval * ratchet.gate as f64 / 127.0);
            ratchet.pending -= 1;
            ratchet.hit += 1;
            ratchet.next_ppq += ratchet.interval;
            self.ratchet = Some(ratchet);
        }
    }
}
