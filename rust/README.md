# Développer NDLR en Rust

Cette page décrit le code. Pour installer et utiliser NDLR, voir le
[README principal](../README.md).

## Compiler et lancer

Il faut [Rust](https://rustup.rs) 1.95 ou supérieur et, sur Mac, les Command
Line Tools (`xcode-select --install`).

```sh
cd rust
cargo run --release -p ndlr      # lancer
cargo test                       # tests
./bundle-macos.sh                # créer target/NDLR Rust.app
./bundle-macos.sh --universal    # Apple Silicon et Intel
```

La première compilation prend plusieurs minutes, les suivantes beaucoup moins.

Le script lit le numéro de version dans `Cargo.toml` et signe l'application de façon
ad hoc.

## Organisation

| Dossier | Contenu |
|---|---|
| `engine` | Moteur, sans interface ni accès au système : motifs, harmonie, séquenceurs, modulation, lecture et écriture des états |
| `app/src/midi.rs` | Ports MIDI, et thread qui fait avancer le moteur toutes les millisecondes |
| `app/src/settings.rs` | Fichiers de réglages |
| `app/src/ui` | Interface GPUI, un fichier par panneau |

Le moteur est partagé derrière un verrou : le thread MIDI le fait avancer, et
l'interface en prend une copie (`View`) 30 fois par seconde pour se dessiner.

`NDLR_HOME` choisit un autre dossier de réglages, par exemple pour un essai. Par
défaut, les réglages sont dans `~/Library/Application Support/NDLR Rust`.

La place des contrôles vient de [`ndlr-state`](../ndlr-state), partagé avec la version
JUCE. Celles qui sont propres à la version Rust sont dans `app/src/ui/layout.rs`.

`cargo test` compare aussi le moteur à des
[traces du moteur C++](engine/tests/reference/README.md).

## Différences avec la version JUCE

Elles sont décrites dans [Version JUCE](../docs/VERSION-JUCE.md#différences-avec-la-version-rust).
