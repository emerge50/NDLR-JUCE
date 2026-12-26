# NDLR JUCE

Portage progressif du projet NDLR Max vers JUCE.

![Interface de NDLR](docs/images/ndlr-ui.png)

## Télécharger

Les binaires macOS Universal 2 pour Apple Silicon et Intel (application
autonome) sont disponibles dans la
[dernière release GitHub](https://github.com/emerge50/NDLR-JUCE/releases/latest).

## Harmony Seq

L'onglet **Harmony Seq** fait évoluer les accords pendant la lecture. Le menu à
droite choisit l'algorithme :

- **Functional** (par défaut) : enchaîne les degrés de la gamme.
- **Harmonic Engine 2** : choisit des accords complets, avec emprunts,
  dominantes secondaires et substitutions tritoniques, et apprend de vos
  préférences. C'est un portage du patch Max for v8 du même nom.

`ON` active le séquenceur et `HOLD` fige l'accord en cours.

### Quand l'accord change

Ces réglages sont communs aux deux algorithmes.

| Réglage | Rôle | Valeurs |
|---|---|---|
| `DIV (BARS)` | Durée d'un pas, en mesures | 1 à 32 |
| `STEPS` | Nombre de pas dans le cycle | 1 à 16 |
| `PULSES` | Nombre de pas où l'accord change | 1 à 16 |
| `ROT` | Décale ces changements dans le cycle | 0 à 15 |

Les `PULSES` sont réparties le plus régulièrement possible sur les `STEPS`
(rythme euclidien). Dans l'affichage, un point plein change l'accord, un point
vide le garde et le point blanc est le pas actuel. Un cycle dure
`DIV` × `STEPS` mesures.

| `DIV` | `STEPS` | `PULSES` | Résultat |
|---|---|---|---|
| 1 | 4 | 4 | Un accord par mesure |
| 2 | 4 | 4 | Un accord toutes les 2 mesures |
| 1 | 4 | 2 | Un accord toutes les 2 mesures |
| 1 | 8 | 3 | 3 accords sur 8 mesures, de durées inégales |

Si `PULSES` est égal ou supérieur à `STEPS`, l'accord change à chaque pas et
`ROT` n'a aucun effet.

### Quel accord est joué (Harmonic Engine 2)

Le moteur donne une probabilité à chaque accord possible, puis tire au sort.

| Réglage | Défaut | Rôle |
|---|---|---|
| `TENSION` | 45 | Bas : accords stables. Haut : davantage de dominantes et d'accords tendus. |
| `CHROMA` | 35 | Part d'accords hors gamme. À 0, tout reste dans la gamme. |
| `COMPLEX` | 55 | Richesse : 7e (0 à 33), 9e (34 à 67), puis 11e et 13e. Un accord de la gamme est simplifié si une extension en sort. |
| `PREDICT` | 65 | Haut : enchaînements classiques. Bas : suites plus surprenantes. |
| `VOICE LD` | 80 | Préfère les accords ayant des notes communes. Sans effet si `ADAPT` est à 0. |
| `ADAPT` | 70 | Force de la forme : montée de tension, cadence, notes communes. |
| `DIVERSITY` | 60 | Évite les accords entendus récemment. |
| `PHRASE` | 8 | Longueur d'une phrase, en accords. La tension monte jusqu'aux trois quarts environ, puis redescend vers une cadence. |
| `SEED` | 1 | Même graine, mêmes réglages, même mémoire et même départ : même suite. |
| `LOOP` | Off | Verrouille l'accord en cours et les suivants, et joue 2 à 8 accords en boucle. |

`PHRASE` et `LOOP` se comptent en accords, pas en mesures. Une progression
verrouillée suit la tonalité, mais ignore les autres réglages du moteur, la
gamme et les accords joués à la main. Elle repart du premier accord à chaque
`PLAY` et elle est enregistrée avec le projet.

Le moteur connaît le majeur et le mineur naturel : il suit la tierce de la
gamme choisie (en dorien, il utilise ses accords mineurs). Le placement des voix
se règle dans l'onglet Pad.

### Apprentissage (Harmonic Engine 2)

| Commande | Défaut | Rôle |
|---|---|---|
| `LIKE` / `DISLIKE` | | Rend plus ou moins probable la transition qui vient d'être jouée. Une évaluation par transition. |
| `LEARN` | 35 | Effet de chaque évaluation ou progression enseignée. À 0, le moteur n'apprend plus. |
| `INFLUENCE` | 80 | Poids de ce qui a été appris. À 0, la mémoire est ignorée sans être effacée. |
| `FORGET` | 1 | Part des anciens apprentissages oubliée à chaque nouvel apprentissage. |
| `MEMORY` | | Enseigner une progression, charger ou sauvegarder un profil, tout effacer. |

La mémoire est enregistrée avec le projet. Les profils JSON sont compatibles
avec le patch Max, dans les deux sens.

Pour enseigner une progression, écrire au moins deux degrés séparés par des
espaces, en respectant les majuscules (par exemple `I vi ii V I`) :

- Majeur : `I ii iii IV V vi vii iv bIII bVI bVII V/ii V/vi V/V V/IV subV`
- Mineur : `i ii bIII iv v bVI bVII V IV bII I V/iv V/bIII subV`

### Points de départ

| Ambiance | `TENSION` | `CHROMA` | `COMPLEX` | `PREDICT` | `ADAPT` |
|---|---|---|---|---|---|
| Calme, dans la gamme | 20 | 0 | 30 | 80 | 70 |
| Néo-soul / jazz | 50 | 60 | 75 | 60 | 70 |
| Exploratoire | 75 | 100 | 100 | 15 | 30 |

Changer `SEED` jusqu'à ce que les accords affichés plaisent, puis les
verrouiller avec `LOOP`.

## Notes des motifs

`SOURCE` choisit les notes dans lesquelles Motif 1 et Motif 2 piochent. Elles
dépendent aussi du `MODE` choisi dans Harmony :

| `SOURCE` | `MODE` Diatonic | `MODE` Chromatic |
|---|---|---|
| `CHORD` | Notes de l'accord | Notes de l'accord |
| `SCALE` | Gamme choisie, à partir de la tonique | Gamme qui suit l'accord, à partir de sa fondamentale |
| `CHROMATIC` | Les 12 demi-tons, à partir de la note de l'accord la plus basse du registre | Identique |

### Gamme qui suit l'accord

En mode Chromatic, le menu de gamme est ignoré et la tonalité est majeure. Avec
la source `SCALE`, la gamme jouée contient toujours toutes les notes de l'accord :

- **Accord de la tonalité** : le motif garde les notes de la tonalité. En do
  majeur, `Em7` donne mi phrygien, donc toujours do ré mi fa sol la si.
- **Accord hors de la tonalité** : le motif prend une gamme propre à l'accord.

| Accord hors tonalité | Gamme |
|---|---|
| Majeur, `maj7`, `6`, `maj9` | Majeure |
| `7`, `9`, `13`, `9sus4` | Mixolydienne |
| Mineur, `m7`, `m6`, `m9`, `m11` | Dorienne |
| `m(maj7)` | Mineure mélodique |
| `maj7(#11)` | Lydienne |
| `7(b5)` | Lydienne dominante |
| `aug` | Lydienne augmentée |
| `dim`, `m7(b5)` | Locrienne |
| `dim7` | 7e mode du mineur harmonique |
| `7(b9)` | Phrygienne dominante |
| `7(#9)` | Majeure hongroise |
| `7(#5)` | Altérée |

La valeur 1 du pattern joue la fondamentale de l'accord et la valeur 8 son
octave : le motif se transpose donc avec le degré.

Avec Harmonic Engine 2, `SCALE` ne suit ses accords qu'en mode Chromatic. En
mode Diatonic, les emprunts et les dominantes secondaires peuvent frotter avec
la gamme : choisir `CHORD` ou passer en mode Chromatic.

## Configuration

- JUCE 8 dans `/Applications/JUCE`
- CMake 3.22 ou supérieur
- Xcode et les Command Line Tools
- VS Code avec C/C++ et CMake Tools

## Compiler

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
