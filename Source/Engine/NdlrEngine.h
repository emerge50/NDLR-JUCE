#pragma once

#include <JuceHeader.h>
#include <atomic>
#include "HarmonySequencer.h"

class NdlrEngine
{
public:
    static constexpr int ppqn = 96;

    struct MotifSettings
    {
        bool enabled = true;
        int divisionIndex = 7;
        int length = 16;
        int variation = 0;
        int velocity = 100;
        int midiChannel = 1;
        int pattern = 0;
        int patternAmplitude = 50;
        int patternType = 0;
        int position = 1;
        int rhythmLength = 8;
        std::array<int, 32> rhythmState {};
        std::array<int, 32> rhythmVelocity {};
        std::array<int, 32> rhythmRatchet {};
        int ratchetVelocityMode = 0;
        int rhythmMode = 0;
        int euclideanPulses = 4;
        int rotation = 0;
        bool customPattern = false;
        int customPatternSource = 0;
        std::array<int, 16> patternSteps {};
        std::array<int, 16> patternGates = []
        {
            std::array<int, 16> values {};
            values.fill (102);
            return values;
        }();
        int humanize = 0;
        int accent = 1;
    };

    struct HarmonySettings
    {
        int root = 0;
        int scale = 0;
        int degree = 0;
        int chordType = 0;          // couleur diatonique (harmony.type)
        int triggerCounter = 0;
        int colourMode = 0;         // ndlr::harmony::ColourMode
        int chromaticType = 0;      // type d'accord chromatique
        bool playEleventh = true;   // jouer la 11e des accords de 13e
        // Accord complet choisi par Harmonic Engine 2 (ndlr::harmonic) : il
        // remplace le degré et la couleur, mais pas la gamme. -1 = aucun.
        int engineChord = -1;
    };

    // Notes de l'accord du degré courant : intervalles en demi-tons depuis
    // la fondamentale, triés ; un intervalle >= 12 est une extension
    // (9e, 11e, 13e) que le Pad place au-dessus de l'accord de base.
    struct ChordTones
    {
        int rootClass = 0;
        std::array<int, 7> intervals {};
        int count = 0;
    };
    [[nodiscard]] static ChordTones chordTones (const HarmonySettings&) noexcept;
    // Gamme effective : en mode chromatique, le menu des gammes est inactif
    // et les degrés suivent la gamme majeure (index 0).
    [[nodiscard]] static int effectiveScale (const HarmonySettings& harmony) noexcept
    {
        return harmony.colourMode != 0 ? 0 : harmony.scale;
    }
    // Identifie la couleur effective (mode, type, 11e) pour détecter un changement.
    [[nodiscard]] static int colourKey (const HarmonySettings& harmony) noexcept
    {
        if (ndlr::harmonic::isValidChord (harmony.engineChord))
            return 100000 + harmony.engineChord;
        return (harmony.colourMode != 0 ? 1000 + harmony.chromaticType : harmony.chordType)
             + (harmony.playEleventh ? 0 : 10000);
    }

    struct TransportSettings
    {
        bool internalPlaying = false;
        double internalTempo = 120.0;
    };
    // Index sauvegardé (drone.source). Key et Chromatic jouent la transposition
    // telle quelle, depuis la tonique ou la fondamentale de l'accord. Chord et
    // Scale ramènent chaque note à la plus proche de l'accord ou de la gamme.
    enum DroneSource
    {
        droneSourceKey = 0, droneSourceChord, droneSourceScale, droneSourceChromatic
    };
    struct DroneSettings
    {
        bool enabled = false;
        int position = 1;
        int type = 1;
        int source = droneSourceChord;
        int divisionIndex = 7;
        int patternLength = 16;
        int velocity = 90;
        int midiChannel = 2;
        std::array<int, 16> patternState = []
        {
            std::array<int, 16> values {};
            values.fill (2);
            values[0] = 1;
            return values;
        }();
        std::array<int, 16> patternVelocity = []
        {
            std::array<int, 16> values {};
            values.fill (90);
            return values;
        }();
        std::array<int, 16> patternGate = []
        {
            std::array<int, 16> values {};
            values.fill (127);
            return values;
        }();
        std::array<int, 16> patternExtension {};
        std::array<int, 16> patternModifier {};
    };
    struct PadSettings
    {
        bool enabled = false;
        int voicing = 0;
        int inversion = 0;
        int registerOctaves = 0;
        int velocity = 100;
        int midiChannel = 1;
        bool strum = false;
        int strumDivision = 16;
        bool group = false;
        int quantize = 0;
        // Option de jeu : à chaque changement d'accord, choisit l'inversion
        // et l'octave qui font le moins bouger les voix.
        bool voiceLeading = false;
    };
    struct PadVoicing
    {
        int targetNote = 64;
        int centreNote = 64;
        std::array<int, 22> candidates {};
        int candidateCount = 0;
        std::array<int, 22> notes {};
        int noteCount = 0;
    };

    [[nodiscard]] static PadVoicing calculatePadVoicing (
        const HarmonySettings&, const PadSettings&) noexcept;
    // Nom usuel de l'accord réellement joué (Cmaj7, Cm7, C7, Bm7b5, C13...).
    // Alloue une chaîne : à n'utiliser que hors du thread audio.
    [[nodiscard]] static juce::String chordName (const HarmonySettings&);
    [[nodiscard]] static PadVoicing calculateVoiceLedPadVoicing (
        const HarmonySettings&, const PadSettings&,
        const std::array<int, 22>& previousNotes, int previousNoteCount) noexcept;
    [[nodiscard]] static std::array<int, 22> minimisePadVoiceMovement (
        const std::array<int, 22>& notes, int noteCount,
        const std::array<int, 22>& previousNotes, int previousNoteCount) noexcept;
    [[nodiscard]] static std::array<int, 22> rotatePadVoicing (
        const std::array<int, 22>& notes, int noteCount, int rotation) noexcept;

    void prepare (double newSampleRate);
    void reset();
    void panic (juce::MidiBuffer& midi);
    void process (juce::MidiBuffer& midi, int numSamples,
                  const juce::AudioPlayHead::PositionInfo& position,
                  bool hasHostPosition,
                  const TransportSettings& transportSettings,
                  const HarmonySettings& harmonySettings,
                  const MotifSettings& motif1Settings,
                  const MotifSettings& motif2Settings,
                  const DroneSettings& droneSettings,
                  const PadSettings& padSettings);

    [[nodiscard]] double getTempo() const noexcept { return tempo.load(); }
    [[nodiscard]] bool isTransportRunning() const noexcept { return transportRunning.load(); }
    // Position interne au début du prochain bloc ; PLAY repart de zéro.
    // À lire depuis le thread audio, avant process().
    [[nodiscard]] double getNextInternalPpq() const noexcept
    { return wasInternalPlaying ? internalPpq : 0.0; }
    [[nodiscard]] int getTransportBar() const noexcept { return transportBar.load(); }
    [[nodiscard]] int getTransportBeat() const noexcept { return transportBeat.load(); }
    [[nodiscard]] int getTransportSixteenth() const noexcept { return transportSixteenth.load(); }
    // Séquenceur harmonique. inputDegree : degré courant avant modulation.
    // manualChanges change à chaque degré choisi à la main (roue, preset) :
    // le séquenceur repart alors de inputDegree, comme pour une note MIDI.
    void setHarmonySequencer (const ndlr::sequencer::Settings& settings, int inputDegree,
                              int manualChanges) noexcept
    {
        sequencerSettings = settings;
        sequencerInputDegree = inputDegree;
        sequencerManualChanges = manualChanges;
    }
    // Dernier accord choisi par le séquenceur (counter change à chaque accord),
    // à recopier dans les paramètres hors du thread audio.
    struct SequencerOutput { int counter = 0; int degree = -1; };
    [[nodiscard]] SequencerOutput getSequencerOutput() const noexcept
    { return { sequencerOutputCounter.load(), sequencerOutputDegree.load() }; }
    [[nodiscard]] int getSequencerStep() const noexcept { return sequencerStep.load(); }
    // Prochains accords (code de ndlr::sequencer), emptyStep = aucun.
    [[nodiscard]] int getSequencerPreview (int index) const noexcept
    {
        return sequencerPreviewChords[static_cast<size_t> (
            juce::jlimit (0, ndlr::sequencer::previewLength - 1, index))].load();
    }
    // Pas du Chords Sequencer dont l'accord sonne, -1 si l'accord vient du panneau.
    [[nodiscard]] int getSoundingStep() const noexcept { return soundingStepDisplay.load(); }
    // Remplace le degré, la couleur et la tonalité par ceux d'un pas ou d'un accord du moteur.
    static void applyStepChord (int code, HarmonySettings& harmony) noexcept
    {
        harmony.engineChord = ndlr::sequencer::isEngineChord (code)
            ? ndlr::sequencer::baseChord (code) : -1;
        if (! ndlr::sequencer::isStepChord (code))
            return;
        if (ndlr::sequencer::hasOwnTonality (code))
        {
            harmony.root = ndlr::sequencer::stepRoot (code);
            harmony.scale = ndlr::sequencer::stepScale (code);
        }
        harmony.degree = ndlr::sequencer::stepDegree (code);
        if (! ndlr::sequencer::isPanelChord (code))
            return;
        const auto chord = ndlr::sequencer::panelChordOf (code);
        harmony.colourMode = chord.colourMode;
        (chord.colourMode == ndlr::harmony::colourModeChromatic
            ? harmony.chromaticType : harmony.chordType) = chord.type;
        harmony.playEleventh = chord.eleventh;
    }
    // Accord joué par Harmonic Engine 2, -1 si cet algorithme n'est pas actif.
    [[nodiscard]] int getSequencerEngineChord() const noexcept { return sequencerEngineChord.load(); }
    // Progression verrouillée (LOOP) : huit accords retenus au verrouillage,
    // dont les harmonicLoop premiers tournent en boucle.
    using HarmonicLoop = std::array<int, ndlr::sequencer::previewLength>;
    [[nodiscard]] HarmonicLoop getHarmonicLoop() const noexcept
    {
        HarmonicLoop result {};
        for (size_t i = 0; i < result.size(); ++i)
            result[i] = harmonicLoopChords[i].load();
        return result;
    }
    // Change à chaque nouveau verrouillage, pour la sauvegarde.
    [[nodiscard]] int getHarmonicLoopVersion() const noexcept { return harmonicLoopVersion.load(); }
    // Accord en cours dans la boucle, -1 si rien n'est verrouillé.
    [[nodiscard]] int getHarmonicLoopPosition() const noexcept { return harmonicLoopDisplay.load(); }
    // Restaure la boucle d'un projet ; nullptr ou accord invalide : aucune.
    void restoreHarmonicLoop (const HarmonicLoop* chords) noexcept
    {
        auto valid = chords != nullptr;
        for (size_t i = 0; valid && i < chords->size(); ++i)
            valid = ndlr::harmonic::isValidChord ((*chords)[i]);
        harmonicLoopValid.store (false);
        if (! valid)
            return;
        for (size_t i = 0; i < chords->size(); ++i)
            harmonicLoopChords[i].store ((*chords)[i]);
        harmonicLoopRewind.store (true);
        harmonicLoopValid.store (true);
    }
    [[nodiscard]] ndlr::harmonic::Memory& getHarmonicMemory() noexcept { return harmonicMemory; }
    [[nodiscard]] bool canRateHarmonicTransition() const noexcept
    { return harmonicTransition.load() >= 0; }
    // Évalue la dernière transition (reward -1..1), une seule fois chacune.
    // À appeler depuis l'interface. Renvoie false s'il n'y a rien à évaluer.
    bool rateHarmonicTransition (double reward, double rate, double forget) noexcept
    {
        const auto key = harmonicTransition.exchange (-1);
        if (key < 0)
            return false;
        if (rate > 0.0)
        {
            harmonicMemory.decay (forget);
            harmonicMemory.learn (key, reward, rate);
        }
        return true;
    }
    [[nodiscard]] int getMotif1Step() const noexcept { return motif1Runtime.patternStep.load(); }
    [[nodiscard]] int getMotif1Length() const noexcept { return motif1Runtime.patternLength.load(); }
    [[nodiscard]] int getMotif1RhythmStep() const noexcept { return motif1Runtime.rhythmStep.load(); }
    [[nodiscard]] int getMotif2Step() const noexcept { return motif2Runtime.patternStep.load(); }
    [[nodiscard]] int getMotif2Length() const noexcept { return motif2Runtime.patternLength.load(); }
    [[nodiscard]] int getMotif2RhythmStep() const noexcept { return motif2Runtime.rhythmStep.load(); }
    [[nodiscard]] int getDronePatternStep() const noexcept { return dronePatternStep.load(); }
    [[nodiscard]] static int motifPatternValue (int pattern, int step) noexcept
    { return getPatternValue (pattern, step); }
    [[nodiscard]] static int motifMidiNote (const HarmonySettings& harmony,
                                            const MotifSettings& motif,
                                            int patternValue) noexcept
    { return getMidiNote (harmony, motif, patternValue); }
    [[nodiscard]] static int applyPatternAmplitude (int value, int amplitude,
                                                     int maximum) noexcept
    {
        maximum = juce::jmax (1, maximum);
        const auto offset = juce::roundToInt (
            static_cast<float> (juce::jlimit (0, 100, amplitude) - 50)
                / 50.0f * static_cast<float> (maximum - 1));
        return juce::jlimit (1, maximum, value + offset);
    }

private:
    struct MotifRuntimeState
    {
        bool noteIsActive = false;
        int activeNote = 60;
        int activeChannel = 1;
        std::atomic<int> patternStep { -1 };
        std::atomic<int> patternLength { 8 };
        std::atomic<int> rhythmStep { -1 };
        int64_t noteCounter = 0;
        double lastBoundaryPpq = -1.0; // position du dernier pas joué
        int lastPatternLength = -1;
        int lastRhythmLength = -1;
        uint32_t humanizeRandomState = 1;
        int pendingRatchets = 0;
        int ratchetNote = 60;
        int ratchetChannel = 1;
        int ratchetVelocity = 100;
        int ratchetGate = 102;
        int ratchetTotal = 1;
        int ratchetHit = 1;
        double nextRatchetPpq = 0.0;
        double ratchetIntervalPpq = 0.0;
        bool ratchetTieAfter = false;
        bool scheduledNoteOff = false;
        double scheduledNoteOffPpq = 0.0;
        int scheduledNote = 60;
        int scheduledChannel = 1;

        void reset (uint32_t humanizeSeed) noexcept
        {
            noteIsActive = false; activeNote = 60; activeChannel = 1;
            patternStep.store (-1); patternLength.store (8); rhythmStep.store (-1);
            noteCounter = 0; lastBoundaryPpq = -1.0; pendingRatchets = 0;
            lastPatternLength = -1; lastRhythmLength = -1;
            humanizeRandomState = humanizeSeed != 0 ? humanizeSeed : 1;
            ratchetNote = 60; ratchetChannel = 1; ratchetVelocity = 100; ratchetGate = 102;
            ratchetTotal = 1; ratchetHit = 1; nextRatchetPpq = 0.0;
            ratchetIntervalPpq = 0.0; ratchetTieAfter = false;
            scheduledNoteOff = false; scheduledNoteOffPpq = 0.0;
            scheduledNote = 60; scheduledChannel = 1;
        }
    };

    static int getDivisionTicks (int divisionIndex) noexcept;
public:
    [[nodiscard]] static int divisionTicksForTests (int divisionIndex) noexcept
    { return getDivisionTicks (divisionIndex); }
private:
    static int applyVariation (int64_t stepNumber, int length, int variation) noexcept;
    static int getPatternValue (int pattern, int motifStep) noexcept;
    // Gamme de la source SCALE et sa fondamentale.
    struct SourceScale
    {
        ndlr::harmony::Scale scale;
        int rootClass = 0;
    };
    [[nodiscard]] static SourceScale sourceScale (const HarmonySettings&,
                                                  const ChordTones&) noexcept;
    static int getMidiNote (const HarmonySettings&, const MotifSettings&,
                            int patternValue) noexcept;
    void stopActiveNote (MotifRuntimeState&, juce::MidiBuffer&, int sampleOffset);
    void emitNoteOn (juce::MidiBuffer&, int channel, int note, int velocity, int sampleOffset);
    void emitNoteOff (juce::MidiBuffer&, int channel, int note, int sampleOffset);
    void processMotif (MotifRuntimeState&, juce::MidiBuffer&, int numSamples,
                       double currentPpq, bool isPlaying,
                       const HarmonySettings&, const MotifSettings&);

    void applyHarmonySequencer (HarmonySettings&, bool& retrigger, bool manualTrigger,
                                double currentPpq, double endPpq, double quartersPerBar,
                                bool isPlaying) noexcept;

    ndlr::sequencer::Settings sequencerSettings;
    ndlr::harmonic::Engine harmonicEngine;
    ndlr::harmonic::Memory harmonicMemory;
    ndlr::harmonic::Settings harmonicPreviewSettings;
    uint32_t harmonicPreviewVersion = 0;
    bool harmonicPreviewValid = false, sequencerUsedHarmonicEngine = false;
    std::array<std::atomic<int>, ndlr::sequencer::previewLength> harmonicLoopChords {};
    std::atomic<bool> harmonicLoopValid { false }, harmonicLoopRewind { false };
    std::atomic<int> harmonicLoopVersion { 0 }, harmonicLoopDisplay { -1 };
    int harmonicLoopPosition = 0, harmonicPreviewLoop = 0;
    std::atomic<int> harmonicTransition { -1 }, sequencerEngineChord { -1 };
    int sequencerInputDegree = 0, sequencerSeed = -1;
    int sequencerManualChanges = 0, sequencerLastManualChanges = 0;
    int soundingStep = -1;
    bool sequencerActive = false, sequencerWasPlaying = false;
    int64_t sequencerLastBoundary = 0;
    double sequencerLastGrid = 0.0;
    std::atomic<int> sequencerOutputCounter { 0 }, sequencerOutputDegree { -1 },
                     sequencerStep { -1 }, soundingStepDisplay { -1 };
    std::array<std::atomic<int>, ndlr::sequencer::previewLength>
        sequencerPreviewChords {};

    double sampleRate = 44100.0;
    std::atomic<double> tempo { 120.0 };
    std::atomic<bool> transportRunning { false };
    std::atomic<int> transportBar { 1 }, transportBeat { 1 }, transportSixteenth { 1 };
    double internalPpq = 0.0;
    bool wasInternalPlaying = false;
    std::array<std::array<int, 128>, 16> noteOwners {};
    MotifRuntimeState motif1Runtime;
    MotifRuntimeState motif2Runtime;
    std::array<int, 22> droneNotes {};
    int droneNoteCount = 0;
    int droneActiveChannel = 2;
    int64_t droneLastBoundary = -1;
    int droneLastDivision = -1;
    int droneLastPatternLength = -1;
    int droneLastSource = -1;
    bool droneScheduledNoteOff = false;
    double droneScheduledNoteOffPpq = 0.0;
    int dronePendingRatchets = 0;
    double droneNextRatchetPpq = 0.0;
    double droneRatchetIntervalPpq = 0.0;
    int droneRatchetVelocity = 90;
    int droneRatchetGate = 127;
    int droneRatchetModifier = 0;
    int droneRatchetHit = 1;
    std::array<int, 22> droneRatchetNotes {};
    int droneRatchetNoteCount = 0;
    std::array<int, 22> droneStrumNotes {};
    int droneStrumNoteCount = 0;
    int droneNextStrumNote = 0;
    double droneNextStrumPpq = 0.0;
    double droneStrumIntervalPpq = 0.0;
    int droneStrumVelocity = 90;
    int dronePendingSlideEvents = 0;
    int droneSlideEvent = 0;
    int droneSlideTarget = 8192;
    double droneNextSlidePpq = 0.0;
    double droneSlideIntervalPpq = 0.0;
    bool dronePitchBendActive = false;
    int droneActiveStep = -1;
    std::atomic<int> dronePatternStep { -1 };
    int droneLastHarmonyRoot = -1, droneLastHarmonyScale = -1;
    int droneLastHarmonyDegree = -1, droneLastHarmonyChordType = -1;
    std::array<int, 22> padNotes {};
    std::array<int, 22> padChannels {};
    std::array<bool, 22> padNoteSounded {};
    int padNoteCount = 0;
    int padNextStrumNote = 0;
    double padNextStrumPpq = 0.0, padStrumIntervalPpq = 0.0;
    bool padPendingTrigger = false;
    double padPendingTriggerPpq = 0.0;
    int padLastVelocity = -1, padLastChannel = -1;
    int padLastStrumDivision = -1, padLastQuantize = -1;
    int padLastVoicing = -1, padLastInversion = -1, padLastRegister = -3;
    int lastHarmonyTriggerCounter = 0;
    bool padLastStrum = false, padLastGroup = false;
};
