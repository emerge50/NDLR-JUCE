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
inline constexpr std::array<const char*, 10> colourNames {{
    "Triads", "7ths", "9ths", "11ths", "13ths", "Suspended",
    "6ths & 7ths", "Minor 7ths & 9ths", "Suspended 4ths, 7ths & 9ths",
    "Dominant 7ths"
}};

// Couleurs à intervalles fixes depuis la fondamentale du degré, indépendantes
// de la gamme (-1 = fin, ligne commençant par -1 = couleur non chromatique).
inline constexpr std::array<std::array<int, 6>, 10> chromaticColourIntervals {{
    {{ -1, -1, -1, -1, -1, -1 }},  // Triads
    {{ -1, -1, -1, -1, -1, -1 }},  // 7ths
    {{ -1, -1, -1, -1, -1, -1 }},  // 9ths
    {{ -1, -1, -1, -1, -1, -1 }},  // 11ths
    {{ -1, -1, -1, -1, -1, -1 }},  // 13ths : dominante, voir dominantColourIntervals
    {{ -1, -1, -1, -1, -1, -1 }},  // Suspended
    {{ -1, -1, -1, -1, -1, -1 }},  // 6ths & 7ths
    {{ 0, 3, 7, 10, 14, -1 }},     // Minor 7ths & 9ths
    {{ 0, 5, 7, 10, 14, -1 }},     // Suspended 4ths, 7ths & 9ths
    {{ -1, -1, -1, -1, -1, -1 }}   // Dominant 7ths : voir dominantColourIntervals
}};

inline constexpr int colour13ths = 4;
inline constexpr int colourDominant7ths = 9;

[[nodiscard]] constexpr bool isDominantColour (int colour) noexcept
{
    return colour == colour13ths || colour == colourDominant7ths;
}

// Intervalles (depuis la fondamentale du degré) des couleurs dominantes.
// La tierce majeure et la 7e mineure sont imposées ; la quinte, la 9e et la
// 13e (13ths seulement) sont prises dans la gamme, comme les tensions en jazz.
// Gamme à 7 notes : la 5e, la 2e et la 6e note de la gamme depuis le degré
// (C Locrian : Gb ; C Phrygian : Db et Ab). Autres gammes, par préférence :
//   quinte : 5 juste, sinon #5, sinon b5
//   9e     : 9, sinon b9, sinon #9
//   13e    : 13, sinon b13
// Une note absente de la gamme retombe sur sa forme naturelle.
// Résultat : { 0, 4, quinte, 10, 9e, 13e } (9e et 13e à -1 pour Dominant 7ths).
[[nodiscard]] inline std::array<int, 6> dominantColourIntervals (
    const Scale& scale, int keyClass, int degree, bool withTensions) noexcept
{
    degree = ((degree % scale.length) + scale.length) % scale.length;
    const auto rootClass = (keyClass + scale.intervals[static_cast<size_t> (degree)]) % 12;
    const auto scaleStep = [&] (int steps, int low, int high, int fallback)
    {
        if (scale.length != 7)
            return fallback;
        const auto pitch = scale.intervals[static_cast<size_t> ((degree + steps) % 7)];
        auto interval = ((keyClass + pitch - rootClass) % 12 + 12) % 12;
        while (interval < low) interval += 12;
        return interval <= high ? interval : fallback;
    };
    std::array<bool, 12> inScale {};
    for (auto i = 0; i < scale.length; ++i)
        inScale[static_cast<size_t> (((keyClass + scale.intervals[static_cast<size_t> (i)]
                                       - rootClass) % 12 + 12) % 12)] = true;
    const auto pick = [&inScale] (std::initializer_list<int> preferences)
    {
        for (const auto interval : preferences)
            if (inScale[static_cast<size_t> (interval % 12)])
                return interval;
        return *preferences.begin();
    };
    const auto fifth = scaleStep (4, 6, 8, pick ({ 7, 8, 6 }));
    if (! withTensions)
        return {{ 0, 4, fifth, 10, -1, -1 }};
    const auto ninth = scaleStep (1, 13, 15, pick ({ 14, 13, 15 }));
    const auto thirteenth = scaleStep (5, 20, 21, pick ({ 21, 20 }));
    // b13 et #5 sont la même note : la 13e est alors déjà jouée comme quinte.
    return {{ 0, 4, fifth, 10, ninth, thirteenth % 12 == fifth ? -1 : thirteenth }};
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
