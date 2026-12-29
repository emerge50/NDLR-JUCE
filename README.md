# NDLR JUCE

Portage progressif du projet NDLR Max vers JUCE.

NDLR est maintenant développé en Rust et GPUI, dans [`rust`](rust/README.md). La
version JUCE reste disponible.

![Interface de NDLR](docs/images/ndlr-ui.png)

## Télécharger

Les applications macOS Universal 2, pour Apple Silicon et Intel, sont dans les
[releases GitHub](https://github.com/emerge50/NDLR-JUCE/releases) :

- **NDLR Rust** : à partir de la version 0.9.0.
- **NDLR JUCE** : jusqu'à la version 0.8.0.

## Sommaire

- [Démarrer](#démarrer)
- [En-tête](#en-tête) : lecture, tempo, horloge et entrées MIDI
- [Harmony](#harmony) : tonalité, gamme et accord
- [Motif 1 et Motif 2](#motif-1-et-motif-2) : deux mélodies indépendantes
- [Pattern Editor](#pattern-editor) : les notes des motifs
- [Rhythm Editor](#rhythm-editor) : le rythme des motifs
- [Bass](#bass) : ligne de basse sur 16 pas
- [Pad](#pad) : accords tenus ou arpégés
- [Mod Matrix](#mod-matrix) et [LFO](#lfo-1-2-et-3) : modulations
- [Perlin Noise](#perlin-noise) : patterns générés
- [Harmony Seq](#harmony-seq) : progressions d'accords automatiques
- [Mode Layout](#mode-layout) : disposition de l'interface
- [Compiler](#compiler)

## Démarrer

NDLR ne produit pas de son : il envoie des notes MIDI à un synthétiseur, un
logiciel ou un appareil externe.

1. Dans `Options` > `Audio/MIDI Settings...`, choisir la sortie MIDI et, si
   besoin, les entrées. Si un port dont le nom contient `NDLR` et finit par `IN`
   existe (par exemple un bus IAC `NDLR Midi IN`), il est la seule entrée active
   à chaque lancement. Sinon, NDLR désactive seulement le bus IAC qui lui sert
   déjà de sortie, pour éviter une boucle.
2. Régler le canal `MIDI CH` de chaque partie sur celui de l'instrument.
3. Activer `ON` dans Motif 1, Motif 2, Bass ou Pad.
4. Cocher `PLAY`, puis changer de tonalité et de degré sur la roue Harmony.

Toutes les parties suivent le même accord. Les réglages sont conservés d'une
session à l'autre ; `Options` permet aussi d'enregistrer et de recharger un état
complet dans un fichier.

Pour changer une valeur numérique : boutons `-` et `+`, glisser verticalement sur
le nombre (`Maj` pour plus de précision), ou cliquer dessus et saisir la valeur.

Les divisions rythmiques s'écrivent `4n` (noire), `8n` (croche), `16n` (double
croche), etc. Le suffixe `d` indique une valeur pointée et `t` un triolet :
`8nd`, `8nt`.

## En-tête

| Commande | Rôle |
|---|---|
| `PLAY` | Démarre ou arrête la lecture avec l'horloge interne |
| BPM | Tempo interne, de 20 à 300 |
| `INT` / `EXT` | Horloge interne, ou synchronisation sur une horloge MIDI reçue |
| `CLOCK OUT` | Envoie l'horloge MIDI et les messages Start, Continue et Stop. Seulement en `INT`. |
| `LAYOUT` | Ouvre le [mode Layout](#mode-layout) |
| `KEY MIDI CH` | Les notes reçues sur ce canal choisissent la tonalité |
| `DEG MIDI CH` | Les touches blanches reçues sur ce canal choisissent le degré : do = I, ré = II, jusqu'à si = VII |
| `ALL NOTES OFF` | Coupe toutes les notes en cours |

À droite s'affichent la position (mesure, temps, double croche), l'état de la
lecture et le pas en cours de chaque motif. `EXT WAIT` signifie qu'aucune horloge
externe n'est reçue.

## Harmony

L'anneau extérieur de la roue choisit la tonalité (cycle des quintes) et l'anneau
intérieur le degré, de I à VII. L'accord joué est écrit sous la roue.

| Commande | Rôle |
|---|---|
| `MODE` | `Diatonic` : l'accord est construit avec les notes de la gamme. `Chromatic` : son type est fixe, quelle que soit la gamme. |
| `SCALES` | Gamme du mode Diatonic. Ignorée en Chromatic, où la tonalité est majeure. |
| `COLORS` | Richesse ou type de l'accord |
| `11TH` | Ajoute ou retire la 11e des accords de 13e |

- **Gammes** : Major, Dorian, Phrygian, Lydian, Mixolydian, Minor (Aeolian),
  Locrian, Gypsy Min, Harmonic Minor, Minor Pentatonic, Whole Tone, Tonic 2nds,
  Tonic 3rds, Tonic 4ths, Tonic 6ths. Les quatre dernières n'ont que deux notes.
- **Couleurs en Diatonic** : Triads, 7ths, 9ths, 11ths, 13ths, Sus 2, Sus 4, 6ths,
  Add 9, 6/9, 7sus4, 9sus4.
- **Couleurs en Chromatic** : 34 types d'accords, classés en accords de base,
  septièmes et sixtes, extensions et altérations.

Quand [Harmony Seq](#harmony-seq) joue un accord, il choisit le degré et le type
d'accord. `COLORS` est alors désactivé, sauf si un pas est sélectionné.

## Motif 1 et Motif 2

Chaque motif joue une note à la fois, en combinant un
[pattern](#pattern-editor) (quelles notes) et un [rythme](#rhythm-editor)
(quand). Le Pattern Editor et le Rhythm Editor montrent le motif de l'onglet
ouvert : bleu pour Motif 1, orange pour Motif 2.

| Commande | Rôle |
|---|---|
| `ON` | Active le motif |
| `MIDI CH` | Canal de sortie |
| `VARIATION` | Ordre de lecture du pattern |
| `VELOCITY` | Vélocité générale, de 1 à 127 : curseur en haut à droite, valeur après le nom |
| `ACCENT` | Façon de calculer la vélocité de chaque note |
| `HUMANIZE` | Variation aléatoire de la vélocité. Agit seulement avec l'accent `Humanized`. |
| `SOURCE` | Notes disponibles, voir [Notes des motifs](#notes-des-motifs) |
| `REGISTER` | Hauteur générale, de -2 à +2 |

| `VARIATION` | Lecture |
|---|---|
| `Forward` | Du premier au dernier pas |
| `Reverse` | Du dernier au premier |
| `Ping-pong` | Aller-retour |
| `Ping-pong hold` | Aller-retour en répétant le premier et le dernier pas |
| `Odds / evens` | Un pas sur deux à partir du 2e, puis les autres |
| `Random` | Ordre aléatoire |

| `ACCENT` | Vélocité |
|---|---|
| `Rhythm` | Celle de chaque pas du Rhythm Editor, dosée par `VELOCITY` |
| `Humanized` | Comme `Rhythm`, avec la variation de `HUMANIZE` |
| `Motif fixed` | Toujours `VELOCITY` |
| `H-L (2)` à `H-L-H-L-H-L-L-L (8)` | Cycle d'accents : `H` = `VELOCITY`, `L` = 55 % de `VELOCITY` |

### Notes des motifs

`SOURCE` choisit les notes dans lesquelles Motif 1 et Motif 2 piochent. Elles
dépendent aussi du `MODE` choisi dans Harmony :

| `SOURCE` | `MODE` Diatonic | `MODE` Chromatic |
|---|---|---|
| `CHORD` | Notes de l'accord | Notes de l'accord |
| `SCALE` | Gamme choisie, à partir de la tonique | Gamme qui suit l'accord, à partir de sa fondamentale |
| `CHROMATIC` | Les 12 demi-tons, à partir de la note de l'accord la plus basse du registre | Identique |

#### Gamme qui suit l'accord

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

## Pattern Editor

Chaque barre est un pas : sa hauteur choisit la note parmi celles de `SOURCE`, sa
largeur la durée (gate). Le pas en cours est jaune.

| Action | Effet |
|---|---|
| Glisser verticalement | Change la note |
| Glisser horizontalement | Change la durée. `Maj` ou le bord droit de la barre règle directement la durée. |
| Menu | Charge un pattern : 20 patterns d'usine, puis User 21 à 40. Rechoisir un pattern annule ses modifications. |
| `LENGTH` | Nombre de pas joués, de 1 à 16 |
| `SAVE` | Ouvre un menu pour choisir l'emplacement User où enregistrer le pattern. Inactif quand Perlin Noise remplace les notes. |

La hauteur maximale dépend de la source : 20 pour `CHORD`, 40 pour `SCALE` et 60
pour `CHROMATIC`. Les emplacements User sont communs aux deux motifs.

Modifier un pattern crée une copie propre au motif affiché, signalée par un
astérisque (`Root Pivot *`). L'original ne change pas : `SAVE` enregistre la copie
dans l'emplacement choisi, et choisir un pattern dans le menu l'abandonne. Les
durées d'un pattern d'usine restent réglées par motif, sans astérisque.

Le pattern n'avance que sur les notes jouées. Avec un pattern et un rythme de
longueurs différentes, la combinaison évolue avant de se répéter.

## Rhythm Editor

La roue montre les pas du rythme, dans le sens horaire à partir du haut. La
longueur d'un rayon est la vélocité du pas.

| Action | Effet |
|---|---|
| Glisser depuis un pas vers le centre | Règle sa vélocité |
| `Maj` + clic sur un pas | Alterne note, liaison et silence. Une liaison prolonge la note précédente. |
| `Option` + clic sur un pas | Répète la note 1 à 4 fois dans le pas (ratchet) |
| Clic à gauche ou à droite du centre, ou molette | Change `DIVISION`, la durée d'un pas |
| `Option` + clic au centre | Vélocité des répétitions : égale (`=`), montante (`UP`) ou descendante (`DN`) |

| Commande | Rôle |
|---|---|
| `NORMAL` | Rythme dessiné à la main |
| `EUCLIDEAN` | Répartit `BEATS` notes le plus régulièrement possible sur `LENGTH` pas |
| `ROTATE` | Tourne le rythme : positif dans le sens horaire, négatif dans l'autre |
| `BEATS` | Nombre de notes du mode Euclidean |
| `LENGTH` | Nombre de pas, de 4 à 32 |
| Menu | Charge aussitôt un des 40 rythmes, communs aux deux motifs |
| `SAVE` | Ouvre un menu pour choisir l'emplacement où enregistrer le rythme. Inactif quand la modulation change de rythme. |

Repasser de `EUCLIDEAN` à `NORMAL` garde le rythme calculé, pour le retoucher.

`[USED]` signale un emplacement enregistré et `[----]` un emplacement vide, qui
remet l'éditeur à ses valeurs de départ. Un astérisque (`[USED] User 3 *`)
signale des modifications non enregistrées. Rechoisir l'emplacement les annule,
en choisir un autre les remplace : utiliser `SAVE` avant pour les garder.

`SAVE` propose tous les emplacements, celui affiché étant coché. L'éditeur passe
sur l'emplacement choisi, et le précédent garde sa version enregistrée. Choisir
un emplacement `[USED]` remplace son contenu.

## Bass

![Module Bass](docs/images/bass.png)

| Commande | Rôle |
|---|---|
| `ON` | Active la basse |
| Menu et `SAVE` | 20 emplacements, qui fonctionnent comme ceux du Rhythm Editor |
| `MIDI CH` | Canal de sortie |
| `POSITION` | Registre, de C1-B2 à C4-B5 |
| `TYPE` | Notes jouées : fondamentale seule (`Root`), avec l'octave, la quinte, ou les deux |
| `SOURCE` | Point de départ et notes permises, voir [Notes de la basse](#notes-de-la-basse) |
| `DIV` | Durée d'un pas |

Dans la grille :

| Zone | Action |
|---|---|
| Case numérotée | Clic : active ou coupe le pas |
| Barre | Glisser verticalement : vélocité. Glisser le bord droit : durée, jusque sur les pas suivants. Double-clic : valeurs initiales. |
| Rangée du haut | Clic : choisit un modificateur. Clic droit ou double-clic : le retire. |
| Ligne du bas | Glisser la poignée : longueur du pattern, de 1 à 16 pas |

| Modificateur | Effet sur le pas |
|---|---|
| Transpose | Décale les notes de -24 à +24 demi-tons, puis les ramène aux notes permises par `SOURCE` |
| Slide | Glisse de -24 à +24 demi-tons par pitch bend, jusqu'à une note permise par `SOURCE`. L'instrument doit être réglé sur ±24 demi-tons. |
| Chord | Joue l'accord entier, une moitié de ses notes (`Voicing`) ou un renversement |
| Lowest / Highest | Joue seulement la note la plus basse ou la plus haute de l'accord |
| Step Divider | Répète la note 2, 3 ou 4 fois, à vélocité égale, montante (`Rise`) ou descendante (`Fall`) |
| Down / Up | Égrène l'accord vers l'aigu ou vers le grave. `Lo` et `Hi` n'en gardent qu'une moitié, `Inv` le renverse. |

### Notes de la basse

| `SOURCE` | Départ | Notes permises |
|---|---|---|
| `KEY` | Tonique | Toutes |
| `CHORD` | Fondamentale de l'accord | Notes de l'accord |
| `SCALE` | Fondamentale de l'accord | [Même gamme que les motifs](#notes-des-motifs), plus les notes de l'accord |
| `CHROMATIC` | Fondamentale de l'accord | Toutes |

Avec `CHORD` et `SCALE`, une note hors de la source est remplacée par la plus
proche ; à égale distance, dans le sens de la transposition. En do majeur, sur
l'accord de ré mineur, +4 donne fa# avec `CHROMATIC`, sol avec `SCALE` et fa avec
`CHORD`. La quinte de `TYPE` suit la même règle. Deux transpositions voisines
peuvent donc jouer la même note.

Dans les sessions et les emplacements enregistrés avant la version 0.8.0, `CHORD`
devient `CHROMATIC` : le son ne change pas.

## Pad

![Module Pad](docs/images/pad.png)

Le Pad tient l'accord et le rejoue quand il change. Le clavier montre les notes
jouées.

| Commande | Rôle |
|---|---|
| `ON` | Active le Pad |
| `VOICE LEADING` | Choisit le renversement qui déplace le moins les voix depuis l'accord précédent. `INVERSION` est alors ignoré. |
| `MIDI CH` | Canal de sortie |
| `VOICING` | Disposition des notes de l'accord |
| `INVERSION` | Note de basse : position fondamentale, puis 1er, 2e et 3e renversement |
| `REGISTER` | Décalage de -2 à +2 octaves |
| `STRUM` | Joue les notes l'une après l'autre, du grave à l'aigu |
| `GROUP` | Avec `STRUM`, joue d'abord trois notes ensemble, puis les autres une à une |
| `DIV` | Temps entre deux notes de `STRUM` |
| `VELOCITY` | Vélocité, de 1 à 127 : curseur en haut à droite, valeur après le nom |

| `VOICING` | Disposition |
|---|---|
| `Close` | Notes serrées |
| `Spread` | Basse une octave plus bas, reste de l'accord étalé |
| `Open` | Tierce et septième montées d'une octave |
| `Drop 2`, `Drop 3`, `Drop 2 & 3` | 2e et/ou 3e voix en partant du haut descendues d'une octave |
| `Shell` | Fondamentale, septième et tierce, sans la quinte |
| `Rootless A`, `Rootless B` | Sans fondamentale à partir de l'accord de 7e ; commence sur la tierce (A) ou la septième (B) |
| `Quartal` | Quartes empilées |
| `Guitar` | Accord jouable sur une guitare en accordage standard |

Les 9e, 11e et 13e sont en général placées au-dessus de l'accord.

## Mod Matrix

Huit lignes relient une source à une destination.

| Colonne | Rôle |
|---|---|
| `SLOT` | Active la ligne |
| `SOURCE` | LFO 1 à 3, vélocité MIDI reçue, pitch bend, MIDI CC ou aftertouch |
| `DESTINATION` | Réglage modulé |
| `MIDI CC`, `MIDI CH` | Numéro et canal du contrôleur, affichés si la source ou la destination est `MIDI CC` |
| `AMOUNT` | Force : à 0 le réglage ne bouge pas, à 100 il suit entièrement la source |
| `RANGE %` | Limites basse et haute, en pourcentage de l'étendue du réglage |

| Module | Destinations |
|---|---|
| Harmony | Key, Scales, Degree, Colors |
| Pad | On, Register, Inversion, Voicing, Strum (durée entre les notes), Velocity |
| Bass | On, Position, Type, Pattern Length, Velocity |
| M1 et M2 | On, Register, Pattern, Active Pattern Pitch, Length, Variation, Division, Velocity, Active Pattern Gate, Accent, Rhythm |
| Perlin | Zoom, Roughness, Seed, Brightness, Spacing, Persistence, Resolution, X et Y (position dans l'image) |
| Externe | MIDI CC, envoyé sur la sortie MIDI |

`Active Pattern Pitch` pousse les notes du pattern vers le grave ou l'aigu, et
`Active Pattern Gate` change leur durée. `Rhythm` parcourt les 40 rythmes ; un
emplacement vide laisse le rythme en cours.

## LFO 1, 2 et 3

![Module LFO](docs/images/lfo.png)

Un LFO n'agit que s'il est choisi comme source dans la Mod Matrix.

La valeur de chaque curseur s'affiche après son nom. La molette la règle plus
finement.

Le scope à droite montre la forme sur un cycle, de 0 à 100 %, avec sa durée. La
ligne blanche suit la lecture et le point indique le niveau réel. La courbe tient
compte de `PROBABILITY` et de `MOD SOURCE` ; la forme d'origine reste en
filigrane. Le scope affiche plusieurs cycles, 8 au plus, si la forme est `Random`,
si `PROBABILITY` est entre 1 et 99, ou si `MOD SOURCE` est un LFO plus lent.

| Commande | Rôle |
|---|---|
| `SHAPE` | Sine, Triangle, Ramp, Saw, Square, Pulse, Random, ou un des 40 patterns du Pattern Editor |
| `PULSE WIDTH` | Largeur de l'impulsion, pour la forme Pulse |
| `LENGTH` | Remplace `PULSE WIDTH` quand la forme est un pattern : nombre de pas lus |
| `MODE` | `FREE` : continu. `RETRIGGER` : repart au début à chaque `PLAY`. `SYNC` : calé sur les mesures, arrêté avec la lecture. |
| `RATE` | Vitesse, de 0,01 à 20 Hz, ou de 64 mesures à 1/16 de mesure en `SYNC` |
| `PROBABILITY` | Chance que chaque cycle soit joué |
| `MOD SOURCE` | Source qui module l'amplitude de ce LFO : un autre LFO ou un contrôle MIDI |
| `AMPLITUDE` | Force de cette modulation |
| `MOD PHASE` | Décalage de phase, si la source est un autre LFO |
| `MIDI CC`, `MIDI CH` | Remplacent `MOD PHASE` si la source est MIDI : numéro et canal du contrôleur |

## Perlin Noise

![Module Perlin Noise](docs/images/perlin.png)

Remplace les notes des patterns par des courbes tirées d'une image de bruit, plus
continues qu'un tirage au hasard. Glisser dans l'image pour s'y déplacer : la
ligne bleue donne les notes de Motif 1, la ligne orange celles de Motif 2.

| Commande | Rôle |
|---|---|
| `ON` | Active le module |
| `M1`, `M2` | Motifs concernés. Choisir un pattern dans le Pattern Editor désactive celui du motif affiché. |
| Curseurs | Le nom et la valeur s'affichent au-dessus. La molette règle la valeur plus finement. |
| `ZOOM` | Bas : courbes douces. Haut : grands écarts entre les pas. |
| `SPC` | Écart entre les deux lignes. À 0, les deux motifs lisent la même courbe. À 100, Motif 2 lit le bas de l'image. |
| `RUFF` | Contraste entre les notes graves et aiguës |
| `PER` | Quantité de petits détails |
| `LUM` | Luminosité : plus elle est basse, plus les notes sont graves |
| `SEED` | Change l'image, de 0 à 999 |
| `RES` | Largeur de l'image lue par les 16 pas. Bas : courbes douces. Haut : courbes plus agitées. Règle aussi la finesse de l'affichage. |

## Harmony Seq

L'onglet **Harmony Seq** fait évoluer les accords pendant la lecture. Le menu à
droite choisit le mode :

- **Chords Sequencer** (par défaut) : joue les accords que vous placez sur les pas.
- **Harmonic Engine 2** : choisit des accords complets, avec emprunts,
  dominantes secondaires et substitutions tritoniques, et apprend de vos
  préférences. C'est un portage du patch Max for v8 du même nom.

`ON` active le séquenceur. Avec Harmonic Engine 2, `HOLD` fige l'accord en cours.
Les accords s'affichent en bas : les pas pour Chords Sequencer, l'accord en cours et
les suivants pour Harmonic Engine 2. Un degré joué à la main (roue ou MIDI)
sonne jusqu'au prochain changement d'accord ; Harmonic Engine 2 en fait son nouveau point de départ.

### Quand l'accord change

| Réglage | Rôle | Valeurs |
|---|---|---|
| `DIV (BARS)` | Durée d'un pas, en mesures | 1 à 32 |
| `STEPS` | Nombre de pas dans le cycle | 1 à 16 |
| `PULSES` | Harmonic Engine 2 : nombre de pas où l'accord change | 1 à 16 |
| `ROT` | Harmonic Engine 2 : décale ces changements dans le cycle | 0 à 15 |

Un cycle dure `DIV` × `STEPS` mesures.

**Chords Sequencer** : chaque pas rempli change l'accord, un pas vide garde le
précédent. Le pas actuel est en vert.

**Harmonic Engine 2** : les `PULSES` sont réparties le plus régulièrement possible sur
les `STEPS` (rythme euclidien). Un point plein change l'accord, un point vide le garde
et le point blanc est le pas actuel.

| `DIV` | `STEPS` | `PULSES` | Résultat |
|---|---|---|---|
| 1 | 4 | 4 | Un accord par mesure |
| 2 | 4 | 4 | Un accord toutes les 2 mesures |
| 1 | 4 | 2 | Un accord toutes les 2 mesures |
| 1 | 8 | 3 | 3 accords sur 8 mesures, de durées inégales |

Si `PULSES` est égal ou supérieur à `STEPS`, l'accord change à chaque pas et
`ROT` n'a aucun effet.

### Remplir les pas (Chords Sequencer)

1. Cliquer sur un pas : son contour devient orange.
2. Choisir un degré sur la roue. Le pas prend ce degré, avec `MODE`, `COLORS` et
   `11TH` du panneau Harmony. Modifier ces menus change ensuite l'accord du pas.
3. Pour changer la tonalité ou la gamme de ce pas seulement, utiliser l'anneau
   extérieur de la roue ou `SCALES`. Le degré s'écrit alors `G: II`.
4. Cliquer sur le pas suivant, ou de nouveau sur le même pas pour terminer.

| Commande | Rôle |
|---|---|
| `COPY` | Copie le pas sélectionné, ou tous les accords si aucun pas n'est sélectionné |
| `PASTE` | Colle les accords copiés à partir du pas sélectionné, sinon du premier |
| `CLEAR` | Vide le pas sélectionné ou toute la séquence |

Un pas vide garde l'accord précédent. Les pas sont enregistrés avec le projet.

Sans pas sélectionné, la tonalité et `SCALES` s'appliquent à tous les pas qui n'ont
pas les leurs. Un pas réglé de nouveau sur la tonalité et la gamme générales
recommence à les suivre.

**Depuis Harmonic Engine 2** : Maj+clic sur un accord du cadre du bas le copie (contour
orange), puis repasser sur `Chords Sequencer` et appuyer sur `PASTE`, qui affiche le
nombre d'accords copiés. Un second Maj+clic retire un accord, un clic simple efface
tout. Un accord choisi puis joué reste copié, et les accords sont collés dans l'ordre
de la progression. La séquence s'allonge si
besoin pour les contenir.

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

## Mode Layout

`LAYOUT` permet de réorganiser l'interface. La disposition est enregistrée avec
les réglages.

| Action | Effet |
|---|---|
| Glisser un élément | Le déplace, aligné sur une grille de 8 pixels |
| Glisser son coin inférieur droit | Le redimensionne |
| `Option` pendant le glissement | Ignore la grille |
| Clic droit | Change sa couleur |
| Panneau d'attributs | Règle précisément la position, la taille, la couleur et l'aspect des boutons `-` et `+` |
| `Réinitialiser le layout` | Après confirmation, remet la disposition d'origine de la version installée, sans toucher aux réglages, aux motifs ni au MIDI |

Décocher `LAYOUT` pour revenir à l'utilisation normale.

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
