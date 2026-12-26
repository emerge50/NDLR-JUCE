#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

// Portage de Harmonic Engine 2.0 (Max for v8, harmonic_engine_v2.js).
//
// Second algorithme du séquenceur harmonique : il choisit des accords
// complets (diatoniques, empruntés, dominantes secondaires, substitution
// tritonique) selon leur fonction (T, P, D, C), une cible de tension qui suit
// la phrase, la cadence, les accords récents, les notes communes et des
// préférences apprises (Like / Dislike, progressions, profils JSON).
// Les tables, les poids et les formules sont ceux du script Max. Le placement
// des voix, le gate et le legato restent l'affaire du Pad.
// Tout est déterministe pour une graine donnée et sans allocation.
namespace ndlr::harmonic
{
enum Quality { maj = 0, min, dom, alt, half };
enum Function { tonic = 0, predominant, dominant, colour };

struct Voicing
{
    const char* symbol;
    std::array<int, 6> intervals; // depuis la fondamentale ; >= 12 : extension du Pad
};

// Trois niveaux de COMPLEXITY par qualité.
inline constexpr std::array<std::array<Voicing, 3>, 5> voicings {{
    {{ { "maj7", {{ 0, 4, 7, 11, -1, -1 }} }, { "maj9", {{ 0, 4, 7, 11, 14, -1 }} },
       { "maj13", {{ 0, 4, 11, 14, 21, -1 }} } }},
    {{ { "m7", {{ 0, 3, 7, 10, -1, -1 }} }, { "m9", {{ 0, 3, 7, 10, 14, -1 }} },
       { "m11", {{ 0, 3, 10, 14, 17, -1 }} } }},
    {{ { "7", {{ 0, 4, 7, 10, -1, -1 }} }, { "9", {{ 0, 4, 7, 10, 14, -1 }} },
       { "13", {{ 0, 4, 10, 14, 21, -1 }} } }},
    {{ { "7b9", {{ 0, 4, 7, 10, 13, -1 }} }, { "7b9b13", {{ 0, 4, 10, 13, 20, -1 }} },
       { "7#9b13", {{ 0, 4, 10, 15, 20, -1 }} } }},
    {{ { "m7b5", {{ 0, 3, 6, 10, -1, -1 }} }, { "m7b5", {{ 0, 3, 6, 10, -1, -1 }} },
       { "m9b5", {{ 0, 3, 6, 10, 14, -1 }} } }}
}};

struct Degree
{
    const char* id;
    int offset;        // demi-tons depuis la tonique
    Quality quality;
    Function function;
    double tension;    // 0..1
    bool chromatic;
    int target;        // résolution attendue (index), -1 = aucune
    int step;          // degré de la roue du NDLR, 0..6
};

inline constexpr int maxDegrees = 16;
inline constexpr int majorCount = 16, minorCount = 14;
inline constexpr std::array<std::array<Degree, maxDegrees>, 2> pools {{
    {{ { "I",     0, maj,  tonic,       .10, false, -1, 0 },
       { "ii",    2, min,  predominant, .35, false, -1, 1 },
       { "iii",   4, min,  tonic,       .28, false, -1, 2 },
       { "IV",    5, maj,  predominant, .25, false, -1, 3 },
       { "V",     7, dom,  dominant,    .75, false, -1, 4 },
       { "vi",    9, min,  tonic,       .22, false, -1, 5 },
       { "vii",  11, half, dominant,    .83, false, -1, 6 },
       { "iv",    5, min,  predominant, .56, true,  -1, 3 },
       { "bIII",  3, maj,  colour,      .52, true,  -1, 2 },
       { "bVI",   8, maj,  colour,      .65, true,  -1, 5 },
       { "bVII", 10, dom,  dominant,    .64, true,  -1, 6 },
       { "V/ii",  9, alt,  dominant,    .93, true,   1, 5 },
       { "V/vi",  4, alt,  dominant,    .92, true,   5, 2 },
       { "V/V",   2, dom,  dominant,    .86, true,   4, 1 },
       { "V/IV",  0, dom,  dominant,    .82, true,   3, 0 },
       { "subV",  1, dom,  dominant,    .89, true,   0, 1 } }},
    {{ { "i",      0, min,  tonic,       .12, false, -1, 0 },
       { "ii",     2, half, predominant, .52, false, -1, 1 },
       { "bIII",   3, maj,  tonic,       .26, false, -1, 2 },
       { "iv",     5, min,  predominant, .35, false, -1, 3 },
       { "v",      7, min,  dominant,    .57, false, -1, 4 },
       { "bVI",    8, maj,  predominant, .27, false, -1, 5 },
       { "bVII",  10, dom,  dominant,    .66, false, -1, 6 },
       { "V",      7, alt,  dominant,    .91, true,   0, 4 },
       { "IV",     5, dom,  predominant, .59, true,  -1, 3 },
       { "bII",    1, maj,  predominant, .74, true,  -1, 1 },
       { "I",      0, maj,  colour,      .56, true,  -1, 0 },
       { "V/iv",   0, alt,  dominant,    .90, true,   3, 0 },
       { "V/bIII", 10, alt, dominant,    .88, true,   2, 6 },
       { "subV",   1, dom,  dominant,    .90, true,   0, 1 },
       { "", 0, maj, tonic, 0.0, false, -1, 0 },
       { "", 0, maj, tonic, 0.0, false, -1, 0 } }}
}};

[[nodiscard]] constexpr int degreeCount (int mode) noexcept
{
    return mode == 0 ? majorCount : minorCount;
}

// Un accord tient dans un entier (mode, degré, niveau) : il traverse les
// atomiques et HarmonySettings::engineChord. -1 = pas d'accord du moteur.
[[nodiscard]] constexpr int encodeChord (int mode, int index, int tier) noexcept
{
    return mode * 64 + index * 4 + tier;
}
[[nodiscard]] constexpr bool isValidChord (int code) noexcept
{
    return code >= 0 && code < 128 && code % 4 < 3 && code % 64 / 4 < degreeCount (code / 64);
}
[[nodiscard]] constexpr const Degree& degreeOf (int code) noexcept
{
    return pools[static_cast<size_t> (code / 64)][static_cast<size_t> (code % 64 / 4)];
}
[[nodiscard]] constexpr const Voicing& voicingOf (int code) noexcept
{
    return voicings[static_cast<size_t> (degreeOf (code).quality)][static_cast<size_t> (code % 4)];
}

// Mémoire long terme : log-poids (-2..2) de chaque transition, indépendants de
// la tonalité. Écrite par l'interface, lue par le thread audio.
class Memory
{
public:
    static constexpr int size = 2 * maxDegrees * maxDegrees;

    [[nodiscard]] static constexpr int key (int mode, int from, int to) noexcept
    {
        return (mode * maxDegrees + from) * maxDegrees + to;
    }
    [[nodiscard]] double get (int index) const noexcept
    {
        return values[static_cast<size_t> (index)].load (std::memory_order_relaxed);
    }
    void set (int index, double value) noexcept
    {
        value = std::clamp (value, -2.0, 2.0);
        values[static_cast<size_t> (index)].store (std::abs (value) < 0.00001 ? 0.0 : value,
                                                   std::memory_order_relaxed);
        changes.fetch_add (1);
    }
    void learn (int index, double reward, double rate) noexcept
    {
        set (index, get (index) + rate * reward);
    }
    // Oubli : seulement avant un apprentissage explicite, jamais en jouant.
    void decay (double forget) noexcept
    {
        if (forget <= 0.0)
            return;
        for (auto index = 0; index < size; ++index)
            if (const auto value = get (index) * (1.0 - forget); get (index) != 0.0)
                set (index, std::abs (value) < 0.001 ? 0.0 : value);
    }
    void clear() noexcept
    {
        for (auto index = 0; index < size; ++index)
            set (index, 0.0);
    }
    [[nodiscard]] int count() const noexcept
    {
        auto result = 0;
        for (auto index = 0; index < size; ++index)
            result += get (index) != 0.0 ? 1 : 0;
        return result;
    }
    [[nodiscard]] uint32_t version() const noexcept { return changes.load(); }

private:
    std::array<std::atomic<double>, size> values {};
    std::atomic<uint32_t> changes { 0 };
};

struct Settings
{
    int tension = 45;          // tous en 0..100, sauf phrase
    int chromaticism = 35;
    int complexity = 55;
    int predictability = 65;
    int voiceLeading = 80;
    int adaptation = 70;
    int diversity = 60;
    int influence = 80;
    int phrase = 8;            // 2..16 accords

    bool operator== (const Settings& o) const noexcept
    {
        return tension == o.tension && chromaticism == o.chromaticism && complexity == o.complexity
            && predictability == o.predictability && voiceLeading == o.voiceLeading
            && adaptation == o.adaptation && diversity == o.diversity && influence == o.influence
            && phrase == o.phrase;
    }
    bool operator!= (const Settings& o) const noexcept { return ! (*this == o); }
};

class Engine
{
public:
    // Repart de l'accord diatonique du degré donné, premier accord de la phrase.
    void restart (int step, int newMode, uint32_t rngState, const Settings& settings) noexcept
    {
        mode = newMode != 0 ? 1 : 0;
        rng = rngState;
        current = std::clamp (step, 0, 6); // les 7 premiers de chaque table sont I..VII
        code = encodeChord (mode, current, tierFor (current, settings));
        recentCount = 0;
        remember (current);
        phraseLength = std::clamp (settings.phrase, 2, 16);
        phrasePosition = 1 % phraseLength;
        transition = -1;
    }

    [[nodiscard]] int chord() const noexcept { return code; }
    [[nodiscard]] int step() const noexcept { return degree (current).step; }
    [[nodiscard]] int currentMode() const noexcept { return mode; }
    // Clé Memory de la dernière transition, -1 après un nouveau départ.
    [[nodiscard]] int lastTransition() const noexcept { return transition; }

    int advance (const Settings& settings, const Memory& memory) noexcept
    {
        if (const auto wanted = std::clamp (settings.phrase, 2, 16); wanted != phraseLength)
        {
            phraseLength = wanted;
            phrasePosition = 0;
        }
        const auto weights = distribution (settings, memory);
        auto total = 0.0;
        for (const auto weight : weights)
            total += weight;
        auto pick = next01() * total;
        auto next = 0;
        for (auto index = 0; index < degreeCount (mode); ++index)
        {
            if (weights[static_cast<size_t> (index)] <= 0.0)
                continue;
            next = index;
            pick -= weights[static_cast<size_t> (index)];
            if (pick < 0.0)
                break;
        }

        transition = Memory::key (mode, current, next);
        current = next;
        code = encodeChord (mode, current, tierFor (current, settings));
        remember (current);
        phrasePosition = (phrasePosition + 1) % phraseLength;
        return code;
    }

    // Joue un accord imposé (progression verrouillée) au lieu d'en choisir un.
    void play (int newCode) noexcept
    {
        const auto newMode = newCode / 64;
        const auto next = newCode % 64 / 4;
        if (newMode != mode)
            recentCount = 0; // les index récents appartiennent à l'autre table
        transition = newMode == mode ? Memory::key (mode, current, next) : -1;
        mode = newMode;
        current = next;
        code = newCode;
        remember (current);
        phrasePosition = (phrasePosition + 1) % phraseLength;
    }

    // Poids (non normalisés) de chaque accord suivant possible.
    [[nodiscard]] std::array<double, maxDegrees> distribution (const Settings& settings,
                                                             const Memory& memory) const noexcept
    {
        static constexpr std::array<std::array<double, 4>, 4> transitions {{
            {{ 2.0, 5.0, 2.5, 2.0 }},   // T
            {{ 1.9, 1.6, 6.0, 2.1 }},   // P
            {{ 7.0, 1.4, 1.0, 1.4 }},   // D
            {{ 3.0, 4.0, 3.0, 1.0 }}    // C
        }};
        std::array<double, maxDegrees> result {};
        const auto& last = degree (current);
        const auto drive = targetTension (settings);
        const auto adventurous = settings.chromaticism / 100.0;
        const auto exponent = .25 + 1.75 * settings.predictability / 100.0;
        const auto previousClasses = classMask (current, code % 4);
        for (auto index = 0; index < degreeCount (mode); ++index)
        {
            const auto& candidate = degree (index);
            if (candidate.chromatic && settings.chromaticism <= 0)
                continue;
            auto weight = transitions[static_cast<size_t> (last.function)]
                                     [static_cast<size_t> (candidate.function)];
            if (last.target == index) weight *= 8.0;
            if (index == current) weight *= .08;
            if (last.function == dominant && index == 0) weight *= 1.6;
            weight = std::pow (weight, exponent);
            const auto distance = candidate.tension - drive;
            weight *= .15 + std::exp (-(distance * distance) / .14);
            weight *= candidate.chromatic ? adventurous * 1.6 : 1.0;
            weight *= std::exp (memory.get (Memory::key (mode, current, index))
                                * settings.influence / 100.0);
            weight *= recentPenalty (index, settings) * cadence (index, settings);
            const auto common = bitCount (previousClasses
                                          & classMask (index, tierFor (index, settings)));
            weight *= std::exp (.24 * common * settings.voiceLeading / 100.0
                                * settings.adaptation / 100.0);
            result[static_cast<size_t> (index)] = weight;
        }
        return result;
    }

private:
    [[nodiscard]] const Degree& degree (int index) const noexcept
    {
        return pools[static_cast<size_t> (mode)][static_cast<size_t> (index)];
    }

    // Tension visée pour le prochain accord : monte jusqu'aux trois quarts de
    // la phrase puis redescend. ADAPT 0 : valeur fixe de TENSION.
    [[nodiscard]] double targetTension (const Settings& settings) const noexcept
    {
        const auto adaptation = settings.adaptation / 100.0;
        const auto phase = static_cast<double> (phrasePosition) / (phraseLength - 1);
        const auto arch = phase <= .75 ? phase / .75 : (1.0 - phase) / .25;
        const auto planned = .10 + .80 * arch;
        const auto tail = std::min (3, recentCount);
        auto mean = 0.0;
        for (auto i = recentCount - tail; i < recentCount; ++i)
            mean += degree (recent[static_cast<size_t> (i)]).tension;
        mean = tail > 0 ? mean / tail : 0.0;
        const auto pressure = std::max (0.0, mean - .60);
        return std::clamp (settings.tension / 100.0 * (1.0 - .75 * adaptation)
                               + planned * .75 * adaptation - .45 * adaptation * pressure,
                           0.0, 1.0);
    }

    [[nodiscard]] double recentPenalty (int index, const Settings& settings) const noexcept
    {
        auto recurrences = 0.0;
        for (auto i = 0; i < recentCount; ++i)
            if (recent[static_cast<size_t> (i)] == index)
                recurrences += std::pow (.78, recentCount - 1 - i);
        return std::exp (-1.5 * settings.diversity / 100.0 * recurrences);
    }

    [[nodiscard]] double cadence (int index, const Settings& settings) const noexcept
    {
        const auto adaptation = settings.adaptation / 100.0;
        if (phrasePosition == phraseLength - 1)
            return std::exp ((index == 0 ? 2.6 : -.6) * adaptation);
        if (phrasePosition == phraseLength - 2 && phraseLength > 2)
            return degree (index).function == dominant ? std::exp (1.7 * adaptation) : 1.0;
        if (phrasePosition == 0 && index == 0)
            return std::exp (.8 * adaptation);
        return 1.0;
    }

    // Un accord diatonique le reste avec ses extensions : si l'une d'elles sort
    // de la gamme (majeure ou mineure naturelle), on prend un niveau inférieur.
    [[nodiscard]] int tierFor (int index, const Settings& settings) const noexcept
    {
        const auto wanted = std::clamp (settings.complexity * 3 / 101, 0, 2);
        const auto& item = degree (index);
        if (item.chromatic)
            return wanted;
        const auto scale = mode == 0 ? 0xab5 : 0x5ad; // 0 2 4 5 7 9 11 / 0 2 3 5 7 8 10
        for (auto tier = wanted; tier >= 0; --tier)
            if ((classMask (index, tier) & ~scale) == 0)
                return tier;
        return wanted;
    }

    // Classes de hauteurs de l'accord, relatives à la tonique.
    [[nodiscard]] int classMask (int index, int tier) const noexcept
    {
        const auto& item = degree (index);
        auto mask = 0;
        for (const auto interval : voicings[static_cast<size_t> (item.quality)]
                                           [static_cast<size_t> (tier)].intervals)
            if (interval >= 0)
                mask |= 1 << ((item.offset + interval) % 12);
        return mask;
    }
    [[nodiscard]] static int bitCount (int mask) noexcept
    {
        auto result = 0;
        for (; mask != 0; mask &= mask - 1)
            ++result;
        return result;
    }

    void remember (int index) noexcept
    {
        if (recentCount == static_cast<int> (recent.size()))
        {
            std::move (recent.begin() + 1, recent.end(), recent.begin());
            --recentCount;
        }
        recent[static_cast<size_t> (recentCount++)] = index;
    }

    double next01() noexcept
    {
        rng = 1664525u * rng + 1013904223u; // même générateur que le script Max
        return static_cast<double> (rng) / 4294967296.0;
    }

    int mode = 0;
    int current = 0;
    int code = 0;
    std::array<int, 8> recent {};
    int recentCount = 0;
    int phrasePosition = 0;
    int phraseLength = 8;
    int transition = -1;
    uint32_t rng = 1;
};
}
