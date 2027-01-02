# NDLR en Rust

Portage de NDLR de C++/JUCE vers Rust et [GPUI](https://www.gpui.rs), le
toolkit graphique de l'éditeur Zed. Les commandes sont celles décrites dans le
[README principal](../README.md).

## Installer

Télécharger `NDLR-Rust-…-macOS-Universal2.zip` dans les
[releases GitHub](https://github.com/emerge50/NDLR-JUCE/releases) et copier
`NDLR Rust.app` dans `/Applications`. macOS 11 ou supérieur, Apple Silicon et
Intel. L'application s'installe à côté de la version JUCE.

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

## Différences avec la version JUCE

- `OPTIONS`, dans l'en-tête, remplace le menu `Options` et le mode `LAYOUT` :
  sortie et entrées MIDI, enregistrement, chargement et remise à zéro de l'état.
  Le bouton affiche `NO MIDI OUT` si aucune sortie n'est ouverte.
- Le mode Layout n'est pas porté. L'interface garde la disposition de
  [`ndlr-state`](../ndlr-state), et celle d'un état chargé est ignorée.
- Dans Harmony Seq, des curseurs remplacent les boutons `-` et `+`, comme dans
  Perlin Noise. La valeur suit le nom ; cliquer dessus pour la saisir.
- Dans la Mod Matrix, `AMOUNT` est aussi un curseur, avec sa valeur dessous ;
  cliquer sur la valeur pour la saisir.
- Dans Bass, `LENGTH` donne au pattern 16, 32, 48 ou 64 pas et affiche la
  dernière mesure jouée : `16` montre les pas 1 à 16, `32` les pas 17 à 32, etc.
  Les pas des autres mesures sont conservés. La poignée du bas raccourcit la
  mesure affichée. La version JUCE ne lit que les 16 premiers pas d'un tel
  projet. `Bass Pattern Length`, dans la matrice, varie de 1 au nombre de pas
  choisi.
- Dans l'en-tête, `PLAY` est un triangle, remplacé par un carré pendant la lecture.
  Dans Motif 1, Motif 2, Bass, Pad et Harmony Seq, un bouton `START` / `STOP`
  remplace la case `ON`. Chaque bouton annonce l'effet du clic et s'allume quand il
  est actif. Avec l'horloge externe, le bouton de lecture indique seulement si elle
  tourne.
- Dans Harmony Seq, le Chords Sequencer a jusqu'à 64 pas, affichés par groupes de
  16 : `1-16`, `17-32`, `33-48` et `49-64`. Un trait souligne le groupe en cours de
  lecture. Harmonic Engine 2 reste limité à 16 pas. La version JUCE ne lit que les
  16 premiers pas.
- Le Chords Sequencer a aussi 20 emplacements User et un bouton `SAVE`, comme Bass.
  Un emplacement contient `DIV`, `STEPS` et les accords ; en choisir un le charge.
  Les pas sans tonalité propre suivent toujours celle du panneau Harmony.
- Option-clic (Alt-clic hors Mac) sur un pas du Chords Sequencer l'entoure de vert et
  ouvre le clavier de Pad pour en choisir les notes : un clic sur une touche l'ajoute
  ou la retire, et un pas sans note est vide. Un accord déjà présent sert de point de
  départ. Option-clic sur un autre pas passe à celui-ci ; Échap ou un nouvel
  Option-clic termine. Pad joue exactement ces notes, sans `VOICING`, `INVERSION` ni
  `VOICE LEADING` ; `REGISTER` les décale. Les motifs et Bass suivent l'accord
  qu'elles forment. Elles ne sont pas transposées avec la tonalité. Choisir un degré
  sur la roue, le pas étant sélectionné, les remplace. La version JUCE lit à la place
  l'accord le plus proche.
- Bass n'a pas de réglage `TYPE`. Un projet garde les notes choisies avec la
  version JUCE ou une version précédente ; sinon, la basse joue la fondamentale et
  l'octave. `POSITION` a quatre boutons au lieu d'un menu.
- Pad a un réglage `LEGATO` : quand l'accord change, les notes communes restent
  tenues et seules les autres sont jouées, avant l'arrêt des anciennes. Un accord
  identique n'est pas rejoué. Avec `STRUM`, seules les nouvelles notes sont
  égrenées. `VOICE LEADING` augmente le nombre de notes communes. Les deux réglages
  forment un bouton double à droite de `START`, et peuvent être actifs ensemble.
- Les réglages sont séparés de ceux de la version JUCE, dans `~/Library/Application
  Support/NDLR Rust`. Un état enregistré par la version JUCE s'ouvre
  avec `OPTIONS` > `Load a saved state...`.

## Organisation

| Dossier | Contenu |
|---|---|
| `engine` | Moteur, sans interface ni accès au système : motifs, harmonie, séquenceurs, modulation, lecture et écriture des états |
| `app/src/midi.rs` | Ports MIDI, et thread qui fait avancer le moteur toutes les millisecondes |
| `app/src/settings.rs` | Fichiers de réglages |
| `app/src/ui` | Interface GPUI, un fichier par panneau |

Le moteur est partagé derrière un verrou : le thread MIDI le fait avancer, et
l'interface en prend une copie (`View`) 30 fois par seconde pour se dessiner.

`NDLR_HOME` choisit un autre dossier de réglages, par exemple pour un essai.
