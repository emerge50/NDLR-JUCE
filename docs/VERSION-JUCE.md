# Version JUCE

La version C++/JUCE de NDLR précède la version Rust. Elle reste dans le dépôt, mais les
nouveautés arrivent dans la [version Rust](../README.md).

- **Télécharger** : la dernière version publiée est la
  [0.8.0](https://github.com/emerge50/NDLR-JUCE/releases/tag/v0.8.0). Copier
  `Standalone/NDLR.app` dans `/Applications`. Si macOS bloque l'ouverture, suivre
  [les mêmes étapes](INSTALLATION-macOS.md#première-ouverture) que pour NDLR Rust.
- **Utiliser** : le
  [README de la version 0.8.0](https://github.com/emerge50/NDLR-JUCE/blob/v0.8.0/README.md)
  décrit toutes ses commandes, dont le mode Layout.

## Passer à la version Rust

Les deux applications peuvent être installées ensemble et ont des réglages séparés.

1. Dans NDLR JUCE, enregistrer l'état avec `Options` > `Save current state...`.
2. Dans NDLR Rust, l'ouvrir avec `OPTIONS` > `Load a saved state...`.
3. Choisir de nouveau les ports MIDI dans `OPTIONS`.

La disposition modifiée avec le mode Layout n'est pas reprise. Les notes de `TYPE`,
dans Bass, sont conservées. Dans les états enregistrés avant la version 0.8.0, la
source `CHORD` de Bass devient `CHROMATIC` : le son ne change pas.

Dans l'autre sens, la version JUCE ne lit que les 16 premiers pas de Bass et du Chords
Sequencer, et remplace les notes choisies au clavier par l'accord le plus proche.

## Différences avec la version Rust

| Partie | Version JUCE | Version Rust |
|---|---|---|
| Interface | Mode `LAYOUT` pour la réorganiser | Disposition fixe ; `OPTIONS` prend la place de `LAYOUT` |
| Lecture | Case `PLAY` | Triangle / carré |
| Motifs, Bass, Pad et Harmony Seq | Case `ON` | Bouton `START` / `STOP` |
| Bass | 16 pas ; réglage `TYPE` ; menu `POSITION` | Jusqu'à 64 pas ; fondamentale et octave, sauf projet ayant un autre `TYPE` ; quatre boutons `POSITION` |
| Pad | Rejoue tout l'accord à chaque changement | `LEGATO` tient les notes communes ; `STYLE` joue l'accord en rythme, avec une timeline |
| Chords Sequencer | 16 pas | Jusqu'à 64 pas, 20 emplacements User, notes au clavier du Pad |
| Harmony Seq et `AMOUNT` | Boutons `-` et `+` | Curseurs, avec saisie au clavier |

La version Rust corrige aussi trois défauts encore présents dans la version JUCE :

- une note du Pad pouvait rester tenue quand l'accord changeait pendant un `STRUM` ;
- des notes pouvaient être rejouées avec une horloge MIDI externe irrégulière ;
- moduler la longueur de Bass relançait la note en cours.

## Compiler

Il faut :

- JUCE 8 dans `/Applications/JUCE`
- CMake 3.22 ou supérieur
- Xcode et les Command Line Tools
- pour VS Code, les extensions C/C++ et CMake Tools

Depuis la racine du dépôt :

```sh
cmake -S . -B build -DJUCE_DIR=/Applications/JUCE -DCMAKE_BUILD_TYPE=Debug
cmake --build build --config Debug -j 4
ctest --test-dir build --output-on-failure -C Debug
```

NDLR est une application autonome (Standalone) : aucun plug-in AU ou VST3
n'est produit. Après compilation, l'application se trouve dans
`build/NDLR_artefacts/Debug/Standalone/NDLR.app`.

L'architecture macOS native est utilisée par défaut. Pour produire un binaire
universel, ajouter `-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"` à la configuration.
Les builds locaux sont signés ad hoc après génération des ressources ; utiliser
`-DNDLR_ADHOC_SIGN_BUNDLES=OFF` lorsqu'une signature de distribution est appliquée
par une étape dédiée.
