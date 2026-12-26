#pragma once

#include <cmath>
#include <cstdint>

namespace ndlr::timing
{
template <typename Integer>
[[nodiscard]] constexpr Integer positiveModulo (Integer value, Integer modulus) noexcept
{
    const auto remainder = value % modulus;
    return remainder < 0 ? remainder + modulus : remainder;
}

struct SyncedPhase
{
    double phase = 0.0;
    int64_t cycle = 0;
};

struct OffsetPhase
{
    double phase = 0.0;
    int64_t cycleOffset = 0;
};

[[nodiscard]] inline SyncedPhase phaseFromPpq (double ppq, double periodInQuarters) noexcept
{
    const auto cycles = ppq / periodInQuarters;
    const auto cycle = static_cast<int64_t> (std::floor (cycles));
    return { cycles - static_cast<double> (cycle), cycle };
}

// Phase valable pour les notes d'un bloc audio : si un cycle commence pendant le
// bloc, la note jouée sur cette frontière doit déjà recevoir le nouveau cycle.
[[nodiscard]] inline SyncedPhase phaseForBlock (double startPpq, double lengthPpq,
                                                double periodInQuarters) noexcept
{
    return phaseFromPpq (startPpq + (lengthPpq > 1.0e-9 ? lengthPpq - 1.0e-9 : 0.0),
                         periodInQuarters);
}

[[nodiscard]] inline OffsetPhase phaseWithOffset (double phase,
                                                  double offsetInCycles) noexcept
{
    // A full-cycle offset is identical to zero (100% == 360 degrees).
    const auto normalizedOffset = offsetInCycles - std::floor (offsetInCycles);
    const auto shifted = phase + normalizedOffset;
    const auto cycleOffset = static_cast<int64_t> (std::floor (shifted));
    return { shifted - static_cast<double> (cycleOffset), cycleOffset };
}

// Valeur de la forme Random, de 0 à 1, pour un cycle donné. Elle ne dépend que du
// cycle et du LFO : la suite est reproductible, sans motif audible (SplitMix64).
[[nodiscard]] constexpr float randomValue (uint64_t cycle, uint64_t lfo) noexcept
{
    auto z = cycle * 0x9e3779b97f4a7c15ull + (lfo + 1u) * 0xd1b54a32d192ed03ull;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    z ^= z >> 31;
    return static_cast<float> (z >> 40) / 16777215.0f;
}

[[nodiscard]] constexpr bool probabilityGate (uint64_t cycle, uint64_t lfo,
                                              int probabilityPercent) noexcept
{
    if (probabilityPercent <= 0) return false;
    if (probabilityPercent >= 100) return true;
    // Suite distincte de celle de la forme Random du même LFO.
    return randomValue (cycle, lfo + 16u) * 100.0f < static_cast<float> (probabilityPercent);
}

[[nodiscard]] inline int patternStepFromPhase (double phase, int length) noexcept
{
    length = length < 1 ? 1 : length > 16 ? 16 : length;
    const auto normalized = phase - std::floor (phase);
    const auto step = static_cast<int> (normalized * static_cast<double> (length));
    return step < 0 ? 0 : step >= length ? length - 1 : step;
}
}
