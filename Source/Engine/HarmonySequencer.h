#pragma once

#include "HarmonicEngine2.h"
#include "RhythmUtilities.h"

#include <array>
#include <cstdint>

// Séquenceur harmonique algorithmique (algorithme fonctionnel).
//
// À chaque impulsion de son rythme euclidien, il choisit le degré suivant par
// une chaîne de Markov inspirée de l'harmonie tonale :
//   repos (I, III, VI) -> préparation (II, IV) -> tension (V, VII) -> repos.
// TENSION mélange deux tables de transitions (calme / tendue), VARIATION
// mélange le résultat avec un choix uniforme. Avec PHRASE, les deux derniers
// accords de chaque phrase forment une cadence (V ou IV, puis I).
// AUTO COLOR choisit une couleur diatonique selon la fonction et la tension.
// Tout est déterministe pour une graine donnée.
namespace ndlr::sequencer
{
struct Settings
{
    bool enabled = false;
    bool hold = false;
    bool autoColour = false;
    int gridBars = 1;           // durée d'un pas du rythme, en mesures (1..32)
    int steps = 4;
    int pulses = 4;
    int rotation = 0;
    int tension = 30;           // 0..100
    int variation = 10;         // 0..100
    int phrase = 8;             // accords par phrase, 0 = sans cadence
    int seed = 1;
    // Second algorithme : Harmonic Engine 2 remplace TENSION, VARIATION,
    // PHRASE et AUTO COLOR par ses propres réglages. Rythme, HOLD et graine
    // restent communs.
    bool useHarmonicEngine = false;
    ndlr::harmonic::Settings harmonic;
    int harmonicLoop = 0;       // progression verrouillée : 0 = non, sinon 2..8 accords
};

struct Chord
{
    int degree = 0;    // 0..6
    int colour = -1;   // couleur diatonique, -1 = inchangée
    int engineChord = -1; // accord de Harmonic Engine 2, -1 = aucun
};

class HarmonySequencer
{
public:
    static constexpr int previewLength = 8;

    // Repart de l'accord donné (début de lecture, accord joué à la main).
    void restart (int degree, int seed) noexcept
    {
        current = { clampDegree (degree), -1 };
        chordNumber = 0;
        rng = seedState (seed);
    }

    [[nodiscard]] Chord currentChord() const noexcept { return current; }

    // Choisit l'accord suivant et le rend courant.
    Chord advance (const Settings& settings) noexcept
    {
        ++chordNumber;
        const auto phrasePosition = settings.phrase >= 2 ? chordNumber % settings.phrase : -1;
        const auto tension = clamp01 (settings.tension);
        const auto variation = clamp01 (settings.variation);

        auto degree = 0;
        if (settings.phrase >= 2 && phrasePosition == 0)
            degree = 0;                                       // cadence : I
        else if (settings.phrase >= 2 && phrasePosition == settings.phrase - 1)
            degree = next01() < (1.0 - tension) * 0.3 ? 3 : 4; // IV (plagale) ou V
        else
            degree = chooseDegree (current.degree, tension, variation);

        current = { degree, settings.autoColour ? chooseColour (degree, tension, variation) : -1 };
        return current;
    }

    // Les prochains accords, sans modifier l'état réel.
    [[nodiscard]] std::array<Chord, previewLength> preview (const Settings& settings) const noexcept
    {
        auto copy = *this;
        std::array<Chord, previewLength> result {};
        for (auto& chord : result)
            chord = copy.advance (settings);
        return result;
    }

    // Les degrés et couleurs diatoniques (index de ndlr::harmony::colourNames).
    static constexpr int triads = 0, sevenths = 1, ninths = 2, elevenths = 3, thirteenths = 4;

    static uint32_t seedState (int seed) noexcept
    {
        auto state = static_cast<uint32_t> (seed) * 2654435761u + 0x9e3779b9u;
        return state == 0 ? 1u : state;
    }

private:
    static constexpr int degreeCount = 7;
    using Row = std::array<double, degreeCount>;

    // Poids des enchaînements usuels (lignes : depuis I..VII, colonnes : vers I..VII).
    static constexpr std::array<Row, degreeCount> calm {{
        {{ 0, 2, 0, 5, 4, 3, 0 }},   // I   -> IV, V, VI, II
        {{ 1, 0, 0, 1, 6, 0, 0 }},   // II  -> V
        {{ 1, 0, 0, 3, 0, 4, 0 }},   // III -> VI, IV
        {{ 5, 2, 0, 0, 5, 0, 0 }},   // IV  -> I, V, II
        {{ 8, 0, 0, 1, 0, 2, 0 }},   // V   -> I, VI (rompue)
        {{ 1, 4, 0, 4, 2, 0, 0 }},   // VI  -> II, IV, V
        {{ 6, 0, 1, 0, 0, 0, 0 }}    // VII -> I
    }};
    static constexpr std::array<Row, degreeCount> tense {{
        {{ 0, 4, 2, 3, 4, 3, 1 }},
        {{ 0, 0, 0, 0, 6, 0, 3 }},   // II  -> V, VII
        {{ 0, 0, 0, 2, 0, 5, 0 }},
        {{ 1, 3, 0, 0, 5, 0, 3 }},
        {{ 4, 0, 1, 0, 0, 5, 0 }},   // V   -> I, VI (rompue plus fréquente)
        {{ 0, 5, 1, 3, 2, 0, 0 }},
        {{ 4, 0, 4, 0, 0, 0, 0 }}    // VII -> I, III
    }};

    int chooseDegree (int from, double tension, double variation) noexcept
    {
        Row weights {};
        auto total = 0.0;
        for (auto to = 0; to < degreeCount; ++to)
        {
            const auto index = static_cast<size_t> (to);
            weights[index] = calm[static_cast<size_t> (from)][index] * (1.0 - tension)
                           + tense[static_cast<size_t> (from)][index] * tension;
            total += weights[index];
        }
        // VARIATION : mélange avec un choix uniforme parmi les autres degrés.
        for (auto to = 0; to < degreeCount; ++to)
        {
            const auto index = static_cast<size_t> (to);
            const auto uniform = to == from ? 0.0 : 1.0 / (degreeCount - 1);
            weights[index] = (total > 0.0 ? weights[index] / total : uniform) * (1.0 - variation)
                           + uniform * variation;
        }
        auto pick = next01();
        for (auto to = 0; to < degreeCount; ++to)
        {
            pick -= weights[static_cast<size_t> (to)];
            if (pick < 0.0 && to != from)
                return to;
        }
        return from == 0 ? 4 : 0;
    }

    // Repos : triade -> 7e -> 9e ; préparation : 7e -> 9e -> 11e ;
    // tension : 7e -> 9e -> 13e. VARIATION décale parfois d'un niveau.
    int chooseColour (int degree, double tension, double variation) noexcept
    {
        static constexpr std::array<int, 3> rest { triads, sevenths, ninths };
        static constexpr std::array<int, 3> preparation { sevenths, ninths, elevenths };
        static constexpr std::array<int, 3> dominant { sevenths, ninths, thirteenths };
        const auto& levels = (degree == 4 || degree == 6) ? dominant
                           : (degree == 1 || degree == 3) ? preparation : rest;
        auto level = tension < 1.0 / 3.0 ? 0 : tension < 2.0 / 3.0 ? 1 : 2;
        if (next01() < variation * 0.5)
            level += next01() < 0.5 ? -1 : 1;
        level = level < 0 ? 0 : level > 2 ? 2 : level;
        return levels[static_cast<size_t> (level)];
    }

    static int clampDegree (int degree) noexcept { return degree < 0 ? 0 : degree > 6 ? 6 : degree; }
    static double clamp01 (int percent) noexcept
    {
        return percent <= 0 ? 0.0 : percent >= 100 ? 1.0 : static_cast<double> (percent) / 100.0;
    }
    double next01() noexcept
    {
        // xorshift32 : rapide, sans allocation, reproductible.
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return static_cast<double> (rng) / 4294967296.0;
    }

    Chord current;
    int chordNumber = 0;
    uint32_t rng = 1;
};

// Rythme propre du séquenceur : un pas euclidien par grille.
[[nodiscard]] inline bool isPulse (const Settings& settings, int64_t boundary) noexcept
{
    const auto steps = settings.steps < 1 ? 1 : settings.steps > 16 ? 16 : settings.steps;
    const auto pattern = ndlr::rhythm::euclidean (steps, settings.pulses, settings.rotation);
    auto step = static_cast<int> (boundary % steps);
    if (step < 0)
        step += steps;
    return pattern[static_cast<size_t> (step)] != 0;
}
}
