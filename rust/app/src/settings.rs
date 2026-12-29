//! Ce que NDLR retient d'une session à l'autre : ports MIDI et projet en cours.

use std::path::{Path, PathBuf};
use std::{env, fs, io};

use ndlr_engine::state::{self, Tree};
use serde_json::{Value, json};

#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct MidiSettings {
    pub inputs: Vec<String>,
    pub output: Option<String>,
}

impl MidiSettings {
    fn from_json(text: &str) -> Option<Self> {
        let value: Value = serde_json::from_str(text).ok()?;
        let name = |value: &Value| value.as_str().map(String::from);
        Some(Self {
            inputs: value["midiInputs"].as_array()?.iter().filter_map(name).collect(),
            output: name(&value["midiOutput"]),
        })
    }
    fn to_json(&self) -> String {
        format!("{:#}\n", json!({ "midiInputs": self.inputs, "midiOutput": self.output }))
    }
}

/// Dossier de l'application, distinct des réglages de la version JUCE.
#[derive(Clone)]
pub struct Store {
    folder: PathBuf,
}

impl Store {
    pub fn open() -> Self {
        let home = || env::var_os("HOME").map(PathBuf::from).unwrap_or_default();
        let folder = if let Some(folder) = env::var_os("NDLR_HOME") {
            folder.into()
        } else if cfg!(target_os = "macos") {
            home().join("Library/Application Support/NDLR Rust")
        } else if cfg!(windows) {
            env::var_os("APPDATA").map(PathBuf::from).unwrap_or_default().join("NDLR Rust")
        } else {
            env::var_os("XDG_CONFIG_HOME").map(PathBuf::from).unwrap_or_else(|| home().join(".config")).join("ndlr")
        };
        Self { folder }
    }

    pub fn midi(&self) -> MidiSettings {
        fs::read_to_string(self.folder.join("midi.json"))
            .ok()
            .and_then(|text| MidiSettings::from_json(&text))
            .unwrap_or_default()
    }
    pub fn save_midi(&self, settings: &MidiSettings) -> io::Result<()> {
        write(&self.folder.join("midi.json"), settings.to_json().as_bytes())
    }

    pub fn project(&self) -> Option<Tree> {
        read_project(&self.folder.join("project"))
    }
    pub fn save_project(&self, tree: &Tree) -> io::Result<()> {
        write_project(&self.folder.join("project"), tree)
    }
}

/// Même format que « Save current state » de la version JUCE.
pub fn read_project(path: &Path) -> Option<Tree> {
    state::parse(&fs::read(path).ok()?).filter(|tree| tree.tag == state::ROOT_TAG)
}
pub fn write_project(path: &Path, tree: &Tree) -> io::Result<()> {
    write(path, &state::to_binary(tree))
}

/// Écrit à côté puis renomme : une coupure ne laisse pas un fichier tronqué.
fn write(path: &Path, content: &[u8]) -> io::Result<()> {
    if let Some(folder) = path.parent() {
        fs::create_dir_all(folder)?;
    }
    let mut name = path.file_name().unwrap_or_default().to_os_string();
    name.push(".new");
    let temporary = path.with_file_name(name);
    fs::write(&temporary, content)?;
    fs::rename(&temporary, path)
}

#[cfg(test)]
mod tests {
    use super::*;
    use ndlr_engine::processor::Processor;

    #[test]
    fn settings_survive_a_restart() {
        let store = Store { folder: env::temp_dir().join(format!("ndlr-test-{}", std::process::id())) };
        assert_eq!(store.midi(), MidiSettings::default());
        let midi = MidiSettings { inputs: vec!["Clavier « A »".into()], output: Some("IAC NDLR OUT".into()) };
        store.save_midi(&midi).unwrap();
        assert_eq!(store.midi(), midi);

        let mut processor = Processor::new(48_000.0);
        processor.set("transport.tempo", 93.5);
        store.save_project(&processor.save_state()).unwrap();
        let mut reopened = Processor::new(48_000.0);
        reopened.load_state(store.project().unwrap());
        assert_eq!(reopened.params.get("transport.tempo"), 93.5);
        fs::remove_dir_all(&store.folder).unwrap();
    }
}
