#pragma once

#include <string>

namespace ndlr::drone
{
// Omnisphere's modifier ordering deliberately fills the complete 0...126 range.
enum Modifier
{
    none = 0,

    transposeMinus24 = 1,
    transposeMinus12 = 13,
    transposeMinus7 = 18,
    transposeMinus5 = 20,
    transposeMinus4 = 21,
    transposeMinus3 = 22,
    transposeMinus2 = 23,
    transposeMinus1 = 24,
    transposePlus1 = 25,
    transposePlus2 = 26,
    transposePlus3 = 27,
    transposePlus4 = 28,
    transposePlus5 = 29,
    transposePlus7 = 31,
    transposePlus12 = 36,
    transposePlus24 = 48,

    slideMinus24 = 49,
    slideMinus1 = 72,
    slidePlus1 = 73,
    slidePlus24 = 96,

    chord = 97,
    chordVoicing1,
    chordVoicing2,
    chordInversionPlus1,
    chordInversionPlus2,
    chordInversionPlus3,
    chordInversionMinus1,
    chordInversionMinus2,
    chordInversionMinus3,

    lowest,
    highest,

    divider2,
    divider3,
    divider4,
    divider2Rise,
    divider3Rise,
    divider4Rise,
    divider2Fall,
    divider3Fall,
    divider4Fall,

    downFull,
    downLow,
    downHigh,
    downInverted,
    downInvertedLow,
    downInvertedHigh,
    upFull,
    upHigh,
    upInverted,
    upInvertedHigh,

    count
};

enum class ModifierFamily
{
    none,
    transpose,
    slide,
    chords,
    hiLow,
    stepDividers,
    strum
};

[[nodiscard]] inline constexpr bool isTranspose (int modifier) noexcept
{
    return modifier >= transposeMinus24 && modifier <= transposePlus24;
}

[[nodiscard]] inline constexpr bool isSlide (int modifier) noexcept
{
    return modifier >= slideMinus24 && modifier <= slidePlus24;
}

[[nodiscard]] inline constexpr bool isChord (int modifier) noexcept
{
    return modifier >= chord && modifier <= chordInversionMinus3;
}

[[nodiscard]] inline constexpr bool isHiLow (int modifier) noexcept
{
    return modifier >= lowest && modifier <= highest;
}

[[nodiscard]] inline constexpr bool isDivider (int modifier) noexcept
{
    return modifier >= divider2 && modifier <= divider4Fall;
}

[[nodiscard]] inline constexpr bool isStrum (int modifier) noexcept
{
    return modifier >= downFull && modifier <= upInvertedHigh;
}

[[nodiscard]] inline constexpr bool isUpstroke (int modifier) noexcept
{
    return modifier >= upFull && modifier <= upInvertedHigh;
}

[[nodiscard]] inline constexpr bool isInvertedStrum (int modifier) noexcept
{
    return modifier == downInverted || modifier == downInvertedLow
        || modifier == downInvertedHigh || modifier == upInverted
        || modifier == upInvertedHigh;
}

[[nodiscard]] inline constexpr ModifierFamily familyFor (int modifier) noexcept
{
    return isTranspose (modifier) ? ModifierFamily::transpose
         : isSlide (modifier) ? ModifierFamily::slide
         : isChord (modifier) ? ModifierFamily::chords
         : isHiLow (modifier) ? ModifierFamily::hiLow
         : isDivider (modifier) ? ModifierFamily::stepDividers
         : isStrum (modifier) ? ModifierFamily::strum
         : ModifierFamily::none;
}

[[nodiscard]] inline constexpr int transposeModifierFor (int semitones) noexcept
{
    return semitones < 0 ? 25 + semitones : semitones > 0 ? 24 + semitones : none;
}

[[nodiscard]] inline constexpr int slideModifierFor (int semitones) noexcept
{
    return semitones < 0 ? 73 + semitones : semitones > 0 ? 72 + semitones : none;
}

[[nodiscard]] inline constexpr int transposeFor (int modifier) noexcept
{
    return modifier >= transposeMinus24 && modifier <= transposeMinus1
        ? modifier - 25
        : modifier >= transposePlus1 && modifier <= transposePlus24
            ? modifier - 24 : 0;
}

[[nodiscard]] inline constexpr int slideFor (int modifier) noexcept
{
    return modifier >= slideMinus24 && modifier <= slideMinus1
        ? modifier - 73
        : modifier >= slidePlus1 && modifier <= slidePlus24
            ? modifier - 72 : 0;
}

[[nodiscard]] inline constexpr int dividerFor (int modifier) noexcept
{
    switch (modifier)
    {
        case divider2: case divider2Rise: case divider2Fall: return 2;
        case divider3: case divider3Rise: case divider3Fall: return 3;
        case divider4: case divider4Rise: case divider4Fall: return 4;
        default: return 1;
    }
}

[[nodiscard]] inline constexpr bool dividerRises (int modifier) noexcept
{
    return modifier >= divider2Rise && modifier <= divider4Rise;
}

[[nodiscard]] inline constexpr bool dividerFalls (int modifier) noexcept
{
    return modifier >= divider2Fall && modifier <= divider4Fall;
}

[[nodiscard]] inline constexpr int chordInversionFor (int modifier) noexcept
{
    return modifier >= chordInversionPlus1 && modifier <= chordInversionPlus3
        ? modifier - chordInversionPlus1 + 1
        : modifier >= chordInversionMinus1 && modifier <= chordInversionMinus3
            ? -(modifier - chordInversionMinus1 + 1) : 0;
}

[[nodiscard]] inline std::string signedValue (int value)
{
    return value > 0 ? "+" + std::to_string (value) : std::to_string (value);
}

[[nodiscard]] inline std::string modifierName (int modifier)
{
    if (modifier == none) return "None";
    if (isTranspose (modifier)) return "Transpose " + signedValue (transposeFor (modifier));
    if (isSlide (modifier)) return "Slide " + signedValue (slideFor (modifier));

    switch (modifier)
    {
        case chord: return "Chord";
        case chordVoicing1: return "Chord Voicing 1";
        case chordVoicing2: return "Chord Voicing 2";
        case chordInversionPlus1: return "Chord Inversion +1";
        case chordInversionPlus2: return "Chord Inversion +2";
        case chordInversionPlus3: return "Chord Inversion +3";
        case chordInversionMinus1: return "Chord Inversion -1";
        case chordInversionMinus2: return "Chord Inversion -2";
        case chordInversionMinus3: return "Chord Inversion -3";
        case lowest: return "Lowest";
        case highest: return "Highest";
        case divider2: return "Step Divider 2";
        case divider3: return "Step Divider 3";
        case divider4: return "Step Divider 4";
        case divider2Rise: return "Step Divider 2 Rise";
        case divider3Rise: return "Step Divider 3 Rise";
        case divider4Rise: return "Step Divider 4 Rise";
        case divider2Fall: return "Step Divider 2 Fall";
        case divider3Fall: return "Step Divider 3 Fall";
        case divider4Fall: return "Step Divider 4 Fall";
        case downFull: return "Down Full";
        case downLow: return "Down Lo";
        case downHigh: return "Down Hi";
        case downInverted: return "Down Inv";
        case downInvertedLow: return "Down Inv Lo";
        case downInvertedHigh: return "Down Inv Hi";
        case upFull: return "Up Full";
        case upHigh: return "Up Hi";
        case upInverted: return "Up Inv";
        case upInvertedHigh: return "Up Inv Hi";
        default: return "None";
    }
}

[[nodiscard]] inline std::string modifierLabel (int modifier)
{
    if (isTranspose (modifier)) return signedValue (transposeFor (modifier));
    if (isSlide (modifier)) return signedValue (slideFor (modifier));

    switch (modifier)
    {
        case chord: return "Chd";
        case chordVoicing1: return "V1";
        case chordVoicing2: return "V2";
        case chordInversionPlus1: return "+";
        case chordInversionPlus2: return "++";
        case chordInversionPlus3: return "+++";
        case chordInversionMinus1: return "-";
        case chordInversionMinus2: return "--";
        case chordInversionMinus3: return "---";
        case lowest: return "Lo";
        case highest: return "Hi";
        case divider2: return "II";
        case divider3: return "III";
        case divider4: return "IIII";
        case divider2Rise: return "II+";
        case divider3Rise: return "III+";
        case divider4Rise: return "IV+";
        case divider2Fall: return "II-";
        case divider3Fall: return "III-";
        case divider4Fall: return "IV-";
        case downFull: return "Dn";
        case downLow: return "DL";
        case downHigh: return "DH";
        case downInverted: return "D+";
        case downInvertedLow: return "DL+";
        case downInvertedHigh: return "DH+";
        case upFull: return "Up";
        case upHigh: return "UH";
        case upInverted: return "U+";
        case upInvertedHigh: return "UH+";
        default: return "";
    }
}

// Modifier indices used by Drone pattern version 2 and earlier.
[[nodiscard]] inline constexpr int migrateLegacyModifier (int legacy) noexcept
{
    switch (legacy)
    {
        case 1: return transposeMinus12;
        case 2: return transposeMinus7;
        case 3: return transposeMinus5;
        case 4: return transposeMinus4;
        case 5: return transposeMinus3;
        case 6: return transposeMinus2;
        case 7: return transposeMinus1;
        case 8: return transposePlus1;
        case 9: return transposePlus2;
        case 10: return transposePlus3;
        case 11: return transposePlus4;
        case 12: return transposePlus5;
        case 13: return transposePlus7;
        case 14: return transposePlus12;
        case 15: return chord;
        case 16: return lowest;
        case 17: return highest;
        case 18: return chordInversionPlus1;
        case 19: return chordInversionPlus2;
        case 20: return divider2;
        case 21: return divider3;
        case 22: return divider4;
        default: return none;
    }
}
}
