#include <JuceHeader.h>
#include <set>

#include "Engine/ChordSelection.h"
#include "Engine/HarmonicProfile.h"
#include "Engine/HarmonyData.h"
#include "Engine/DronePattern.h"
#include "Engine/MidiClockTransport.h"
#include "Engine/NdlrEngine.h"
#include "Engine/PatternUtilities.h"
#include "Engine/PerlinNoise.h"
#include "Engine/MidiInputSelection.h"
#include "Engine/TimingUtilities.h"

#include <cmath>
#include <iostream>
#include <utility>
#include <vector>

namespace
{
int failures = 0;

void expect (bool condition, const char* message)
{
    if (condition) return;
    std::cerr << "FAIL: " << message << '\n';
    ++failures;
}

juce::AudioPlayHead::PositionInfo hostPosition (double ppq, double bpm = 120.0)
{
    juce::AudioPlayHead::PositionInfo position;
    position.setPpqPosition (ppq);
    position.setBpm (bpm);
    position.setIsPlaying (true);
    return position;
}

NdlrEngine::MotifSettings enabledMotif()
{
    NdlrEngine::MotifSettings settings;
    settings.enabled = true;
    settings.divisionIndex = 7;
    settings.rhythmLength = 8;
    settings.rhythmState.fill (1);
    settings.rhythmVelocity.fill (100);
    settings.rhythmRatchet.fill (1);
    return settings;
}

void testTimingUtilities()
{
    expect (ndlr::timing::positiveModulo (-1, 8) == 7,
            "negative indices must wrap into the rhythm array");
    expect (ndlr::timing::positiveModulo (9, 8) == 1,
            "positive indices must wrap normally");

    const auto positive = ndlr::timing::phaseFromPpq (35.0, 32.0);
    expect (positive.cycle == 1 && std::abs (positive.phase - 0.09375) < 1.0e-12,
            "host-synced phase must follow PPQ");
    // Mesure 2 à 4.0 : elle commence pendant le premier bloc, pas pendant le second.
    expect (ndlr::timing::phaseForBlock (3.99, 0.02, 4.0).cycle == 1,
            "a cycle starting inside a block must apply to that block");
    expect (ndlr::timing::phaseForBlock (3.98, 0.02, 4.0).cycle == 0
                && ndlr::timing::phaseForBlock (4.0, 0.02, 4.0).cycle == 1,
            "a cycle starting on a block edge must belong to the next block");

    const auto negative = ndlr::timing::phaseFromPpq (-0.25, 1.0);
    expect (negative.cycle == -1 && std::abs (negative.phase - 0.75) < 1.0e-12,
            "host-synced phase must remain normalized during preroll");

    const auto offset = ndlr::timing::phaseWithOffset (0.80, 0.25);
    expect (offset.cycleOffset == 1 && std::abs (offset.phase - 0.05) < 1.0e-12,
            "LFO phase offset must wrap and advance the effective cycle");
    const auto fullCycleOffset = ndlr::timing::phaseWithOffset (0.37, 1.0);
    expect (fullCycleOffset.cycleOffset == 0
                && std::abs (fullCycleOffset.phase - 0.37) < 1.0e-12,
            "a 100-percent LFO phase offset must equal zero percent");

    expect (ndlr::timing::patternStepFromPhase (0.0, 7) == 0
                && ndlr::timing::patternStepFromPhase (0.999, 7) == 6,
            "an LFO pattern must traverse only its active steps");
    expect (ndlr::timing::patternStepFromPhase (0.999, 16) == 15,
            "the default LFO pattern length must keep all sixteen steps active");
    expect (std::abs (ndlr::pattern::normalizeValue (9, 16) - 8.0f / 15.0f) < 1.0e-6f
                && ndlr::pattern::normalizeValue (16, 16) == 1.0f,
            "LFO patterns above value eight must remain inside their adaptive range");

    for (uint64_t cycle = 0; cycle < 256; ++cycle)
    {
        expect (! ndlr::timing::probabilityGate (cycle, 0, 0),
                "zero-percent probability must always be closed");
        expect (ndlr::timing::probabilityGate (cycle, 0, 100),
                "hundred-percent probability must always be open");
    }
}

void testNegativeHostPreroll()
{
    NdlrEngine engine;
    engine.prepare (48000.0);
    juce::MidiBuffer midi;
    auto motif1 = enabledMotif();
    NdlrEngine::MotifSettings motif2;
    motif2.enabled = false;
    engine.process (midi, 512, hostPosition (-1.01), true,
                    {}, {}, motif1, motif2, {}, {});

    const auto rhythmStep = engine.getMotif1RhythmStep();
    expect (rhythmStep >= 0 && rhythmStep < motif1.rhythmLength,
            "preroll must never publish or index a negative rhythm step");
    for (const auto metadata : midi)
        expect (metadata.samplePosition >= 0 && metadata.samplePosition < 512,
                "preroll MIDI events must stay inside the current block");
}

void testStoppedExternalPositionIsAuthoritative()
{
    NdlrEngine engine;
    engine.prepare (48000.0);
    juce::AudioPlayHead::PositionInfo stoppedPosition;
    stoppedPosition.setPpqPosition (8.0);
    stoppedPosition.setBpm (96.0);
    stoppedPosition.setIsPlaying (false);
    juce::MidiBuffer midi;
    auto motif1 = enabledMotif();
    NdlrEngine::TransportSettings internalTransport { true, 120.0 };
    engine.process (midi, 512, stoppedPosition, true, internalTransport,
                    {}, motif1, {}, {}, {});

    expect (! engine.isTransportRunning() && midi.isEmpty(),
            "a stopped host or external MIDI position must not fall through to internal Play");
    expect (std::abs (engine.getTempo() - 96.0) < 1.0e-9,
            "a stopped host or external MIDI position must retain its reference tempo");
}

void testTransportCounterMatchesNdlrMax()
{
    NdlrEngine engine;
    engine.prepare (48000.0);
    auto position = hostPosition (5.75, 120.0);
    position.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
    juce::MidiBuffer midi;
    engine.process (midi, 256, position, true, {}, {}, {}, {}, {}, {});
    expect (engine.getTransportBar() == 2
                && engine.getTransportBeat() == 2
                && engine.getTransportSixteenth() == 4,
            "the transport counter must display bar, beat and sixteenth like NDLR-Max");

    position.setPpqPosition (3.0);
    position.setTimeSignature (juce::AudioPlayHead::TimeSignature { 3, 4 });
    position.setBarCount (1);
    position.setPpqPositionOfLastBarStart (3.0);
    midi.clear();
    engine.process (midi, 256, position, true, {}, {}, {}, {}, {}, {});
    expect (engine.getTransportBar() == 2
                && engine.getTransportBeat() == 1
                && engine.getTransportSixteenth() == 1,
            "the transport counter must follow host bar and time-signature information");
}

void testMotifLengthsResynchroniseDuringPlayback()
{
    NdlrEngine engine;
    engine.prepare (48000.0);
    auto motif1 = enabledMotif();
    NdlrEngine::MotifSettings motif2;
    motif2.enabled = false;

    motif1.length = 5;
    motif1.rhythmLength = 4;
    for (auto ppq = 0; ppq < 3; ++ppq)
    {
        juce::MidiBuffer block;
        engine.process (block, 512, hostPosition (static_cast<double> (ppq)), true,
                        {}, {}, motif1, motif2, {}, {});
    }
    expect (engine.getMotif1Step() == 2,
            "the pattern must advance independently through sounding rhythm steps");

    motif1.rhythmLength = 7;
    juce::MidiBuffer rhythmLengthChange;
    engine.process (rhythmLengthChange, 512, hostPosition (3.0), true,
                    {}, {}, motif1, motif2, {}, {});
    expect (engine.getMotif1Step() == 0,
            "changing rhythm length during Play must resynchronise the pattern phase");
    expect (engine.getMotif1RhythmStep() == 3 && engine.getMotif1Length() == 5,
            "rhythm and pattern lengths must remain independent after resynchronising");

    motif1.length = 3;
    juce::MidiBuffer patternLengthChange;
    engine.process (patternLengthChange, 512, hostPosition (4.0), true,
                    {}, {}, motif1, motif2, {}, {});
    expect (engine.getMotif1Step() == 0,
            "changing pattern length during Play must resynchronise with the rhythm");
    expect (engine.getMotif1RhythmStep() == 4 && engine.getMotif1Length() == 3,
            "resynchronising must not copy one motif length into the other");
}

void testMotifDoesNotRestartOnBlockBoundaryRounding()
{
    // 48 kHz, blocs de 480 échantillons, 120 BPM : des pas tombent pile sur
    // les frontières de blocs. Un arrondi relançait alors le motif au pas 0,
    // qui finissait par tourner sur 5 ou 6 pas au bout de quelques mesures.
    NdlrEngine engine;
    engine.prepare (48000.0);
    auto motif1 = enabledMotif();
    motif1.length = 7;
    const NdlrEngine::TransportSettings internalTransport { true, 120.0 };
    const juce::AudioPlayHead::PositionInfo noHost;
    constexpr auto blockSize = 480;
    constexpr auto bars = 64;
    const auto blocks = static_cast<int> (48000.0 * 2.0 * bars / blockSize); // 2 s par mesure
    auto previousStep = -1;
    auto unexpectedJumps = 0;
    auto noteOns = 0;
    for (auto block = 0; block < blocks; ++block)
    {
        juce::MidiBuffer midi;
        engine.process (midi, blockSize, noHost, false, internalTransport,
                        {}, motif1, {}, {}, {});
        for (const auto metadata : midi)
            noteOns += metadata.getMessage().isNoteOn() ? 1 : 0;
        const auto step = engine.getMotif1Step();
        if (previousStep >= 0 && step != previousStep && step != (previousStep + 1) % 7)
            ++unexpectedJumps;
        if (step >= 0)
            previousStep = step;
    }
    expect (unexpectedJumps == 0,
            "a motif must never restart because a step falls on a block boundary");
    const auto totalPpq = static_cast<double> (blocks) * blockSize * 120.0 / (60.0 * 48000.0);
    const auto expectedSteps = totalPpq * NdlrEngine::ppqn
                             / NdlrEngine::divisionTicksForTests (motif1.divisionIndex);
    expect (std::abs (static_cast<double> (noteOns) - expectedSteps) <= 1.0,
            "a step on a block boundary must sound exactly once");

    // Un vrai retour en arrière du transport (boucle du DAW) relance le motif.
    NdlrEngine looping;
    looping.prepare (48000.0);
    auto ppq = 0.0;
    for (auto block = 0; block < 1000 && (block < 300 || looping.getMotif1Step() <= 0); ++block)
    {
        juce::MidiBuffer midi;
        looping.process (midi, blockSize, hostPosition (ppq), true, {}, {}, motif1, {}, {}, {});
        ppq += blockSize * 120.0 / (60.0 * 48000.0);
    }
    expect (looping.getMotif1Step() > 0, "the loop test must start mid-pattern");
    juce::MidiBuffer midi;
    looping.process (midi, blockSize, hostPosition (0.0), true, {}, {}, motif1, {}, {}, {});
    expect (looping.getMotif1Step() == 0,
            "jumping back in the host timeline must restart the motif at its first step");
}

void testPatternStepGatesControlNoteLengths()
{
    NdlrEngine engine;
    engine.prepare (48000.0);
    auto motif1 = enabledMotif();
    motif1.length = 2;
    motif1.patternGates[0] = 32;
    motif1.patternGates[1] = 96;
    NdlrEngine::MotifSettings motif2;
    motif2.enabled = false;

    juce::MidiBuffer midi;
    engine.process (midi, 48000, hostPosition (0.0), true,
                    {}, {}, motif1, motif2, {}, {});

    std::array<int, 2> noteOffSamples { -1, -1 };
    auto noteOffCount = 0;
    for (const auto metadata : midi)
        if (metadata.getMessage().isNoteOff() && noteOffCount < 2)
            noteOffSamples[static_cast<size_t> (noteOffCount++)] = metadata.samplePosition;

    expect (noteOffCount == 2,
            "two pattern steps must each schedule their own gate note-off");
    expect (noteOffSamples[0] >= 6000 && noteOffSamples[0] <= 6100,
            "the first pattern bar width must control the first note length");
    expect (noteOffSamples[1] >= 42100 && noteOffSamples[1] <= 42200,
            "the second pattern bar width must control the second note length");
}

void testDronePositionMatchesDisplayedRegister()
{
    for (auto position = 0; position < 4; ++position)
    {
        NdlrEngine engine;
        engine.prepare (48000.0);
        NdlrEngine::DroneSettings drone;
        drone.enabled = true;
        drone.position = position;
        drone.type = 1; // Root + octave spans the complete displayed register.

        juce::MidiBuffer midi;
        engine.process (midi, 512, hostPosition (0.0), true,
                        {}, {}, {}, {}, drone, {});

        std::array<int, 2> noteOns { -1, -1 };
        auto noteOnCount = 0;
        for (const auto metadata : midi)
            if (metadata.getMessage().isNoteOn() && noteOnCount < 2)
                noteOns[static_cast<size_t> (noteOnCount++)] =
                    metadata.getMessage().getNoteNumber();

        const auto expectedRoot = 24 + position * 12;
        expect (noteOnCount == 2
                    && noteOns[0] == expectedRoot
                    && noteOns[1] == expectedRoot + 12,
                "drone positions must match the displayed C1-B2 through C4-B5 registers");
    }
}

void testDroneIgnoresColourChanges()
{
    // Une modulation de Colors (LFO synchronisé) arrive un bloc après le pas
    // du Drone : elle ne doit pas redéclencher un Drone dont les notes ne
    // changent pas.
    const auto noteOns = [] (const juce::MidiBuffer& midi)
    {
        auto count = 0;
        for (const auto metadata : midi)
            count += metadata.getMessage().isNoteOn() ? 1 : 0;
        return count;
    };
    NdlrEngine::MotifSettings motif1, motif2;
    motif1.enabled = motif2.enabled = false;
    NdlrEngine::DroneSettings drone;
    drone.enabled = true;
    drone.type = 0;
    drone.patternState.fill (0);
    drone.patternState[0] = 1;
    drone.patternGate.fill (127);
    drone.patternLength = 4;

    NdlrEngine engine;
    engine.prepare (48000.0);
    NdlrEngine::HarmonySettings harmony;
    harmony.chordType = 1;
    juce::MidiBuffer step;
    engine.process (step, 512, hostPosition (0.0), true, {}, harmony, motif1, motif2, drone, {});
    expect (noteOns (step) == 1, "the Drone step must fire once");

    harmony.chordType = 4;
    juce::MidiBuffer colourChange;
    engine.process (colourChange, 512, hostPosition (0.0107), true, {}, harmony, motif1, motif2, drone, {});
    expect (noteOns (colourChange) == 0, "a Colors change must not retrigger the Drone");

    harmony.colourMode = ndlr::harmony::colourModeChromatic;
    harmony.chromaticType = 25;
    harmony.playEleventh = false;
    juce::MidiBuffer modeChange;
    engine.process (modeChange, 512, hostPosition (0.0214), true, {}, harmony, motif1, motif2, drone, {});
    expect (noteOns (modeChange) == 0, "a Color Mode or 11th change must not retrigger the Drone");

    harmony.degree = 4;
    juce::MidiBuffer degreeChange;
    engine.process (degreeChange, 512, hostPosition (0.0321), true, {}, harmony, motif1, motif2, drone, {});
    expect (noteOns (degreeChange) == 1, "a new degree must still retrigger the Drone");
}

void testHarmonicChordSelection()
{
    ndlr::sequencer::ChordSelection selection;
    const auto is = [&] (std::vector<int> expected) { return selection.codes() == expected; };
    selection.update ({ 10, 20, 30, 40 }, 5, false);
    selection.toggle (2);
    selection.toggle (0);
    expect (is ({ 10, 30 }) && selection.contains (0) && ! selection.contains (1),
            "selected chords must be copied in progression order");
    selection.update ({ 20, 30, 40, 50 }, 6, false);
    selection.update ({ 20, 30, 40, 50 }, 6, false);
    expect (is ({ 10, 30 }) && selection.contains (1) && ! selection.contains (0),
            "the selection must follow its chords when the progression advances");
    selection.toggle (1);
    expect (is ({ 10 }), "a second click must remove the chord");
    selection.toggle (3);
    selection.update ({ 20, 30, 40, 60 }, 6, false);
    expect (is ({ 10, 50 }), "one inconsistent reading must not lose the selection");
    selection.update ({ 20, 30, 40, 60 }, 6, false);
    expect (is ({ 10 }), "a replaced chord must leave the selection");
    selection.toggle (9);
    selection.toggle (-1);
    expect (selection.size() == 1, "clicks outside the chords must be ignored");
    selection.update ({ 20, 30 }, 0, true);
    expect (selection.size() == 0, "locking the progression must clear the selection");
}

void testHarmonyStepChords()
{
    using namespace ndlr::sequencer;
    // Un accord du panneau survit à l'encodage, sans se confondre avec ceux du moteur.
    for (auto mode = 0; mode < 2; ++mode)
        for (auto type = 0; type < (mode == 0 ? 12 : 34); ++type)
            for (auto degree = 0; degree < 7; ++degree)
                for (const auto eleventh : { false, true })
                {
                    const auto code = encodePanelChord ({ degree, mode, type, eleventh });
                    const auto chord = panelChordOf (code);
                    expect (isPanelChord (code) && ! ndlr::harmonic::isValidChord (code)
                                && chord.degree == degree && chord.colourMode == mode
                                && chord.type == type && chord.eleventh == eleventh,
                            "a step must keep the degree and colour of the Harmony panel");
                }
    expect (! isStepChord (emptyStep) && ! isStepChord (encodePanelChord ({ 7, 0, 0, true }))
                && ! isStepChord (encodePanelChord ({ 0, 0, 12, true })),
            "invalid step chords must be rejected");

    // Un pas peut avoir sa propre tonalité et sa propre gamme.
    for (const auto base : { ndlr::harmonic::encodeChord (0, 15, 0), encodePanelChord ({ 6, 1, 33, true }) })
        for (auto root = 0; root < 12; ++root)
            for (auto scale = 0; scale < 15; ++scale)
            {
                const auto code = withTonality (withTonality (base, 3, 2), root, scale);
                expect (isStepChord (code) && baseChord (code) == base && hasOwnTonality (code)
                            && stepRoot (code) == root && stepScale (code) == scale
                            && isEngineChord (code) == isEngineChord (base)
                            && stepDegree (code) == stepDegree (base),
                        "a step must keep its chord with its own key and scale");
            }
    expect (! hasOwnTonality (encodePanelChord ({ 6, 1, 33, true })) && ! hasOwnTonality (emptyStep)
                && ! isStepChord (withTonality (0, 0, 15)),
            "a step without its own key must follow the Harmony panel");

    Settings settings;
    settings.steps = 4;
    settings.pulses = 2;
    auto pulses = 0;
    for (auto boundary = 0; boundary < 8; ++boundary)
        pulses += isPulse (settings, boundary) ? 1 : 0;
    expect (pulses == 4 && isPulse (settings, 0) && ! isPulse (settings, 1),
            "Harmonic Engine 2 must follow its own euclidean rhythm");

    settings.chords[0] = encodePanelChord ({ 3, 0, 0, true });
    settings.chords[1] = encodePanelChord ({ 4, 0, 0, true });
    settings.rotation = 1;
    expect (soundingStep (settings, 0) == 0 && soundingStep (settings, 1) == 1,
            "each filled step must play, whatever PULSES and ROT");
    expect (soundingStep (settings, 3) == 1, "a step without chord must hold the previous chord");
    settings.chords[0] = emptyStep;
    expect (soundingStep (settings, 0) == -1 && soundingStep (settings, 4) == 1,
            "nothing plays before the first filled step, then the cycle holds");
}

void testHarmonyStepSequencerInEngine()
{
    using namespace ndlr::sequencer;
    NdlrEngine::MotifSettings motif1, motif2;
    motif1.enabled = motif2.enabled = false;
    NdlrEngine::DroneSettings drone;
    drone.enabled = false;
    NdlrEngine::PadSettings pad;
    pad.enabled = true;
    NdlrEngine::HarmonySettings harmony; // C majeur, I, triade

    Settings settings;
    settings.enabled = true;
    settings.chords[0] = encodePanelChord ({ 3, 0, ndlr::harmony::diatonic7ths, true });  // Fmaj7
    settings.chords[1] = ndlr::harmonic::encodeChord (0, 15, 0);                          // subV : Db7
    settings.chords[3] = encodePanelChord ({ 4, 1, 0, true });                            // G majeur

    NdlrEngine engine;
    engine.prepare (48000.0);
    auto ppq = 0.0;
    auto manualChanges = 0;
    // Classes de hauteur attaquées par le Pad pendant le bloc.
    const auto block = [&]
    {
        juce::MidiBuffer midi;
        engine.setHarmonySequencer (settings, harmony.degree, manualChanges);
        engine.process (midi, 1000, hostPosition (ppq), true, {}, harmony, motif1, motif2, drone, pad);
        ppq += 1000.0 / 24000.0;
        std::set<int> notes;
        auto count = 0;
        for (const auto metadata : midi)
            if (metadata.getMessage().isNoteOn())
            {
                notes.insert (metadata.getMessage().getNoteNumber() % 12);
                ++count;
            }
        expect (count <= 4, "a step must trigger the Pad only once");
        return notes;
    };
    // Joue jusqu'au milieu de la mesure ; renvoie la dernière attaque.
    const auto playBar = [&] (int bar)
    {
        std::set<int> last;
        while (ppq < bar * 4.0 + 2.0)
            if (const auto notes = block(); ! notes.empty())
                last = notes;
        return last;
    };

    expect (playBar (0) == std::set<int> { 5, 9, 0, 4 } && engine.getSoundingStep() == 0,
            "PLAY must start on the chord of step 1");
    expect (playBar (1) == std::set<int> { 1, 5, 8, 11 } && engine.getSequencerEngineChord() == settings.chords[1],
            "a pasted Harmonic Engine 2 chord must play as it was");
    expect (playBar (2).empty() && engine.getSoundingStep() == 1, "an empty step must hold the chord");
    expect (playBar (3) == std::set<int> { 7, 11, 2 } && engine.getSequencerEngineChord() == -1,
            "a chromatic step must play its own chord type");
    expect (engine.getSequencerPreview (0) == settings.chords[0]
                && engine.getSequencerPreview (1) == settings.chords[1],
            "the preview must show the next filled steps");
    expect (playBar (4) == std::set<int> { 5, 9, 0, 4 }, "the sequence must loop");

    // Modifier le pas en cours s'entend sans attendre.
    settings.chords[0] = encodePanelChord ({ 1, 0, 0, true });
    block();
    expect (engine.getSoundingStep() == 0 && ! playBar (5).empty() && engine.getSoundingStep() == 1,
            "editing the current step must not break the sequence");

    // Accord joué à la main : jusqu'au prochain pas rempli.
    harmony.degree = 5;
    ++manualChanges;
    block();
    expect (engine.getSoundingStep() == -1, "a manual chord must replace the current step");
    playBar (7);
    expect (engine.getSoundingStep() == 3, "the sequence must resume on the next filled step");

    settings.hold = true;
    playBar (12);
    expect (engine.getSoundingStep() == 0, "HOLD must not stop the chords sequencer");
    settings.hold = false;

    // Tonalité propre : seul ce pas change ; les autres suivent le panneau (index 1 = G).
    const auto one = encodePanelChord ({ 0, 0, 0, true });
    settings.chords = emptySteps();
    settings.chords[0] = one;
    settings.chords[1] = withTonality (one, 2, 0);  // D majeur
    settings.chords[2] = withTonality (one, 0, 5);  // C mineur
    settings.chords[3] = withTonality (ndlr::harmonic::encodeChord (0, 15, 0), 1, 0); // subV de G : Ab7
    harmony.root = 1;
    expect (playBar (16) == std::set<int> { 7, 11, 2 }, "a step without its own key must follow the panel");
    expect (playBar (17) == std::set<int> { 2, 6, 9 }, "a step must play in its own key");
    expect (playBar (18) == std::set<int> { 0, 3, 7 }, "a step must play in its own scale");
    expect (playBar (19) == std::set<int> { 8, 0, 3, 6 }, "an engine chord must follow the key of its step");

    // Un degré choisi sur la roue pour un pas s'entend dans la tonalité de ce pas.
    settings.manualStep = 1;
    ++manualChanges;
    expect (block() == std::set<int> { 2, 6, 9 } && engine.getSoundingStep() == 1,
            "editing a step by hand must sound that step");
    settings.manualStep = -1;

    settings.chords = emptySteps();
    block();
    expect (engine.getSoundingStep() == -1, "an empty sequence must leave the Harmony panel in charge");
}

// Suites produites par le script Max original (harmonic_engine_v2.js, exécuté
// sous Node), premier accord compris.
void testHarmonicEngineMatchesMaxScript()
{
    using namespace ndlr::harmonic;
    const auto matches = [] (int mode, int seed, const Settings& settings, const Memory& memory,
                             const char* expected)
    {
        Engine engine;
        engine.restart (0, mode, ndlr::sequencer::seedState (seed), settings);
        juce::StringArray chords;
        chords.add (juce::String (degreeOf (engine.chord()).id) + ":" + voicingOf (engine.chord()).symbol);
        for (auto i = 0; i < 32; ++i)
        {
            const auto code = engine.advance (settings, memory);
            chords.add (juce::String (degreeOf (code).id) + ":" + voicingOf (code).symbol);
        }
        const auto actual = chords.joinIntoString (" ");
        if (actual != expected)
            std::cerr << "got: " << actual << "\n";
        return actual == expected;
    };

    Memory memory;
    Settings settings;
    expect (matches (0, 1, settings, memory,
        "I:maj9 iii:m7 bIII:maj9 iii:m7 bVII:9 V/IV:9 IV:maj9 I:maj9 "
        "IV:maj9 V:9 iii:m7 bIII:maj9 ii:m9 V/vi:7b9b13 vi:m9 I:maj9 "
        "iv:m9 subV:9 I:maj9 V/V:9 iii:m7 ii:m9 bVII:9 I:maj9 "
        "iv:m9 bIII:maj9 bVII:9 I:maj9 V/V:9 I:maj9 ii:m9 vi:m9 "
        "ii:m9"), "the default major progression must match the Max script");

    settings.chromaticism = 100;
    settings.complexity = 100;
    settings.phrase = 5;
    settings.predictability = 20;
    settings.tension = 80;
    expect (matches (0, 7, settings, memory,
        "I:maj13 iv:m11 bIII:maj13 subV:13 I:maj13 bVI:maj13 bIII:maj13 V:13 "
        "V/ii:7#9b13 V/IV:13 IV:maj13 bVII:13 subV:13 vii:m7b5 I:maj13 bIII:maj13 "
        "bVII:13 V:13 subV:13 I:maj13 V/V:13 vi:m11 vii:m7b5 iv:m11 "
        "V/ii:7#9b13 ii:m11 subV:13 bIII:maj13 bVII:13 I:maj13 V:13 V/vi:7#9b13 "
        "bIII:maj13"), "a chromatic major progression must match the Max script");

    settings = {};
    settings.chromaticism = 80;
    settings.complexity = 70;
    settings.diversity = 20;
    settings.adaptation = 40;
    settings.voiceLeading = 30;
    for (auto i = 0; i < 2; ++i)
        expect (learnProgression ("i bII V i", 1, 0.35, 0.01, memory), "the progression must be learned");
    expect (matches (1, 42, settings, memory,
        "i:m11 iv:m11 subV:13 i:m11 bII:maj13 V/bIII:7#9b13 bIII:maj13 V/iv:7#9b13 "
        "i:m11 bVI:maj13 V/bIII:7#9b13 bIII:maj13 bII:maj13 V/iv:7#9b13 iv:m11 subV:13 "
        "i:m11 iv:m11 bVII:13 i:m11 bVI:maj13 V:7#9b13 i:m11 IV:13 "
        "v:m7 I:maj13 bIII:maj13 V/bIII:7#9b13 bIII:maj13 v:m7 ii:m7b5 bVII:13 "
        "bIII:maj13"), "a learned minor progression must match the Max script");
}

void testHarmonicEngineRulesAndMemory()
{
    using namespace ndlr::harmonic;
    Settings settings;
    Memory memory;

    settings.chromaticism = 0;
    settings.complexity = 100;
    for (auto mode = 0; mode < 2; ++mode)
    {
        const auto scale = mode == 0 ? 0xab5 : 0x5ad;
        Engine engine;
        engine.restart (0, mode, 99, settings);
        auto diatonic = true;
        for (auto i = 0; i < 500; ++i)
        {
            const auto code = engine.advance (settings, memory);
            for (const auto interval : voicingOf (code).intervals)
                if (interval >= 0)
                    diatonic = diatonic
                        && ((scale >> ((degreeOf (code).offset + interval) % 12)) & 1) != 0;
        }
        expect (diatonic, "CHROMA 0 must keep every chord tone inside the scale");
    }

    const auto fiveToOne = Memory::key (0, 4, 0);
    Engine onFive;
    onFive.restart (4, 0, 1, settings);
    const auto before = onFive.distribution (settings, memory)[0];
    memory.learn (fiveToOne, 1.0, 0.5);
    expect (onFive.distribution (settings, memory)[0] > before, "a liked transition must become more likely");
    settings.influence = 0;
    expect (std::abs (onFive.distribution (settings, memory)[0] - before) < 1.0e-12, "INFLUENCE 0 must ignore the memory");
    for (auto i = 0; i < 10; ++i)
        memory.learn (fiveToOne, 1.0, 1.0);
    expect (memory.get (fiveToOne) == 2.0, "learned preferences must stay bounded");

    // Profils : aller-retour, et refus sans perte.
    memory.clear();
    expect (learnProgression ("I V/ii  ii V I", 0, 0.35, 0.01, memory) && memory.count() == 4,
            "a progression must teach each of its transitions");
    expect (! learnProgression ("I nope V", 0, 0.35, 0.01, memory) && memory.count() == 4,
            "an unknown degree must reject the whole progression");
    Memory copy;
    expect (profileFromJson (profileToJson (memory), copy) && copy.count() == 4
                && std::abs (copy.get (fiveToOne) - 0.35) < 1.0e-9,
            "a profile must survive a save and load round trip");
    expect (! profileFromJson (R"({"format":"harmonic-engine-memory","version":1,"preferences":{"0:V>I":3}})", copy)
                && ! profileFromJson (R"({"format":"other","version":1,"preferences":{}})", copy)
                && ! profileFromJson ({}, copy) && copy.count() == 4,
            "an invalid profile must leave the memory untouched");
    expect (profileFromJson (R"({"format":"harmonic-engine-memory","version":1,)"
                             R"("preferences":{"0:I>V/ii":0.55,"1:V>i":0.8}})", copy)
                && copy.count() == 2 && std::abs (copy.get (Memory::key (1, 7, 0)) - 0.8) < 1.0e-9,
            "a profile written by the Max patch must load");
}

void testHarmonicEngineInNdlr()
{
    using namespace ndlr::harmonic;
    // Chaque accord : notes, nom et tous les voicings du Pad.
    NdlrEngine::HarmonySettings chord;
    chord.engineChord = encodeChord (0, 9, 1);
    expect (NdlrEngine::chordName (chord) == "Abmaj9", "bVI in C must be named Abmaj9");
    chord.root = 2; // D
    expect (NdlrEngine::chordName (chord) == "Bbmaj9", "a borrowed root must be spelled with a flat");
    chord.engineChord = encodeChord (0, 4, 0);
    expect (NdlrEngine::chordName (chord) == "A7", "V in D must be named A7");
    chord.root = 0;
    for (auto mode = 0; mode < 2; ++mode)
        for (auto index = 0; index < degreeCount (mode); ++index)
            for (auto tier = 0; tier < 3; ++tier)
            {
                chord.engineChord = encodeChord (mode, index, tier);
                chord.scale = mode == 0 ? 0 : 5;
                std::array<bool, 12> classes {};
                for (const auto interval : voicingOf (chord.engineChord).intervals)
                    if (interval >= 0)
                        classes[static_cast<size_t> ((degreeOf (chord.engineChord).offset + interval) % 12)] = true;
                for (auto voicing = 0; voicing < static_cast<int> (ndlr::harmony::padVoicingNames.size()); ++voicing)
                {
                    if (voicing == ndlr::harmony::padQuartal && ! degreeOf (chord.engineChord).chromatic)
                        continue; // quartes de la gamme, pas de l'accord
                    NdlrEngine::PadSettings pad;
                    pad.voicing = voicing;
                    const auto result = NdlrEngine::calculatePadVoicing (chord, pad);
                    auto inChord = result.noteCount >= 3;
                    for (auto i = 0; i < result.noteCount; ++i)
                        inChord = inChord && classes[static_cast<size_t> (result.notes[static_cast<size_t> (i)] % 12)];
                    expect (inChord, "every Pad voicing must only play notes of the engine's chord");
                }
            }

    // Dans le moteur : départ, avance à chaque mesure, évaluation unique.
    NdlrEngine::MotifSettings motif1, motif2;
    motif1.enabled = motif2.enabled = false;
    NdlrEngine::DroneSettings drone;
    drone.enabled = false;
    NdlrEngine::HarmonySettings harmony;
    ndlr::sequencer::Settings settings;
    settings.enabled = true;
    settings.useHarmonicEngine = true;
    settings.seed = 7;
    settings.harmonic.chromaticism = 100;
    NdlrEngine engine;
    engine.prepare (48000.0);
    engine.setHarmonySequencer (settings, 0, 0);
    auto ppq = 0.0;
    const auto block = [&]
    {
        juce::MidiBuffer midi;
        engine.process (midi, 1000, hostPosition (ppq), true, {}, harmony, motif1, motif2, drone, {});
        ppq += 1000.0 / 24000.0;
    };
    block();
    expect (engine.getSequencerEngineChord() == encodeChord (0, 0, 1) && ! engine.canRateHarmonicTransition(),
            "the engine must start on its I chord, with nothing to rate");
    const auto next = engine.getSequencerPreview (0);
    while (ppq < 4.1)
        block();
    expect (engine.getSequencerEngineChord() == next
                && engine.getSequencerOutput().degree == degreeOf (next).step,
            "the previewed chord must be the next one played");
    expect (engine.rateHarmonicTransition (1.0, 0.35, 0.01) && ! engine.rateHarmonicTransition (1.0, 0.35, 0.01)
                && engine.getHarmonicMemory().count() == 1,
            "each transition can be rated once");

    // Gamme mineure : l'autre table, sur le même degré.
    harmony.scale = 5;
    block();
    expect (engine.getSequencerEngineChord() / 64 == 1, "a minor scale must select the minor chords");
    settings.useHarmonicEngine = false;
    engine.setHarmonySequencer (settings, 0, 0);
    block();
    expect (engine.getSequencerEngineChord() == -1, "the step sequencer must not keep an engine chord");
}

void testHarmonicEngineLoop()
{
    NdlrEngine::MotifSettings motif1, motif2;
    motif1.enabled = motif2.enabled = false;
    NdlrEngine::DroneSettings drone;
    drone.enabled = false;
    NdlrEngine::HarmonySettings harmony;
    ndlr::sequencer::Settings settings;
    settings.enabled = true;
    settings.useHarmonicEngine = true;
    settings.harmonic.chromaticism = 80;
    NdlrEngine engine;
    engine.prepare (48000.0);
    auto ppq = 0.0;
    // Joue jusqu'au milieu de la mesure et renvoie l'accord entendu.
    const auto chordAtBar = [&] (NdlrEngine& target, int bar)
    {
        target.setHarmonySequencer (settings, 0, 0);
        while (ppq < bar * 4.0 + 2.0)
        {
            juce::MidiBuffer midi;
            target.process (midi, 1000, hostPosition (ppq), true, {}, harmony, motif1, motif2, drone, {});
            ppq += 1000.0 / 24000.0;
        }
        return target.getSequencerEngineChord();
    };

    std::array<int, 4> locked {};
    locked[0] = chordAtBar (engine, 5);
    for (size_t i = 1; i < locked.size(); ++i)
        locked[i] = engine.getSequencerPreview (static_cast<int> (i) - 1);

    settings.harmonicLoop = 4;
    auto loops = true;
    for (auto bar = 6; bar < 18; ++bar)
    {
        if (bar == 10) settings.harmonic.tension = 100;        // réglages, graine et gamme
        if (bar == 11) settings.seed = 77;                     // n'y changent rien
        if (bar == 12) harmony.scale = 5;
        loops = loops && chordAtBar (engine, bar) == locked[static_cast<size_t> ((bar - 5) % 4)];
    }
    expect (loops, "LOOP 4 must repeat the four displayed chords");
    expect (engine.getHarmonicLoopVersion() == 1, "a locked progression must be captured once");

    // Un autre moteur, projet rechargé : même boucle, depuis son début.
    const auto saved = engine.getHarmonicLoop();
    NdlrEngine reloaded;
    reloaded.prepare (48000.0);
    reloaded.restoreHarmonicLoop (&saved);
    ppq = 0.0;
    auto same = true;
    for (auto bar = 0; bar < 8; ++bar)
        same = same && chordAtBar (reloaded, bar) == locked[static_cast<size_t> (bar % 4)];
    expect (same && reloaded.getHarmonicLoopVersion() == 0, "a saved progression must replay from its first chord");

    settings.harmonicLoop = 2;
    chordAtBar (reloaded, 8);
    const auto inShortLoop = chordAtBar (reloaded, 9);
    expect (chordAtBar (reloaded, 11) == inShortLoop, "LOOP can be shortened while locked");
    settings.harmonicLoop = 0;
    chordAtBar (reloaded, 12);
    expect (reloaded.getHarmonicLoopPosition() == -1, "LOOP Off must release the progression");
}

// Changer DIV en cours de lecture, ou revenir en arrière dans l'hôte, ne doit
// ni bloquer la progression ni jouer plusieurs accords d'un coup.
void testHarmonySequencerFollowsDivisionAndLoops()
{
    for (const auto useHarmonicEngine : { false, true })
    {
        NdlrEngine::MotifSettings motif1, motif2;
        motif1.enabled = motif2.enabled = false;
        NdlrEngine::DroneSettings drone;
        drone.enabled = false;
        ndlr::sequencer::Settings settings;
        settings.enabled = true;
        settings.useHarmonicEngine = useHarmonicEngine;
        settings.chords.fill (ndlr::sequencer::encodePanelChord ({}));
        // Le Chords Sequencer joue aussi son premier pas au démarrage.
        const auto first = useHarmonicEngine ? 0 : 1;
        NdlrEngine engine;
        engine.prepare (48000.0);
        auto ppq = 0.0;
        const auto playUntilBar = [&] (double bar)
        {
            const auto before = engine.getSequencerOutput().counter;
            engine.setHarmonySequencer (settings, 0, 0);
            while (ppq < bar * 4.0 - 0.02)
            {
                juce::MidiBuffer midi;
                engine.process (midi, 1000, hostPosition (ppq), true, {}, {}, motif1, motif2, drone, {});
                ppq += 1000.0 / 24000.0;
            }
            return engine.getSequencerOutput().counter - before;
        };
        expect (playUntilBar (10.5) == 10 + first, "DIV 1 must change chord on every bar");
        settings.gridBars = 4;
        expect (playUntilBar (20.5) == 3, "raising DIV while playing must not block the progression");
        settings.gridBars = 1;
        expect (playUntilBar (22.5) == 2, "lowering DIV while playing must not skip chords");
        ppq = 8.0; // boucle de l'hôte : retour au début de la mesure 3
        expect (playUntilBar (4.5) == 3, "a host loop must not block the progression");
    }
}

void testDroneTriggersAreSampleAccurate()
{
    const auto firstNoteOn = [] (const juce::MidiBuffer& midi)
    {
        for (const auto metadata : midi)
            if (metadata.getMessage().isNoteOn())
                return metadata.samplePosition;
        return -1;
    };

    NdlrEngine::MotifSettings motif1, motif2;
    motif1.enabled = motif2.enabled = false;
    NdlrEngine::DroneSettings drone;
    drone.enabled = true;
    drone.type = 0;
    drone.velocity = 127;
    drone.patternState.fill (0);
    drone.patternVelocity.fill (100);
    drone.patternGate.fill (127);
    drone.patternLength = 4;

    {
        NdlrEngine engine;
        engine.prepare (48000.0);
        drone.patternState[0] = 1;
        drone.patternState[1] = 1;

        juce::MidiBuffer initialStep;
        engine.process (initialStep, 512, hostPosition (0.25), true,
                        {}, {}, motif1, motif2, drone, {});
        expect (firstNoteOn (initialStep) == 0,
                "an active Drone pattern step must start immediately inside its gate");

        juce::MidiBuffer crossingStepTwo;
        engine.process (crossingStepTwo, 512, hostPosition (0.99), true,
                        {}, {}, motif1, motif2, drone, {});
        const auto offset = firstNoteOn (crossingStepTwo);
        expect (offset >= 200 && offset <= 280,
                "Drone pattern steps must fire sample-accurately inside an audio block");
    }

    {
        NdlrEngine engine;
        engine.prepare (48000.0);
        drone.patternState.fill (0);
        drone.patternState[1] = 1;

        juce::MidiBuffer restStep;
        engine.process (restStep, 512, hostPosition (0.0), true,
                        {}, {}, motif1, motif2, drone, {});
        expect (firstNoteOn (restStep) < 0,
                "a Drone REST step must remain silent");

        juce::MidiBuffer crossingNote;
        engine.process (crossingNote, 512, hostPosition (0.99), true,
                        {}, {}, motif1, motif2, drone, {});
        expect (firstNoteOn (crossingNote) >= 200,
                "a NOTE following a REST must trigger on its boundary");
    }

    {
        NdlrEngine engine;
        engine.prepare (48000.0);
        drone.patternState.fill (0);
        drone.patternState[0] = 1;
        drone.patternGate[0] = 64;

        juce::MidiBuffer gatedStep;
        engine.process (gatedStep, 13000, hostPosition (0.0), true,
                        {}, {}, motif1, motif2, drone, {});
        auto noteOff = -1;
        for (const auto metadata : gatedStep)
            if (metadata.getMessage().isNoteOff())
                noteOff = metadata.samplePosition;
        expect (noteOff >= 12050 && noteOff <= 12150,
                "each Drone bar width must control its MIDI gate duration");
    }

    {
        NdlrEngine engine;
        engine.prepare (48000.0);
        drone.patternState.fill (0);
        drone.patternState[0] = 1;
        drone.patternExtension[0] = 1;
        drone.patternGate[0] = 64;

        juce::MidiBuffer initial;
        engine.process (initial, 512, hostPosition (0.0), true,
                        {}, {}, motif1, motif2, drone, {});

        juce::MidiBuffer tieEnd;
        engine.process (tieEnd, 512, hostPosition (1.49), true,
                        {}, {}, motif1, motif2, drone, {});
        auto noteOff = -1;
        for (const auto metadata : tieEnd)
            if (metadata.getMessage().isNoteOff())
                noteOff = metadata.samplePosition;
        expect (firstNoteOn (tieEnd) < 0 && noteOff >= 300 && noteOff <= 380,
                "a Drone gate extension must cross an OFF step without retriggering");
    }

    {
        NdlrEngine engine;
        engine.prepare (48000.0);
        drone.patternState.fill (0);
        drone.patternState[0] = 1;

        NdlrEngine::HarmonySettings harmony;
        juce::MidiBuffer initial;
        engine.process (initial, 512, hostPosition (0.0), true,
                        {}, harmony, motif1, motif2, drone, {});

        harmony.root = 1;
        ++harmony.triggerCounter;
        juce::MidiBuffer harmonyChange;
        engine.process (harmonyChange, 512, hostPosition (0.25), true,
                        {}, harmony, motif1, motif2, drone, {});
        expect (firstNoteOn (harmonyChange) == 0,
                "a harmony change must immediately update a sounding Drone pattern note");
    }
}

void testDroneStepModifiers()
{
    expect (ndlr::drone::count == 127,
            "the Drone modifier catalogue must match Omnisphere's 127 choices");
    expect (ndlr::drone::transposeModifierFor (-24) == ndlr::drone::transposeMinus24
                && ndlr::drone::transposeModifierFor (24) == ndlr::drone::transposePlus24
                && ndlr::drone::slideModifierFor (-24) == ndlr::drone::slideMinus24
                && ndlr::drone::slideModifierFor (24) == ndlr::drone::slidePlus24,
            "Transpose and Slide modifier ranges must cover +/-24 semitones");

    const auto noteOns = [] (const juce::MidiBuffer& midi)
    {
        std::vector<std::pair<int, int>> events;
        for (const auto metadata : midi)
            if (metadata.getMessage().isNoteOn())
                events.emplace_back (metadata.getMessage().getNoteNumber(),
                                     metadata.samplePosition);
        return events;
    };

    NdlrEngine::MotifSettings motif1, motif2;
    NdlrEngine::DroneSettings drone;
    drone.enabled = true;
    drone.position = 1;
    drone.type = 0;
    drone.velocity = 127;
    drone.patternState.fill (0);
    drone.patternState[0] = 1;
    drone.patternGate.fill (127);
    drone.patternExtension.fill (0);
    drone.patternLength = 4;

    {
        NdlrEngine engine;
        engine.prepare (48000.0);
        drone.patternModifier[0] = ndlr::drone::transposePlus2;
        auto chromatic = drone;
        chromatic.source = NdlrEngine::droneSourceChromatic;
        juce::MidiBuffer midi;
        engine.process (midi, 512, hostPosition (0.0), true,
                        {}, {}, motif1, motif2, chromatic, {});
        const auto events = noteOns (midi);
        expect (events.size() == 1 && events[0].first == 38,
                "a Drone transpose modifier must offset the complete step voicing");
    }

    {
        NdlrEngine engine;
        engine.prepare (48000.0);
        drone.patternModifier[0] = ndlr::drone::chord;
        juce::MidiBuffer midi;
        engine.process (midi, 512, hostPosition (0.0), true,
                        {}, {}, motif1, motif2, drone, {});
        const auto events = noteOns (midi);
        expect (events.size() == 3 && events[0].first == 36
                    && events[1].first == 40 && events[2].first == 43,
                "the Chord modifier must emit the current harmony chord");
    }

    {
        NdlrEngine engine;
        engine.prepare (48000.0);
        drone.patternModifier[0] = ndlr::drone::chordInversionPlus1;
        juce::MidiBuffer midi;
        engine.process (midi, 512, hostPosition (0.0), true,
                        {}, {}, motif1, motif2, drone, {});
        const auto events = noteOns (midi);
        expect (events.size() == 3 && events[0].first == 40
                    && events[1].first == 43 && events[2].first == 48,
                "the first-inversion modifier must rotate the current chord");
    }

    {
        NdlrEngine engine;
        engine.prepare (48000.0);
        drone.patternModifier[0] = ndlr::drone::chordVoicing1;
        juce::MidiBuffer midi;
        engine.process (midi, 512, hostPosition (0.0), true,
                        {}, {}, motif1, motif2, drone, {});
        const auto events = noteOns (midi);
        expect (events.size() == 2 && events[0].first == 36 && events[1].first == 43,
                "Chord Voicing 1 must retain the odd-numbered held chord notes");
    }

    {
        NdlrEngine engine;
        engine.prepare (48000.0);
        drone.patternModifier[0] = ndlr::drone::chordInversionMinus1;
        juce::MidiBuffer midi;
        engine.process (midi, 512, hostPosition (0.0), true,
                        {}, {}, motif1, motif2, drone, {});
        const auto events = noteOns (midi);
        expect (events.size() == 3 && events[0].first == 31
                    && events[1].first == 36 && events[2].first == 40,
                "negative chord inversions must rotate chord notes downward");
    }

    {
        NdlrEngine engine;
        engine.prepare (48000.0);
        drone.patternModifier[0] = ndlr::drone::divider3;
        juce::MidiBuffer midi;
        engine.process (midi, 24000, hostPosition (0.0), true,
                        {}, {}, motif1, motif2, drone, {});
        const auto events = noteOns (midi);
        expect (events.size() == 3,
                "a Divide x3 modifier must emit three attacks inside the step");
        expect (events.size() == 3 && events[0].second == 0
                    && events[1].second >= 7990 && events[1].second <= 8010
                    && events[2].second >= 15990 && events[2].second <= 16010,
                "Drone ratchets must remain sample-accurate inside the audio block");
    }

    {
        NdlrEngine engine;
        engine.prepare (48000.0);
        drone.patternModifier[0] = ndlr::drone::divider3Rise;
        juce::MidiBuffer midi;
        engine.process (midi, 24000, hostPosition (0.0), true,
                        {}, {}, motif1, motif2, drone, {});
        std::vector<int> velocities;
        for (const auto metadata : midi)
            if (metadata.getMessage().isNoteOn())
                velocities.push_back (metadata.getMessage().getVelocity());
        expect (velocities.size() == 3 && velocities[0] < velocities[1]
                    && velocities[1] < velocities[2],
                "Rise Step Dividers must increase velocity on each repetition");
    }

    {
        NdlrEngine engine;
        engine.prepare (48000.0);
        drone.patternModifier[0] = ndlr::drone::slideModifierFor (12);
        juce::MidiBuffer midi;
        engine.process (midi, 24000, hostPosition (0.0), true,
                        {}, {}, motif1, motif2, drone, {});
        auto pitchWheelCount = 0;
        auto finalPitchWheel = 8192;
        for (const auto metadata : midi)
            if (metadata.getMessage().isPitchWheel())
            {
                ++pitchWheelCount;
                finalPitchWheel = metadata.getMessage().getPitchWheelValue();
            }
        expect (pitchWheelCount == 17 && finalPitchWheel > 12000,
                "Slide modifiers must emit a smooth pitch-bend ramp");
    }

    {
        NdlrEngine engine;
        engine.prepare (48000.0);
        drone.patternModifier[0] = ndlr::drone::downFull;
        juce::MidiBuffer midi;
        engine.process (midi, 24000, hostPosition (0.0), true,
                        {}, {}, motif1, motif2, drone, {});
        const auto events = noteOns (midi);
        expect (events.size() == 3 && events[0].first == 36
                    && events[1].first == 40 && events[2].first == 43
                    && events[0].second < events[1].second
                    && events[1].second < events[2].second,
                "Down Full must strum the complete chord from low to high");
        expect (events.size() == 3 && events[1].second >= 7990
                    && events[1].second <= 8010,
                "a full-gate three-note strum must divide the gate into thirds");
    }

    {
        NdlrEngine engine;
        engine.prepare (48000.0);
        drone.patternModifier[0] = ndlr::drone::downFull;
        drone.patternGate[0] = 64;
        juce::MidiBuffer midi;
        engine.process (midi, 24000, hostPosition (0.0), true,
                        {}, {}, motif1, motif2, drone, {});
        const auto events = noteOns (midi);
        expect (events.size() == 3 && events[1].second >= 4020
                    && events[1].second <= 4050
                    && events[2].second >= 8040 && events[2].second <= 8080,
                "shortening the gate must proportionally accelerate the Drone strum");
    }
}

void testDroneTempoDivision()
{
    const auto firstNoteOn = [] (const juce::MidiBuffer& midi)
    {
        for (const auto metadata : midi)
            if (metadata.getMessage().isNoteOn())
                return metadata.samplePosition;
        return -1;
    };

    NdlrEngine::MotifSettings motif1, motif2;
    NdlrEngine::DroneSettings drone;
    drone.enabled = true;
    drone.type = 0;
    drone.patternState.fill (1);
    drone.patternGate.fill (127);
    drone.patternLength = 2;

    {
        NdlrEngine engine;
        engine.prepare (48000.0);
        drone.divisionIndex = 10; // 8n: half a quarter note.

        juce::MidiBuffer initial;
        engine.process (initial, 512, hostPosition (0.25), true,
                        {}, {}, motif1, motif2, drone, {});
        expect (firstNoteOn (initial) == 0,
                "Drone division must start on the active eligible step");

        juce::MidiBuffer crossingEighth;
        engine.process (crossingEighth, 512, hostPosition (0.49), true,
                        {}, {}, motif1, motif2, drone, {});
        const auto offset = firstNoteOn (crossingEighth);
        expect (offset >= 200 && offset <= 280,
                "8n Drone division must retrigger on each eighth-note boundary");
    }

    {
        NdlrEngine engine;
        engine.prepare (48000.0);
        drone.divisionIndex = 4; // 2n: two quarter notes.

        juce::MidiBuffer initial;
        engine.process (initial, 512, hostPosition (0.25), true,
                        {}, {}, motif1, motif2, drone, {});

        juce::MidiBuffer crossingQuarter;
        engine.process (crossingQuarter, 512, hostPosition (0.99), true,
                        {}, {}, motif1, motif2, drone, {});
        expect (firstNoteOn (crossingQuarter) < 0,
                "2n Drone division must not retrigger at a quarter-note boundary");

        juce::MidiBuffer crossingHalf;
        engine.process (crossingHalf, 512, hostPosition (1.99), true,
                        {}, {}, motif1, motif2, drone, {});
        expect (firstNoteOn (crossingHalf) >= 200,
                "2n Drone division must retrigger at its own boundary");
    }

    {
        NdlrEngine engine;
        engine.prepare (48000.0);
        drone.patternState.fill (0);
        drone.patternState[0] = 1;
        drone.patternLength = 3;
        drone.divisionIndex = 7;

        juce::MidiBuffer firstStep;
        engine.process (firstStep, 512, hostPosition (0.0), true,
                        {}, {}, motif1, motif2, drone, {});

        juce::MidiBuffer crossingLoop;
        engine.process (crossingLoop, 512, hostPosition (2.99), true,
                        {}, {}, motif1, motif2, drone, {});
        const auto offset = firstNoteOn (crossingLoop);
        expect (offset >= 200 && offset <= 280,
                "Drone pattern length must wrap without deleting hidden steps");
    }
}

void testMotifAccentsMatchNdlrMax()
{
    static constexpr std::array<std::array<int, 8>, 7> accentPatterns {{
        {{1,0,0,0,0,0,0,0}}, {{1,0,0,0,0,0,0,0}}, {{1,0,1,0,0,0,0,0}},
        {{1,0,0,0,0,0,0,0}}, {{1,1,0,0,0,0,0,0}}, {{1,0,0,1,0,0,0,0}},
        {{1,0,1,0,1,0,0,0}}
    }};
    static constexpr std::array<int, 7> accentLengths { 2, 4, 6, 3, 4, 6, 8 };

    const auto velocitiesForChannels = [] (const juce::MidiBuffer& midi)
    {
        std::array<int, 2> velocities { -1, -1 };
        for (const auto metadata : midi)
        {
            const auto message = metadata.getMessage();
            if (message.isNoteOn() && message.getChannel() >= 1 && message.getChannel() <= 2)
                velocities[static_cast<size_t> (message.getChannel() - 1)] =
                    message.getVelocity();
        }
        return velocities;
    };

    for (auto accent = 1; accent <= 10; ++accent)
    {
        NdlrEngine engine;
        engine.prepare (48000.0);
        auto motif1 = enabledMotif();
        auto motif2 = enabledMotif();
        motif1.midiChannel = 1;
        motif2.midiChannel = 2;
        motif1.accent = motif2.accent = accent;
        motif1.velocity = motif2.velocity = 100;
        motif1.humanize = motif2.humanize = 0;
        motif1.rhythmVelocity.fill (64);
        motif2.rhythmVelocity.fill (64);

        const auto stepsToCheck = accent >= 4
            ? accentLengths[static_cast<size_t> (accent - 4)] : 1;
        for (auto step = 0; step < stepsToCheck; ++step)
        {
            juce::MidiBuffer midi;
            engine.process (midi, 512, hostPosition (static_cast<double> (step)), true,
                            {}, {}, motif1, motif2, {}, {});
            const auto velocities = velocitiesForChannels (midi);
            const auto expected = accent <= 2 ? 50
                                : accent == 3 ? 100
                                : accentPatterns[static_cast<size_t> (accent - 4)]
                                                [static_cast<size_t> (step)] != 0
                                    ? 100 : 55;
            expect (velocities[0] == expected && velocities[1] == expected,
                    "Motif 1 and 2 accent modes must match NDLR-Max");
        }
    }

    NdlrEngine engine;
    engine.prepare (48000.0);
    auto motif1 = enabledMotif();
    auto motif2 = enabledMotif();
    motif1.midiChannel = 1;
    motif2.midiChannel = 2;
    motif1.accent = motif2.accent = 2;
    motif1.humanize = motif2.humanize = 10;
    motif1.velocity = motif2.velocity = 100;
    motif1.rhythmVelocity.fill (10);
    motif2.rhythmVelocity.fill (10);
    auto motifsProducedDifferentHumanize = false;
    for (auto step = 0; step < 16; ++step)
    {
        juce::MidiBuffer midi;
        engine.process (midi, 512, hostPosition (static_cast<double> (step)), true,
                        {}, {}, motif1, motif2, {}, {});
        const auto velocities = velocitiesForChannels (midi);
        motifsProducedDifferentHumanize = motifsProducedDifferentHumanize
            || velocities[0] != velocities[1];
        expect (velocities[0] >= 1 && velocities[0] <= 16
                    && velocities[1] >= 1 && velocities[1] <= 16,
                "humanized accents must scale jitter from the effective rhythm velocity");
    }
    expect (motifsProducedDifferentHumanize,
            "Motif 1 and 2 humanize sequences must be independent like NDLR-Max");
}

void testPadQuantize()
{
    NdlrEngine engine;
    engine.prepare (48000.0);
    NdlrEngine::MotifSettings motif1, motif2;
    motif1.enabled = motif2.enabled = false;
    NdlrEngine::PadSettings pad;
    pad.enabled = true;
    pad.quantize = 1; // Quarter note.

    juce::MidiBuffer beforeBoundary;
    engine.process (beforeBoundary, 512, hostPosition (0.25), true,
                    {}, {}, motif1, motif2, {}, pad);
    expect (beforeBoundary.isEmpty(),
            "quarter-note quantize must defer a pad triggered between grid lines");

    juce::MidiBuffer crossingBoundary;
    engine.process (crossingBoundary, 512, hostPosition (0.99), true,
                    {}, {}, motif1, motif2, {}, pad);
    auto noteOnCount = 0;
    auto firstNoteOnSample = 512;
    for (const auto metadata : crossingBoundary)
        if (metadata.getMessage().isNoteOn())
        {
            ++noteOnCount;
            firstNoteOnSample = juce::jmin (firstNoteOnSample, metadata.samplePosition);
        }
    expect (noteOnCount > 0, "quantized pad must fire when the grid boundary enters the block");
    expect (firstNoteOnSample >= 200 && firstNoteOnSample <= 280,
            "quantized pad onset must be sample-accurate inside the block");
}

void testChordNames()
{
    const auto name = [] (int scale, int degree, int colour, int root = 0)
    {
        NdlrEngine::HarmonySettings harmony;
        harmony.root = root;
        harmony.scale = scale;
        harmony.degree = degree;
        harmony.chordType = colour;
        return NdlrEngine::chordName (harmony);
    };
    const auto check = [] (const juce::String& actual, const char* expected)
    {
        if (actual != expected)
            std::printf ("  chord name: got %s, expected %s\n",
                         actual.toRawUTF8(), expected);
        expect (actual == expected, "chord names must describe the chord actually played");
    };
    // Gammes : 0 Major, 5 Minor (Aeolian). Couleurs diatoniques : 0 Triads,
    // 1 7ths, 2 9ths, 3 11ths, 4 13ths, 5 Sus 2, 6 Sus 4, 7 6ths, 8 Add 9,
    // 9 6/9, 10 7sus4, 11 9sus4.
    check (name (0, 0, 0), "C");
    check (name (0, 1, 0), "Dm");
    check (name (0, 6, 0), "Bdim");
    check (name (0, 0, 1), "Cmaj7");
    check (name (5, 0, 1), "Cm7");
    check (name (0, 1, 1), "Dm7");
    check (name (0, 4, 1), "G7");
    check (name (0, 6, 1), "Bm7b5");
    check (name (0, 0, 2), "Cmaj9");
    check (name (0, 1, 2), "Dm9");
    check (name (0, 0, 3), "Cmaj11");
    check (name (0, 0, 4), "Cmaj13");
    check (name (0, 1, 4), "Dm13");
    check (name (0, 4, 4), "G13");
    check (name (5, 0, 4), "Cm11(b13)");  // C mineur : la 13e de la gamme est Ab
    check (name (0, 0, 5), "Csus2");
    check (name (0, 0, 6), "Csus4");
    check (name (0, 0, 7), "C6");
    check (name (0, 1, 7), "Dm6");
    check (name (0, 0, 8), "Cadd9");
    check (name (5, 0, 8), "Cm(add9)");
    check (name (0, 0, 9), "C6/9");
    check (name (0, 1, 9), "Dm6/9");
    check (name (0, 1, 10), "D7sus4");
    check (name (0, 1, 11), "D9sus4");

    // Mode chromatique : le nom est celui du type choisi, sur la fondamentale du degré.
    const auto chromaticName = [] (int type, int degree = 0, bool eleventh = true)
    {
        NdlrEngine::HarmonySettings harmony;
        harmony.degree = degree;
        harmony.colourMode = ndlr::harmony::colourModeChromatic;
        harmony.chromaticType = type;
        harmony.playEleventh = eleventh;
        return NdlrEngine::chordName (harmony);
    };
    check (chromaticName (0), "C");
    check (chromaticName (1), "Cm");
    check (chromaticName (11), "Cm7(b5)");
    check (chromaticName (7, 1), "Dmaj7");
    check (chromaticName (24), "Cmaj13");
    check (chromaticName (24, 0, false), "Cmaj13(no 11)");
    check (chromaticName (31), "Cmaj7(#11)");
    check (chromaticName (32), "Cmaj9(#11)");
    check (chromaticName (33), "Cmaj13(#11)");
    check (chromaticName (33, 0, false), "Cmaj13(no 11)");
    check (name (0, 2, 1, 1), "Bm7");   // G majeur, degré III : B D F# A
    check (name (0, 6, 1, 1), "F#m7b5"); // G majeur, degré VII
    check (name (5, 2, 1, 10), "Dbmaj7"); // Bb mineur, degré III
    check (name (0, 2, 2), "Em7(b9)");    // C majeur 9ths, degré III : E G B D F
    check (name (0, 3, 3), "Fmaj9(#11)"); // C majeur 11ths, degré IV : F A C E G B
    check (name (3, 3, 0), "F#dim");      // C Lydian, degré IV : F#, pas Gb
    check (name (5, 2, 0), "Eb");         // C mineur, degré III : Eb, pas D#
}

void testPadVoicingInversionAndRegister()
{
    using namespace ndlr::harmony;
    expect (padVoicingNames.size() == 11
                && juce::String (padVoicingNames.front()) == "Close"
                && juce::String (padVoicingNames.back()) == "Guitar",
            "Pad must expose the 11 voicing profiles in order");
    expect (padInversionNames.size() == 4
                && juce::String (padInversionNames.front()) == "Root Position"
                && juce::String (padInversionNames.back()) == "3rd Inversion",
            "Pad must expose Root/1st/2nd/3rd inversions");

    const auto expectNotes = [] (const NdlrEngine::PadVoicing& result,
                                 std::initializer_list<int> expected,
                                 const char* message)
    {
        auto matches = result.noteCount == static_cast<int> (expected.size());
        auto index = 0;
        for (const auto note : expected)
            matches = matches && result.notes[static_cast<size_t> (index++)] == note;
        expect (matches, message);
    };
    const auto voice = [] (int chordType, int voicing, int inversion = 0, int degree = 0)
    {
        NdlrEngine::HarmonySettings harmony;
        harmony.chordType = chordType;
        harmony.degree = degree;
        NdlrEngine::PadSettings pad;
        pad.voicing = voicing;
        pad.inversion = inversion;
        return NdlrEngine::calculatePadVoicing (harmony, pad);
    };

    // C majeur, degré I. Notation : 48 = C2.
    expectNotes (voice (0, padClose), { 48, 52, 55 }, "Close triad: C2 E2 G2");
    expectNotes (voice (2, padClose), { 48, 52, 55, 59, 62 },
                 "Close 9ths must stack the 9th above the base chord: C2 E2 G2 B2 D3");
    expectNotes (voice (3, padClose), { 48, 52, 55, 59, 62, 65 },
                 "Close 11ths stacks the scale: C2 E2 G2 B2 D3 F3");
    expectNotes (voice (4, padClose), { 48, 52, 55, 59, 62, 65, 69 },
                 "Close 13ths stacks the whole scale: C2 E2 G2 B2 D3 F3 A3");
    expectNotes (voice (6, padClose), { 48, 53, 55 }, "Sus 4 on I: C2 F2 G2");
    expectNotes (voice (5, padClose), { 48, 50, 55 }, "Sus 2 on I: C2 D2 G2");
    expectNotes (voice (5, padClose, 0, 4), { 55, 57, 62 }, "Sus 2 on V: G2 A2 D3");
    expectNotes (voice (7, padClose), { 48, 52, 55, 57 }, "6ths on I: C2 E2 G2 A2");
    expectNotes (voice (8, padClose), { 48, 52, 55, 62 }, "Add 9 keeps the 9th above: C2 E2 G2 D3");
    expectNotes (voice (9, padClose), { 48, 52, 55, 57, 62 }, "6/9 on I: C2 E2 G2 A2 D3");
    expectNotes (voice (10, padClose, 0, 4), { 55, 60, 62, 65 }, "7sus4 on V: G2 C3 D3 F3");
    expectNotes (voice (11, padClose, 0, 4), { 55, 60, 62, 65, 69 }, "9sus4 on V: G2 C3 D3 F3 A3");
    const auto scaleVoice = [] (int scale, int chordType)
    {
        NdlrEngine::HarmonySettings harmony;
        harmony.scale = scale;
        harmony.chordType = chordType;
        return NdlrEngine::calculatePadVoicing (harmony, NdlrEngine::PadSettings {});
    };
    // Gammes : 2 Phrygian, 5 Minor. Le mode diatonique ne prend que la gamme.
    expectNotes (scaleVoice (5, 4), { 48, 51, 55, 58, 62, 65, 68 },
                 "13ths in Minor follows the scale: C2 Eb2 G2 Bb2 D3 F3 Ab3");
    expectNotes (scaleVoice (2, 4), { 48, 51, 55, 58, 61, 65, 68 },
                 "13ths in Phrygian follows the scale: C2 Eb2 G2 Bb2 Db3 F3 Ab3");
    expectNotes (voice (4, padClose, 0, 1), { 50, 53, 57, 60, 64, 67, 71 },
                 "13ths on II follows the scale: Dm13 = D2 F2 A2 C3 E3 G3 B3");
    expectNotes (voice (4, padClose, 1), { 52, 55, 59, 60, 62, 65, 69 },
                 "1st inversion must invert the base chord only: E2 G2 B2 C3 D3 F3 A3");
    {
        NdlrEngine::HarmonySettings harmony;
        harmony.chordType = 4;
        harmony.playEleventh = false;
        expectNotes (NdlrEngine::calculatePadVoicing (harmony, NdlrEngine::PadSettings {}),
                     { 48, 52, 55, 59, 62, 69 },
                     "13ths without the 11th: C2 E2 G2 B2 D3 A3");
    }
    // Mode chromatique : types fixes sur la fondamentale du degré.
    const auto chromaticVoice = [] (int type, int degree = 0, bool eleventh = true)
    {
        NdlrEngine::HarmonySettings harmony;
        harmony.degree = degree;
        harmony.colourMode = colourModeChromatic;
        harmony.chromaticType = type;
        harmony.playEleventh = eleventh;
        return NdlrEngine::calculatePadVoicing (harmony, NdlrEngine::PadSettings {});
    };
    expectNotes (chromaticVoice (7, 1), { 50, 54, 57, 61 }, "Chromatic maj7 on II: D2 F#2 A2 C#3");
    expectNotes (chromaticVoice (8), { 48, 52, 55, 58 }, "Chromatic 7: C2 E2 G2 Bb2");
    expectNotes (chromaticVoice (12), { 48, 51, 54, 57 }, "Chromatic dim7: C2 Eb2 Gb2 A2");
    expectNotes (chromaticVoice (15), { 48, 52, 55, 57, 62 }, "Chromatic 6/9: C2 E2 G2 A2 D3");
    expectNotes (chromaticVoice (26), { 48, 51, 55, 58, 62, 65, 69 },
                 "Chromatic m13 with 11th: C2 Eb2 G2 Bb2 D3 F3 A3");
    expectNotes (chromaticVoice (24, 0, false), { 48, 52, 55, 59, 62, 69 },
                 "Chromatic maj13 without 11th: C2 E2 G2 B2 D3 A3");
    expectNotes (chromaticVoice (31), { 48, 52, 55, 59, 66 },
                 "Chromatic maj7(#11): C2 E2 G2 B2 F#3");
    expectNotes (chromaticVoice (32), { 48, 52, 55, 59, 62, 66 },
                 "Chromatic maj9(#11): C2 E2 G2 B2 D3 F#3");
    expectNotes (chromaticVoice (33), { 48, 52, 55, 59, 62, 66, 69 },
                 "Chromatic maj13(#11): C2 E2 G2 B2 D3 F#3 A3");
    expectNotes (chromaticVoice (33, 0, false), { 48, 52, 55, 59, 62, 69 },
                 "Chromatic maj13(#11) without its 11th: C2 E2 G2 B2 D3 A3");
    {
        // Mode chromatique : la gamme est ignorée, les degrés suivent la gamme majeure.
        NdlrEngine::HarmonySettings harmony;
        harmony.scale = 5; // Minor : ignoré
        harmony.degree = 2;
        harmony.colourMode = colourModeChromatic;
        harmony.chromaticType = 7; // maj7
        expectNotes (NdlrEngine::calculatePadVoicing (harmony, NdlrEngine::PadSettings {}),
                     { 52, 56, 59, 63 },
                     "Chromatic mode ignores the scale: degree III = Emaj7 = E2 G#2 B2 D#3");
    }
    expectNotes (voice (0, padClose, 2), { 55, 60, 64 }, "2nd inversion triad: G2 C3 E3");
    expectNotes (voice (1, padClose, 3), { 59, 60, 64, 67 }, "3rd inversion Cmaj7: B2 C3 E3 G3");
    expectNotes (voice (0, padClose, 3), { 48, 52, 55 },
                 "3rd inversion of a triad wraps to root position");

    expectNotes (voice (1, padSpread), { 36, 55, 60, 64, 71 }, "Spread Cmaj7: C1 G2 C3 E3 B3");
    expectNotes (voice (2, padSpread), { 36, 55, 60, 64, 71, 74 },
                 "Spread Cmaj9: C1 G2 C3 E3 B3 D4");
    expectNotes (voice (1, padOpen), { 48, 55, 64, 71 }, "Open Cmaj7: C2 G2 E3 B3");
    expectNotes (voice (1, padDrop2), { 55, 60, 64, 71 }, "Drop 2 Cmaj7: G2 C3 E3 B3");
    expectNotes (voice (1, padDrop3), { 52, 60, 67, 71 }, "Drop 3 Cmaj7: E2 C3 G3 B3");
    expectNotes (voice (1, padDrop2And3), { 52, 55, 60, 71 }, "Drop 2 & 3 Cmaj7: E2 G2 C3 B3");
    expectNotes (voice (4, padDrop2), { 55, 60, 64, 71, 74, 77, 81 },
                 "Drop 2 must keep 13th extensions above the dropped chord");
    expectNotes (voice (0, padDrop2), { 52, 60, 67 }, "Drop 2 triad: E2 C3 G3");
    expectNotes (voice (1, padShell), { 48, 59, 64 }, "Shell Cmaj7: C2 B2 E3");
    expectNotes (voice (2, padRootlessA), { 52, 55, 59, 62 }, "Rootless A Cmaj9: E2 G2 B2 D3");
    expectNotes (voice (2, padRootlessB), { 47, 50, 52, 55 }, "Rootless B Cmaj9: B1 D2 E2 G2");
    expectNotes (voice (1, padRootlessA), { 52, 55, 59 }, "Rootless A Cmaj7 without 9th: E2 G2 B2");
    expectNotes (voice (1, padRootlessB), { 47, 52, 55 }, "Rootless B Cmaj7 without 9th: B1 E2 G2");
    expectNotes (voice (2, padRootlessB, 0, 4), { 53, 57, 59, 62 }, "Rootless B G9: F2 A2 B2 D3");
    expectNotes (voice (1, padQuartal), { 48, 53, 59, 64 }, "Quartal C: C2 F2 B2 E3");
    expectNotes (voice (1, padGuitar, 0, 4), { 43, 47, 53, 55, 62, 67 },
                 "Guitar G7: G B F G D G (320033)");

    // Voice Leading : I - VI - II - V en 7ths, chaque voix bouge au plus d'un ton.
    {
        NdlrEngine::HarmonySettings harmony;
        harmony.chordType = 1;
        NdlrEngine::PadSettings pad;
        pad.voiceLeading = true;
        auto previous = NdlrEngine::calculatePadVoicing (harmony, pad);
        static constexpr std::array<int, 4> degrees { 5, 1, 4, 0 };
        static constexpr std::array<std::array<int, 4>, 4> expected {{
            {{ 55, 57, 60, 64 }},   // Am7 : G2 A2 C3 E3
            {{ 53, 57, 60, 62 }},   // Dm7 : F2 A2 C3 D3
            {{ 53, 55, 59, 62 }},   // G7  : F2 G2 B2 D3
            {{ 52, 55, 59, 60 }}    // Cmaj7 : E2 G2 B2 C3
        }};
        for (size_t i = 0; i < degrees.size(); ++i)
        {
            harmony.degree = degrees[i];
            const auto led = NdlrEngine::calculateVoiceLedPadVoicing (
                harmony, pad, previous.notes, previous.noteCount);
            auto matches = led.noteCount == 4;
            for (size_t v = 0; v < 4 && matches; ++v)
                matches = led.notes[v] == expected[i][v];
            expect (matches, "Voice Leading must move each voice to the nearest chord tone");
            previous = led;
        }

        // Les extensions restent au-dessus de l'accord de base.
        harmony.chordType = 4;
        harmony.degree = 0;
        previous = NdlrEngine::calculatePadVoicing (harmony, pad);
        harmony.degree = 3;
        const auto led = NdlrEngine::calculateVoiceLedPadVoicing (
            harmony, pad, previous.notes, previous.noteCount);
        expect (led.noteCount == 7 && led.notes[4] % 12 == 7 /* G, 9e de F */,
                "Voice Leading must keep 9th/11th/13th above the base chord");

        // Accord identique : aucune note ne bouge.
        const auto same = NdlrEngine::calculateVoiceLedPadVoicing (
            harmony, pad, led.notes, led.noteCount);
        auto unchanged = same.noteCount == led.noteCount;
        for (auto v = 0; v < same.noteCount && unchanged; ++v)
            unchanged = same.notes[static_cast<size_t> (v)] == led.notes[static_cast<size_t> (v)];
        expect (unchanged, "Voice Leading must keep a repeated chord unchanged");
    }

    for (auto scaleIndex = 0; scaleIndex < static_cast<int> (scales.size()); ++scaleIndex)
        for (auto chordType = 0; chordType < static_cast<int> (colourNames.size()); ++chordType)
            for (auto degree = 0; degree < 7; ++degree)
            {
                NdlrEngine::HarmonySettings harmony;
                harmony.scale = scaleIndex;
                harmony.chordType = chordType;
                harmony.degree = degree;
                NdlrEngine::PadSettings pad;
                pad.voicing = padGuitar;
                const auto guitar = NdlrEngine::calculatePadVoicing (harmony, pad);
                expect (guitar.noteCount >= 2 && guitar.noteCount <= 6,
                        "Guitar voicing must use between 2 and 6 strings");
                pad.voicing = padQuartal;
                const auto quartal = NdlrEngine::calculatePadVoicing (harmony, pad);
                expect (quartal.noteCount >= 3,
                        "Quartal voicing must stack at least three voices in every scale");
            }

    NdlrEngine::HarmonySettings harmony;
    NdlrEngine::PadSettings pad;
    pad.inversion = 1;
    const auto firstInversion = NdlrEngine::calculatePadVoicing (harmony, pad);
    pad.registerOctaves = 1;
    const auto raised = NdlrEngine::calculatePadVoicing (harmony, pad);
    expect (raised.noteCount == firstInversion.noteCount
                && raised.notes[0] == firstInversion.notes[0] + 12
                && raised.notes[2] == firstInversion.notes[2] + 12,
            "Register must transpose the complete final voicing by octaves");

    for (auto voicing = 0; voicing < static_cast<int> (padVoicingNames.size()); ++voicing)
        for (auto inversion = 0; inversion < 4; ++inversion)
            for (auto registerOctaves = -2; registerOctaves <= 2; ++registerOctaves)
            {
                pad.voicing = voicing;
                pad.inversion = inversion;
                pad.registerOctaves = registerOctaves;
                const auto result = NdlrEngine::calculatePadVoicing (harmony, pad);
                expect (result.noteCount > 0,
                        "every Pad voicing/inversion/register combination must produce notes");
                for (auto i = 0; i < result.noteCount; ++i)
                {
                    expect (result.notes[static_cast<size_t> (i)] >= 0
                                && result.notes[static_cast<size_t> (i)] <= 127,
                            "Pad voicing notes must remain in the MIDI range");
                    if (i > 0)
                        expect (result.notes[static_cast<size_t> (i - 1)]
                                    < result.notes[static_cast<size_t> (i)],
                                "Pad voicing notes must remain ordered and unique");
                }
            }
}

void testSevenStepScaleMotifDoesNotWrapEarly()
{
    NdlrEngine::HarmonySettings harmony;
    harmony.root = 4;  // E in the circle-of-fifths key ordering.
    harmony.scale = 0; // Major.

    NdlrEngine::MotifSettings motif;
    motif.patternType = 1; // Scale.
    motif.position = 2;    // Register 0.

    static constexpr std::array<int, 7> expected {
        64, 66, 68, 69, 71, 73, 75
    };
    for (auto degree = 1; degree <= 7; ++degree)
        expect (NdlrEngine::motifMidiNote (harmony, motif, degree)
                    == expected[static_cast<size_t> (degree - 1)],
                "a 1..7 Scale motif must play all seven degrees without wrapping");

    expect (NdlrEngine::motifMidiNote (harmony, motif, 8) == 76,
            "the eighth Scale value must continue at the tonic one octave above");
}

void testChordMotifContinuesAcrossOctaves()
{
    NdlrEngine::HarmonySettings harmony;
    harmony.root = 0;      // C.
    harmony.scale = 0;     // Major.
    harmony.degree = 0;    // I.
    harmony.chordType = 0; // Triad.

    NdlrEngine::MotifSettings motif;
    motif.patternType = 0; // Chord.
    motif.position = 2;    // Register 0.

    static constexpr std::array<int, 7> expected {
        48, 52, 55, 60, 64, 67, 72
    };
    for (auto chordTone = 1; chordTone <= 7; ++chordTone)
        expect (NdlrEngine::motifMidiNote (harmony, motif, chordTone)
                    == expected[static_cast<size_t> (chordTone - 1)],
                "Chord values must continue through successive octaves without wrapping");
}

void testOriginalNdlrScalesAndNdlrMaxColours()
{
    expect (ndlr::harmony::scales.size() == 15,
            "the harmony catalogue must expose the 15 original NDLR scales");
    expect (ndlr::harmony::colourNames.size() == 12
                && juce::String (ndlr::harmony::colourNames[5]) == "Sus 2"
                && juce::String (ndlr::harmony::colourNames[6]) == "Sus 4"
                && juce::String (ndlr::harmony::colourNames.back()) == "9sus4",
            "the diatonic colours must be listed in their saved order");
    expect (ndlr::harmony::chromaticChords.size() == 34
                && juce::String (ndlr::harmony::chromaticChords.front().menuName) == "Major"
                && juce::String (ndlr::harmony::chromaticChords.back().menuName) == "maj13(#11)",
            "the chromatic chords must be listed in their saved order");

    static constexpr std::array<const char*, 15> expectedNames {{
        "Major", "Dorian", "Phrygian", "Lydian", "Mixolydian",
        "Minor (Aeolian)", "Locrian", "Gypsy Min", "Harmonic Minor",
        "Minor Pentatonic", "Whole Tone", "Tonic 2nds", "Tonic 3rds",
        "Tonic 4ths", "Tonic 6ths"
    }};
    static constexpr std::array<std::array<int, 8>, 15> expectedIntervals {{
        {{ 0, 2, 4, 5, 7, 9, 11, -1 }},
        {{ 0, 2, 3, 5, 7, 9, 10, -1 }},
        {{ 0, 1, 3, 5, 7, 8, 10, -1 }},
        {{ 0, 2, 4, 6, 7, 9, 11, -1 }},
        {{ 0, 2, 4, 5, 7, 9, 10, -1 }},
        {{ 0, 2, 3, 5, 7, 8, 10, -1 }},
        {{ 0, 1, 3, 5, 6, 8, 10, -1 }},
        {{ 0, 2, 3, 6, 7, 8, 10, -1 }},
        {{ 0, 2, 3, 5, 7, 8, 11, -1 }},
        {{ 0, 3, 5, 7, 10, -1, -1, -1 }},
        {{ 0, 2, 4, 6, 8, 10, -1, -1 }},
        {{ 0, 2, -1, -1, -1, -1, -1, -1 }},
        {{ 0, 4, -1, -1, -1, -1, -1, -1 }},
        {{ 0, 5, -1, -1, -1, -1, -1, -1 }},
        {{ 0, 9, -1, -1, -1, -1, -1, -1 }}
    }};
    static constexpr std::array<int, 15> expectedLengths {
        7, 7, 7, 7, 7, 7, 7, 7, 7, 5, 6, 2, 2, 2, 2
    };
    for (auto i = 0; i < static_cast<int> (expectedNames.size()); ++i)
    {
        expect (juce::String (ndlr::harmony::scaleNames[static_cast<size_t> (i)])
                    == expectedNames[static_cast<size_t> (i)],
                "the original NDLR scale names and order must be preserved");
        expect (ndlr::harmony::scales[static_cast<size_t> (i)].intervals
                    == expectedIntervals[static_cast<size_t> (i)]
                    && ndlr::harmony::scales[static_cast<size_t> (i)].length
                        == expectedLengths[static_cast<size_t> (i)],
                "the original NDLR scale intervals must be preserved");
    }

    struct Formula
    {
        std::array<int, 7> degrees {};
        int length = 0;
        bool chromatic = false;
    };

    const auto expectedFormula = [] (int scaleLength, int colour)
    {
        // colour : index NDLR-Max (0 triade, 1 7e, 2 9e, 3 11e, 4 13e,
        // 5 sus4), 10 = Sus 2.
        if (colour == 10) // Sus 2 : fondamentale, 2e et 5e de la gamme.
        {
            if (scaleLength == 2) return Formula { {{ 0, 1, 0, 0, 0, 0, 0 }}, 2 };
            if (scaleLength == 5) return Formula { {{ 0, 1, 3, 0, 0, 0, 0 }}, 3 };
            return Formula { {{ 0, 1, 4, 0, 0, 0, 0 }}, 3 };
        }

        if (scaleLength == 7)
        {
            static constexpr std::array<Formula, 7> formulas {{
                Formula { {{ 0, 2, 4, 0, 0, 0, 0 }}, 3 },
                Formula { {{ 0, 2, 4, 6, 0, 0, 0 }}, 4 },
                Formula { {{ 0, 2, 4, 6, 8, 0, 0 }}, 5 },
                Formula { {{ 0, 2, 4, 6, 8, 10, 0 }}, 6 },
                Formula { {{ 0, 2, 4, 6, 8, 10, 12 }}, 7 },
                Formula { {{ 0, 3, 4, 0, 0, 0, 0 }}, 3 },
                Formula { {{ 0, 2, 4, 5, 6, 0, 0 }}, 5 }
            }};
            return formulas[static_cast<size_t> (colour)];
        }

        if (scaleLength == 6)
        {
            static constexpr std::array<Formula, 7> formulas {{
                Formula { {{ 0, 2, 4, 0, 0, 0, 0 }}, 3 },
                Formula { {{ 0, 2, 4, 5, 0, 0, 0 }}, 4 },
                Formula { {{ 0, 2, 4, 5, 7, 0, 0 }}, 5 },
                Formula { {{ 0, 1, 2, 3, 4, 5, 0 }}, 6 },
                Formula { {{ 0, 1, 2, 3, 4, 5, 7 }}, 7 },
                Formula { {{ 0, 3, 4, 0, 0, 0, 0 }}, 3 },
                Formula { {{ 0, 2, 4, 5, 0, 0, 0 }}, 4 }
            }};
            return formulas[static_cast<size_t> (colour)];
        }

        if (scaleLength == 2)
            return Formula { {{ 0, 1, 0, 0, 0, 0, 0 }}, 2 };

        static constexpr std::array<Formula, 7> formulas {{
            Formula { {{ 0, 1, 3, 0, 0, 0, 0 }}, 3 },
            Formula { {{ 0, 1, 3, 4, 0, 0, 0 }}, 4 },
            Formula { {{ 0, 1, 3, 4, 5, 0, 0 }}, 5 },
            Formula { {{ 0, 1, 2, 3, 4, 0, 0 }}, 5 },
            Formula { {{ 0, 1, 2, 3, 4, 5, 0 }}, 6 },
            Formula { {{ 0, 2, 3, 0, 0, 0, 0 }}, 3 },
            Formula { {{ 0, 1, 3, 4, 0, 0, 0 }}, 4 }
        }};
        return formulas[static_cast<size_t> (colour)];
    };

    NdlrEngine::MotifSettings motif;
    motif.patternType = 0;
    motif.position = 2;

    for (auto scaleIndex = 0; scaleIndex < static_cast<int> (ndlr::harmony::scales.size());
         ++scaleIndex)
    {
        const auto& scale = ndlr::harmony::scales[static_cast<size_t> (scaleIndex)];
        for (auto degree = 0; degree < 7; ++degree)
        {
            for (auto colour = 0;
                 colour < static_cast<int> (ndlr::harmony::colourNames.size()); ++colour)
            {
                NdlrEngine::HarmonySettings harmony;
                harmony.scale = scaleIndex;
                harmony.degree = degree;
                harmony.chordType = colour;

                std::array<bool, 12> actual {};
                for (auto voice = 1; voice <= 7; ++voice)
                    actual[static_cast<size_t> (
                        NdlrEngine::motifMidiNote (harmony, motif, voice) % 12)] = true;

                std::array<bool, 12> expected {};
                // Couleurs diatoniques reprises de NDLR-Max (index NDLR-Max).
                static constexpr std::array<int, 7> legacyIndex { 0, 1, 2, 3, 4, 10, 5 };
                if (colour >= static_cast<int> (legacyIndex.size()))
                {
                    // Nouvelles couleurs : vérifiées sur les gammes à 7 notes.
                    if (scale.length != 7)
                        continue;
                    static constexpr std::array<std::array<int, 5>, 5> steps {{
                        {{ 0, 2, 4, 5, -1 }},   // 6ths
                        {{ 0, 2, 4, 8, -1 }},   // Add 9
                        {{ 0, 2, 4, 5, 8 }},    // 6/9
                        {{ 0, 3, 4, 6, -1 }},   // 7sus4
                        {{ 0, 3, 4, 6, 8 }}     // 9sus4
                    }};
                    for (const auto step : steps[static_cast<size_t> (colour - 7)])
                        if (step >= 0)
                            expected[static_cast<size_t> (scale.intervals[static_cast<size_t> (
                                (degree + step) % 7)] % 12)] = true;
                    expect (actual == expected,
                            "new diatonic colours must stack notes of the scale");
                    continue;
                }
                const auto formula = expectedFormula (
                    scale.length, legacyIndex[static_cast<size_t> (colour)]);
                for (auto i = 0; i < formula.length; ++i)
                {
                    auto pitchClass = 0;
                    if (formula.chromatic)
                    {
                        pitchClass = scale.intervals[static_cast<size_t> (
                            degree % scale.length)]
                            + formula.degrees[static_cast<size_t> (i)];
                    }
                    else
                    {
                        const auto rawIndex = degree
                            + formula.degrees[static_cast<size_t> (i)];
                        pitchClass = scale.intervals[static_cast<size_t> (
                            rawIndex % scale.length)];
                    }
                    expected[static_cast<size_t> (pitchClass % 12)] = true;
                }
                expect (actual == expected,
                        "every scale, degree and colour must match NDLR-Max chord_builder.js");
            }

            // Mode chromatique : intervalles fixes depuis la fondamentale du degré.
            for (auto type = 0;
                 type < static_cast<int> (ndlr::harmony::chromaticChords.size()); ++type)
            {
                NdlrEngine::HarmonySettings harmony;
                harmony.scale = scaleIndex;
                harmony.degree = degree;
                harmony.colourMode = ndlr::harmony::colourModeChromatic;
                harmony.chromaticType = type;
                std::array<bool, 12> actual {};
                for (auto voice = 1; voice <= 7; ++voice)
                    actual[static_cast<size_t> (
                        NdlrEngine::motifMidiNote (harmony, motif, voice) % 12)] = true;
                std::array<bool, 12> expected {};
                // La gamme est ignorée : fondamentale du degré dans la gamme majeure.
                const auto root = ndlr::harmony::scales[0].intervals[static_cast<size_t> (degree)];
                for (const auto interval : ndlr::harmony::chromaticChords[static_cast<size_t> (type)].intervals)
                    if (interval >= 0)
                        expected[static_cast<size_t> ((root + interval) % 12)] = true;
                expect (actual == expected,
                        "chromatic chords must use fixed intervals from the major-scale degree root");
            }
        }
    }
}

void testPadChordInversionMinimisesMovement()
{
    std::array<int, 22> chord {};
    chord[0] = 60;
    chord[1] = 64;
    chord[2] = 67;
    std::array<int, 22> previous {};
    previous[0] = 64;
    previous[1] = 67;
    previous[2] = 72;

    const auto inverted = NdlrEngine::minimisePadVoiceMovement (
        chord, 3, previous, 3);
    expect (inverted[0] == 64 && inverted[1] == 67 && inverted[2] == 72,
            "Pad Invert must rotate the chord into the nearest previous voicing");
    expect (inverted[0] < inverted[1] && inverted[1] < inverted[2],
            "Pad Invert must preserve a strictly ascending, duplicate-free voicing");
}

void testPadAutoInversionRespectsPositionRegister()
{
    std::array<int, 22> previous {};
    previous[0] = 60;
    previous[1] = 64;
    previous[2] = 67;
    std::array<int, 22> requested {};
    requested[0] = 72;
    requested[1] = 76;
    requested[2] = 79;

    const auto moved = NdlrEngine::minimisePadVoiceMovement (
        requested, 3, previous, 3);
    const auto previousRegister = previous[0] + previous[1] + previous[2];
    const auto movedRegister = moved[0] + moved[1] + moved[2];

    expect (movedRegister >= previousRegister + 12,
            "Pad AUTO must follow POS instead of cancelling a register change");
    expect (moved[0] < moved[1] && moved[1] < moved[2],
            "Pad AUTO must keep the position-adjusted voicing strictly ascending");
}

void testPadFixedChordInversions()
{
    std::array<int, 22> chord {};
    chord[0] = 60;
    chord[1] = 64;
    chord[2] = 67;

    const auto first = NdlrEngine::rotatePadVoicing (chord, 3, 1);
    expect (first[0] == 64 && first[1] == 67 && first[2] == 72,
            "Pad 1ST inversion must move the root above the other chord tones");

    const auto second = NdlrEngine::rotatePadVoicing (chord, 3, 2);
    expect (second[0] == 55 && second[1] == 60 && second[2] == 64,
            "Pad 2ND inversion must keep the fifth in the bass near the original register");
}

void testPerlinPatternLengthTrimsFromTheRight()
{
    ndlr::PerlinNoise noise;
    noise.setSeed (73);
    std::array<int, 16> fullPattern {};
    for (auto step = 0; step < 16; ++step)
        fullPattern[static_cast<size_t> (step)] = noise.patternValue (
            step, 16, 0, 60, 241.0f, 617.0f, 42.0f, 32.0f, 19.0f,
            2.1f, 0.47f, 0.86f);

    for (auto reducedLength = 1; reducedLength < 16; ++reducedLength)
        for (auto step = 0; step < reducedLength; ++step)
            expect (noise.patternValue (step, reducedLength, 0, 60,
                                        241.0f, 617.0f, 42.0f, 32.0f, 19.0f,
                                        2.1f, 0.47f, 0.86f)
                        == fullPattern[static_cast<size_t> (step)],
                    "reducing Perlin pattlen must preserve the left-hand values");
}

void testStartupMidiInputsAvoidFeedback()
{
    const juce::MidiDeviceInfo ndlrIn { "Gestionnaire IAC NDLR Midi IN", "in-1" };
    const juce::MidiDeviceInfo ndlrOutSource { "Gestionnaire IAC NDLR Midi OUT", "in-2" };
    const juce::MidiDeviceInfo keyboard { "Keyboard", "in-3" };
    const juce::Array<juce::MidiDeviceInfo> outputs {
        juce::MidiDeviceInfo { "Gestionnaire IAC NDLR Midi OUT", "out-2" },
        juce::MidiDeviceInfo { "Keyboard", "out-3" } };

    const auto makeSetup = [] (const char* outputName, const char* outputIdentifier)
    {
        // « Bus 1 » est l'ancien nom du bus de sortie : même identifiant.
        auto setup = std::make_unique<juce::XmlElement> ("DEVICESETUP");
        setup->setAttribute ("defaultMidiOutput", outputName);
        setup->setAttribute ("defaultMidiOutputDevice", outputIdentifier);
        for (const auto& saved : { juce::MidiDeviceInfo { "Gestionnaire IAC Bus 1", "in-2" },
                                   juce::MidiDeviceInfo { "Keyboard", "in-3" } })
        {
            auto* child = setup->createNewChildElement ("MIDIINPUT");
            child->setAttribute ("name", saved.name);
            child->setAttribute ("identifier", saved.identifier);
        }
        return setup;
    };
    const auto identifiers = [] (const juce::XmlElement& setup)
    {
        juce::StringArray result;
        for (auto* child : setup.getChildWithTagNameIterator ("MIDIINPUT"))
            result.add (child->getStringAttribute ("identifier"));
        return result.joinIntoString (",");
    };

    auto setup = makeSetup ("Gestionnaire IAC Bus 1", "out-2");
    ndlr::midi::selectStartupInputs (*setup, { ndlrOutSource, ndlrIn, keyboard }, outputs);
    expect (identifiers (*setup) == "in-1", "NDLR IN must be the only startup MIDI input");
    expect (setup->getStringAttribute ("defaultMidiOutputDevice") == "out-2",
            "selecting the startup inputs must keep the MIDI output");

    setup = makeSetup ("Gestionnaire IAC Bus 1", "out-2");
    ndlr::midi::selectStartupInputs (*setup, { ndlrOutSource, keyboard }, outputs);
    expect (identifiers (*setup) == "in-3",
            "without NDLR IN, only the IAC bus used as output must be removed");

    setup = makeSetup ("Keyboard", "out-3");
    ndlr::midi::selectStartupInputs (*setup, { ndlrOutSource, keyboard }, outputs);
    expect (identifiers (*setup) == "in-2,in-3",
            "a hardware device used both ways must stay enabled");
}

void testPerlinSpacingStaysInsideTheImage()
{
    // Le bord bas de l'image carrée est à RES / 2 cellules de la rangée centrale.
    for (const auto zoom : { 1.0f, 28.0f, 100.0f })
        for (const auto resolution : { 10.0f, 52.0f, 80.0f })
        {
            const auto cells = [&] (float spacing)
            {
                return ndlr::PerlinNoise::motif2Offset (spacing, zoom, resolution)
                    / ndlr::PerlinNoise::cellSize (zoom);
            };
            expect (std::abs (cells (0.0f)) < 0.001f, "Perlin SPC 0 must overlay both curves");
            expect (std::abs (cells (50.0f) * 2.0f - cells (100.0f)) < 0.001f,
                    "Perlin SPC 50 must be halfway to SPC 100");
            expect (cells (100.0f) > resolution * 0.4f && cells (100.0f) < resolution * 0.5f,
                    "Perlin SPC 100 must reach the bottom of the image without leaving it");
        }
}

void testPerlinResolutionChangesTheCurve()
{
    ndlr::PerlinNoise noise;
    noise.setSeed (73);
    const auto value = [&noise] (int step, float resolution, int motif)
    {
        // SPC suit la hauteur de l'image, donc RES : à 0, seule la largeur change.
        const auto spacing = motif == 0 ? 19.0f : 0.0f;
        return noise.patternValue (step, 16, motif, 60, 241.0f, 617.0f, 12.0f,
                                   resolution, spacing, 2.1f, 0.47f, 0.86f);
    };

    for (auto motif = 0; motif < 2; ++motif)
    {
        expect (value (0, 10.0f, motif) == value (0, 80.0f, motif),
                "Perlin RES must keep the first step in place");

        auto differences = 0;
        for (auto step = 0; step < 16; ++step)
            differences += value (step, 32.0f, motif) != value (step, 64.0f, motif) ? 1 : 0;
        expect (differences > 0, "Perlin RES must change the pattern values");

        // Doubler RES double la largeur lue : le pas n tombe sur l'ancien pas 2n.
        for (auto step = 0; step < 8; ++step)
            expect (value (step, 64.0f, motif) == value (step * 2, 32.0f, motif),
                    "Perlin RES must scale the width covered by the pattern");
    }
}

void testRandomLfoHasNoPattern()
{
    constexpr auto count = 4000;
    for (auto lfo = 0u; lfo < 3u; ++lfo)
    {
        std::array<int, 10> histogram {};
        auto turns = 0, sameAsNextLfo = 0;
        auto correlation1 = 0.0, correlation2 = 0.0;
        for (auto cycle = 0u; cycle < count; ++cycle)
        {
            const auto value = [lfo] (uint64_t c) { return ndlr::timing::randomValue (c, lfo); };
            const auto a = value (cycle), b = value (cycle + 1u), c = value (cycle + 2u);
            expect (a >= 0.0f && a <= 1.0f, "Random LFO must stay between 0 and 1");
            ++histogram[static_cast<size_t> (std::min (9, static_cast<int> (a * 10.0f)))];
            turns += (b > a) != (c > b) ? 1 : 0;
            sameAsNextLfo += std::abs (a - ndlr::timing::randomValue (cycle, (lfo + 1u) % 3u)) < 0.001f ? 1 : 0;
            correlation1 += (a - 0.5) * (b - 0.5) * 12.0 / count;
            correlation2 += (a - 0.5) * (c - 0.5) * 12.0 / count;
        }
        for (const auto bucket : histogram)
            expect (bucket > 320 && bucket < 480, "Random LFO must cover its range evenly");
        // Une suite aléatoire change de sens deux fois sur trois, pas à chaque cycle.
        expect (turns > count * 0.62 && turns < count * 0.71,
                "Random LFO must not alternate between high and low values");
        expect (std::abs (correlation1) < 0.08 && std::abs (correlation2) < 0.08,
                "Random LFO values must not depend on the previous ones");
        expect (sameAsNextLfo < 40, "each LFO must have its own random sequence");
    }
}

void testProbabilityGateHasNoPattern()
{
    constexpr auto count = 4000;
    for (auto lfo = 0u; lfo < 3u; ++lfo)
        for (const auto percent : { 10, 25, 50, 75, 90 })
        {
            const auto p = percent / 100.0;
            auto open = 0, pairs = 0, sameAsNextLfo = 0;
            auto openRandomSum = 0.0;
            for (auto cycle = 0u; cycle < count; ++cycle)
            {
                const auto gate = ndlr::timing::probabilityGate (cycle, lfo, percent);
                open += gate ? 1 : 0;
                pairs += gate && ndlr::timing::probabilityGate (cycle + 1u, lfo, percent) ? 1 : 0;
                sameAsNextLfo += gate == ndlr::timing::probabilityGate (
                    cycle, (lfo + 1u) % 3u, percent) ? 1 : 0;
                if (gate) openRandomSum += ndlr::timing::randomValue (cycle, lfo);
            }
            expect (std::abs (open / static_cast<double> (count) - p) < 0.03,
                    "PROBABILITY must play the requested share of cycles");
            expect (std::abs (pairs / static_cast<double> (count) - p * p) < 0.03,
                    "PROBABILITY must not depend on the previous cycle");
            expect (std::abs (sameAsNextLfo / static_cast<double> (count)
                              - (p * p + (1.0 - p) * (1.0 - p))) < 0.03,
                    "each LFO must draw its own PROBABILITY");
            expect (std::abs (openRandomSum / open - 0.5) < 0.05,
                    "PROBABILITY must not favour some Random values");
        }
}

void testActivePatternAmplitude()
{
    expect (NdlrEngine::applyPatternAmplitude (9, 50, 20) == 9,
            "50-percent active-pattern amplitude must preserve every step");
    expect (NdlrEngine::applyPatternAmplitude (1, 100, 20) == 20
            && NdlrEngine::applyPatternAmplitude (9, 100, 20) == 20,
            "100-percent active-pattern amplitude must push every step to the maximum");
    expect (NdlrEngine::applyPatternAmplitude (1, 0, 20) == 1
            && NdlrEngine::applyPatternAmplitude (20, 0, 20) == 1,
            "zero active-pattern amplitude must push every step to the minimum");
}

void testExternalMidiClockTransport()
{
    ndlr::MidiClockTransport transport;
    transport.prepare (48000.0);

    juce::MidiBuffer firstClock;
    firstClock.addEvent (juce::MidiMessage::midiClock(), 0);
    const auto first = transport.processInput (firstClock, 1000, true);
    expect (first.detected && first.running && first.startedThisBlock,
            "the first external MIDI clock must auto-start the transport");
    expect (std::abs (first.ppq) < 1.0e-9,
            "the first external MIDI clock must start at PPQ zero");

    juce::MidiBuffer secondClock;
    secondClock.addEvent (juce::MidiMessage::midiClock(), 0);
    const auto second = transport.processInput (secondClock, 1000, true);
    expect (std::abs (second.bpm - 120.0) < 0.01,
            "external MIDI clock must derive tempo from its 24-PPQN interval");
    expect (std::abs (second.ppq - 1.0 / 24.0) < 1.0e-9,
            "external MIDI clock must advance by one twenty-fourth of a quarter note");

    juce::MidiBuffer stop;
    stop.addEvent (juce::MidiMessage::midiStop(), 0);
    const auto stopped = transport.processInput (stop, 64, true);
    expect (! stopped.running && stopped.stoppedThisBlock,
            "MIDI Stop must stop the external transport");

    juce::MidiBuffer clockAfterStop;
    clockAfterStop.addEvent (juce::MidiMessage::midiClock(), 0);
    const auto stillStopped = transport.processInput (clockAfterStop, 64, true);
    expect (! stillStopped.running,
            "clock pulses after MIDI Stop must not auto-start again without Start or Continue");

    juce::MidiBuffer continueAtPosition;
    continueAtPosition.addEvent (juce::MidiMessage::songPositionPointer (16), 0);
    continueAtPosition.addEvent (juce::MidiMessage::midiContinue(), 1);
    continueAtPosition.addEvent (juce::MidiMessage::midiClock(), 2);
    const auto continued = transport.processInput (continueAtPosition, 64, true);
    expect (continued.running && continued.startedThisBlock,
            "MIDI Continue must resume a stopped external transport");
    expect (std::abs (continued.ppq - 4.0) < 0.001,
            "Song Position Pointer must restore its position before MIDI Continue");

    juce::MidiBuffer restart;
    restart.addEvent (juce::MidiMessage::midiStart(), 0);
    const auto restarted = transport.processInput (restart, 64, true);
    expect (restarted.running && std::abs (restarted.ppq) < 1.0e-9,
            "MIDI Start must reset external transport position to zero");
}

void testMidiClockOutput()
{
    ndlr::MidiClockTransport transport;
    transport.prepare (48000.0);
    juce::MidiBuffer output;
    juce::MidiBuffer noInput;
    transport.appendOutput (output, noInput, 2000, true, false,
                            true, 0.0, 120.0, false);

    auto starts = 0;
    auto clocks = 0;
    for (const auto metadata : output)
    {
        starts += metadata.getMessage().isMidiStart() ? 1 : 0;
        clocks += metadata.getMessage().isMidiClock() ? 1 : 0;
    }
    expect (starts == 1 && clocks == 2,
            "internal Clock Out must emit Start and 24-PPQN MIDI clock pulses");

    juce::MidiBuffer stoppedOutput;
    transport.appendOutput (stoppedOutput, noInput, 64, true, false,
                            false, 0.0, 120.0, false);
    auto stops = 0;
    for (const auto metadata : stoppedOutput)
        stops += metadata.getMessage().isMidiStop() ? 1 : 0;
    expect (stops == 1, "Clock Out must emit MIDI Stop on the transport stop edge");

    juce::MidiBuffer externalInput;
    externalInput.addEvent (juce::MidiMessage::midiContinue(), 3);
    externalInput.addEvent (juce::MidiMessage::midiClock(), 7);
    juce::MidiBuffer forwarded;
    transport.appendOutput (forwarded, externalInput, 64, true, true,
                            true, 2.0, 120.0, true);
    auto forwardedMessages = 0;
    for (const auto metadata : forwarded)
        forwardedMessages += metadata.getMessage().isMidiContinue()
                          || metadata.getMessage().isMidiClock() ? 1 : 0;
    expect (forwardedMessages == 2,
            "external Clock Out must forward incoming realtime transport messages");

    juce::MidiBuffer sourceChange;
    transport.appendOutput (sourceChange, noInput, 64, true, false,
                            false, 0.0, 120.0, false);
    stops = 0;
    for (const auto metadata : sourceChange)
        stops += metadata.getMessage().isMidiStop() ? 1 : 0;
    expect (stops == 1,
            "changing Clock Out source must stop the previously driven transport");
}

void testMidiClockOutputPreservesBoundaryPulse()
{
    constexpr auto sampleRate = 44100.0;
    constexpr auto bpm = 120.0;
    constexpr auto blockSize = 512;
    constexpr auto blockCount = 2000;
    constexpr auto clocksPerQuarter = 24.0;

    ndlr::MidiClockTransport transport;
    transport.prepare (sampleRate);
    juce::MidiBuffer noInput;
    auto clockCount = 0;
    auto lastClockSample = int64_t { -1 };

    for (auto block = 0; block < blockCount; ++block)
    {
        juce::MidiBuffer output;
        transport.appendOutput (output, noInput, blockSize, true, false,
                                true, 0.0, bpm, false);
        for (const auto metadata : output)
        {
            if (! metadata.getMessage().isMidiClock())
                continue;
            ++clockCount;
            lastClockSample = static_cast<int64_t> (block) * blockSize
                            + metadata.samplePosition;
        }
    }

    const auto totalSamples = static_cast<int64_t> (blockCount) * blockSize;
    const auto samplesPerClock = sampleRate * 60.0 / (bpm * clocksPerQuarter);
    const auto expectedClocks = static_cast<int> (
        std::ceil (static_cast<double> (totalSamples) / samplesPerClock));
    const auto expectedLastClockSample = juce::roundToInt (
        static_cast<double> (expectedClocks - 1) * samplesPerClock);

    expect (clockCount == expectedClocks,
            "Clock Out must not lose a 24-PPQN pulse rounded across a block boundary");
    expect (lastClockSample == expectedLastClockSample,
            "a boundary-rounded MIDI clock must be deferred to sample zero of the next block");
}

void testChromaticMotifScaleFollowsChord()
{
    using namespace ndlr::harmony;
    NdlrEngine::MotifSettings motif;
    motif.patternType = 1;
    motif.position = 1;
    const auto notes = [&motif] (const NdlrEngine::HarmonySettings& harmony)
    {
        std::array<int, 8> result {};
        for (auto value = 1; value <= 8; ++value)
            result[static_cast<size_t> (value - 1)] = NdlrEngine::motifMidiNote (harmony, motif, value);
        return result;
    };
    const auto check = [&notes] (int type, int degree, std::array<int, 8> expected, const char* message)
    {
        NdlrEngine::HarmonySettings harmony;
        harmony.scale = 5; // ignoré en mode chromatique
        harmony.colourMode = colourModeChromatic;
        harmony.chromaticType = type;
        harmony.degree = degree;
        expect (notes (harmony) == expected, message);
    };
    check (7, 0, { 48, 50, 52, 53, 55, 57, 59, 60 }, "Cmaj7: C major");
    check (9, 0, { 48, 50, 51, 53, 55, 57, 58, 60 }, "Cm7: C dorian");
    check (8, 0, { 48, 50, 52, 53, 55, 57, 58, 60 }, "C7: C mixolydian");
    check (31, 0, { 48, 50, 52, 54, 55, 57, 59, 60 }, "Cmaj7(#11): C lydian");
    check (12, 0, { 48, 49, 51, 52, 54, 56, 57, 60 }, "Cdim7: harmonic minor mode VII");
    check (29, 0, { 48, 49, 52, 53, 55, 56, 58, 60 }, "C7(b9): phrygian dominant");
    check (9, 2, { 52, 53, 55, 57, 59, 60, 62, 64 }, "Em7 belongs to C major and keeps its notes");
    check (7, 2, { 52, 54, 56, 57, 59, 61, 63, 64 }, "Emaj7: E major");

    // Tout accord, y compris ceux de Harmonic Engine 2, est contenu dans sa gamme.
    const auto contains = [&notes, &motif] (NdlrEngine::HarmonySettings harmony)
    {
        std::array<bool, 12> classes {};
        for (const auto note : notes (harmony))
            classes[static_cast<size_t> (note % 12)] = true;
        auto chordMotif = motif;
        chordMotif.patternType = 0;
        for (auto value = 1; value <= 7; ++value)
            if (! classes[static_cast<size_t> (
                    NdlrEngine::motifMidiNote (harmony, chordMotif, value) % 12)])
                return false;
        return true;
    };
    NdlrEngine::HarmonySettings harmony;
    harmony.colourMode = colourModeChromatic;
    for (harmony.root = 0; harmony.root < 12; ++harmony.root)
    {
        harmony.engineChord = -1;
        for (harmony.degree = 0; harmony.degree < 7; ++harmony.degree)
            for (harmony.chromaticType = 0;
                 harmony.chromaticType < static_cast<int> (chromaticChords.size());
                 ++harmony.chromaticType)
                expect (contains (harmony), "the motif scale must contain the chromatic chord");
        for (auto code = 0; code < 128; ++code)
            if (ndlr::harmonic::isValidChord (code))
            {
                harmony.engineChord = code;
                expect (contains (harmony), "the motif scale must contain the engine chord");
            }
    }

    // Le mode diatonique garde la gamme choisie, depuis la tonique.
    NdlrEngine::HarmonySettings diatonic;
    diatonic.scale = 1;
    diatonic.degree = 3;
    expect (notes (diatonic) == std::array<int, 8> { 48, 50, 51, 53, 55, 57, 58, 60 },
            "diatonic mode keeps the selected scale from the tonic");

    // Bass en source KEY reste sur la tonique, quel que soit l'accord.
    NdlrEngine engine;
    engine.prepare (48000.0);
    NdlrEngine::MotifSettings off;
    off.enabled = false;
    NdlrEngine::DroneSettings bass;
    bass.enabled = true;
    bass.source = 0;
    bass.type = 0;
    NdlrEngine::HarmonySettings key;
    key.root = 2; // D
    key.degree = 4;
    key.colourMode = colourModeChromatic;
    key.chromaticType = 9;
    juce::MidiBuffer midi;
    engine.process (midi, 512, hostPosition (0.0), true, {}, key, off, off, bass, {});
    auto bassNote = -1;
    for (const auto metadata : midi)
        if (metadata.getMessage().isNoteOn())
            bassNote = metadata.getMessage().getNoteNumber();
    expect (bassNote >= 0 && bassNote % 12 == 2, "Bass KEY source must stay on the key root");
}

void testDroneSources()
{
    using namespace ndlr::harmony;
    struct Played { std::vector<int> notes; int lastBend = 8192; };
    const auto play = [] (const NdlrEngine::HarmonySettings& harmony, int source, int type, int modifier)
    {
        NdlrEngine engine;
        engine.prepare (48000.0);
        NdlrEngine::MotifSettings off;
        off.enabled = false;
        NdlrEngine::DroneSettings bass;
        bass.enabled = true;
        bass.source = source;
        bass.type = type;
        bass.patternModifier[0] = modifier;
        juce::MidiBuffer midi;
        engine.process (midi, 23000, hostPosition (0.0), true, {}, harmony, off, off, bass, {});
        Played played;
        for (const auto metadata : midi)
        {
            const auto message = metadata.getMessage();
            if (message.isNoteOn()) played.notes.push_back (message.getNoteNumber());
            if (message.isPitchWheel()) played.lastBend = message.getPitchWheelValue();
        }
        return played;
    };
    const auto transposed = [&] (const NdlrEngine::HarmonySettings& harmony, int source, int semitones)
    {
        return play (harmony, source, 0, ndlr::drone::transposeModifierFor (semitones)).notes;
    };
    using Notes = std::vector<int>;
    constexpr auto key = static_cast<int> (NdlrEngine::droneSourceKey);
    constexpr auto chord = static_cast<int> (NdlrEngine::droneSourceChord);
    constexpr auto scale = static_cast<int> (NdlrEngine::droneSourceScale);
    constexpr auto chromatic = static_cast<int> (NdlrEngine::droneSourceChromatic);

    // Do majeur, accord de ré mineur, transposition de +4 : fa#.
    NdlrEngine::HarmonySettings dMinor;
    dMinor.degree = 1;
    expect (transposed (dMinor, key, 4) == Notes { 40 }, "Bass KEY transposes freely from the tonic");
    expect (transposed (dMinor, chromatic, 4) == Notes { 42 }, "Bass CHROMATIC transposes freely");
    expect (transposed (dMinor, chord, 4) == Notes { 41 }, "Bass CHORD must play the nearest chord note");
    expect (transposed (dMinor, scale, 4) == Notes { 43 }, "a tie must follow the transpose direction up");
    expect (transposed (dMinor, scale, -4) == Notes { 33 }, "a tie must follow the transpose direction down");

    const auto classesOf = [] (int rootClass, const auto& intervals, int count)
    {
        auto mask = 0u;
        for (auto i = 0; i < count; ++i)
            mask |= 1u << ((rootClass + intervals[static_cast<size_t> (i)]) % 12);
        return mask;
    };
    auto allInside = true, unique = true, octavesKept = true;
    const auto check = [&] (const NdlrEngine::HarmonySettings& harmony, unsigned scaleMask)
    {
        const auto tones = NdlrEngine::chordTones (harmony);
        const auto chordMask = classesOf (tones.rootClass, tones.intervals, tones.count);
        for (const auto source : { chord, scale })
            for (auto semitones = -24; semitones <= 24; ++semitones)
            {
                const auto notes = play (harmony, source, 3,
                                         ndlr::drone::transposeModifierFor (semitones)).notes;
                const auto allowed = source == chord ? chordMask : chordMask | scaleMask;
                for (const auto note : notes)
                    allInside = allInside && (allowed >> (note % 12) & 1u) != 0;
                unique = unique && ! notes.empty()
                    && std::set<int> (notes.begin(), notes.end()).size() == notes.size();
                if (semitones % 12 == 0)
                    octavesKept = octavesKept
                        && transposed (harmony, source, semitones)
                            == transposed (harmony, chromatic, semitones);
            }
    };
    for (auto scaleIndex = 0; scaleIndex < static_cast<int> (scales.size()); ++scaleIndex)
        for (auto degree = 0; degree < 7; ++degree)
        {
            NdlrEngine::HarmonySettings harmony;
            harmony.root = 2; // D
            harmony.scale = scaleIndex;
            harmony.degree = degree;
            const auto& notes = scales[static_cast<size_t> (scaleIndex)];
            check (harmony, classesOf (2, notes.intervals, notes.length));
        }
    // Mode chromatique : même gamme que la source SCALE des motifs.
    for (auto type = 0; type < static_cast<int> (chromaticChords.size()); ++type)
    {
        NdlrEngine::HarmonySettings harmony;
        harmony.degree = 4;
        harmony.colourMode = colourModeChromatic;
        harmony.chromaticType = type;
        NdlrEngine::MotifSettings motif;
        motif.patternType = 1;
        auto mask = 0u;
        for (auto value = 1; value <= 7; ++value)
            mask |= 1u << (NdlrEngine::motifMidiNote (harmony, motif, value) % 12);
        check (harmony, mask);
    }
    expect (allInside, "Bass CHORD and SCALE must only play notes of their source");
    expect (unique, "Bass voices snapped to one note must play it once");
    expect (octavesKept, "Bass octave transpositions must keep the chord root");

    // La quinte de TYPE devient diminuée sur l'accord diminué du 7e degré.
    NdlrEngine::HarmonySettings diminished;
    diminished.degree = 6;
    expect (play (diminished, chord, 2, ndlr::drone::none).notes == Notes { 47, 53 },
            "Bass CHORD must follow a diminished fifth");
    expect (play (diminished, chromatic, 2, ndlr::drone::none).notes == Notes { 47, 54 },
            "Bass CHROMATIC must keep the perfect fifth");

    // Slide +4 sur ré mineur : +3 avec CHORD, +4 avec CHROMATIC.
    const auto bend = [&] (int source)
    { return play (dMinor, source, 0, ndlr::drone::slideModifierFor (4)).lastBend; };
    expect (bend (chord) == 8192 + juce::roundToInt (3.0 / 24.0 * 8191.0),
            "Bass Slide must end on a note of its source");
    expect (bend (chromatic) == 8192 + juce::roundToInt (4.0 / 24.0 * 8191.0),
            "Bass CHROMATIC must slide freely");
}
}

int main()
{
    testTimingUtilities();
    testNegativeHostPreroll();
    testStoppedExternalPositionIsAuthoritative();
    testTransportCounterMatchesNdlrMax();
    testMotifLengthsResynchroniseDuringPlayback();
    testMotifDoesNotRestartOnBlockBoundaryRounding();
    testPatternStepGatesControlNoteLengths();
    testDronePositionMatchesDisplayedRegister();
    testDroneTriggersAreSampleAccurate();
    testDroneIgnoresColourChanges();
    testHarmonicChordSelection();
    testHarmonyStepChords();
    testChromaticMotifScaleFollowsChord();
    testHarmonyStepSequencerInEngine();
    testHarmonicEngineMatchesMaxScript();
    testHarmonicEngineRulesAndMemory();
    testHarmonicEngineInNdlr();
    testHarmonySequencerFollowsDivisionAndLoops();
    testHarmonicEngineLoop();
    testDroneTempoDivision();
    testDroneStepModifiers();
    testDroneSources();
    testMotifAccentsMatchNdlrMax();
    testPadQuantize();
    testChordNames();
    testPadVoicingInversionAndRegister();
    testSevenStepScaleMotifDoesNotWrapEarly();
    testChordMotifContinuesAcrossOctaves();
    testOriginalNdlrScalesAndNdlrMaxColours();
    testPadChordInversionMinimisesMovement();
    testPadAutoInversionRespectsPositionRegister();
    testPadFixedChordInversions();
    testPerlinPatternLengthTrimsFromTheRight();
    testPerlinSpacingStaysInsideTheImage();
    testPerlinResolutionChangesTheCurve();
    testRandomLfoHasNoPattern();
    testProbabilityGateHasNoPattern();
    testStartupMidiInputsAvoidFeedback();
    testActivePatternAmplitude();
    testExternalMidiClockTransport();
    testMidiClockOutput();
    testMidiClockOutputPreservesBoundaryPulse();
    if (failures == 0)
        std::cout << "All NDLR regression tests passed\n";
    return failures == 0 ? 0 : 1;
}
