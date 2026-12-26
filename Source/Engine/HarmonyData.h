#pragma once

#include <array>

namespace ndlr::harmony
{
struct Scale
{
    std::array<int, 8> intervals;
    int length;
};

inline constexpr std::array<const char*, 15> scaleNames {{
    "Major", "Dorian", "Phrygian", "Lydian", "Mixolydian",
    "Minor (Aeolian)", "Locrian", "Gypsy Min", "Harmonic Minor",
    "Minor Pentatonic", "Whole Tone", "Tonic 2nds", "Tonic 3rds",
    "Tonic 4ths", "Tonic 6ths"
}};

// Deux modes d'enrichissement (harmony.colourMode) :
//  - Diatonique : la couleur choisit un niveau d'enrichissement et toutes les
//    notes sont prises dans la gamme active, empilées depuis le degré.
//  - Chromatique : la couleur est un type d'accord fixe, transposé sur la
//    fondamentale du degré (la gamme ne donne que la fondamentale).
enum ColourMode { colourModeDiatonic = 0, colourModeChromatic = 1 };

inline constexpr std::array<const char*, 2> colourModeNames {{ "Diatonic", "Chromatic" }};

// Couleurs diatoniques. L'index est sauvegardé (harmony.type) : ajouter à la
// fin, sinon prévoir une migration (harmonyColourVersion).
enum DiatonicColour
{
    diatonicTriads = 0, diatonic7ths, diatonic9ths, diatonic11ths, diatonic13ths,
    diatonicSus2, diatonicSus4, diatonic6ths, diatonicAdd9, diatonic6And9,
    diatonic7Sus4, diatonic9Sus4
};

inline constexpr std::array<const char*, 12> colourNames {{
    "Triads", "7ths", "9ths", "11ths", "13ths", "Sus 2", "Sus 4",
    "6ths", "Add 9", "6/9", "7sus4", "9sus4"
}};

// Rangs dans la gamme depuis le degré (gamme à 7 notes). Un rang >= 7 est une
// extension (9e, 11e, 13e) que le Pad place au-dessus de l'accord de base.
inline constexpr std::array<std::array<int, 7>, 12> diatonicColourSteps {{
    {{ 0, 2, 4, -1, -1, -1, -1 }},   // Triads
    {{ 0, 2, 4, 6, -1, -1, -1 }},    // 7ths
    {{ 0, 2, 4, 6, 8, -1, -1 }},     // 9ths
    {{ 0, 2, 4, 6, 8, 10, -1 }},     // 11ths
    {{ 0, 2, 4, 6, 8, 10, 12 }},     // 13ths (rang 10 = 11e, optionnel)
    {{ 0, 1, 4, -1, -1, -1, -1 }},   // Sus 2
    {{ 0, 3, 4, -1, -1, -1, -1 }},   // Sus 4
    {{ 0, 2, 4, 5, -1, -1, -1 }},    // 6ths
    {{ 0, 2, 4, 8, -1, -1, -1 }},    // Add 9
    {{ 0, 2, 4, 5, 8, -1, -1 }},     // 6/9
    {{ 0, 3, 4, 6, -1, -1, -1 }},    // 7sus4
    {{ 0, 3, 4, 6, 8, -1, -1 }}      // 9sus4
}};

// Types d'accords chromatiques, en demi-tons depuis la fondamentale.
// Un intervalle >= 12 est une extension placée au-dessus par le Pad.
// L'index est sauvegardé (harmony.chromaticType) : ajouter à la fin.
struct ChromaticChord
{
    const char* menuName;   // texte du menu COLORS
    const char* symbol;     // suffixe du nom d'accord (C + symbol)
    int group;              // index dans chromaticGroupNames
    std::array<int, 7> intervals;
};

inline constexpr std::array<const char*, 4> chromaticGroupNames {{
    "Basic chords", "Sevenths & sixths", "Extensions", "Alterations"
}};

inline constexpr int chromaticEleventh = 17;
inline constexpr std::array<ChromaticChord, 34> chromaticChords {{
    { "Major",      "",          0, {{ 0, 4, 7, -1, -1, -1, -1 }} },
    { "Minor",      "m",         0, {{ 0, 3, 7, -1, -1, -1, -1 }} },
    { "aug",        "aug",       0, {{ 0, 4, 8, -1, -1, -1, -1 }} },
    { "dim",        "dim",       0, {{ 0, 3, 6, -1, -1, -1, -1 }} },
    { "sus2",       "sus2",      0, {{ 0, 2, 7, -1, -1, -1, -1 }} },
    { "sus4",       "sus4",      0, {{ 0, 5, 7, -1, -1, -1, -1 }} },
    { "5",          "5",         0, {{ 0, 7, -1, -1, -1, -1, -1 }} },
    { "maj7",       "maj7",      1, {{ 0, 4, 7, 11, -1, -1, -1 }} },
    { "7",          "7",         1, {{ 0, 4, 7, 10, -1, -1, -1 }} },
    { "m7",         "m7",        1, {{ 0, 3, 7, 10, -1, -1, -1 }} },
    { "m(maj7)",    "m(maj7)",   1, {{ 0, 3, 7, 11, -1, -1, -1 }} },
    { "m7(b5)",     "m7(b5)",    1, {{ 0, 3, 6, 10, -1, -1, -1 }} },
    { "dim7",       "dim7",      1, {{ 0, 3, 6, 9, -1, -1, -1 }} },
    { "6",          "6",         1, {{ 0, 4, 7, 9, -1, -1, -1 }} },
    { "m6",         "m6",        1, {{ 0, 3, 7, 9, -1, -1, -1 }} },
    { "6/9",        "6/9",       1, {{ 0, 4, 7, 9, 14, -1, -1 }} },
    { "add9",       "add9",      2, {{ 0, 4, 7, 14, -1, -1, -1 }} },
    { "m(add9)",    "m(add9)",   2, {{ 0, 3, 7, 14, -1, -1, -1 }} },
    { "maj9",       "maj9",      2, {{ 0, 4, 7, 11, 14, -1, -1 }} },
    { "9",          "9",         2, {{ 0, 4, 7, 10, 14, -1, -1 }} },
    { "m9",         "m9",        2, {{ 0, 3, 7, 10, 14, -1, -1 }} },
    { "9sus4",      "9sus4",     2, {{ 0, 5, 7, 10, 14, -1, -1 }} },
    { "maj11",      "maj11",     2, {{ 0, 4, 7, 11, 14, 17, -1 }} },
    { "m11",        "m11",       2, {{ 0, 3, 7, 10, 14, 17, -1 }} },
    { "maj13",      "maj13",     2, {{ 0, 4, 7, 11, 14, 17, 21 }} },
    { "13",         "13",        2, {{ 0, 4, 7, 10, 14, 17, 21 }} },
    { "m13",        "m13",       2, {{ 0, 3, 7, 10, 14, 17, 21 }} },
    { "7(#5)",      "7(#5)",     3, {{ 0, 4, 8, 10, -1, -1, -1 }} },
    { "7(b5)",      "7(b5)",     3, {{ 0, 4, 6, 10, -1, -1, -1 }} },
    { "7(b9)",      "7(b9)",     3, {{ 0, 4, 7, 10, 13, -1, -1 }} },
    { "7(#9)",      "7(#9)",     3, {{ 0, 4, 7, 10, 15, -1, -1 }} },
    { "maj7(#11)",  "maj7(#11)", 3, {{ 0, 4, 7, 11, 18, -1, -1 }} },
    { "maj9(#11)",  "maj9(#11)", 3, {{ 0, 4, 7, 11, 14, 18, -1 }} },  // maj11 à 11e augmentée
    { "maj13(#11)", "maj13(#11)", 3, {{ 0, 4, 7, 11, 14, 18, 21 }} }
}};

// Accords de 13e : leur 11e (juste ou augmentée) n'est jouée que si
// harmony.eleventh est actif.
[[nodiscard]] constexpr bool isChromaticThirteenth (int index) noexcept
{
    return chromaticChords[static_cast<size_t> (index)].intervals[6] == 21;
}

// Ordre des voicings du Pad (version 3). Le Voicing décrit l'écartement des
// voix ; l'Inversion choisit seulement la note de basse de l'accord de base.
// Les extensions (9e, 11e, 13e) sont toujours empilées au-dessus.
// Voice Leading n'est plus un voicing mais une option de jeu (pad.voiceLeading).
// Toute modification de cet ordre impose une migration dans PluginProcessor.
enum PadVoicing
{
    padClose = 0, padSpread, padOpen, padDrop2, padDrop3, padDrop2And3,
    padShell, padRootlessA, padRootlessB, padQuartal, padGuitar
};

inline constexpr std::array<const char*, 11> padVoicingNames {{
    "Close", "Spread", "Open", "Drop 2", "Drop 3", "Drop 2 & 3",
    "Shell", "Rootless A", "Rootless B", "Quartal", "Guitar"
}};

inline constexpr std::array<const char*, 4> padInversionNames {{
    "Root Position", "1st Inversion", "2nd Inversion", "3rd Inversion"
}};

inline constexpr std::array<Scale, 15> scales {{
    Scale { { 0, 2, 4, 5, 7, 9, 11, -1 }, 7 },
    Scale { { 0, 2, 3, 5, 7, 9, 10, -1 }, 7 },
    Scale { { 0, 1, 3, 5, 7, 8, 10, -1 }, 7 },
    Scale { { 0, 2, 4, 6, 7, 9, 11, -1 }, 7 },
    Scale { { 0, 2, 4, 5, 7, 9, 10, -1 }, 7 },
    Scale { { 0, 2, 3, 5, 7, 8, 10, -1 }, 7 },
    Scale { { 0, 1, 3, 5, 6, 8, 10, -1 }, 7 },
    Scale { { 0, 2, 3, 6, 7, 8, 10, -1 }, 7 },
    Scale { { 0, 2, 3, 5, 7, 8, 11, -1 }, 7 },
    Scale { { 0, 3, 5, 7, 10, -1, -1, -1 }, 5 },
    Scale { { 0, 2, 4, 6, 8, 10, -1, -1 }, 6 },
    Scale { { 0, 2, -1, -1, -1, -1, -1, -1 }, 2 },
    Scale { { 0, 4, -1, -1, -1, -1, -1, -1 }, 2 },
    Scale { { 0, 5, -1, -1, -1, -1, -1, -1 }, 2 },
    Scale { { 0, 9, -1, -1, -1, -1, -1, -1 }, 2 }
}};

// Gammes des motifs (source SCALE) en mode chromatique, depuis la fondamentale
// de l'accord. La première qui contient tout l'accord est retenue : l'ordre va
// de la plus simple à la plus altérée, et chacune a sept notes.
inline constexpr std::array<Scale, 14> chordScales {{
    Scale { { 0, 2, 4, 5, 7, 9, 11, -1 }, 7 },  // Majeure : maj, maj7, 6, sus
    Scale { { 0, 2, 4, 5, 7, 9, 10, -1 }, 7 },  // Mixolydien : 7, 9, 13, 9sus4
    Scale { { 0, 2, 3, 5, 7, 9, 10, -1 }, 7 },  // Dorien : m, m7, m6, m9
    Scale { { 0, 2, 4, 6, 7, 9, 11, -1 }, 7 },  // Lydien : maj7(#11)
    Scale { { 0, 2, 3, 5, 7, 9, 11, -1 }, 7 },  // Mineur mélodique : m(maj7)
    Scale { { 0, 2, 4, 6, 7, 9, 10, -1 }, 7 },  // Lydien dominant : 7(b5)
    Scale { { 0, 2, 4, 6, 8, 9, 11, -1 }, 7 },  // Lydien augmenté : aug
    Scale { { 0, 1, 3, 5, 6, 8, 10, -1 }, 7 },  // Locrien : dim, m7(b5)
    Scale { { 0, 2, 3, 5, 6, 8, 10, -1 }, 7 },  // Locrien 9 : m9(b5)
    Scale { { 0, 1, 3, 4, 6, 8, 10, -1 }, 7 },  // Altérée : 7(#5), 7(b9b13)
    Scale { { 0, 1, 4, 5, 7, 8, 10, -1 }, 7 },  // Phrygien dominant : 7(b9)
    Scale { { 0, 1, 3, 4, 6, 8, 9, -1 }, 7 },   // VIIe mode du mineur harmonique : dim7
    Scale { { 0, 3, 4, 6, 7, 9, 10, -1 }, 7 },  // Majeure hongroise : 7(#9)
    Scale { { 0, 1, 3, 5, 7, 8, 10, -1 }, 7 }   // Phrygien
}};

// Gamme de l'accord, en demi-tons depuis sa fondamentale. chordMask : bit n =
// note à n demi-tons ; keyOffset : fondamentale depuis la tonique (0..11).
// Un accord de la tonalité (majeure en mode chromatique) garde ses notes.
[[nodiscard]] constexpr Scale chordScale (unsigned chordMask, int keyOffset) noexcept
{
    const auto fits = [chordMask] (const Scale& scale)
    {
        auto mask = 0u;
        for (auto i = 0; i < scale.length; ++i)
            mask |= 1u << scale.intervals[static_cast<size_t> (i)];
        return (chordMask & ~mask) == 0;
    };
    const auto& key = scales[0];
    for (auto degree = 0; degree < key.length; ++degree)
    {
        if (key.intervals[static_cast<size_t> (degree)] != keyOffset)
            continue;
        auto mode = key;
        for (auto i = 0; i < key.length; ++i)
            mode.intervals[static_cast<size_t> (i)]
                = (key.intervals[static_cast<size_t> ((degree + i) % key.length)]
                   - keyOffset + 12) % 12;
        if (fits (mode))
            return mode;
    }
    for (const auto& scale : chordScales)
        if (fits (scale))
            return scale;
    return key;
}
}
