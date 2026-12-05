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

inline constexpr std::array<const char*, 9> colourNames {{
    "Triads", "7ths", "9ths", "11ths", "13ths", "Suspended",
    "6ths & 7ths", "Minor 7ths & 9ths", "Suspended 4ths, 7ths & 9ths"
}};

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
}
