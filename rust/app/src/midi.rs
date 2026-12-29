//! Entrées et sortie MIDI, et thread qui fait avancer le moteur.
//!
//! NDLR ne produit pas de son : il n'y a pas de carte audio pour rythmer le
//! moteur. Un thread dédié le réveille toutes les millisecondes et lui demande le
//! nombre d'échantillons correspondant au temps écoulé.

use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex, MutexGuard, mpsc};
use std::thread::JoinHandle;
use std::time::{Duration, Instant};

use midir::{Ignore, MidiInput, MidiInputConnection, MidiOutput, MidiOutputConnection};
use ndlr_engine::midi::{MidiBuffer, MidiMessage, startup_inputs};
use ndlr_engine::processor::Processor;

use crate::settings::MidiSettings;

pub const SAMPLE_RATE: f64 = 48_000.0;
const PERIOD: Duration = Duration::from_millis(1);
/// Au-delà (Mac en veille, processus suspendu), le retard n'est pas rattrapé :
/// les notes manquées ne partent pas toutes d'un coup.
const MAX_DELAY: Duration = Duration::from_millis(100);
const CLIENT: &str = "NDLR Rust";

type Received = (Instant, MidiMessage);
type Output = Arc<Mutex<Option<MidiOutputConnection>>>;

/// Une panique dans un thread ne doit pas arrêter la musique dans l'autre.
pub fn lock<T>(mutex: &Mutex<T>) -> MutexGuard<'_, T> {
    mutex.lock().unwrap_or_else(|poisoned| poisoned.into_inner())
}

fn send(output: &mut Option<MidiOutputConnection>, messages: &MidiBuffer) {
    if let Some(connection) = output {
        for event in messages.iter() {
            // Un port débranché est détecté par `MidiIo::refresh`.
            let _ = connection.send(event.message.bytes());
        }
    }
}

/// Convertit le temps écoulé en échantillons, sans dérive.
struct SampleClock {
    start: Instant,
    samples: u64,
}

impl SampleClock {
    fn new(now: Instant) -> Self {
        Self { start: now, samples: 0 }
    }
    /// Échantillons à produire pour arriver à `now`.
    fn advance(&mut self, now: Instant) -> i32 {
        let target = (now.duration_since(self.start).as_secs_f64() * SAMPLE_RATE) as u64;
        let due = target.saturating_sub(self.samples);
        let limit = (MAX_DELAY.as_secs_f64() * SAMPLE_RATE) as u64;
        if due > limit {
            *self = Self::new(now);
            return limit as i32;
        }
        self.samples = target;
        due as i32
    }
}

/// Entrées et sortie ouvertes, et état des ports du système.
pub struct MidiIo {
    processor: Arc<Mutex<Processor>>,
    sender: mpsc::Sender<Received>,
    output: Output,
    connected_output: Option<String>,
    inputs: Vec<(String, MidiInputConnection<()>)>,
    pub settings: MidiSettings,
    pub available_inputs: Vec<String>,
    pub available_outputs: Vec<String>,
    scanners: Option<(MidiInput, MidiOutput)>,
    stop: Arc<AtomicBool>,
    thread: Option<JoinHandle<()>>,
}

impl MidiIo {
    pub fn new(processor: Arc<Mutex<Processor>>, settings: MidiSettings) -> Self {
        let (sender, receiver) = mpsc::channel();
        let output: Output = Arc::default();
        let stop = Arc::new(AtomicBool::new(false));
        let thread = {
            let (processor, output, stop) = (processor.clone(), output.clone(), stop.clone());
            std::thread::Builder::new()
                .name("ndlr-timing".into())
                .spawn(move || run(&processor, &receiver, &output, &stop))
                .expect("thread MIDI")
        };
        let scanners = MidiInput::new(CLIENT).ok().zip(MidiOutput::new(CLIENT).ok());
        let mut io = Self {
            processor,
            sender,
            output,
            connected_output: None,
            inputs: Vec::new(),
            settings,
            available_inputs: Vec::new(),
            available_outputs: Vec::new(),
            scanners,
            stop,
            thread: Some(thread),
        };
        io.scan();
        // Le port NDLR IN est prioritaire à chaque lancement.
        io.settings.inputs = startup_inputs(&io.settings.inputs, &io.available_inputs, io.settings.output.as_deref());
        io.refresh();
        io
    }

    fn scan(&mut self) {
        let Some((input, output)) = &self.scanners else { return };
        self.available_inputs = input.ports().iter().filter_map(|port| input.port_name(port).ok()).collect();
        self.available_outputs = output.ports().iter().filter_map(|port| output.port_name(port).ok()).collect();
    }

    /// Relit les ports, rouvre ceux qui sont revenus et ferme ceux qui ont disparu.
    pub fn refresh(&mut self) {
        self.scan();
        let wanted = self.settings.output.clone().filter(|name| self.available_outputs.contains(name));
        if wanted != self.connected_output {
            self.close_output();
            *lock(&self.output) = wanted.as_deref().and_then(open_output);
            self.connected_output = wanted.filter(|_| lock(&self.output).is_some());
        }
        let (settings, available) = (&self.settings, &self.available_inputs);
        self.inputs.retain(|(name, _)| settings.inputs.contains(name) && available.contains(name));
        for name in settings.inputs.iter().filter(|name| available.contains(name)) {
            if self.inputs.iter().all(|(open, _)| open != name)
                && let Some(connection) = open_input(name, self.sender.clone())
            {
                self.inputs.push((name.clone(), connection));
            }
        }
    }

    pub fn is_output_open(&self) -> bool {
        self.connected_output.is_some()
    }

    pub fn select_output(&mut self, name: Option<String>) {
        self.settings.output = name;
        self.refresh();
    }
    pub fn toggle_input(&mut self, name: &str) {
        if self.settings.inputs.iter().any(|input| input == name) {
            self.settings.inputs.retain(|input| input != name);
        } else {
            self.settings.inputs.push(name.into());
        }
        self.refresh();
    }

    /// Ferme la sortie après avoir arrêté les notes tenues. Elle est retirée au
    /// thread MIDI d'abord : aucune note ne peut partir entre les deux.
    fn close_output(&mut self) {
        let mut connection = lock(&self.output).take();
        let mut messages = MidiBuffer::default();
        lock(&self.processor).engine.panic(&mut messages);
        send(&mut connection, &messages);
    }

    pub fn shutdown(&mut self) {
        self.stop.store(true, Ordering::Relaxed);
        if let Some(thread) = self.thread.take() {
            let _ = thread.join();
            self.close_output();
        }
    }
}

impl Drop for MidiIo {
    fn drop(&mut self) {
        self.shutdown();
    }
}

fn open_output(name: &str) -> Option<MidiOutputConnection> {
    let output = MidiOutput::new(CLIENT).ok()?;
    let port = output.ports().into_iter().find(|port| output.port_name(port).as_deref() == Ok(name))?;
    output.connect(&port, "NDLR OUT").ok()
}

fn open_input(name: &str, sender: mpsc::Sender<Received>) -> Option<MidiInputConnection<()>> {
    let mut input = MidiInput::new(CLIENT).ok()?;
    input.ignore(Ignore::Sysex);
    let port = input.ports().into_iter().find(|port| input.port_name(port).as_deref() == Ok(name))?;
    let receive = move |_: u64, bytes: &[u8], _: &mut ()| {
        if let Some(message) = MidiMessage::new(bytes) {
            let _ = sender.send((Instant::now(), message));
        }
    };
    input.connect(&port, "NDLR IN", receive, ()).ok()
}

fn run(processor: &Mutex<Processor>, received: &mpsc::Receiver<Received>, output: &Output, stop: &AtomicBool) {
    prioritise();
    let mut clock = SampleClock::new(Instant::now());
    let mut block_start = clock.start;
    let (mut input, mut messages) = (MidiBuffer::default(), MidiBuffer::default());
    while !stop.load(Ordering::Relaxed) {
        std::thread::sleep(PERIOD);
        let now = Instant::now();
        let samples = clock.advance(now);
        if samples == 0 {
            continue;
        }
        input.clear();
        for (time, message) in received.try_iter() {
            // Place exacte dans le bloc : l'horloge MIDI reçue en dépend.
            let delay = time.saturating_duration_since(block_start).as_secs_f64();
            input.add(message, ((delay * SAMPLE_RATE) as i32).min(samples - 1));
        }
        block_start = now;
        lock(processor).process_block(&input, &mut messages, samples);
        if !messages.is_empty() {
            send(&mut lock(output), &messages);
        }
    }
}

/// Demande au système de réveiller ce thread à l'heure.
#[cfg(target_os = "macos")]
fn prioritise() {
    use objc2_foundation::{NSActivityOptions, NSProcessInfo, ns_string};
    // SAFETY : l'appel ne concerne que le thread courant.
    unsafe {
        libc::pthread_set_qos_class_self_np(libc::qos_class_t::QOS_CLASS_USER_INTERACTIVE, 0);
    }
    // Sans cela, macOS ralentit une application masquée (App Nap) : le tempo ne
    // tiendrait plus dès que la fenêtre passe derrière une autre.
    let options = NSActivityOptions::UserInitiatedAllowingIdleSystemSleep | NSActivityOptions::LatencyCritical;
    let activity = NSProcessInfo::processInfo().beginActivityWithOptions_reason(options, ns_string!("MIDI sequencing"));
    // L'activité dure autant que l'application.
    std::mem::forget(activity);
}
#[cfg(not(target_os = "macos"))]
fn prioritise() {}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn sample_clock_does_not_drift() {
        let start = Instant::now();
        let mut clock = SampleClock::new(start);
        // 1,3 ms ne tombe jamais sur un nombre entier d'échantillons.
        let total: i64 = (1..=10_000).map(|i| clock.advance(start + Duration::from_micros(1300 * i)) as i64).sum();
        assert_eq!(total, 13 * 48_000);
    }

    #[test]
    fn sample_clock_drops_long_pauses() {
        let start = Instant::now();
        let mut clock = SampleClock::new(start);
        let resumed = start + Duration::from_secs(3600);
        assert_eq!(clock.advance(resumed), 4800);
        assert_eq!(clock.advance(resumed + PERIOD), 48);
    }
}
