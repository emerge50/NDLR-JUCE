#pragma once

#include "HarmonicEngine2.h"
#include "HarmonyData.h"
#include "RhythmUtilities.h"

#include <array>
#include <cstdint>

// Séquenceur harmonique : un rythme euclidien commun à deux modes.
//  - Chords Sequencer : chaque pas contient un accord choisi par l'utilisateur.
//    Un pas sans impulsion ou sans accord garde l'accord précédent.
//  - Harmonic Engine 2 : chaque impulsion demande un accord au moteur.
namespace ndlr::sequencer
{
inline constexpr int maxSteps = 16;
inline constexpr int previewLength = 8;

// Accord d'un pas, dans un entier (atomiques, sauvegarde) :
//  - emptyStep : pas d'accord ;
//  - 0..127 : accord de Harmonic Engine 2 (ndlr::harmonic::encodeChord) ;
//  - à partir de 128 : degré et couleur du panneau Harmony.
// S'y ajoute tonalityUnit * (1 + tonalité + 12 * gamme) si le pas a sa propre
// tonalité et sa propre gamme ; sinon il suit celles du panneau Harmony.
inline constexpr int emptyStep = -1;

inline constexpr int tonalityUnit = 2048;
[[nodiscard]] constexpr int baseChord (int code) noexcept
{
    return code < 0 ? code : code % tonalityUnit;
}
[[nodiscard]] constexpr bool hasOwnTonality (int code) noexcept { return code >= tonalityUnit; }
[[nodiscard]] constexpr int stepRoot (int code) noexcept { return (code / tonalityUnit - 1) % 12; }
[[nodiscard]] constexpr int stepScale (int code) noexcept { return (code / tonalityUnit - 1) / 12; }
[[nodiscard]] constexpr int withTonality (int code, int root, int scale) noexcept
{
    return baseChord (code) + tonalityUnit * (1 + root + 12 * scale);
}
// Accord de Harmonic Engine 2, avec ou sans tonalité propre.
[[nodiscard]] constexpr bool isEngineChord (int code) noexcept
{
    return ndlr::harmonic::isValidChord (baseChord (code));
}

struct PanelChord
{
    int degree = 0;         // 0..6
    int colourMode = 0;     // ndlr::harmony::ColourMode
    int type = 0;           // couleur diatonique ou type chromatique
    bool eleventh = true;
};

[[nodiscard]] constexpr int encodePanelChord (const PanelChord& chord) noexcept
{
    return 128 + chord.degree + 8 * chord.colourMode + 16 * (chord.eleventh ? 1 : 0) + 32 * chord.type;
}
[[nodiscard]] constexpr PanelChord panelChordOf (int code) noexcept
{
    const auto bits = baseChord (code) - 128;
    return { bits % 8, bits / 8 % 2, bits / 32, bits / 16 % 2 != 0 };
}
[[nodiscard]] constexpr bool isPanelChord (int code) noexcept
{
    if (baseChord (code) < 128) return false;
    const auto chord = panelChordOf (code);
    return chord.degree < 7
        && chord.type < static_cast<int> (chord.colourMode == ndlr::harmony::colourModeChromatic
                                              ? ndlr::harmony::chromaticChords.size()
                                              : ndlr::harmony::colourNames.size());
}
[[nodiscard]] constexpr bool isStepChord (int code) noexcept
{
    return (isEngineChord (code) || isPanelChord (code))
        && (! hasOwnTonality (code)
            || stepScale (code) < static_cast<int> (ndlr::harmony::scaleNames.size()));
}
[[nodiscard]] constexpr int stepDegree (int code) noexcept
{
    return isPanelChord (code) ? panelChordOf (code).degree : ndlr::harmonic::degreeOf (baseChord (code)).step;
}

using StepChords = std::array<int, maxSteps>;
[[nodiscard]] constexpr StepChords emptySteps() noexcept
{
    StepChords result {};
    for (auto& chord : result) chord = emptyStep;
    return result;
}

struct Settings
{
    bool enabled = false;
    bool hold = false;          // Harmonic Engine 2 seulement
    int gridBars = 1;           // durée d'un pas du rythme, en mesures (1..32)
    int steps = 4;
    int pulses = 4;
    int rotation = 0;
    StepChords chords = emptySteps();
    int manualStep = -1;        // pas modifié par le dernier degré choisi à la main
    // Harmonic Engine 2 choisit les accords à la place des pas.
    bool useHarmonicEngine = false;
    int seed = 1;
    ndlr::harmonic::Settings harmonic;
    int harmonicLoop = 0;       // progression verrouillée : 0 = non, sinon 2..8 accords
};

[[nodiscard]] inline uint32_t seedState (int seed) noexcept
{
    const auto state = static_cast<uint32_t> (seed) * 2654435761u + 0x9e3779b9u;
    return state == 0 ? 1u : state;
}

[[nodiscard]] constexpr int stepAt (const Settings& settings, int64_t boundary) noexcept
{
    const auto steps = settings.steps < 1 ? 1 : settings.steps > maxSteps ? maxSteps : settings.steps;
    const auto step = static_cast<int> (boundary % steps);
    return step < 0 ? step + steps : step;
}

// Rythme propre du séquenceur : un pas euclidien par grille.
[[nodiscard]] inline bool isPulse (const Settings& settings, int64_t boundary) noexcept
{
    const auto steps = settings.steps < 1 ? 1 : settings.steps > maxSteps ? maxSteps : settings.steps;
    const auto pattern = ndlr::rhythm::euclidean (steps, settings.pulses, settings.rotation);
    return pattern[static_cast<size_t> (stepAt (settings, boundary))] != 0;
}

// Vrai si l'accord change à cette frontière en mode Chords Sequencer.
[[nodiscard]] inline bool changesChord (const Settings& settings, int64_t boundary) noexcept
{
    return isPulse (settings, boundary)
        && isStepChord (settings.chords[static_cast<size_t> (stepAt (settings, boundary))]);
}

// Pas dont l'accord sonne à cette position, -1 si aucun n'a encore été joué.
[[nodiscard]] inline int soundingStep (const Settings& settings, int64_t boundary) noexcept
{
    for (auto back = 0; back < maxSteps && boundary - back >= 0; ++back)
        if (changesChord (settings, boundary - back))
            return stepAt (settings, boundary - back);
    return -1;
}
}
