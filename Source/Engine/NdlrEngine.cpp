#include "NdlrEngine.h"
#include "DronePattern.h"
#include "HarmonyData.h"
#include "RhythmUtilities.h"
#include "TimingUtilities.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

void NdlrEngine::prepare (double newSampleRate)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 44100.0;
    reset();
}

void NdlrEngine::reset()
{
    motif1Runtime.reset (0x6d2b79f5u);
    motif2Runtime.reset (0x1b873593u);
    droneNoteCount = 0;
    droneLastBoundary = -1;
    droneLastDivision = -1;
    droneLastPatternLength = -1;
    droneLastSource = -1;
    droneScheduledNoteOff = false;
    dronePendingRatchets = 0;
    droneStrumNoteCount = droneNextStrumNote = 0;
    dronePendingSlideEvents = droneSlideEvent = 0;
    dronePitchBendActive = false;
    droneActiveStep = -1;
    dronePatternStep.store (-1);
    droneLastHarmonyRoot = droneLastHarmonyScale = -1;
    droneLastHarmonyDegree = droneLastHarmonyChordType = -1;
    padNoteCount = 0;
    padNoteSounded.fill (false);
    padNextStrumNote = 0;
    padPendingTrigger = false;
    padPendingTriggerPpq = 0.0;
    padLastVelocity = padLastChannel = padLastStrumDivision = -1;
    padLastQuantize = -1;
    padLastVoicing = padLastInversion = -1;
    padLastRegister = -3;
    lastHarmonyTriggerCounter = 0;
    for (auto& channel : noteOwners) channel.fill (0);
    transportRunning.store (false);
    transportBar.store (1);
    transportBeat.store (1);
    transportSixteenth.store (1);
    motif1Runtime.patternStep.store (-1);
    motif1Runtime.rhythmStep.store (-1);
    internalPpq = 0.0;
    wasInternalPlaying = false;
}

void NdlrEngine::panic (juce::MidiBuffer& midi)
{
    stopActiveNote (motif1Runtime, midi, 0);
    stopActiveNote (motif2Runtime, midi, 0);
    for (auto channel = 1; channel <= 16; ++channel)
        midi.addEvent (juce::MidiMessage::allNotesOff (channel), 0);
    motif1Runtime.reset (0x6d2b79f5u);
    motif2Runtime.reset (0x1b873593u);
    droneNoteCount = 0;
    droneLastBoundary = -1;
    droneLastDivision = -1;
    droneLastPatternLength = -1;
    droneLastSource = -1;
    droneScheduledNoteOff = false;
    dronePendingRatchets = 0;
    droneStrumNoteCount = droneNextStrumNote = 0;
    dronePendingSlideEvents = droneSlideEvent = 0;
    dronePitchBendActive = false;
    droneActiveStep = -1;
    dronePatternStep.store (-1);
    droneLastHarmonyRoot = droneLastHarmonyScale = -1;
    droneLastHarmonyDegree = droneLastHarmonyChordType = -1;
    padNoteCount = 0;
    padNoteSounded.fill (false);
    padNextStrumNote = 0;
    padPendingTrigger = false;
    padPendingTriggerPpq = 0.0;
    lastHarmonyTriggerCounter = 0;
    for (auto& channel : noteOwners) channel.fill (0);
}

void NdlrEngine::process (juce::MidiBuffer& midi, int numSamples,
                          const juce::AudioPlayHead::PositionInfo& position,
                          bool hasHostPosition,
                          const TransportSettings& transportSettings,
                          const HarmonySettings& inputHarmony,
                          const MotifSettings& motif1Settings,
                          const MotifSettings& motif2Settings,
                          const DroneSettings& droneSettings,
                          const PadSettings& padSettings)
{
    const auto hostPpq = position.getPpqPosition();
    const auto hasMusicalPosition = hasHostPosition && static_cast<bool> (hostPpq);
    const auto hostIsPlaying = hasMusicalPosition && position.getIsPlaying();
    const auto internalIsPlaying = ! hasMusicalPosition && transportSettings.internalPlaying;
    const auto isPlaying = hostIsPlaying || internalIsPlaying;
    double currentPpq = 0.0;

    if (hasMusicalPosition)
    {
        currentPpq = *hostPpq;
        if (const auto bpm = position.getBpm())
            tempo.store (*bpm);
        wasInternalPlaying = false;
    }
    else
    {
        const auto internalTempo = juce::jlimit (20.0, 300.0, transportSettings.internalTempo);
        tempo.store (internalTempo);

        if (internalIsPlaying && ! wasInternalPlaying)
            internalPpq = 0.0;

        currentPpq = internalPpq;
        if (internalIsPlaying)
            internalPpq += static_cast<double> (numSamples) * internalTempo
                         / (60.0 * sampleRate);

        wasInternalPlaying = internalIsPlaying;
    }

    transportRunning.store (isPlaying);
    const auto displayPpq = juce::jmax (0.0, currentPpq);
    auto numerator = 4;
    auto denominator = 4;
    if (hasMusicalPosition)
        if (const auto signature = position.getTimeSignature())
        {
            numerator = juce::jmax (1, signature->numerator);
            denominator = juce::jmax (1, signature->denominator);
        }
    const auto quartersPerBeat = 4.0 / static_cast<double> (denominator);
    const auto quartersPerBar = static_cast<double> (numerator) * quartersPerBeat;
    auto barStartPpq = std::floor (displayPpq / quartersPerBar) * quartersPerBar;
    auto bar = juce::roundToInt (std::floor (displayPpq / quartersPerBar)) + 1;
    if (hasMusicalPosition)
    {
        if (const auto hostBar = position.getBarCount())
            bar = static_cast<int> (juce::jmax<int64_t> (0, *hostBar)) + 1;
        if (const auto hostBarStart = position.getPpqPositionOfLastBarStart())
            barStartPpq = *hostBarStart;
    }
    const auto withinBar = juce::jmax (0.0, displayPpq - barStartPpq);
    const auto beatIndex = juce::jlimit (0, numerator - 1,
        static_cast<int> (std::floor (withinBar / quartersPerBeat + 1.0e-9)));
    const auto withinBeat = withinBar - static_cast<double> (beatIndex) * quartersPerBeat;
    const auto sixteenthsPerBeat = juce::jmax (1,
        juce::roundToInt (quartersPerBeat / 0.25));
    const auto sixteenthIndex = juce::jlimit (0, sixteenthsPerBeat - 1,
        static_cast<int> (std::floor (withinBeat / 0.25 + 1.0e-9)));
    transportBar.store (juce::jmax (1, bar));
    transportBeat.store (beatIndex + 1);
    transportSixteenth.store (sixteenthIndex + 1);
    // Le séquenceur harmonique peut remplacer le degré et la couleur.
    auto harmonySettings = inputHarmony;
    const auto manualHarmonyTrigger = harmonySettings.triggerCounter != lastHarmonyTriggerCounter;
    auto harmonyRetrigger = manualHarmonyTrigger;
    lastHarmonyTriggerCounter = harmonySettings.triggerCounter;
    applyHarmonySequencer (harmonySettings, harmonyRetrigger, manualHarmonyTrigger, currentPpq,
                           currentPpq + static_cast<double> (numSamples) * tempo.load()
                               / (60.0 * sampleRate),
                           quartersPerBar, isPlaying);
    processMotif (motif1Runtime, midi, numSamples, currentPpq, isPlaying,
                  harmonySettings, motif1Settings);
    processMotif (motif2Runtime, midi, numSamples, currentPpq, isPlaying,
                  harmonySettings, motif2Settings);

    auto stopPad = [&]
    {
        for (auto i = 0; i < padNoteCount; ++i)
            if (padNoteSounded[static_cast<size_t> (i)])
                emitNoteOff (midi, padChannels[static_cast<size_t> (i)],
                             padNotes[static_cast<size_t> (i)], 0);
        padNoteCount = 0;
        padNextStrumNote = 0;
        padPendingTrigger = false;
        padNoteSounded.fill (false);
    };

    const auto padSamplesPerQuarter = sampleRate * 60.0 / tempo.load();
    const auto padEndPpq = currentPpq + static_cast<double> (numSamples) / padSamplesPerQuarter;
    const auto startPad = [&] (double triggerPpq)
    {
        const auto offset = juce::jlimit (0, juce::jmax (0, numSamples - 1),
            juce::roundToInt ((triggerPpq - currentPpq) * padSamplesPerQuarter));
        const auto initialCount = padSettings.strum
            ? juce::jmin (padNoteCount, padSettings.group ? 3 : 1) : padNoteCount;
        for (auto i = 0; i < initialCount; ++i)
        {
            const auto index = static_cast<size_t> (i);
            emitNoteOn (midi, padChannels[index], padNotes[index],
                        juce::jlimit (1, 127, padSettings.velocity), offset);
            padNoteSounded[index] = true;
        }
        padNextStrumNote = initialCount;
        padNextStrumPpq = triggerPpq + padStrumIntervalPpq;
        padPendingTrigger = false;
    };

    if (isPlaying && padSettings.enabled && padPendingTrigger
        && padPendingTriggerPpq < padEndPpq - 1.0e-12)
        startPad (padPendingTriggerPpq);

    while (isPlaying && padSettings.enabled
           && padNextStrumNote > 0 && padNextStrumNote < padNoteCount
           && padNextStrumPpq < padEndPpq - 1.0e-12)
    {
        const auto offset = juce::jlimit (0, juce::jmax (0, numSamples - 1),
            juce::roundToInt ((padNextStrumPpq - currentPpq) * padSamplesPerQuarter));
        const auto index = static_cast<size_t> (padNextStrumNote);
        emitNoteOn (midi, padChannels[index], padNotes[index],
                    juce::jlimit (1, 127, padSettings.velocity), offset);
        padNoteSounded[index] = true;
        ++padNextStrumNote;
        padNextStrumPpq += padStrumIntervalPpq;
    }

    if (! isPlaying || ! padSettings.enabled)
        stopPad();
    else
    {
        const auto voicing = padSettings.voiceLeading && padNoteCount > 0
            ? calculateVoiceLedPadVoicing (harmonySettings, padSettings,
                                           padNotes, padNoteCount)
            : calculatePadVoicing (harmonySettings, padSettings);
        auto wanted = voicing.notes;
        auto wantedCount = voicing.noteCount;

        auto changed = wantedCount != padNoteCount;
        for (auto i = 0; i < wantedCount && ! changed; ++i)
            changed = wanted[static_cast<size_t> (i)] != padNotes[static_cast<size_t> (i)];
        const auto articulationChanged = padSettings.velocity != padLastVelocity
            || padSettings.midiChannel != padLastChannel
            || padSettings.strum != padLastStrum || padSettings.group != padLastGroup
            || padSettings.voicing != padLastVoicing
            || padSettings.inversion != padLastInversion
            || padSettings.registerOctaves != padLastRegister
            || padSettings.strumDivision != padLastStrumDivision
            || padSettings.quantize != padLastQuantize;

        if (changed || articulationChanged || harmonyRetrigger)
        {
            stopPad();
            padNotes = wanted;
            padNoteCount = wantedCount;
            padNoteSounded.fill (false);
            for (auto i = 0; i < padNoteCount; ++i)
                padChannels[static_cast<size_t> (i)] =
                    juce::jlimit (1, 16, padSettings.midiChannel);

            static constexpr std::array<int, 21> ticks {
                576,384,256,288,192,128,144,96,64,72,48,32,36,24,16,18,12,8,9,6,3
            };
            padStrumIntervalPpq = static_cast<double> (
                ticks[static_cast<size_t> (juce::jlimit (0, 20, padSettings.strumDivision))]) / ppqn;
            const auto quantize = juce::jlimit (0, 2, padSettings.quantize);
            const auto grid = quantize == 1 ? 1.0 : 0.5;
            const auto triggerPpq = quantize == 0 ? currentPpq
                : std::ceil (currentPpq / grid - 1.0e-9) * grid;
            if (triggerPpq < padEndPpq - 1.0e-12)
                startPad (triggerPpq);
            else
            {
                padPendingTrigger = true;
                padPendingTriggerPpq = triggerPpq;
            }
        }

        padLastVelocity = padSettings.velocity;
        padLastChannel = padSettings.midiChannel;
        padLastStrum = padSettings.strum;
        padLastGroup = padSettings.group;
        padLastVoicing = padSettings.voicing;
        padLastInversion = padSettings.inversion;
        padLastRegister = padSettings.registerOctaves;
        padLastStrumDivision = padSettings.strumDivision;
        padLastQuantize = padSettings.quantize;
    }

    auto stopDrone = [&] (int sampleOffset)
    {
        for (auto i = 0; i < droneNoteCount; ++i)
            emitNoteOff (midi, droneActiveChannel,
                         droneNotes[static_cast<size_t> (i)], sampleOffset);
        if (dronePitchBendActive)
            midi.addEvent (juce::MidiMessage::pitchWheel (
                droneActiveChannel, 8192), sampleOffset);
        droneNoteCount = 0;
        droneScheduledNoteOff = false;
        droneStrumNoteCount = droneNextStrumNote = 0;
        dronePendingSlideEvents = droneSlideEvent = 0;
        dronePitchBendActive = false;
    };
    if (! isPlaying || ! droneSettings.enabled)
    {
        stopDrone (0);
        droneLastBoundary = -1;
        droneLastDivision = -1;
        droneLastPatternLength = -1;
        droneLastSource = -1;
        dronePendingRatchets = 0;
        droneStrumNoteCount = droneNextStrumNote = 0;
        dronePendingSlideEvents = droneSlideEvent = 0;
        dronePatternStep.store (-1);
        droneLastHarmonyRoot = droneLastHarmonyScale = -1;
        droneLastHarmonyDegree = droneLastHarmonyChordType = -1;
        return;
    }

    const auto source = juce::jlimit (static_cast<int> (droneSourceKey),
                                      static_cast<int> (droneSourceChromatic),
                                      droneSettings.source);
    const auto chordMode = source != droneSourceKey;
    static constexpr std::array<int, 12> keyMidi { 0, 7, 2, 9, 4, 11, 6, 1, 8, 3, 10, 5 };
    const auto tones = chordTones (harmonySettings);
    const auto chordRootClass = tones.rootClass;
    const auto rootClass = chordMode ? chordRootClass
                                     : keyMidi[static_cast<size_t> (
                                           juce::jlimit (0, 11, harmonySettings.root))];
    auto base = 12 * (juce::jlimit (0, 3, droneSettings.position) + 2) + rootClass;
    std::array<int, 22> wanted { base, base + 12, base + 7 };
    auto wantedCount = 1;
    if (droneSettings.type == 1) wanted[1] = base + 12, wantedCount = 2;
    if (droneSettings.type == 2) wanted[1] = base + 7, wantedCount = 2;
    if (droneSettings.type >= 3) wanted[1] = base + 7, wanted[2] = base + 12, wantedCount = 3;

    std::array<int, 22> chordNotes {};
    auto chordNoteCount = 0;
    std::array<bool, 12> chordClasses {};
    MotifSettings chordLookup;
    chordLookup.patternType = 0;
    chordLookup.position = 2;
    for (auto voice = 1; voice <= 7; ++voice)
        chordClasses[static_cast<size_t> (
            getMidiNote (harmonySettings, chordLookup, voice) % 12)] = true;
    const auto chordBase = 12 * (juce::jlimit (0, 3, droneSettings.position) + 2)
                         + chordRootClass;
    for (auto offset = 0; offset < 12; ++offset)
        if (chordClasses[static_cast<size_t> ((chordBase + offset) % 12)])
            chordNotes[static_cast<size_t> (chordNoteCount++)] = chordBase + offset;

    // Notes permises par SOURCE. La gamme garde aussi les notes de l'accord :
    // un accord emprunté conserve ainsi sa fondamentale et sa quinte.
    auto sourceClasses = chordClasses;
    if (source == droneSourceScale)
    {
        const auto [scale, scaleRoot] = sourceScale (harmonySettings, tones);
        for (auto i = 0; i < scale.length; ++i)
            sourceClasses[static_cast<size_t> (
                (scaleRoot + scale.intervals[static_cast<size_t> (i)]) % 12)] = true;
    }
    // Note permise la plus proche ; à égale distance, dans le sens de la transposition.
    const auto noteInSource = [&] (int note, int transpose)
    {
        if (source != droneSourceChord && source != droneSourceScale)
            return note;
        const auto direction = transpose < 0 ? -1 : 1;
        for (auto distance = 0; distance <= 6; ++distance)
            for (const auto candidate : { note + direction * distance, note - direction * distance })
                if (candidate >= 0 && candidate <= 127
                    && sourceClasses[static_cast<size_t> (candidate % 12)])
                    return candidate;
        return note;
    };

    const auto notesForModifier = [&] (int modifier, std::array<int, 22>& notes,
                                        int& noteCount)
    {
        modifier = juce::jlimit (0, ndlr::drone::count - 1, modifier);
        if (ndlr::drone::isChord (modifier) || ndlr::drone::isHiLow (modifier)
            || ndlr::drone::isStrum (modifier))
        {
            notes = chordNotes;
            noteCount = chordNoteCount;

            if (modifier == ndlr::drone::chordVoicing1
                || modifier == ndlr::drone::chordVoicing2)
            {
                const auto parity = modifier == ndlr::drone::chordVoicing1 ? 0 : 1;
                auto destination = 0;
                for (auto voice = parity; voice < noteCount; voice += 2)
                    notes[static_cast<size_t> (destination++)] =
                        notes[static_cast<size_t> (voice)];
                noteCount = destination;
            }

            auto inversion = ndlr::drone::chordInversionFor (modifier);
            if (ndlr::drone::isInvertedStrum (modifier))
                inversion = 1;
            if (inversion != 0 && noteCount > 0)
            {
                const auto rotation = juce::jmin (std::abs (inversion), noteCount);
                std::array<int, 22> inverted {};
                if (inversion > 0)
                {
                    for (auto voice = 0; voice < noteCount; ++voice)
                    {
                        auto note = notes[static_cast<size_t> ((voice + rotation) % noteCount)];
                        if (voice >= noteCount - rotation)
                            note += 12;
                        inverted[static_cast<size_t> (voice)] = note;
                    }
                }
                else
                {
                    for (auto voice = 0; voice < noteCount; ++voice)
                    {
                        auto note = notes[static_cast<size_t> (
                            (voice + noteCount - rotation) % noteCount)];
                        if (voice < rotation)
                            note -= 12;
                        inverted[static_cast<size_t> (voice)] = note;
                    }
                }
                notes = inverted;
            }

            if (modifier == ndlr::drone::lowest && noteCount > 0)
                noteCount = 1;
            else if (modifier == ndlr::drone::highest && noteCount > 0)
            {
                notes[0] = notes[static_cast<size_t> (noteCount - 1)];
                noteCount = 1;
            }

            if (ndlr::drone::isStrum (modifier) && noteCount > 0)
            {
                const auto emphasisCount = (noteCount + 1) / 2;
                const auto lowOnly = modifier == ndlr::drone::downLow
                                  || modifier == ndlr::drone::downInvertedLow;
                const auto highOnly = modifier == ndlr::drone::downHigh
                                   || modifier == ndlr::drone::downInvertedHigh
                                   || modifier == ndlr::drone::upHigh
                                   || modifier == ndlr::drone::upInvertedHigh;
                if (highOnly)
                {
                    const auto first = noteCount - emphasisCount;
                    for (auto voice = 0; voice < emphasisCount; ++voice)
                        notes[static_cast<size_t> (voice)] =
                            notes[static_cast<size_t> (first + voice)];
                    noteCount = emphasisCount;
                }
                else if (lowOnly)
                    noteCount = emphasisCount;

                if (ndlr::drone::isUpstroke (modifier))
                    std::reverse (notes.begin(), notes.begin() + noteCount);
            }
            return;
        }

        noteCount = 0;
        const auto transpose = ndlr::drone::transposeFor (modifier);
        for (auto voice = 0; voice < wantedCount; ++voice)
        {
            const auto note = noteInSource (juce::jlimit (
                0, 127, wanted[static_cast<size_t> (voice)] + transpose), transpose);
            // Deux voix ramenées à la même note ne la jouent qu'une fois.
            const auto end = notes.begin() + noteCount;
            if (std::find (notes.begin(), end, note) == end)
                notes[static_cast<size_t> (noteCount++)] = note;
        }
    };

    const auto requestedDroneChannel = juce::jlimit (1, 16, droneSettings.midiChannel);
    const auto dividerVelocity = [] (int modifier, int baseVelocity, int hit, int total)
    {
        if (total <= 1)
            return baseVelocity;
        if (ndlr::drone::dividerRises (modifier))
            return juce::jlimit (1, 127, juce::roundToInt (
                static_cast<float> (baseVelocity) * static_cast<float> (hit + 1)
                    / static_cast<float> (total)));
        if (ndlr::drone::dividerFalls (modifier))
            return juce::jlimit (1, 127, juce::roundToInt (
                static_cast<float> (baseVelocity) * static_cast<float> (total - hit)
                    / static_cast<float> (total)));
        return baseVelocity;
    };
    const auto addDroneNote = [&] (int note, int sampleOffset, int velocity)
    {
        if (droneNoteCount >= static_cast<int> (droneNotes.size()))
            return;
        droneNotes[static_cast<size_t> (droneNoteCount++)] = note;
        emitNoteOn (midi, droneActiveChannel, note,
                    juce::jlimit (1, 127, velocity), sampleOffset);
    };
    const auto fireDrone = [&] (const std::array<int, 22>& notes, int noteCount,
                                int sampleOffset, int velocity)
    {
        stopDrone (sampleOffset);
        droneActiveChannel = requestedDroneChannel;
        for (auto i = 0; i < noteCount; ++i)
            addDroneNote (notes[static_cast<size_t> (i)], sampleOffset, velocity);
    };
    const auto startStrum = [&] (const std::array<int, 22>& notes, int noteCount,
                                  double triggerPpq, double gateDurationPpq,
                                  int sampleOffset, int velocity)
    {
        stopDrone (sampleOffset);
        droneActiveChannel = requestedDroneChannel;
        droneStrumNotes = notes;
        droneStrumNoteCount = noteCount;
        droneNextStrumNote = 0;
        droneStrumVelocity = velocity;
        droneStrumIntervalPpq = gateDurationPpq
                             / static_cast<double> (juce::jmax (1, noteCount));
        if (noteCount > 0)
        {
            addDroneNote (droneStrumNotes[0], sampleOffset, velocity);
            droneNextStrumNote = 1;
            droneNextStrumPpq = triggerPpq + droneStrumIntervalPpq;
        }
    };
    const auto startSlide = [&] (int semitones, double boundaryPpq,
                                  double stepPpq, int sampleOffset)
    {
        dronePitchBendActive = true;
        droneSlideTarget = juce::jlimit (0, 16383, juce::roundToInt (
            8192.0 + static_cast<double> (semitones) / 24.0
                * static_cast<double> (semitones > 0 ? 8191 : 8192)));
        constexpr auto slidePoints = 16;
        dronePendingSlideEvents = slidePoints;
        droneSlideEvent = 1;
        droneSlideIntervalPpq = stepPpq * 0.75 / static_cast<double> (slidePoints);
        droneNextSlidePpq = boundaryPpq + droneSlideIntervalPpq;
        midi.addEvent (juce::MidiMessage::pitchWheel (
            droneActiveChannel, 8192), sampleOffset);
    };

    const auto division = juce::jlimit (0, 20, droneSettings.divisionIndex);
    const auto patternLength = juce::jlimit (1, 16, droneSettings.patternLength);
    const auto timingChanged = droneLastBoundary >= 0
        && (division != droneLastDivision || patternLength != droneLastPatternLength);
    // Un nouvel accord (tonalité, degré, déclenchement MIDI) relance le Drone.
    // La gamme et la couleur ne le relancent que si elles changent ses notes
    // (voir voicingChanged) : une modulation de Colors ou de Scales, appliquée
    // au bloc suivant le pas du Drone, le ferait sinon sonner deux fois.
    const auto harmonyChanged = harmonyRetrigger
        || harmonySettings.root != droneLastHarmonyRoot
        || harmonySettings.degree != droneLastHarmonyDegree;
    const auto divisionPpq = static_cast<double> (getDivisionTicks (division))
                           / static_cast<double> (ppqn);
    const auto grid = divisionPpq;
    const auto currentBoundary = static_cast<int64_t> (
        std::floor (currentPpq / grid + 1.0e-9));
    const auto samplesPerQuarter = sampleRate * 60.0 / tempo.load();
    const auto endPpq = currentPpq
        + static_cast<double> (numSamples) / samplesPerQuarter;
    const auto sampleOffsetFor = [&] (double ppq)
    {
        return juce::jlimit (0, juce::jmax (0, numSamples - 1),
            juce::roundToInt ((ppq - currentPpq) * samplesPerQuarter));
    };
    const auto stepForBoundary = [patternLength] (int64_t boundary)
    {
        auto step = static_cast<int> (boundary % patternLength);
        if (step < 0)
            step += patternLength;
        return step;
    };
    const auto emitScheduledOffBefore = [&] (double ppq, bool inclusive)
    {
        if (! droneScheduledNoteOff)
            return;
        const auto due = inclusive ? droneScheduledNoteOffPpq <= ppq + 1.0e-12
                                   : droneScheduledNoteOffPpq < ppq - 1.0e-12;
        if (due)
            stopDrone (sampleOffsetFor (droneScheduledNoteOffPpq));
    };
    const auto processDroneStep = [&] (int64_t boundary, double boundaryPpq,
                                       int sampleOffset)
    {
        const auto step = stepForBoundary (boundary);
        dronePatternStep.store (step);
        dronePendingRatchets = 0;
        if (droneSettings.patternState[static_cast<size_t> (step)] != 1)
            return;

        const auto modifier = juce::jlimit (0, ndlr::drone::count - 1,
            droneSettings.patternModifier[static_cast<size_t> (step)]);
        std::array<int, 22> stepNotes {};
        auto stepNoteCount = 0;
        notesForModifier (modifier, stepNotes, stepNoteCount);
        if (stepNoteCount == 0)
            return;

        const auto gate = juce::jlimit (5, 127,
            droneSettings.patternGate[static_cast<size_t> (step)]);
        const auto divider = ndlr::drone::dividerFor (modifier);
        const auto extension = divider > 1 ? 0 : juce::jlimit (
            0, patternLength - step - 1,
            droneSettings.patternExtension[static_cast<size_t> (step)]);
        const auto intervalPpq = grid / static_cast<double> (divider);
        const auto triggerPpq = juce::jmax (boundaryPpq, currentPpq);
        const auto noteOffPpq = triggerPpq + (divider > 1 ? intervalPpq : grid)
            * (static_cast<double> (extension) + static_cast<double> (gate) / 127.0);
        if (noteOffPpq <= currentPpq + 1.0e-12)
            return;

        const auto stepVelocity = juce::jlimit (1, 127,
            droneSettings.patternVelocity[static_cast<size_t> (step)]);
        const auto velocity = juce::jlimit (1, 127, juce::roundToInt (
            static_cast<float> (stepVelocity)
                * static_cast<float> (juce::jlimit (1, 127, droneSettings.velocity)) / 127.0f));
        const auto attackVelocity = dividerVelocity (modifier, velocity, 0, divider);
        if (ndlr::drone::isStrum (modifier))
            startStrum (stepNotes, stepNoteCount, triggerPpq,
                        noteOffPpq - triggerPpq,
                        sampleOffset, attackVelocity);
        else
            fireDrone (stepNotes, stepNoteCount, sampleOffset, attackVelocity);
        if (ndlr::drone::isSlide (modifier))
        {
            // Le pitch bend déplace toutes les voix : la fondamentale fixe l'arrivée.
            const auto slide = ndlr::drone::slideFor (modifier);
            startSlide (noteInSource (base + slide, slide) - base,
                        boundaryPpq, grid, sampleOffset);
        }
        droneActiveStep = step;
        droneScheduledNoteOff = true;
        droneScheduledNoteOffPpq = noteOffPpq;

        if (divider > 1)
        {
            dronePendingRatchets = divider - 1;
            droneNextRatchetPpq = boundaryPpq + intervalPpq;
            while (dronePendingRatchets > 0
                   && droneNextRatchetPpq <= currentPpq + 1.0e-12)
            {
                --dronePendingRatchets;
                droneNextRatchetPpq += intervalPpq;
            }
            droneRatchetIntervalPpq = intervalPpq;
            droneRatchetVelocity = velocity;
            droneRatchetGate = gate;
            droneRatchetModifier = modifier;
            droneRatchetHit = 1;
            droneRatchetNotes = stepNotes;
            droneRatchetNoteCount = stepNoteCount;
        }
    };

    const auto processRatchetsBefore = [&] (double limitPpq, bool inclusive)
    {
        while (dronePendingRatchets > 0)
        {
            const auto due = inclusive ? droneNextRatchetPpq <= limitPpq + 1.0e-12
                                       : droneNextRatchetPpq < limitPpq - 1.0e-12;
            if (! due)
                break;
            emitScheduledOffBefore (droneNextRatchetPpq, true);
            const auto total = ndlr::drone::dividerFor (droneRatchetModifier);
            fireDrone (droneRatchetNotes, droneRatchetNoteCount,
                       sampleOffsetFor (droneNextRatchetPpq),
                       dividerVelocity (droneRatchetModifier, droneRatchetVelocity,
                                        droneRatchetHit, total));
            droneScheduledNoteOff = true;
            droneScheduledNoteOffPpq = droneNextRatchetPpq + droneRatchetIntervalPpq
                * static_cast<double> (droneRatchetGate) / 127.0;
            --dronePendingRatchets;
            ++droneRatchetHit;
            droneNextRatchetPpq += droneRatchetIntervalPpq;
        }
    };
    const auto processStrumsBefore = [&] (double limitPpq, bool inclusive)
    {
        while (droneNextStrumNote < droneStrumNoteCount)
        {
            const auto due = inclusive ? droneNextStrumPpq <= limitPpq + 1.0e-12
                                       : droneNextStrumPpq < limitPpq - 1.0e-12;
            if (! due)
                break;
            addDroneNote (droneStrumNotes[static_cast<size_t> (droneNextStrumNote)],
                          sampleOffsetFor (droneNextStrumPpq), droneStrumVelocity);
            ++droneNextStrumNote;
            droneNextStrumPpq += droneStrumIntervalPpq;
        }
    };
    const auto processSlidesBefore = [&] (double limitPpq, bool inclusive)
    {
        while (dronePendingSlideEvents > 0)
        {
            const auto due = inclusive ? droneNextSlidePpq <= limitPpq + 1.0e-12
                                       : droneNextSlidePpq < limitPpq - 1.0e-12;
            if (! due)
                break;
            constexpr auto slidePoints = 16;
            const auto value = juce::jlimit (0, 16383, juce::roundToInt (
                8192.0 + static_cast<double> (droneSlideTarget - 8192)
                    * static_cast<double> (droneSlideEvent)
                    / static_cast<double> (slidePoints)));
            midi.addEvent (juce::MidiMessage::pitchWheel (
                droneActiveChannel, value), sampleOffsetFor (droneNextSlidePpq));
            --dronePendingSlideEvents;
            ++droneSlideEvent;
            droneNextSlidePpq += droneSlideIntervalPpq;
        }
    };

    if (timingChanged)
    {
        stopDrone (0);
        droneLastBoundary = -1;
        dronePendingRatchets = 0;
        droneStrumNoteCount = droneNextStrumNote = 0;
        dronePendingSlideEvents = droneSlideEvent = 0;
    }
    emitScheduledOffBefore (currentPpq, true);

    if (currentBoundary != droneLastBoundary)
    {
        processDroneStep (currentBoundary, static_cast<double> (currentBoundary) * grid, 0);
        droneLastBoundary = currentBoundary;
    }
    else
    {
        dronePatternStep.store (stepForBoundary (currentBoundary));
        const auto sourceChanged = source != droneLastSource;
        std::array<int, 22> currentNotes {};
        auto currentNoteCount = 0;
        const auto activeStep = juce::jlimit (0, patternLength - 1,
                                              juce::jmax (0, droneActiveStep));
        const auto activeModifier = juce::jlimit (0, ndlr::drone::count - 1,
            droneSettings.patternModifier[static_cast<size_t> (activeStep)]);
        notesForModifier (activeModifier, currentNotes, currentNoteCount);
        const auto strumIsStillStarting = ndlr::drone::isStrum (activeModifier)
                                       && droneNextStrumNote < droneStrumNoteCount;
        auto voicingChanged = ! strumIsStillStarting
            && (currentNoteCount != droneNoteCount
                || requestedDroneChannel != droneActiveChannel);
        if (! strumIsStillStarting)
            for (auto voice = 0; voice < currentNoteCount && ! voicingChanged; ++voice)
                voicingChanged = currentNotes[static_cast<size_t> (voice)]
                              != droneNotes[static_cast<size_t> (voice)];
        if (droneNoteCount > 0 && (harmonyChanged || voicingChanged || sourceChanged))
        {
            const auto scheduled = droneScheduledNoteOff;
            const auto scheduledPpq = droneScheduledNoteOffPpq;
            const auto stepVelocity = juce::jlimit (1, 127,
                droneSettings.patternVelocity[static_cast<size_t> (activeStep)]);
            fireDrone (currentNotes, currentNoteCount, 0,
                       juce::jlimit (1, 127, juce::roundToInt (
                static_cast<float> (stepVelocity)
                    * static_cast<float> (juce::jlimit (1, 127, droneSettings.velocity)) / 127.0f)));
            droneScheduledNoteOff = scheduled;
            droneScheduledNoteOffPpq = scheduledPpq;
            droneRatchetNotes = currentNotes;
            droneRatchetNoteCount = currentNoteCount;
        }
    }

    for (auto boundary = currentBoundary + 1;
         static_cast<double> (boundary) * grid < endPpq - 1.0e-12;
         ++boundary)
    {
        const auto boundaryPpq = static_cast<double> (boundary) * grid;
        processStrumsBefore (boundaryPpq, false);
        processSlidesBefore (boundaryPpq, false);
        processRatchetsBefore (boundaryPpq, false);
        emitScheduledOffBefore (boundaryPpq, true);
        processDroneStep (boundary, boundaryPpq, sampleOffsetFor (boundaryPpq));
        droneLastBoundary = boundary;
    }
    processStrumsBefore (endPpq, false);
    processSlidesBefore (endPpq, false);
    processRatchetsBefore (endPpq, false);
    emitScheduledOffBefore (endPpq, false);

    droneLastDivision = division;
    droneLastPatternLength = patternLength;
    droneLastSource = source;
    droneLastHarmonyRoot = harmonySettings.root;
    droneLastHarmonyScale = effectiveScale (harmonySettings);
    droneLastHarmonyDegree = harmonySettings.degree;
    droneLastHarmonyChordType = colourKey (harmonySettings);
}

static bool isMinorScale (int scaleIndex) noexcept
{
    const auto& scale = ndlr::harmony::scales[static_cast<size_t> (juce::jlimit (
        0, static_cast<int> (ndlr::harmony::scales.size()) - 1, scaleIndex))];
    auto minorThird = false, majorThird = false;
    for (auto i = 0; i < scale.length; ++i)
    {
        minorThird = minorThird || scale.intervals[static_cast<size_t> (i)] == 3;
        majorThird = majorThird || scale.intervals[static_cast<size_t> (i)] == 4;
    }
    return minorThird && ! majorThird;
}

void NdlrEngine::applyHarmonySequencer (HarmonySettings& harmony, bool& retrigger,
                                        bool manualTrigger, double currentPpq,
                                        double endPpq, double quartersPerBar,
                                        bool isPlaying) noexcept
{
    const auto& settings = sequencerSettings;
    const auto loopLength = settings.harmonicLoop < 2 ? 0
        : juce::jmin (settings.harmonicLoop, static_cast<int> (harmonicLoopChords.size()));
    if (loopLength == 0)
        harmonicLoopValid.store (false);
    if (! settings.enabled || ! settings.useHarmonicEngine || loopLength == 0)
        harmonicLoopDisplay.store (-1);
    if (! settings.enabled)
    {
        sequencerActive = false;
        sequencerStep.store (-1);
        soundingStep = -1;
        soundingStepDisplay.store (-1);
        sequencerEngineChord.store (-1);
        harmonicTransition.store (-1);
        sequencerWasPlaying = isPlaying;
        return;
    }

    // Un pas du rythme = gridBars mesures (selon la signature rythmique).
    const auto grid = juce::jmax (1.0e-3, static_cast<double> (juce::jlimit (1, 32, settings.gridBars))
                                              * quartersPerBar);
    const auto inputDegree = juce::jlimit (0, 6, sequencerInputDegree);
    // Départ : activation, début de lecture ou nouvelle graine. Un accord joué
    // à la main (MIDI, roue) fait repartir Harmonic Engine 2 de cet accord ; en
    // mode Chords Sequencer, il sonne jusqu'au prochain pas joué.
    const auto rewound = ! sequencerActive || (isPlaying && ! sequencerWasPlaying)
                      || settings.useHarmonicEngine != sequencerUsedHarmonicEngine;
    const auto started = rewound || settings.seed != sequencerSeed;
    sequencerUsedHarmonicEngine = settings.useHarmonicEngine;
    // Harmonic Engine 2 ne connaît que le majeur et le mineur : il suit la
    // tierce de la gamme active.
    const auto harmonicMode = isMinorScale (effectiveScale (harmony)) ? 1 : 0;
    const auto manual = manualTrigger || sequencerManualChanges != sequencerLastManualChanges;
    sequencerLastManualChanges = sequencerManualChanges;
    sequencerSeed = settings.seed;
    const auto modeChanged = harmonicMode != harmonicEngine.currentMode();
    const auto loopIsLocked = loopLength > 0 && harmonicLoopValid.load();
    if (settings.useHarmonicEngine && loopIsLocked)
    {
        // Verrouillée, la progression ignore la graine, la gamme et les accords
        // joués à la main ; elle suit la tonalité et repart au début avec PLAY.
        const auto restored = harmonicLoopRewind.exchange (false);
        if (rewound || restored)
        {
            harmonicLoopPosition = 0;
            harmonicEngine.play (harmonicLoopChords[0].load());
            harmonicTransition.store (-1);
            harmonicPreviewValid = false;
        }
    }
    else if (settings.useHarmonicEngine && (started || manual || modeChanged))
    {
        // Un changement de mode garde le degré joué, dans l'autre table.
        harmonicEngine.restart (started || manual ? inputDegree : harmonicEngine.step(),
                                harmonicMode,
                                ndlr::sequencer::seedState (settings.seed),
                                settings.harmonic);
        harmonicTransition.store (-1);
        harmonicPreviewValid = false;
    }
    if (settings.useHarmonicEngine && loopLength > 0 && ! loopIsLocked)
    {
        // Verrouillage : l'accord en cours et les suivants, tels qu'affichés.
        auto copy = harmonicEngine;
        harmonicLoopChords[0].store (copy.chord());
        for (size_t i = 1; i < harmonicLoopChords.size(); ++i)
            harmonicLoopChords[i].store (copy.advance (settings.harmonic, harmonicMemory));
        harmonicLoopPosition = 0;
        harmonicLoopRewind.store (false);
        harmonicLoopValid.store (true);
        harmonicLoopVersion.fetch_add (1);
    }
    if (started)
    {
        // Le premier pas joue l'accord de départ : pas de changement à l'instant 0.
        sequencerLastBoundary = static_cast<int64_t> (std::floor (currentPpq / grid + 1.0e-9));
        sequencerActive = true;
    }
    else if (std::abs (grid - sequencerLastGrid) > 1.0e-9)
        // DIV ou la signature a changé : les pas n'ont plus la même numérotation.
        sequencerLastBoundary = static_cast<int64_t> (std::floor (currentPpq / grid + 1.0e-9));
    else if (static_cast<double> (sequencerLastBoundary) * grid > currentPpq + 0.01)
        // Retour en arrière (boucle de l'hôte) : un pas pile au point de retour compte.
        sequencerLastBoundary = static_cast<int64_t> (std::ceil (currentPpq / grid - 1.0e-9)) - 1;
    sequencerLastGrid = grid;

    auto changed = false;
    if (! settings.useHarmonicEngine)
    {
        // Un degré choisi à la main pour un pas fait entendre ce pas.
        if (! isPlaying || manual || rewound)
            soundingStep = isPlaying && ! manualTrigger
                ? juce::jlimit (-1, ndlr::sequencer::maxSteps - 1, settings.manualStep) : -1;
        // La lecture peut démarrer au milieu de la séquence, ou sur le premier pas.
        if (isPlaying && rewound)
        {
            soundingStep = ndlr::sequencer::soundingStep (settings, sequencerLastBoundary);
            changed = soundingStep >= 0;
        }
    }
    if (isPlaying)
    {
        // Les pas qui tombent dans ce bloc s'appliquent dès son début : les
        // notes jouées sur le pas entendent déjà le nouvel accord.
        for (auto boundary = sequencerLastBoundary + 1;
             static_cast<double> (boundary) * grid < endPpq - 1.0e-12; ++boundary)
        {
            if (! settings.hold && settings.useHarmonicEngine
                && ndlr::sequencer::isPulse (settings, boundary))
            {
                if (loopLength > 0)
                {
                    harmonicLoopPosition = harmonicLoopPosition + 1 >= loopLength
                        ? 0 : harmonicLoopPosition + 1;
                    harmonicEngine.play (harmonicLoopChords[
                        static_cast<size_t> (harmonicLoopPosition)].load());
                }
                else
                    harmonicEngine.advance (settings.harmonic, harmonicMemory);
                harmonicTransition.store (harmonicEngine.lastTransition());
                harmonicPreviewValid = false;
                changed = true;
            }
            else if (! settings.useHarmonicEngine
                     && ndlr::sequencer::changesChord (settings, boundary))
            {
                soundingStep = ndlr::sequencer::stepAt (settings, boundary);
                changed = true;
            }
            sequencerLastBoundary = boundary;
        }
        sequencerStep.store (ndlr::sequencer::stepAt (settings, sequencerLastBoundary));
    }
    else
    {
        sequencerLastBoundary = static_cast<int64_t> (std::floor (currentPpq / grid + 1.0e-9));
        sequencerStep.store (-1);
    }

    if (changed)
    {
        retrigger = true;
        sequencerOutputDegree.store (settings.useHarmonicEngine
            ? harmonicEngine.step()
            : ndlr::sequencer::stepDegree (settings.chords[static_cast<size_t> (soundingStep)]));
        sequencerOutputCounter.fetch_add (1);
    }
    if (settings.useHarmonicEngine)
    {
        // Aperçu plus coûteux : recalculé seulement quand il peut changer.
        const auto version = harmonicMemory.version();
        if (! harmonicPreviewValid || version != harmonicPreviewVersion
            || settings.harmonic != harmonicPreviewSettings || loopLength != harmonicPreviewLoop)
        {
            auto copy = harmonicEngine;
            for (size_t i = 0; i < sequencerPreviewChords.size(); ++i)
            {
                if (loopLength > 0)
                    copy.play (harmonicLoopChords[static_cast<size_t> (
                        (harmonicLoopPosition + 1 + static_cast<int> (i)) % loopLength)].load());
                else
                    copy.advance (settings.harmonic, harmonicMemory);
                sequencerPreviewChords[i].store (copy.chord());
            }
            harmonicPreviewVersion = version;
            harmonicPreviewSettings = settings.harmonic;
            harmonicPreviewLoop = loopLength;
            harmonicPreviewValid = true;
        }
        harmony.degree = harmonicEngine.step();
        harmony.engineChord = harmonicEngine.chord();
        sequencerEngineChord.store (harmony.engineChord);
        harmonicLoopDisplay.store (loopLength > 0 ? harmonicLoopPosition : -1);
        soundingStep = -1;
        soundingStepDisplay.store (-1);
        sequencerWasPlaying = isPlaying;
        return;
    }
    harmonicTransition.store (-1);
    {
        // Prochains accords : à l'arrêt, ceux que PLAY fera entendre.
        auto boundary = isPlaying ? sequencerLastBoundary + 1 : int64_t { 0 };
        const auto last = boundary + ndlr::sequencer::maxSteps * ndlr::sequencer::previewLength;
        for (auto& preview : sequencerPreviewChords)
        {
            while (boundary < last && ! ndlr::sequencer::changesChord (settings, boundary))
                ++boundary;
            preview.store (boundary < last
                ? settings.chords[static_cast<size_t> (ndlr::sequencer::stepAt (settings, boundary))]
                : ndlr::sequencer::emptyStep);
            if (boundary < last) ++boundary;
        }
    }

    // Lu à chaque bloc : modifier le pas en cours s'entend aussitôt.
    const auto code = soundingStep >= 0 ? settings.chords[static_cast<size_t> (soundingStep)]
                                        : ndlr::sequencer::emptyStep;
    if (! ndlr::sequencer::isStepChord (code))
        soundingStep = -1;
    applyStepChord (code, harmony);
    sequencerEngineChord.store (harmony.engineChord);
    soundingStepDisplay.store (soundingStep);
    sequencerWasPlaying = isPlaying;
}

void NdlrEngine::processMotif (MotifRuntimeState& runtime,
                               juce::MidiBuffer& midi, int numSamples,
                               double currentPpq, bool isPlaying,
                               const HarmonySettings& harmonySettings,
                               const MotifSettings& settings)
{
    const auto length = juce::jlimit (1, 16, settings.length);
    const auto rhythmLength = juce::jlimit (4, 32, settings.rhythmLength);
    runtime.patternLength.store (length);

    const auto lengthsChanged = runtime.lastPatternLength >= 0
        && (runtime.lastPatternLength != length
            || runtime.lastRhythmLength != rhythmLength);
    runtime.lastPatternLength = length;
    runtime.lastRhythmLength = rhythmLength;

    if (! isPlaying || ! settings.enabled)
    {
        stopActiveNote (runtime, midi, 0);
        runtime.patternStep.store (-1);
        runtime.rhythmStep.store (-1);
        runtime.noteCounter = 0;
        runtime.lastBoundaryPpq = -1.0;
        runtime.pendingRatchets = 0;
        runtime.scheduledNoteOff = false;
        return;
    }

    // Pattern and rhythm lengths remain independent, but changing either one
    // starts a fresh phase relationship at the next sounding rhythm step.
    // This is the same resynchronisation that previously happened only after
    // stopping and restarting the transport.
    if (lengthsChanged)
    {
        runtime.noteCounter = 0;
        runtime.patternStep.store (-1);
    }

    const auto divisionTicks = getDivisionTicks (settings.divisionIndex);
    const auto stepPpq = static_cast<double> (divisionTicks) / ppqn;
    const auto absoluteTick = static_cast<int64_t> (std::floor (currentPpq * ppqn + 1.0e-9));
    const auto stepNumber = absoluteTick / divisionTicks;
    const auto signedRotation = juce::jlimit (-(rhythmLength - 1), rhythmLength - 1,
                                              settings.rotation);
    // Convention UI : une valeur positive tourne la roue dans le sens horaire.
    const auto rotation = (((-signedRotation) % rhythmLength) + rhythmLength) % rhythmLength;
    const auto euclideanPattern = ndlr::rhythm::euclidean (
        rhythmLength, juce::jlimit (1, rhythmLength, settings.euclideanPulses), rotation);
    runtime.rhythmStep.store (static_cast<int> (
        ndlr::timing::positiveModulo (stepNumber, static_cast<int64_t> (rhythmLength))));

    const auto currentTempo = tempo.load();
    const auto samplesPerQuarter = sampleRate * 60.0 / currentTempo;
    const auto endPpq = currentPpq + static_cast<double> (numSamples) / samplesPerQuarter;
    auto boundaryNumber = static_cast<int64_t> (std::ceil (currentPpq / stepPpq - 1.0e-9));

    // Quand un pas tombe pile sur la frontière entre deux blocs audio, un
    // arrondi peut le faire réapparaître au début du bloc suivant. Il a déjà
    // été joué : on le saute. Seul un vrai retour en arrière du transport
    // (boucle du DAW, relocalisation) relance le motif à son premier pas.
    if (runtime.lastBoundaryPpq >= 0.0)
    {
        const auto jitterPpq = 2.0 / samplesPerQuarter; // deux échantillons
        if (currentPpq < runtime.lastBoundaryPpq - jitterPpq)
            runtime.noteCounter = 0;
        else
            while (static_cast<double> (boundaryNumber) * stepPpq
                   <= runtime.lastBoundaryPpq + 1.0e-9)
                ++boundaryNumber;
    }

    if (runtime.scheduledNoteOff && runtime.scheduledNoteOffPpq < endPpq - 1.0e-12)
    {
        const auto offset = juce::jlimit (0, juce::jmax (0, numSamples - 1),
            juce::roundToInt ((runtime.scheduledNoteOffPpq - currentPpq) * samplesPerQuarter));
        emitNoteOff (midi, runtime.scheduledChannel, runtime.scheduledNote, offset);
        runtime.scheduledNoteOff = false;
        runtime.noteIsActive = false;
    }

    auto scheduleGateOff = [&] (double startPpq, double durationPpq, int channel, int note)
    {
        const auto offPpq = startPpq + durationPpq;
        if (offPpq < endPpq - 1.0e-12)
        {
            const auto offset = juce::jlimit (0, juce::jmax (0, numSamples - 1),
                juce::roundToInt ((offPpq - currentPpq) * samplesPerQuarter));
            emitNoteOff (midi, channel, note, offset);
            runtime.noteIsActive = false;
        }
        else
        {
            runtime.scheduledNoteOff = true;
            runtime.scheduledNoteOffPpq = offPpq;
            runtime.scheduledChannel = channel;
            runtime.scheduledNote = note;
        }
    };

    auto emitPendingRatchets = [&]
    {
        while (runtime.pendingRatchets > 0 && runtime.nextRatchetPpq < endPpq - 1.0e-12)
        {
            if (runtime.nextRatchetPpq >= currentPpq - 1.0e-12)
            {
                const auto offset = juce::jlimit (0, juce::jmax (0, numSamples - 1),
                    juce::roundToInt ((runtime.nextRatchetPpq - currentPpq) * samplesPerQuarter));
                runtime.scheduledNoteOff = false;
                stopActiveNote (runtime, midi, offset);
                auto hitVelocity = runtime.ratchetVelocity;
                if (settings.ratchetVelocityMode == 1)
                    hitVelocity = juce::jmax (1, runtime.ratchetVelocity * (runtime.ratchetHit + 1) / runtime.ratchetTotal);
                else if (settings.ratchetVelocityMode == 2)
                    hitVelocity = juce::jmax (1, runtime.ratchetVelocity * (runtime.ratchetTotal - runtime.ratchetHit) / runtime.ratchetTotal);

                emitNoteOn (midi, runtime.ratchetChannel, runtime.ratchetNote,
                            hitVelocity, offset);
                runtime.noteIsActive = true;
                runtime.activeNote = runtime.ratchetNote;
                runtime.activeChannel = runtime.ratchetChannel;
                if (! (runtime.ratchetTieAfter && runtime.ratchetHit == runtime.ratchetTotal - 1))
                    scheduleGateOff (runtime.nextRatchetPpq,
                                     runtime.ratchetIntervalPpq
                                         * juce::jlimit (5, 127, runtime.ratchetGate) / 127.0,
                                     runtime.ratchetChannel, runtime.ratchetNote);
            }

            runtime.nextRatchetPpq += runtime.ratchetIntervalPpq;
            --runtime.pendingRatchets;
            ++runtime.ratchetHit;
        }
    };

    // Termine d'abord les sous-frappes commencées dans le bloc précédent.
    emitPendingRatchets();

    for (;; ++boundaryNumber)
    {
        const auto boundaryPpq = static_cast<double> (boundaryNumber) * stepPpq;
        if (boundaryPpq >= endPpq - 1.0e-12)
            break;

        const auto sampleOffset = juce::jlimit (
            0, juce::jmax (0, numSamples - 1),
            juce::roundToInt ((boundaryPpq - currentPpq) * samplesPerQuarter));
        runtime.lastBoundaryPpq = boundaryPpq;

        const auto rhythmStep = static_cast<int> (
            ndlr::timing::positiveModulo (boundaryNumber, static_cast<int64_t> (rhythmLength)));
        runtime.rhythmStep.store (rhythmStep);
        const auto sourceStep = settings.rhythmMode == 1
                              ? rhythmStep : (rhythmStep + rotation) % rhythmLength;
        const auto rhythmState = settings.rhythmMode == 1
                               ? euclideanPattern[static_cast<size_t> (rhythmStep)]
                               : settings.rhythmState[static_cast<size_t> (sourceStep)];

        if (rhythmState == 0) // REST coupe la note et n'avance pas le pattern.
        {
            stopActiveNote (runtime, midi, sampleOffset);
            continue;
        }

        if (rhythmState == 2) // TIE prolonge la note et n'avance pas le pattern.
            continue;

        const auto variedStep = applyVariation (runtime.noteCounter++, length, settings.variation);
        const auto stepGate = juce::jlimit (
            5, 127, settings.patternGates[static_cast<size_t> (variedStep)]);
        const auto useStoredPattern = settings.pattern >= 20
                                   || (settings.customPattern
                                       && settings.pattern == settings.customPatternSource);
        const auto originalPatternValue = useStoredPattern
            ? juce::jmax (1, settings.patternSteps[static_cast<size_t> (variedStep)])
            : getPatternValue (settings.pattern, variedStep);
        // 50 % conserve la forme d'origine. Les deux extremites poussent tous
        // les pas vers le minimum ou le maximum du type de pattern actif.
        static constexpr std::array<int, 3> patternMaxima { 20, 40, 60 };
        const auto patternMaximum = patternMaxima[static_cast<size_t> (
            juce::jlimit (0, 2, settings.patternType))];
        const auto patternValue = applyPatternAmplitude (
            originalPatternValue, settings.patternAmplitude, patternMaximum);
        const auto note = getMidiNote (harmonySettings, settings, patternValue);
        const auto channel = juce::jlimit (1, 16, settings.midiChannel);
        const auto stepVelocity = juce::jlimit (1, 127,
            settings.rhythmVelocity[static_cast<size_t> (sourceStep)]);
        auto velocity = juce::roundToInt (static_cast<float> (stepVelocity * settings.velocity) / 127.0f);
        if (settings.accent == 3)
            velocity = settings.velocity;
        else if (settings.accent >= 4)
        {
            static constexpr std::array<std::array<int, 8>, 7> accentPatterns {{
                {{1,0,0,0,0,0,0,0}}, {{1,0,0,0,0,0,0,0}}, {{1,0,1,0,0,0,0,0}},
                {{1,0,0,0,0,0,0,0}}, {{1,1,0,0,0,0,0,0}}, {{1,0,0,1,0,0,0,0}},
                {{1,0,1,0,1,0,0,0}}
            }};
            static constexpr std::array<int, 7> accentLengths { 2, 4, 6, 3, 4, 6, 8 };
            const auto accentIndex = juce::jlimit (4, 10, settings.accent) - 4;
            const auto& pattern = accentPatterns[static_cast<size_t> (juce::jlimit (4, 10, settings.accent) - 4)];
            velocity = pattern[static_cast<size_t> (rhythmStep % accentLengths[static_cast<size_t> (accentIndex)])] != 0
                     ? settings.velocity
                     : juce::roundToInt (static_cast<float> (settings.velocity) * 0.55f);
        }
        // Accent 2 is the dedicated humanized-rhythm mode. Keeping the jitter
        // here makes Accent 1 (raw rhythm velocity) and the fixed/preset modes
        // behave distinctly, as their explicit menu labels indicate.
        if (settings.accent == 2 && settings.humanize > 0)
        {
            auto& randomState = runtime.humanizeRandomState;
            randomState ^= randomState << 13;
            randomState ^= randomState >> 17;
            randomState ^= randomState << 5;
            const auto range = juce::jmax (1, juce::roundToInt (
                static_cast<float> (velocity * settings.humanize) / 10.0f));
            const auto jitter = static_cast<int> (
                randomState % static_cast<uint32_t> (range * 2 + 1)) - range;
            velocity += jitter;
        }
        velocity = juce::jlimit (1, 127, velocity);

        const auto ratchetCount = juce::jlimit (1, 4,
            settings.rhythmRatchet[static_cast<size_t> (sourceStep)]);
        const auto nextRhythmStep = (rhythmStep + 1) % rhythmLength;
        const auto nextSourceStep = settings.rhythmMode == 1
                                  ? nextRhythmStep : (nextRhythmStep + rotation) % rhythmLength;
        const auto nextState = settings.rhythmMode == 1
                             ? euclideanPattern[static_cast<size_t> (nextRhythmStep)]
                             : settings.rhythmState[static_cast<size_t> (nextSourceStep)];
        const auto tieAfter = nextState == 2;
        auto firstVelocity = velocity;
        if (settings.ratchetVelocityMode == 1 && ratchetCount > 1)
            firstVelocity = juce::jmax (1, velocity / ratchetCount);

        runtime.scheduledNoteOff = false;
        stopActiveNote (runtime, midi, sampleOffset);
        emitNoteOn (midi, channel, note, firstVelocity, sampleOffset);
        runtime.noteIsActive = true;
        runtime.activeNote = note;
        runtime.activeChannel = channel;
        runtime.patternStep.store (variedStep);
        if (! (tieAfter && ratchetCount == 1))
            scheduleGateOff (boundaryPpq,
                             stepPpq / static_cast<double> (ratchetCount)
                                * stepGate / 127.0,
                             channel, note);

        runtime.pendingRatchets = ratchetCount - 1;
        runtime.ratchetNote = note;
        runtime.ratchetChannel = channel;
        runtime.ratchetVelocity = velocity;
        runtime.ratchetGate = stepGate;
        runtime.ratchetTotal = ratchetCount;
        runtime.ratchetHit = 1;
        runtime.ratchetTieAfter = tieAfter;
        runtime.ratchetIntervalPpq = stepPpq / static_cast<double> (ratchetCount);
        runtime.nextRatchetPpq = boundaryPpq + runtime.ratchetIntervalPpq;
        emitPendingRatchets();
    }
}
int NdlrEngine::getDivisionTicks (int divisionIndex) noexcept
{
    // Musical divisions expressed on NDLR's 96 PPQN clock.
    static constexpr std::array<int, 21> ticks {
        576, 384, 256, 288, 192, 128, 144, 96, 64, 72, 48,
        32, 36, 24, 16, 18, 12, 8, 9, 6, 3
    };

    return ticks[static_cast<size_t> (juce::jlimit (0, static_cast<int> (ticks.size()) - 1,
                                                    divisionIndex))];
}

int NdlrEngine::applyVariation (int64_t stepNumber, int length, int variation) noexcept
{
    const auto forward = static_cast<int> (stepNumber % length);

    switch (variation)
    {
        case 1: // Reverse
            return length - 1 - forward;

        case 2: // Ping-pong
        {
            const auto period = juce::jmax (1, length * 2 - 2);
            const auto position = static_cast<int> (stepNumber % period);
            return position < length ? position : period - position;
        }

        case 3: // Ping-pong with held end points
        {
            const auto period = length * 2;
            const auto position = static_cast<int> (stepNumber % period);
            return position < length ? position : period - 1 - position;
        }

        case 4: // Odd steps, then even steps
        {
            const auto oddCount = length / 2;
            return forward < oddCount ? forward * 2 + 1 : (forward - oddCount) * 2;
        }

        case 5: // Deterministic random order, stable when the host seeks
        {
            auto value = static_cast<uint32_t> (stepNumber);
            value ^= value >> 16;
            value *= 0x7feb352du;
            value ^= value >> 15;
            value *= 0x846ca68bu;
            value ^= value >> 16;
            return static_cast<int> (value % static_cast<uint32_t> (length));
        }

        default:
            return forward;
    }
}

int NdlrEngine::getPatternValue (int pattern, int motifStep) noexcept
{
    static constexpr std::array<std::array<int, 16>, 20> patterns {{
        {{0,1,2,3,4,5,6,7,6,5,4,3,2,1,0,1}}, {{0,2,4,1,3,5,2,4,6,3,5,7,4,6,5,3}},
        {{0,2,0,3,0,4,0,5,0,4,0,3,0,2,0,1}}, {{0,2,1,3,2,4,3,5,4,6,5,7,6,5,4,3}},
        {{0,4,1,4,2,4,3,4,2,4,1,4,0,4,1,2}}, {{0,1,2,0,1,2,3,1,2,3,4,2,3,4,5,3}},
        {{0,2,4,6,1,3,5,7,0,2,4,6,1,3,5,4}}, {{0,2,1,2,0,2,1,2,0,3,1,3,0,3,1,3}},
        {{0,1,3,0,1,3,5,0,1,3,5,7,3,5,7,5}}, {{0,3,5,3,0,4,6,4,0,3,5,3,1,4,6,4}},
        {{0,0,1,1,2,2,3,3,4,4,5,5,4,3,2,1}}, {{0,7,1,6,2,5,3,4,3,5,2,6,1,7,0,4}},
        {{0,1,0,0,1,0,1,0,0,1,0,1,0,0,1,2}}, {{0,1,2,4,0,1,3,4,0,2,3,4,0,1,2,3}},
        {{0,2,4,7,0,2,4,7,0,2,5,7,0,3,5,7}}, {{0,4,2,6,1,5,3,7,0,4,2,6,1,5,3,5}},
        {{0,1,3,2,4,3,5,4,6,5,7,6,8,7,6,5}}, {{0,1,0,2,1,3,2,4,3,5,4,6,5,7,6,4}},
        {{0,3,1,4,2,5,3,6,4,7,5,4,3,5,2,4}}, {{0,2,5,3,0,4,6,2,0,3,5,7,2,4,6,0}}
    }};

    return patterns[static_cast<size_t> (juce::jlimit (0, 19, pattern))]
                   [static_cast<size_t> (juce::jlimit (0, 15, motifStep))] + 1;
}

NdlrEngine::ChordTones NdlrEngine::chordTones (const HarmonySettings& harmony) noexcept
{
    using namespace ndlr::harmony;
    using Formula = std::array<int, 7>;
    static constexpr int x = -1;
    static constexpr std::array<int, 12> keyMidi { 0, 7, 2, 9, 4, 11, 6, 1, 8, 3, 10, 5 };

    // Formules NDLR-Max (rangs dans la gamme) pour les gammes qui n'ont pas
    // 7 notes. Types : 0 triade, 1 7e, 2 sus2, 3 sus4, 4 6te, 6 add9, 7 9e,
    // 12 11e, 13 13e.
    static constexpr std::array<Formula, 14> formulas6 {{
        {{0,2,4,x,x,x,x}}, {{0,2,4,5,x,x,x}}, {{0,1,4,x,x,x,x}}, {{0,3,4,x,x,x,x}},
        {{0,2,4,5,x,x,x}}, {{0,1,2,4,x,x,x}}, {{0,2,4,7,x,x,x}}, {{0,2,4,5,7,x,x}},
        {{0,3,5,x,x,x,x}}, {{0,3,x,x,x,x,x}}, {{0,2,5,x,x,x,x}}, {{0,3,7,x,x,x,x}},
        {{0,1,2,3,4,5,x}}, {{0,1,2,3,4,5,7}}
    }};
    static constexpr std::array<Formula, 14> formulas5 {{
        {{0,1,3,x,x,x,x}}, {{0,1,3,4,x,x,x}}, {{0,1,3,x,x,x,x}}, {{0,2,3,x,x,x,x}},
        {{0,1,3,4,x,x,x}}, {{0,1,2,3,x,x,x}}, {{0,1,3,5,x,x,x}}, {{0,1,3,4,5,x,x}},
        {{0,2,4,x,x,x,x}}, {{0,3,x,x,x,x,x}}, {{0,1,4,x,x,x,x}}, {{0,3,6,x,x,x,x}},
        {{0,1,2,3,4,x,x}}, {{0,1,2,3,4,5,x}}
    }};

    const auto& scale = scales[static_cast<size_t> (
        juce::jlimit (0, static_cast<int> (scales.size()) - 1, effectiveScale (harmony)))];
    const auto keyClass = keyMidi[static_cast<size_t> (juce::jlimit (0, 11, harmony.root))];
    const auto degree = juce::jlimit (0, 6, harmony.degree) % scale.length;
    const auto rootPitch = scale.intervals[static_cast<size_t> (degree)];

    ChordTones tones;
    if (ndlr::harmonic::isValidChord (harmony.engineChord))
    {
        // Harmonic Engine 2 : fondamentale et notes viennent de son accord.
        tones.rootClass = (keyClass + ndlr::harmonic::degreeOf (harmony.engineChord).offset) % 12;
        for (const auto interval : ndlr::harmonic::voicingOf (harmony.engineChord).intervals)
            if (interval >= 0)
                tones.intervals[static_cast<size_t> (tones.count++)] = interval;
        return tones;
    }
    tones.rootClass = (keyClass + rootPitch) % 12;
    const auto add = [&tones] (int interval)
    {
        for (auto i = 0; i < tones.count; ++i)
            if (tones.intervals[static_cast<size_t> (i)] % 12 == interval % 12)
                return;
        if (tones.count < static_cast<int> (tones.intervals.size()))
            tones.intervals[static_cast<size_t> (tones.count++)] = interval;
    };

    if (harmony.colourMode == colourModeChromatic)
    {
        const auto index = juce::jlimit (
            0, static_cast<int> (chromaticChords.size()) - 1, harmony.chromaticType);
        for (const auto interval : chromaticChords[static_cast<size_t> (index)].intervals)
        {
            if (interval < 0)
                break;
            if ((interval == chromaticEleventh || interval == chromaticEleventh + 1)
                && isChromaticThirteenth (index) && ! harmony.playEleventh)
                continue;
            add (interval);
        }
    }
    else
    {
        const auto colour = juce::jlimit (
            0, static_cast<int> (colourNames.size()) - 1, harmony.chordType);
        const auto addStep = [&] (int step)
        {
            const auto index = degree + step;
            add (scale.intervals[static_cast<size_t> (index % scale.length)]
                 + 12 * (index / scale.length) - rootPitch);
        };

        if (scale.length == 7)
        {
            for (const auto step : diatonicColourSteps[static_cast<size_t> (colour)])
            {
                if (step < 0)
                    break;
                if (colour == diatonic13ths && step == 10 && ! harmony.playEleventh)
                    continue;
                addStep (step);
            }
        }
        else if (scale.length == 2)
        {
            addStep (0);
            addStep (1);
        }
        else
        {
            const auto& formulas = scale.length == 5 ? formulas5 : formulas6;
            const auto addFormula = [&] (int type, int from = 0, int to = 7)
            {
                const auto& formula = formulas[static_cast<size_t> (type)];
                for (auto i = from; i < to && formula[static_cast<size_t> (i)] >= 0; ++i)
                    addStep (formula[static_cast<size_t> (i)]);
            };
            switch (colour)
            {
                case diatonicTriads: addFormula (0); break;
                case diatonic7ths:   addFormula (1); break;
                case diatonic9ths:   addFormula (7); break;
                case diatonic11ths:  addFormula (12); break;
                case diatonic13ths:  addFormula (13); break;
                case diatonicSus2:   addFormula (2); break;
                case diatonicSus4:   addFormula (3); break;
                case diatonic6ths:   addFormula (4); break;
                case diatonicAdd9:   addFormula (6); break;
                case diatonic6And9:  addFormula (4); addFormula (6); break;
                case diatonic7Sus4:  addFormula (3); addFormula (1, 3, 4); break;
                case diatonic9Sus4:  addFormula (3); addFormula (1, 3, 4); addFormula (7, 4, 5); break;
                default: addFormula (0); break;
            }
            if (colour == diatonic13ths && ! harmony.playEleventh)
            {
                // 11e : quarte juste, sinon quarte augmentée si la quinte juste est là.
                const auto find = [&tones] (int interval)
                {
                    for (auto i = 0; i < tones.count; ++i)
                        if (tones.intervals[static_cast<size_t> (i)] % 12 == interval)
                            return i;
                    return -1;
                };
                auto eleventh = find (5);
                if (eleventh < 0 && find (7) >= 0)
                    eleventh = find (6);
                if (eleventh >= 0)
                {
                    for (auto i = eleventh; i + 1 < tones.count; ++i)
                        tones.intervals[static_cast<size_t> (i)]
                            = tones.intervals[static_cast<size_t> (i + 1)];
                    --tones.count;
                }
            }
        }
    }

    std::sort (tones.intervals.begin(), tones.intervals.begin() + tones.count);
    return tones;
}

NdlrEngine::SourceScale NdlrEngine::sourceScale (const HarmonySettings& harmony,
                                                 const ChordTones& tones) noexcept
{
    static constexpr std::array<int, 12> keyMidi { 0, 7, 2, 9, 4, 11, 6, 1, 8, 3, 10, 5 };
    // En mode chromatique, la gamme suit l'accord et part de sa
    // fondamentale ; sinon c'est la gamme choisie, depuis la tonique.
    const auto keyClass = keyMidi[static_cast<size_t> (juce::jlimit (0, 11, harmony.root))];
    if (harmony.colourMode == ndlr::harmony::colourModeChromatic)
    {
        auto chordMask = 0u;
        for (auto i = 0; i < tones.count; ++i)
            chordMask |= 1u << (tones.intervals[static_cast<size_t> (i)] % 12);
        return { ndlr::harmony::chordScale (chordMask, (tones.rootClass - keyClass + 12) % 12),
                 tones.rootClass };
    }
    return { ndlr::harmony::scales[static_cast<size_t> (
                 juce::jlimit (0, static_cast<int> (ndlr::harmony::scales.size()) - 1,
                               effectiveScale (harmony)))],
             keyClass };
}

int NdlrEngine::getMidiNote (const HarmonySettings& harmony,
                             const MotifSettings& motif, int patternValue) noexcept
{
    std::array<bool, 12> chordClasses {};
    const auto tones = chordTones (harmony);
    for (auto i = 0; i < tones.count; ++i)
        chordClasses[static_cast<size_t> ((tones.rootClass
            + tones.intervals[static_cast<size_t> (i)]) % 12)] = true;

    static constexpr std::array<std::array<int, 2>, 5> positionRanges {{
        {{12,47}}, {{24,59}}, {{48,71}}, {{60,83}}, {{72,95}}
    }};
    const auto range = positionRanges[static_cast<size_t> (juce::jlimit (0, 4, motif.position))];
    const auto value = juce::jmax (1, patternValue);

    if (motif.patternType == 1)
    {
        // Scale values are degrees, not indices into the subset of notes that
        // happens to fit below the current register ceiling. Keeping a fixed
        // tonic anchor means 1..7 always plays a complete seven-note scale;
        // higher values continue naturally into following octaves.
        const auto [scale, rootClass] = sourceScale (harmony, tones);
        const auto degreeIndex = value - 1;
        const auto scaleIndex = degreeIndex % scale.length;
        const auto octave = degreeIndex / scale.length;
        const auto registerRoot = 36 + juce::jlimit (0, 4, motif.position) * 12
                                + rootClass;
        return juce::jlimit (0, 127,
            registerRoot + scale.intervals[static_cast<size_t> (scaleIndex)]
                         + octave * 12);
    }

    std::array<int, 36> pool {};
    auto poolSize = 0;
    for (auto note = range[0]; note <= range[1]; ++note)
        if (chordClasses[static_cast<size_t> (note % 12)])
            pool[static_cast<size_t> (poolSize++)] = note;

    if (poolSize == 0)
        return 48;

    if (motif.patternType == 2)
        return juce::jlimit (0, 127, pool[0] + value - 1);

    // Chord values are successive chord tones, not indices that wrap inside
    // the small register preview window. Continue collecting chord tones up
    // to the MIDI ceiling so 1..20 can naturally span several octaves.
    std::array<int, 128> chordPool {};
    auto chordPoolSize = 0;
    for (auto note = range[0]; note <= 127; ++note)
        if (chordClasses[static_cast<size_t> (note % 12)])
            chordPool[static_cast<size_t> (chordPoolSize++)] = note;

    if (chordPoolSize == 0)
        return 48;

    return chordPool[static_cast<size_t> (
        juce::jmin (value - 1, chordPoolSize - 1))];
}

NdlrEngine::PadVoicing NdlrEngine::calculatePadVoicing (
    const HarmonySettings& harmony, const PadSettings& pad) noexcept
{
    using namespace ndlr::harmony;

    // Accord de base (fondamentale, tierce, quinte, septième) en position
    // fondamentale dans le registre central (C2 pour C), et extensions
    // (9e, 11e, 13e) au-dessus de l'accord de base.
    const auto tones = chordTones (harmony);
    const auto rootClass = tones.rootClass;
    const auto root = 48 + rootClass;
    std::array<int, 12> base {};
    auto baseCount = 0;
    std::array<int, 12> extensions {};
    auto extensionCount = 0;
    for (auto i = 0; i < tones.count; ++i)
    {
        const auto interval = tones.intervals[static_cast<size_t> (i)];
        if (interval >= 12)
            extensions[static_cast<size_t> (extensionCount++)] = root + interval;
        else
            base[static_cast<size_t> (baseCount++)] = root + interval;
    }
    if (baseCount == 0)
        base[static_cast<size_t> (baseCount++)] = root;

    std::array<bool, 12> chordClasses {};
    std::array<bool, 12> upperExtensionClasses {};
    for (auto i = 0; i < tones.count; ++i)
    {
        const auto interval = tones.intervals[static_cast<size_t> (i)];
        chordClasses[static_cast<size_t> ((rootClass + interval) % 12)] = true;
        if (interval >= 12)
            upperExtensionClasses[static_cast<size_t> ((rootClass + interval) % 12)] = true;
    }
    static constexpr std::array<int, 12> keyMidi { 0, 7, 2, 9, 4, 11, 6, 1, 8, 3, 10, 5 };
    const auto& scale = scales[static_cast<size_t> (
        juce::jlimit (0, static_cast<int> (scales.size()) - 1, effectiveScale (harmony)))];
    const auto keyClass = keyMidi[static_cast<size_t> (juce::jlimit (0, 11, harmony.root))];

    // L'inversion ne fait tourner que l'accord de base.
    const auto inversion = juce::jlimit (
        0, static_cast<int> (padInversionNames.size()) - 1, pad.inversion);
    std::array<int, 12> inv {};
    for (auto voice = 0; voice < baseCount; ++voice)
    {
        auto note = base[static_cast<size_t> ((voice + inversion) % baseCount)];
        if (voice > 0)
            while (note <= inv[static_cast<size_t> (voice - 1)])
                note += 12;
        inv[static_cast<size_t> (voice)] = note;
    }
    const auto at = [&inv] (int index) { return inv[static_cast<size_t> (index)]; };

    std::array<int, 22> voiced {};
    auto voicedCount = 0;
    const auto add = [&] (int note)
    {
        if (voicedCount < static_cast<int> (voiced.size()))
            voiced[static_cast<size_t> (voicedCount++)] = note;
    };
    const auto highest = [&]
    {
        auto top = std::numeric_limits<int>::min();
        for (auto i = 0; i < voicedCount; ++i)
            top = juce::jmax (top, voiced[static_cast<size_t> (i)]);
        return top;
    };
    // Les extensions s'empilent toujours au-dessus de la voix la plus haute.
    const auto stackExtensions = [&] (int first)
    {
        for (auto i = first; i < extensionCount; ++i)
        {
            auto note = extensions[static_cast<size_t> (i)];
            const auto top = highest();
            while (note <= top)
                note += 12;
            add (note);
        }
    };
    const auto addAboveClass = [] (int noteClass, int floor)
    {
        return floor + ((noteClass - floor) % 12 + 12) % 12;
    };

    const auto voicing = juce::jlimit (
        0, static_cast<int> (padVoicingNames.size()) - 1, pad.voicing);
    switch (voicing)
    {
        case padSpread:
            // Basse une octave sous l'accord, quinte au milieu, puis le reste
            // de l'accord dans l'octave supérieure.
            add (at (0) - 12);
            if (baseCount >= 3) add (at (2));
            add (at (0) + 12);
            if (baseCount >= 2) add (at (1) + 12);
            for (auto i = 3; i < baseCount; ++i) add (at (i) + 12);
            stackExtensions (0);
            break;

        case padOpen:
            add (at (0));
            if (baseCount >= 3) add (at (2));
            if (baseCount >= 2) add (at (1) + 12);
            for (auto i = 3; i < baseCount; ++i) add (at (i) + 12);
            stackExtensions (0);
            break;

        case padDrop2:
        case padDrop3:
        case padDrop2And3:
        {
            // Accord serré une octave plus haut, puis la 2e et/ou la 3e voix
            // en partant du haut descend d'une octave.
            for (auto i = 0; i < baseCount; ++i)
            {
                auto note = at (i) + 12;
                const auto fromTop = baseCount - i;
                if ((fromTop == 2 && voicing != padDrop3)
                    || (fromTop == 3 && voicing != padDrop2))
                    note -= 12;
                add (note);
            }
            stackExtensions (0);
            break;
        }

        case padShell:
            // Fondamentale, septième, puis tierce à l'octave : la quinte est omise.
            add (at (0));
            if (baseCount >= 3)
            {
                add (at (baseCount - 1));
                add (at (1) + 12);
            }
            else
                for (auto i = 1; i < baseCount; ++i) add (at (i));
            stackExtensions (0);
            break;

        case padRootlessA:
        case padRootlessB:
        {
            if (baseCount < 2)
            {
                add (at (0));
                stackExtensions (0);
                break;
            }
            // Voicing sans fondamentale : tierce, quinte, septième, plus la 9e
            // si l'accord en a une. Une triade garde sa fondamentale à l'octave
            // (sinon il ne resterait que deux notes). L'inversion est ignorée :
            // ces voicings définissent leur propre basse.
            std::array<int, 12> rootlessTones {};
            auto toneCount = 0;
            for (auto i = 1; i < baseCount; ++i)
                rootlessTones[static_cast<size_t> (toneCount++)] = base[static_cast<size_t> (i)];
            const auto hasNinth = extensionCount > 0
                && extensions[0] - root - 12 < 4;
            if (hasNinth)
                rootlessTones[static_cast<size_t> (toneCount++)] = extensions[0];
            else if (baseCount <= 3)
                rootlessTones[static_cast<size_t> (toneCount++)] = root + 12;

            // Rootless B commence sur la septième (7-9-3-5, ou 7-3-5 sans 9e) ;
            // pour une triade, sur la quinte.
            const auto seventhIndex = (hasNinth || baseCount <= 3) ? toneCount - 2
                                                                   : toneCount - 1;
            const auto rotation = voicing == padRootlessB ? seventhIndex : 0;
            auto first = rootlessTones[static_cast<size_t> (rotation)];
            while (first > rootlessTones[0]) first -= 12;
            if (voicing == padRootlessB && first == rootlessTones[0]) first -= 12;
            add (first);
            for (auto i = 1; i < toneCount; ++i)
                add (addAboveClass (rootlessTones[static_cast<size_t> ((i + rotation) % toneCount)] % 12,
                                    voiced[static_cast<size_t> (voicedCount - 1)] + 1));
            stackExtensions (hasNinth ? 1 : 0);
            break;
        }

        case padQuartal:
        {
            // Quartes diatoniques empilées depuis la fondamentale : chaque voix
            // est la note de gamme la plus proche à une quarte ou plus au-dessus.
            std::array<bool, 12> scaleClasses {};
            for (auto i = 0; i < scale.length; ++i)
                scaleClasses[static_cast<size_t> (
                    (keyClass + scale.intervals[static_cast<size_t> (i)]) % 12)] = true;
            // Un accord chromatique de Harmonic Engine 2 n'est pas dans la
            // gamme : empiler ses propres notes.
            if (ndlr::harmonic::isValidChord (harmony.engineChord)
                && ndlr::harmonic::degreeOf (harmony.engineChord).chromatic)
                scaleClasses = chordClasses;
            const auto count = juce::jlimit (3, 5, baseCount + extensionCount);
            add (root);
            for (auto i = 1; i < count; ++i)
            {
                const auto previous = voiced[static_cast<size_t> (voicedCount - 1)];
                auto note = previous + 5;
                while (! scaleClasses[static_cast<size_t> (note % 12)] && note < previous + 11)
                    ++note;
                if (! scaleClasses[static_cast<size_t> (note % 12)])
                    note = previous + 5;
                add (note);
            }
            break;
        }

        case padGuitar:
        {
            // Accord de guitare jouable en accordage standard : la basse
            // (fondamentale ou note d'inversion) est sur la corde de Mi grave
            // ou de La, puis chaque corde aiguë prend une note de l'accord dans
            // une fenêtre de quatre cases, en couvrant d'abord tierce et septième.
            static constexpr std::array<int, 6> tuning { 40, 45, 50, 55, 59, 64 };
            const auto bassClass = at (0) % 12;
            auto bassString = 0;
            auto bassFret = ((bassClass - tuning[0]) % 12 + 12) % 12;
            if (bassFret > 5)
            {
                bassString = 1;
                bassFret = ((bassClass - tuning[1]) % 12 + 12) % 12;
            }
            add (tuning[static_cast<size_t> (bassString)] + bassFret);

            std::array<bool, 12> used {};
            used[static_cast<size_t> (bassClass)] = true;
            // Note encore absente : tierce/septième d'abord, puis extensions,
            // quinte, fondamentale. Note déjà jouée : on double de préférence
            // la fondamentale, puis la quinte, jamais d'abord la tierce.
            const auto rank = [&] (int noteClass, bool alreadyUsed)
            {
                const auto interval = (noteClass - rootClass + 12) % 12;
                const auto isExtension = upperExtensionClasses[static_cast<size_t> (noteClass)];
                if (! alreadyUsed)
                    return interval == 0 ? 4 : interval == 7 ? 3 : isExtension ? 2 : 1;
                return 50 + (interval == 0 ? 1 : interval == 7 ? 2 : isExtension ? 3 : 4);
            };
            for (auto string = bassString + 1; string < 6; ++string)
            {
                auto bestNote = -1;
                auto bestScore = std::numeric_limits<int>::max();
                for (auto fret = 0; fret <= bassFret + 2; ++fret)
                {
                    if (fret != 0 && fret < bassFret - 2)
                        continue;
                    const auto note = tuning[static_cast<size_t> (string)] + fret;
                    const auto noteClass = note % 12;
                    if (! chordClasses[static_cast<size_t> (noteClass)]
                        || note <= voiced[static_cast<size_t> (voicedCount - 1)])
                        continue;
                    const auto score = rank (noteClass, used[static_cast<size_t> (noteClass)]) * 10
                                     + (fret == 0 ? 0 : std::abs (fret - bassFret));
                    if (score < bestScore)
                    {
                        bestScore = score;
                        bestNote = note;
                    }
                }
                if (bestNote >= 0)
                {
                    add (bestNote);
                    used[static_cast<size_t> (bestNote % 12)] = true;
                }
            }
            break;
        }

        case padClose:
        default:
            for (auto i = 0; i < baseCount; ++i) add (at (i));
            stackExtensions (0);
            break;
    }

    const auto sortUnique = [] (std::array<int, 22> notes, int& count)
    {
        for (auto i = 0; i < count; ++i)
            notes[static_cast<size_t> (i)] = juce::jlimit (
                0, 127, notes[static_cast<size_t> (i)]);
        std::sort (notes.begin(), notes.begin() + count);
        auto write = 0;
        for (auto read = 0; read < count; ++read)
            if (write == 0 || notes[static_cast<size_t> (read)]
                                != notes[static_cast<size_t> (write - 1)])
                notes[static_cast<size_t> (write++)] = notes[static_cast<size_t> (read)];
        count = write;
        return notes;
    };

    const auto registerShift = juce::jlimit (-2, 2, pad.registerOctaves) * 12;
    for (auto i = 0; i < voicedCount; ++i)
        voiced[static_cast<size_t> (i)] += registerShift;
    voiced = sortUnique (voiced, voicedCount);

    PadVoicing result;
    result.notes = voiced;
    result.noteCount = voicedCount;
    result.candidates = voiced;
    result.candidateCount = voicedCount;
    result.targetNote = juce::jlimit (0, 127, root + registerShift);
    result.centreNote = voicedCount > 0
        ? voiced[static_cast<size_t> (voicedCount / 2)] : result.targetNote;
    return result;
}

juce::String NdlrEngine::chordName (const HarmonySettings& harmony)
{
    std::array<bool, 12> classes {};
    const auto tones = chordTones (harmony);
    for (auto i = 0; i < tones.count; ++i)
        classes[static_cast<size_t> ((tones.rootClass
            + tones.intervals[static_cast<size_t> (i)]) % 12)] = true;

    static constexpr std::array<int, 12> keyMidi { 0, 7, 2, 9, 4, 11, 6, 1, 8, 3, 10, 5 };
    const auto& scale = ndlr::harmony::scales[static_cast<size_t> (juce::jlimit (
        0, static_cast<int> (ndlr::harmony::scales.size()) - 1, effectiveScale (harmony)))];
    const auto key = juce::jlimit (0, 11, harmony.root);
    const auto degree = juce::jlimit (0, 6, harmony.degree) % scale.length;
    const auto rootClass = (keyMidi[static_cast<size_t> (key)]
                            + scale.intervals[static_cast<size_t> (degree)]) % 12;

    // Dièses ou bémols : on garde l'orthographe où les notes de la gamme
    // utilisent le moins de fois la même lettre (C Lydian : F#, pas Gb ;
    // C mineur : Eb, pas D#). À égalité, les tonalités G à B prennent des dièses.
    static const std::array<const char*, 12> sharpNames {
        "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    static const std::array<const char*, 12> flatNames {
        "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };
    const auto repeatedLetters = [&] (const std::array<const char*, 12>& spelling)
    {
        std::array<int, 7> letters {};
        auto repeats = 0;
        for (auto i = 0; i < scale.length; ++i)
        {
            const auto pitch = (keyMidi[static_cast<size_t> (key)]
                                + scale.intervals[static_cast<size_t> (i)]) % 12;
            const auto letter = (spelling[static_cast<size_t> (pitch)][0] - 'A' + 7) % 7;
            if (letters[static_cast<size_t> (letter)]++ > 0)
                ++repeats;
        }
        return repeats;
    };
    const auto sharpRepeats = repeatedLetters (sharpNames);
    const auto flatRepeats = repeatedLetters (flatNames);
    const auto useSharps = sharpRepeats != flatRepeats ? sharpRepeats < flatRepeats
                                                       : (key >= 1 && key <= 5);
    const auto& names = useSharps ? sharpNames : flatNames;

    if (ndlr::harmonic::isValidChord (harmony.engineChord))
    {
        // bIII, bVI, subV... : une fondamentale hors gamme s'écrit en bémol.
        auto inScale = false;
        for (auto i = 0; i < scale.length; ++i)
            inScale = inScale || (keyMidi[static_cast<size_t> (key)]
                + scale.intervals[static_cast<size_t> (i)]) % 12 == tones.rootClass;
        return juce::String ((inScale ? names : flatNames)[static_cast<size_t> (tones.rootClass)])
             + ndlr::harmonic::voicingOf (harmony.engineChord).symbol;
    }

    // Mode chromatique : le nom est celui du type d'accord choisi.
    if (harmony.colourMode == ndlr::harmony::colourModeChromatic)
    {
        const auto index = juce::jlimit (
            0, static_cast<int> (ndlr::harmony::chromaticChords.size()) - 1,
            harmony.chromaticType);
        juce::String name = names[static_cast<size_t> (rootClass)];
        juce::String symbol = ndlr::harmony::chromaticChords[static_cast<size_t> (index)].symbol;
        if (ndlr::harmony::isChromaticThirteenth (index) && ! harmony.playEleventh)
            symbol = symbol.replace ("(#11)", "") + "(no 11)";
        return name + symbol;
    }

    const auto has = [&] (int interval)
    { return classes[static_cast<size_t> ((rootClass + interval) % 12)]; };

    const auto majorThird = has (4);
    const auto minorThird = has (3) && ! majorThird;
    const auto perfectFifth = has (7);
    const auto flatFifth = has (6) && ! perfectFifth;
    const auto sharpFifth = has (8) && ! perfectFifth;
    const auto majorSeventh = has (11);
    const auto minorSeventh = has (10);
    const auto diminishedSeventh = minorThird && flatFifth && has (9)
                                   && ! majorSeventh && ! minorSeventh;
    const auto hasSeventh = majorSeventh || minorSeventh;

    juce::String name = names[static_cast<size_t> (rootClass)];
    auto count = 0;
    for (const auto present : classes)
        count += present ? 1 : 0;
    if (count <= 2)
    {
        // Gammes « Tonic » : simple dyade.
        for (auto interval = 1; interval < 12; ++interval)
            if (has (interval))
                return name + " + " + names[static_cast<size_t> ((rootClass + interval) % 12)];
        return name;
    }

    const auto ninth = has (2) && (majorThird || minorThird || has (5));
    const auto eleventh = has (5) && (majorThird || minorThird);
    const auto thirteenth = has (9) && hasSeventh;

    // Extension la plus haute présente au-dessus de la septième.
    const auto extension = thirteenth ? juce::String ("13")
                         : eleventh && hasSeventh ? juce::String ("11")
                         : ninth && hasSeventh ? juce::String ("9")
                         : juce::String ("7");

    if (! majorThird && ! minorThird)
    {
        const auto sus = has (5) ? juce::String ("sus4") : has (2) ? juce::String ("sus2")
                                                                   : juce::String();
        if (minorSeventh)
            name << (ninth && has (5) ? "9" : "7") << sus;
        else if (majorSeventh)
            name << "maj7" << sus;
        else
            name << sus;
        return name;
    }

    if (minorThird)
    {
        if (diminishedSeventh) return name + "dim7";
        if (flatFifth && minorSeventh) return name + "m" + extension + "b5";
        if (flatFifth && ! hasSeventh) name << "dim";
        else name << "m";
        if (majorSeventh) name << "(maj" << extension << ")";
        else if (minorSeventh) name << extension;
        else if (has (9)) name << "6";
    }
    else
    {
        if (sharpFifth && ! hasSeventh) name << "aug";
        if (majorSeventh) name << "maj" << extension;
        else if (minorSeventh) name << extension;
        else if (has (9)) name << "6";
        if (flatFifth) name << "(b5)";
        if (sharpFifth && hasSeventh) name << "(#5)";
    }
    if (! hasSeventh)
    {
        if (ninth && has (9) && name.endsWith ("6"))
            name << "/9";
        else if (ninth)
            name << (minorThird ? "(add9)" : "add9");
        if (eleventh) name << "add11";
    }
    else
    {
        // Extensions altérées présentes dans l'accord.
        if (has (1)) name << "(b9)";
        if (has (3) && majorThird) name << "(#9)";
        if (has (6) && perfectFifth) name << "(#11)";
        if (has (8) && perfectFifth) name << "(b13)";
    }
    return name;
}

NdlrEngine::PadVoicing NdlrEngine::calculateVoiceLedPadVoicing (
    const HarmonySettings& harmony, const PadSettings& pad,
    const std::array<int, 22>& previousNotes, int previousNoteCount) noexcept
{
    // Voice Leading essaie chaque inversion de l'accord de base (les
    // extensions restent au-dessus), place chacune dans l'octave la plus
    // proche du registre demandé, puis garde celle qui déplace le moins les
    // voix par rapport à l'accord précédent.
    const auto reference = calculatePadVoicing (harmony, pad);
    previousNoteCount = juce::jlimit (
        0, static_cast<int> (previousNotes.size()), previousNoteCount);
    if (previousNoteCount < 1 || reference.noteCount < 1)
        return reference;

    const auto mean = [] (const std::array<int, 22>& notes, int count)
    {
        auto sum = 0.0;
        for (auto i = 0; i < count; ++i)
            sum += notes[static_cast<size_t> (i)];
        return sum / static_cast<double> (juce::jmax (1, count));
    };
    const auto referenceMean = mean (reference.notes, reference.noteCount);

    auto best = reference;
    auto bestScore = std::numeric_limits<double>::max();
    for (auto inversion = 0;
         inversion < static_cast<int> (ndlr::harmony::padInversionNames.size()); ++inversion)
    {
        auto candidatePad = pad;
        candidatePad.inversion = inversion;
        auto candidate = calculatePadVoicing (harmony, candidatePad);
        if (candidate.noteCount < 1)
            continue;

        const auto shift = 12 * juce::roundToInt (
            (referenceMean - mean (candidate.notes, candidate.noteCount)) / 12.0);
        auto valid = true;
        for (auto i = 0; i < candidate.noteCount; ++i)
        {
            auto& note = candidate.notes[static_cast<size_t> (i)];
            note += shift;
            valid = valid && note >= 0 && note <= 127;
        }
        if (! valid)
            continue;

        // Mouvement voix par voix, de la plus grave à la plus aiguë. Si le
        // nombre de voix change, chaque voix est comparée à la voix précédente
        // de même rang relatif. À mouvement égal, on garde l'inversion choisie.
        auto score = inversion == pad.inversion ? 0.0 : 0.001;
        for (auto i = 0; i < candidate.noteCount; ++i)
        {
            const auto previousIndex = candidate.noteCount == 1 ? 0
                : juce::roundToInt (static_cast<double> (i * (previousNoteCount - 1))
                                    / static_cast<double> (candidate.noteCount - 1));
            score += std::abs (candidate.notes[static_cast<size_t> (i)]
                               - previousNotes[static_cast<size_t> (previousIndex)]);
        }
        if (score < bestScore)
        {
            bestScore = score;
            best = candidate;
        }
    }

    best.candidates = best.notes;
    best.candidateCount = best.noteCount;
    best.centreNote = best.notes[static_cast<size_t> (best.noteCount / 2)];
    return best;
}

std::array<int, 22> NdlrEngine::minimisePadVoiceMovement (
    const std::array<int, 22>& notes, int noteCount,
    const std::array<int, 22>& previousNotes, int previousNoteCount) noexcept
{
    noteCount = juce::jlimit (0, static_cast<int> (notes.size()), noteCount);
    previousNoteCount = juce::jlimit (
        0, static_cast<int> (previousNotes.size()), previousNoteCount);
    if (noteCount < 1 || previousNoteCount < 1)
        return notes;

    auto requestedRegisterSum = 0;
    for (auto voice = 0; voice < noteCount; ++voice)
        requestedRegisterSum += notes[static_cast<size_t> (voice)];

    auto best = notes;
    auto bestScore = std::numeric_limits<double>::max();
    for (auto rotation = 0; rotation < noteCount; ++rotation)
    {
        std::array<int, 22> rotated {};
        for (auto voice = 0; voice < noteCount; ++voice)
        {
            auto note = notes[static_cast<size_t> ((voice + rotation) % noteCount)];
            if (voice > 0)
                while (note <= rotated[static_cast<size_t> (voice - 1)])
                    note += 12;
            rotated[static_cast<size_t> (voice)] = note;
        }

        // AUTO choisit l'inversion la plus proche du voicing precedent, mais
        // doit rester dans le registre demandé par POS. Pour chaque inversion,
        // on ne conserve donc que l'octave dont le centre est le plus proche
        // du voicing brut calculé à partir de la position courante.
        std::array<int, 22> registerCandidate {};
        auto registerCandidateIsValid = false;
        auto bestRegisterDistance = std::numeric_limits<int>::max();
        auto bestOctaveDistance = std::numeric_limits<int>::max();
        for (auto octave = -5; octave <= 5; ++octave)
        {
            std::array<int, 22> candidate {};
            auto valid = true;
            auto candidateRegisterSum = 0;
            for (auto voice = 0; voice < noteCount; ++voice)
            {
                const auto note = rotated[static_cast<size_t> (voice)] + octave * 12;
                if (note < 0 || note > 127)
                {
                    valid = false;
                    break;
                }
                candidate[static_cast<size_t> (voice)] = note;
                candidateRegisterSum += note;
            }
            if (! valid)
                continue;

            const auto registerDistance = std::abs (
                candidateRegisterSum - requestedRegisterSum);
            const auto octaveDistance = std::abs (octave);
            if (registerDistance < bestRegisterDistance
                || (registerDistance == bestRegisterDistance
                    && octaveDistance < bestOctaveDistance))
            {
                registerCandidate = candidate;
                registerCandidateIsValid = true;
                bestRegisterDistance = registerDistance;
                bestOctaveDistance = octaveDistance;
            }
        }

        if (! registerCandidateIsValid)
            continue;

        double score = rotation * 0.001;
        for (auto voice = 0; voice < noteCount; ++voice)
        {
            const auto targetIndex = noteCount == 1 ? 0
                : juce::roundToInt (static_cast<float> (voice * (previousNoteCount - 1))
                                   / static_cast<float> (noteCount - 1));
            score += std::abs (
                registerCandidate[static_cast<size_t> (voice)]
                - previousNotes[static_cast<size_t> (targetIndex)]);
        }
        if (score < bestScore)
        {
            best = registerCandidate;
            bestScore = score;
        }
    }
    return best;
}

std::array<int, 22> NdlrEngine::rotatePadVoicing (
    const std::array<int, 22>& notes, int noteCount, int rotation) noexcept
{
    noteCount = juce::jlimit (0, static_cast<int> (notes.size()), noteCount);
    if (noteCount < 2)
        return notes;
    rotation = ndlr::timing::positiveModulo (rotation, noteCount);
    if (rotation == 0)
        return notes;

    std::array<int, 22> rotated {};
    for (auto voice = 0; voice < noteCount; ++voice)
    {
        auto note = notes[static_cast<size_t> ((voice + rotation) % noteCount)];
        if (voice > 0)
            while (note <= rotated[static_cast<size_t> (voice - 1)])
                note += 12;
        rotated[static_cast<size_t> (voice)] = note;
    }

    auto best = notes;
    auto bestScore = std::numeric_limits<int>::max();
    for (auto octave = -5; octave <= 5; ++octave)
    {
        std::array<int, 22> candidate {};
        auto valid = true;
        auto score = 0;
        for (auto voice = 0; voice < noteCount; ++voice)
        {
            const auto note = rotated[static_cast<size_t> (voice)] + octave * 12;
            if (note < 0 || note > 127)
            {
                valid = false;
                break;
            }
            candidate[static_cast<size_t> (voice)] = note;
            score += std::abs (note - notes[static_cast<size_t> (voice)]);
        }
        if (valid && score < bestScore)
        {
            best = candidate;
            bestScore = score;
        }
    }
    return best;
}

void NdlrEngine::stopActiveNote (MotifRuntimeState& runtime,
                                 juce::MidiBuffer& midi, int sampleOffset)
{
    if (! runtime.noteIsActive)
        return;

    emitNoteOff (midi, runtime.activeChannel, runtime.activeNote, sampleOffset);
    runtime.noteIsActive = false;
}

void NdlrEngine::emitNoteOn (juce::MidiBuffer& midi, int channel, int note,
                             int velocity, int sampleOffset)
{
    channel = juce::jlimit (1, 16, channel);
    note = juce::jlimit (0, 127, note);
    auto& owners = noteOwners[static_cast<size_t> (channel - 1)][static_cast<size_t> (note)];
    // Certains synthés empilent les Note On identiques et réclament autant de
    // Note Off. Une réarticulation explicite évite cette pile tout en gardant
    // la note tenue par l'autre module.
    if (owners > 0)
        midi.addEvent (juce::MidiMessage::noteOff (channel, note), sampleOffset);
    owners = juce::jmin (owners + 1, 1024);
    midi.addEvent (juce::MidiMessage::noteOn (channel, note,
                                              static_cast<juce::uint8> (juce::jlimit (1, 127, velocity))),
                   sampleOffset);
}

void NdlrEngine::emitNoteOff (juce::MidiBuffer& midi, int channel, int note,
                              int sampleOffset)
{
    channel = juce::jlimit (1, 16, channel);
    note = juce::jlimit (0, 127, note);
    auto& owners = noteOwners[static_cast<size_t> (channel - 1)][static_cast<size_t> (note)];
    if (owners > 0)
        --owners;
    if (owners == 0)
        midi.addEvent (juce::MidiMessage::noteOff (channel, note), sampleOffset);
}
