#pragma once

#include <JuceHeader.h>
#include "HarmonicEngine2.h"

// Profils de mémoire de Harmonic Engine 2, au format JSON du patch Max :
// { "format": "harmonic-engine-memory", "version": 1,
//   "preferences": { "0:V>I": 0.45, ... } }   (0 = majeur, 1 = mineur)
// Les fichiers s'échangent donc dans les deux sens. Hors du thread audio.
namespace ndlr::harmonic
{
[[nodiscard]] inline int findDegree (int mode, const juce::String& id)
{
    for (auto index = 0; index < degreeCount (mode); ++index)
        if (id == pools[static_cast<size_t> (mode)][static_cast<size_t> (index)].id)
            return index;
    return -1;
}

[[nodiscard]] inline juce::String profileToJson (const Memory& memory)
{
    auto* preferences = new juce::DynamicObject();
    for (auto mode = 0; mode < 2; ++mode)
        for (auto from = 0; from < degreeCount (mode); ++from)
            for (auto to = 0; to < degreeCount (mode); ++to)
                if (const auto value = memory.get (Memory::key (mode, from, to)); value != 0.0)
                    preferences->setProperty (
                        juce::String (mode) + ":" + pools[static_cast<size_t> (mode)][static_cast<size_t> (from)].id
                            + ">" + pools[static_cast<size_t> (mode)][static_cast<size_t> (to)].id, value);
    auto* profile = new juce::DynamicObject();
    const juce::var result { profile };
    profile->setProperty ("format", "harmonic-engine-memory");
    profile->setProperty ("version", 1);
    profile->setProperty ("preferences", juce::var { preferences });
    return juce::JSON::toString (result);
}

// Remplace toute la mémoire, ou ne change rien si le profil est invalide.
[[nodiscard]] inline bool profileFromJson (const juce::String& json, Memory& memory)
{
    const auto isNumber = [] (const juce::var& value)
    { return value.isInt() || value.isInt64() || value.isDouble(); };

    const auto profile = juce::JSON::parse (json);
    const auto version = profile["version"];
    const auto* preferences = profile["preferences"].getDynamicObject();
    if (profile["format"].toString() != "harmonic-engine-memory"
        || ! isNumber (version) || static_cast<double> (version) != 1.0 || preferences == nullptr)
        return false;

    std::array<double, Memory::size> values {};
    for (const auto& item : preferences->getProperties())
    {
        const auto name = item.name.toString();
        const auto mode = name.startsWith ("0:") ? 0 : name.startsWith ("1:") ? 1 : -1;
        if (mode < 0 || ! isNumber (item.value))
            return false;
        const auto pair = name.substring (2);
        const auto from = findDegree (mode, pair.upToFirstOccurrenceOf (">", false, false));
        const auto to = findDegree (mode, pair.fromFirstOccurrenceOf (">", false, false));
        const auto value = static_cast<double> (item.value);
        if (from < 0 || to < 0 || ! std::isfinite (value) || std::abs (value) > 2.0)
            return false;
        values[static_cast<size_t> (Memory::key (mode, from, to))] = value;
    }
    for (auto index = 0; index < Memory::size; ++index)
        memory.set (index, values[static_cast<size_t> (index)]);
    return true;
}

// Apprend une suite de degrés, par exemple "I vi ii V I". Refusée en entier si
// un degré est inconnu dans ce mode ou s'il y en a moins de deux.
[[nodiscard]] inline bool learnProgression (const juce::String& text, int mode, double rate,
                                            double forget, Memory& memory)
{
    const auto tokens = juce::StringArray::fromTokens (text.trim(), " ,\t\r\n", {});
    std::vector<int> degrees;
    for (const auto& token : tokens)
    {
        if (token.isEmpty())
            continue;
        const auto index = findDegree (mode, token);
        if (index < 0)
            return false;
        degrees.push_back (index);
    }
    if (degrees.size() < 2 || degrees.size() > 256)
        return false;
    memory.decay (forget);
    for (size_t i = 1; i < degrees.size(); ++i)
        memory.learn (Memory::key (mode, degrees[i - 1], degrees[i]), 1.0, rate);
    return true;
}
}
