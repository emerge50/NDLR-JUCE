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

// Les nouvelles couleurs s'ajoutent à la fin : l'index est sauvegardé dans
// les états, l'insérer ailleurs imposerait une migration.
inline constexpr std::array<const char*, 11> colourNames {{
    "Triads", "7ths", "9ths", "11ths", "13ths", "Sus 4",
    "6ths & 7ths", "Minor 7ths & 9ths", "Suspended 4ths, 7ths & 9ths",
    "Dominant 7ths", "Sus 2"
}};

// Couleurs à intervalles fixes depuis la fondamentale du degré, indépendantes
// de la gamme (-1 = fin, ligne commençant par -1 = couleur non chromatique).
inline constexpr std::array<std::array<int, 6>, 11> chromaticColourIntervals {{
    {{ -1, -1, -1, -1, -1, -1 }},  // Triads
    {{ -1, -1, -1, -1, -1, -1 }},  // 7ths
    {{ -1, -1, -1, -1, -1, -1 }},  // 9ths
    {{ -1, -1, -1, -1, -1, -1 }},  // 11ths : 11e augmentée si la tierce est majeure
    {{ -1, -1, -1, -1, -1, -1 }},  // 13ths : 7 notes de la gamme empilées en tierces, 11e augmentée si la tierce est majeure, 13e majeure si elle est mineure
    {{ -1, -1, -1, -1, -1, -1 }},  // Sus 4 : fondamentale, 4e et 5e de la gamme
    {{ -1, -1, -1, -1, -1, -1 }},  // 6ths & 7ths
    {{ 0, 3, 7, 10, 14, -1 }},     // Minor 7ths & 9ths
    {{ 0, 5, 7, 10, 14, -1 }},     // Suspended 4ths, 7ths & 9ths
    {{ -1, -1, -1, -1, -1, -1 }},  // Dominant 7ths : voir dominantColourIntervals
    {{ -1, -1, -1, -1, -1, -1 }}   // Sus 2 : fondamentale, 2e et 5e de la gamme
}};

inline constexpr int colour11ths = 3;
inline constexpr int colour13ths = 4;
inline constexpr int colourDominant7ths = 9;

[[nodiscard]] constexpr bool isDominantColour (int colour) noexcept
{
    return colour == colourDominant7ths;
}

// Intervalles (depuis la fondamentale du degré) de la couleur Dominant 7ths.
// Seule la 7e mineure est imposée ; la tierce et la quinte sont prises dans
// la gamme : 3e et 5e note de la gamme depuis le degré pour une gamme à
// 7 notes (C Minor : Eb et G ; C Locrian : Eb et Gb), sinon par préférence
// tierce majeure puis mineure, quinte juste puis #5 puis b5.
// Une note absente de la gamme retombe sur la tierce majeure / quinte juste.
// Résultat : { 0, tierce, quinte, 10 }.
[[nodiscard]] inline std::array<int, 4> dominantColourIntervals (
    const Scale& scale, int keyClass, int degree) noexcept
{
    degree = ((degree % scale.length) + scale.length) % scale.length;
    const auto rootClass = (keyClass + scale.intervals[static_cast<size_t> (degree)]) % 12;
    std::array<bool, 12> inScale {};
    for (auto i = 0; i < scale.length; ++i)
        inScale[static_cast<size_t> (((keyClass + scale.intervals[static_cast<size_t> (i)]
                                       - rootClass) % 12 + 12) % 12)] = true;
    const auto fromScale = [&] (int steps, int low, int high,
                                std::initializer_list<int> preferences)
    {
        if (scale.length == 7)
        {
            const auto interval = ((scale.intervals[static_cast<size_t> ((degree + steps) % 7)]
                                    + keyClass - rootClass) % 12 + 12) % 12;
            if (interval >= low && interval <= high)
                return interval;
        }
        for (const auto candidate : preferences)
            if (inScale[static_cast<size_t> (candidate)])
                return candidate;
        return *preferences.begin();
    };
    const auto third = fromScale (2, 3, 4, { 4, 3 });
    const auto fifth = fromScale (4, 6, 8, { 7, 8, 6 });
    return {{ 0, third, fifth, 10 }};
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
}
