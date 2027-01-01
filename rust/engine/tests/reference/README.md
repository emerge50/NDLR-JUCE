# Traces de référence

Ces fichiers contiennent des réglages tirés au hasard et les événements MIDI que
le moteur C++ (`Source/Engine`) produit avec eux. `cargo test` les rejoue dans le
moteur Rust et exige les mêmes événements, au même échantillon.

- `engine.txt` : motifs, Pad, Bass, séquenceur harmonique et noms d'accords ;
- `clock.txt` : horloge MIDI reçue et émise ;
- `noise.txt` : bruit de Perlin et suites aléatoires des LFO ;
- `processor.txt` : application complète (paramètres, entrée MIDI, modulation) ;
- `projects.txt` : anciens projets et réglages obtenus après leur ouverture.

Trois différences sont voulues. Le moteur C++ rejoue des notes quand la longueur
de la Bass change pendant une note, et quand une horloge MIDI externe irrégulière
recule un peu. Quand l'accord du Pad change pendant un strum, il peut jouer une
note de l'ancien accord après l'avoir arrêtée, et elle reste tenue. Les blocs concernés sont listés dans `DIFFERENT_BLOCKS`
(`tests/processor.rs` et `tests/reference.rs`), à refaire si les traces sont
régénérées.

Après un changement voulu du moteur C++, les régénérer :

```sh
cmake -B /tmp/reference -DJUCE_DIR=/chemin/JUCE -DCMAKE_BUILD_TYPE=Release .
cmake --build /tmp/reference
reference=/tmp/reference/reference_artefacts/Release/reference
$reference e 1 60 300 > engine.txt
$reference c 1 10 600 > clock.txt
$reference p 1 1500 > noise.txt
processor=/tmp/reference/processor_artefacts/Release/processor
$processor p 1 30 200 > processor.txt
$processor m 1 20 > projects.txt
```

Pour une comparaison plus longue, écrire ces fichiers dans un autre dossier
et lancer `NDLR_TRACE=/ce/dossier cargo test --release -p ndlr-engine`.
