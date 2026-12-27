#pragma once

#include <JuceHeader.h>
#include <atomic>
#include <mutex>
#include "Engine/MidiClockTransport.h"
#include "Engine/NdlrEngine.h"
#include "Engine/PerlinNoise.h"

namespace ndlr::modulation
{
enum Destination
{
    none = 0,
    harmonyKey, harmonyMode, harmonyDegree, harmonyChordType,
    padOn, padRegister, padInversion, padVoicing, padStrum, padVelocity,
    droneOn, dronePosition, droneType, droneTrigger, droneVelocity,
    motif1On, motif1Position, motif1Pattern, motif1ActivePattern, motif1Length, motif1Variation,
    motif1Division, motif1Velocity, motif1Gate, motif1Accent, motif1Rhythm,
    motif2On, motif2Position, motif2Pattern, motif2ActivePattern, motif2Length, motif2Variation,
    motif2Division, motif2Velocity, motif2Gate, motif2Accent, motif2Rhythm,
    // Même ordre que les réglages de l'onglet Perlin Noise.
    perlinZoom, perlinRoughness, perlinSeed, perlinBrightness,
    perlinSpacing, perlinPersistence, perlinResolution, perlinX, perlinY,
    midiCc,
    count
};
}

class NdlrAudioProcessor final : public juce::AudioProcessor,
                                 private juce::Timer,
                                 private juce::AudioProcessorValueTreeState::Listener
{
public:
    NdlrAudioProcessor();
    ~NdlrAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return true; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    [[nodiscard]] NdlrEngine& getEngine() noexcept { return engine; }
    // Réglages courants du séquenceur harmonique (paramètres harmonySeq.*).
    [[nodiscard]] ndlr::sequencer::Settings getHarmonySequencerSettings() const noexcept;
    // Accords du Chords Sequencer, enregistrés avec le projet.
    void setHarmonySteps (const ndlr::sequencer::StepChords& chords);
    // Pas que modifie le degré en train d'être choisi sur la roue, -1 : aucun.
    void setEditedHarmonyStep (int step) noexcept { editedHarmonyStep.store (step); }
    // Mémoire de Harmonic Engine 2 : chaque modification est recopiée dans
    // l'état sauvegardé. À appeler depuis le thread de l'interface.
    bool rateHarmonicTransition (bool liked);
    [[nodiscard]] bool teachHarmonicProgression (const juce::String& degrees, int mode);
    [[nodiscard]] bool loadHarmonicProfile (const juce::File& file);
    [[nodiscard]] bool saveHarmonicProfile (const juce::File& file);
    void clearHarmonicMemory();
    [[nodiscard]] juce::AudioProcessorValueTreeState& getParameters() noexcept { return parameters; }
    // Valeur brute d'un LFO : -1 à 1 pour Sine, 0 à 1 pour les autres formes.
    [[nodiscard]] float getLfoShapeValue (int lfo, double phase, uint64_t cycle) const noexcept;
    // position : cycles écoulés, partie entière comprise.
    struct LfoState { double position = 0.0; float level = 0.0f, sourceLevel = 1.0f; };
    [[nodiscard]] std::array<LfoState, 3> getLfoStates() const noexcept;
    [[nodiscard]] double getLfoPeriodSeconds (int lfo) const noexcept;
    // Niveau de 0 à 1 pour l'aperçu : forme seule, ou sortie avec PROBABILITY et MOD SOURCE.
    [[nodiscard]] float getLfoPreviewLevel (int lfo, double position, bool modulated,
                                            const std::array<LfoState, 3>& states) const noexcept;
    [[nodiscard]] bool isModulationTransportRunning() const noexcept
    { return modulationTransportRunning.load(); }
    [[nodiscard]] bool isExternalMidiClockDetected() const noexcept
    { return externalMidiClockDetected.load(); }
    [[nodiscard]] uint64_t getMidiHarmonyGeneration() const noexcept
    { return midiHarmonyGeneration.load(); }
    [[nodiscard]] int getLatestMidiHarmonyKey() const noexcept
    { return latestMidiHarmonyKey.load(); }
    [[nodiscard]] int getLatestMidiHarmonyDegree() const noexcept
    { return latestMidiHarmonyDegree.load(); }
    [[nodiscard]] bool isDestinationModulated (int destination) const noexcept
    { return modulationDestinationActive[static_cast<size_t> (
        juce::jlimit (0, ndlr::modulation::midiCc - 1, destination))].load(); }
    [[nodiscard]] int getModulatedDestinationValue (int destination) const noexcept
    { return modulationDestinationValues[static_cast<size_t> (
        juce::jlimit (0, ndlr::modulation::midiCc - 1, destination))].load(); }
    [[nodiscard]] bool isPatternGateModulated (int motif) const noexcept
    { return modulatedPatternGateActive[static_cast<size_t> (juce::jlimit (0, 1, motif))].load(); }
    [[nodiscard]] int getModulatedPatternGate (int motif, int step) const noexcept
    {
        return modulatedPatternGates[static_cast<size_t> (juce::jlimit (0, 1, motif))]
                                    [static_cast<size_t> (juce::jlimit (0, 15, step))].load();
    }
    void requestPanic() noexcept { panicRequested.store (true); }
    struct RhythmMemory
    {
        bool used = false;
        int length = 8, mode = 0, pulses = 4, rotation = 0, division = 7, ratchetVelocityMode = 0;
        std::array<int, 32> state {}, velocity {}, ratchet {};
    };
    void refreshRhythmMemoryCache();
    [[nodiscard]] bool getRhythmMemory (int slot, RhythmMemory& destination);

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void timerCallback() override;
    // Compte les degrés choisis à la main (roue, preset, automation) : le
    // séquenceur harmonique en repart. Ses propres accords ne comptent pas.
    void parameterChanged (const juce::String& parameterID, float newValue) override;
    void cacheParameterPointers();
    static void migrateStateTree (juce::ValueTree&);

    struct MotifParameterRefs
    {
        std::atomic<float>* on = nullptr;
        std::atomic<float>* division = nullptr;
        std::atomic<float>* length = nullptr;
        std::atomic<float>* variation = nullptr;
        std::atomic<float>* velocity = nullptr;
        std::atomic<float>* channel = nullptr;
        std::atomic<float>* pattern = nullptr;
        std::atomic<float>* patternType = nullptr;
        std::atomic<float>* position = nullptr;
        std::atomic<float>* rhythmLength = nullptr;
        std::atomic<float>* rhythmSlot = nullptr;
        std::atomic<float>* ratchetVelocityMode = nullptr;
        std::atomic<float>* rhythmMode = nullptr;
        std::atomic<float>* euclideanPulses = nullptr;
        std::atomic<float>* rotation = nullptr;
        std::atomic<float>* humanize = nullptr;
        std::atomic<float>* accent = nullptr;
        std::atomic<float>* gate = nullptr;
        std::atomic<float>* customPattern = nullptr;
        std::atomic<float>* customPatternSource = nullptr;
        std::array<std::atomic<float>*, 16> patternSteps {};
        std::array<std::atomic<float>*, 16> patternGates {};
        std::array<std::atomic<float>*, 16> userGates {};
        std::array<std::atomic<float>*, 32> rhythmStates {};
        std::array<std::atomic<float>*, 32> rhythmVelocities {};
        std::array<std::atomic<float>*, 32> rhythmRatchets {};
    };

    struct LfoParameterRefs
    {
        std::atomic<float>* shape = nullptr;
        std::atomic<float>* rate = nullptr;
        std::atomic<float>* sync = nullptr;
        std::atomic<float>* retrigger = nullptr;
        std::atomic<float>* division = nullptr;
        std::atomic<float>* probability = nullptr;
        std::atomic<float>* pulseWidth = nullptr;
        std::atomic<float>* length = nullptr;
        std::atomic<float>* phase = nullptr;
        std::atomic<float>* amplitudeSource = nullptr;
        std::atomic<float>* amplitude = nullptr;
        std::atomic<float>* amplitudeCcNumber = nullptr;
        std::atomic<float>* amplitudeCcChannel = nullptr;
    };

    struct ModSlotParameterRefs
    {
        std::atomic<float>* on = nullptr;
        std::atomic<float>* source = nullptr;
        std::atomic<float>* destination = nullptr;
        std::atomic<float>* ccNumber = nullptr;
        std::atomic<float>* ccChannel = nullptr;
        std::atomic<float>* amount = nullptr;
        std::atomic<float>* low = nullptr;
        std::atomic<float>* high = nullptr;
    };

    NdlrEngine engine;
    ndlr::MidiClockTransport midiClockTransport;
    ndlr::PerlinNoise perlinNoise;
    juce::AudioProcessorValueTreeState parameters;
    std::atomic<float>* transportPlay = nullptr;
    std::atomic<float>* transportTempo = nullptr;
    std::atomic<float>* transportClockSource = nullptr;
    std::atomic<float>* transportClockOut = nullptr;
    std::atomic<float>* harmonyRoot = nullptr;
    std::atomic<float>* harmonyScale = nullptr;
    std::atomic<float>* harmonyDegree = nullptr;
    std::atomic<float>* harmonyType = nullptr;
    std::atomic<float>* harmonyColourMode = nullptr;
    std::atomic<float>* harmonyChromaticType = nullptr;
    std::atomic<float>* harmonyEleventh = nullptr;
    std::atomic<float>* harmonyKeyMidiChannel = nullptr;
    std::atomic<float>* harmonyDegreeMidiChannel = nullptr;
    std::array<MotifParameterRefs, 2> motifParameters {};
    std::array<std::array<std::atomic<float>*, 16>, 20> sharedPatternSteps {};
    std::array<std::array<std::atomic<float>*, 16>, 20> sharedPatternGates {};
    std::array<LfoParameterRefs, 3> lfoParameters {};
    std::array<ModSlotParameterRefs, 8> modSlotParameters {};
    std::atomic<float>* droneOn = nullptr;
    std::atomic<float>* dronePosition = nullptr;
    std::atomic<float>* droneType = nullptr;
    std::atomic<float>* droneTrigger = nullptr;
    std::atomic<float>* droneSource = nullptr;
    std::atomic<float>* droneDivision = nullptr;
    std::atomic<float>* dronePatternLength = nullptr;
    std::atomic<float>* dronePatternSlot = nullptr;
    std::array<std::atomic<float>*, 16> dronePatternStates {};
    std::array<std::atomic<float>*, 16> dronePatternVelocities {};
    std::array<std::atomic<float>*, 16> dronePatternGates {};
    std::array<std::atomic<float>*, 16> dronePatternExtensions {};
    std::array<std::atomic<float>*, 16> dronePatternModifiers {};
    std::atomic<float>* droneVelocity = nullptr;
    std::atomic<float>* droneChannel = nullptr;
    std::atomic<float>* padOn = nullptr;
    std::atomic<float>* padVoicing = nullptr;
    std::atomic<float>* padRegister = nullptr;
    std::atomic<float>* padVelocity = nullptr;
    std::atomic<float>* padChannel = nullptr;
    std::atomic<float>* padStrum = nullptr;
    std::atomic<float>* padStrumDivision = nullptr;
    std::atomic<float>* padGroup = nullptr;
    std::atomic<float>* padInversionMode = nullptr;
    std::atomic<float>* padVoiceLeading = nullptr;
    std::atomic<float>* padQuantize = nullptr;
    std::atomic<float>* perlinOn = nullptr;
    std::atomic<float>* perlinM1 = nullptr;
    std::atomic<float>* perlinM2 = nullptr;
    std::atomic<float>* perlinSeed = nullptr;
    std::atomic<float>* perlinX = nullptr;
    std::atomic<float>* perlinY = nullptr;
    std::atomic<float>* perlinZoom = nullptr;
    std::atomic<float>* perlinSpacing = nullptr;
    std::atomic<float>* perlinBrightness = nullptr;
    std::atomic<float>* perlinRoughness = nullptr;
    std::atomic<float>* perlinPersistence = nullptr;
    std::atomic<float>* perlinResolution = nullptr;
    std::atomic<bool> panicRequested { false };
    std::atomic<int> pendingMidiKey { -1 }, pendingMidiDegree { -1 };
    std::atomic<int> harmonyTriggerCounter { 0 };
    std::atomic<int> manualDegreeChanges { 0 };
    std::atomic<bool> committingSequencerChord { false };
    std::atomic<int> editedHarmonyStep { -1 }, manualHarmonyStep { -1 };
    int lastCommittedSequencerCounter = 0;
    struct HarmonySequencerRefs
    {
        std::atomic<float>* on = nullptr; std::atomic<float>* hold = nullptr;
        std::atomic<float>* bars = nullptr; std::atomic<float>* steps = nullptr;
        std::atomic<float>* pulses = nullptr; std::atomic<float>* rotation = nullptr;
        std::atomic<float>* seed = nullptr;
    } harmonySequencer;
    std::array<std::atomic<int>, ndlr::sequencer::maxSteps> harmonySteps {};
    struct HarmonicEngineRefs
    {
        std::atomic<float>* algorithm = nullptr; std::atomic<float>* tension = nullptr;
        std::atomic<float>* chroma = nullptr; std::atomic<float>* complexity = nullptr;
        std::atomic<float>* predict = nullptr; std::atomic<float>* voiceLeading = nullptr;
        std::atomic<float>* adapt = nullptr; std::atomic<float>* diversity = nullptr;
        std::atomic<float>* phrase = nullptr; std::atomic<float>* influence = nullptr;
        std::atomic<float>* learnRate = nullptr; std::atomic<float>* forget = nullptr;
        std::atomic<float>* loop = nullptr;
    } harmonicEngine;
    int lastStoredHarmonicLoop = 0;
    void storeHarmonicMemory();
    std::atomic<int> latestMidiHarmonyKey { 0 }, latestMidiHarmonyDegree { 0 };
    std::atomic<uint64_t> midiHarmonyGeneration { 0 };
    std::array<std::array<int, 128>, 16> incomingCcValues {};
    std::array<int, 16> incomingPitchBendValues {};
    std::array<int, 16> incomingAftertouchValues {};
    int incomingMidiVelocity = 0;
    std::array<double, 3> modulationPhase {};
    std::array<uint64_t, 3> modulationCycle {};
    bool modulationHostTransportWasPlaying = false;
    bool modulationInternalTransportWasPlaying = false;
    double modulationLastProcessTimeMs = 0.0;
    std::atomic<bool> modulationTransportRunning { false };
    std::atomic<bool> externalMidiClockDetected { false };
    std::array<std::atomic<double>, 3> lfoDisplayPosition {};
    std::array<std::atomic<float>, 3> lfoDisplayLevel {}, lfoDisplaySourceLevel {};
    std::atomic<uint32_t> lfoDisplaySequence { 0 };
    std::array<std::atomic<int>, ndlr::modulation::midiCc> modulationDestinationValues {};
    std::array<std::atomic<bool>, ndlr::modulation::midiCc> modulationDestinationActive {};
    std::array<std::array<std::atomic<int>, 16>, 2> modulatedPatternGates {};
    std::array<std::atomic<bool>, 2> modulatedPatternGateActive {};
    std::array<int, 8> lastMidiCcValue { -1, -1, -1, -1, -1, -1, -1, -1 };
    std::array<int, 8> lastMidiCcNumber { -1, -1, -1, -1, -1, -1, -1, -1 };
    std::array<int, 8> lastMidiCcChannel { -1, -1, -1, -1, -1, -1, -1, -1 };
    std::mutex rhythmMemoryMutex;
    std::array<RhythmMemory, 40> rhythmMemoryCache {};
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NdlrAudioProcessor)
};
