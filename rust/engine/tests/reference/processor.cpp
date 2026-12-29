// Génère les traces de référence avec le processeur C++ d'origine : paramètres,
// entrée MIDI, modulation, mémoires et lecture des anciens projets.
//   processor p <graine> <scénarios> <blocs> > processor.txt
//   processor m <graine> <projets> > projects.txt
#include <JuceHeader.h>
#include <atomic>
#include <mutex>
#include <random>
#define private public
#include "../../../../Source/PluginProcessor.h"
#undef private

// L'application teste les entrées MIDI ouvertes au démarrage ; rien à faire ici.
#include "../../../../Source/StandaloneMidiInputs.h"
void ndlr::standalone::prepareMidiInputs() {}

std::mt19937 rng;
int R (int a, int b) { return a + static_cast<int> (rng() % static_cast<unsigned> (b - a + 1)); }
bool P (int percent) { return R (1, 100) <= percent; }
void hex (char kind, const juce::MidiMessage& m, int offset)
{
    printf ("%c %d ", kind, offset);
    for (auto i = 0; i < m.getRawDataSize(); ++i) printf ("%02x", m.getRawData()[i]);
    printf ("\n");
}

struct Runner
{
    NdlrAudioProcessor processor;
    std::vector<juce::String> common, steps;

    Runner()
    {
        processor.setRateAndBufferSizeDetails (48000, 512);
        processor.prepareToPlay (48000, 512);
        for (auto* p : static_cast<juce::AudioProcessor&> (processor).getParameters())
        {
            const auto id = dynamic_cast<juce::AudioProcessorParameterWithID*> (p)->paramID;
            if (id.startsWith ("motif1.user") || id.startsWith ("motif2.user") || id == "drone.trigger"
                || id.startsWith ("perlin.previous") || id.startsWith ("transport")
                || id == "harmony.degreeMidiChannel")
            { if (! id.contains ("userGate")) continue; }
            (id.containsAnyOf ("0123456789") && ! id.startsWith ("mod.") && juce::CharacterFunctions::isDigit (id.getLastCharacter())
                ? steps : common).push_back (id);
        }
    }
    float raw (const juce::String& id) { return processor.parameters.getRawParameterValue (id)->load(); }
    void set (const juce::String& id, float value)
    {
        auto* p = processor.parameters.getParameter (id);
        const auto before = raw (id);
        p->setValueNotifyingHost (p->convertTo0to1 (value));
        if (raw (id) != before) printf ("s %s %.9g\n", id.toRawUTF8(), static_cast<double> (raw (id)));
    }
    void randomise (const juce::String& id)
    {
        auto* p = processor.parameters.getParameter (id);
        auto value = p->convertFrom0to1 (static_cast<float> (R (0, 10000)) / 10000.0f);
        if (id.endsWith (".on") && ! id.startsWith ("perlin")) value = P (75) ? 1.0f : 0.0f;
        if (id == "harmonySeq.bars") value = static_cast<float> (R (1, 2));
        if (id.contains ("ivision") && ! id.contains ("lfo")) value = static_cast<float> (R (6, 17));
        if (id.endsWith (".rate")) value = static_cast<float> (R (1, 2000)) / 100.0f;
        if (id.endsWith (".low") && P (60)) value = 0.0f;
        if (id.endsWith (".high") && P (60)) value = 100.0f;
        if (id.endsWith ("hannel") && ! id.startsWith ("mod")) value = static_cast<float> (R (1, 3));
        if (id == "harmony.keyMidiChannel") value = static_cast<float> (R (1, 16));
        set (id, value);
    }
    void saveRhythm (int motif, int slot)
    {
        printf ("w %d %d\n", motif, slot);
        const auto prefix = "motif" + juce::String (motif + 1) + ".";
        auto memory = processor.parameters.state.getOrCreateChildWithName ("RhythmMemories", nullptr)
                          .getOrCreateChildWithName ("User" + juce::String (slot), nullptr);
        memory.setProperty ("used", true, nullptr);
        for (const auto& name : { "rhythmLength", "rhythmMode", "euclideanPulses", "rotation", "division", "ratchetVelocityMode" })
            memory.setProperty (name, raw (prefix + name), nullptr);
        for (auto step = 1; step <= 32; ++step)
        {
            const auto n = juce::String (step);
            memory.setProperty ("state" + n, raw (prefix + "rhythmState" + n), nullptr);
            memory.setProperty ("velocity" + n, raw (prefix + "rhythmVelocity" + n), nullptr);
            memory.setProperty ("ratchet" + n, raw (prefix + "rhythmRatchet" + n), nullptr);
        }
        auto* p = processor.parameters.getParameter (prefix + "rhythmSlot");
        p->setValueNotifyingHost (p->convertTo0to1 (static_cast<float> (slot)));
        processor.refreshRhythmMemoryCache();
    }

    void scenario (int blocks)
    {
        for (const auto& id : common) randomise (id);
        for (const auto& id : steps) if (P (40)) randomise (id);
        // Le mode EXT, HE2 et le Chords Sequencer dans des scénarios différents.
        const auto external = P (25);
        if (P (50)) set ("harmonySeq.on", 0.0f);
        set ("transport.clockSource", external ? 1.0f : 0.0f);
        set ("harmony.degreeMidiChannel", 16.0f);
        set ("perlin.on", P (25) ? 1.0f : 0.0f);
        auto playing = false;
        double nextClock = 0.0, position = 0.0, bpm = 120.0;
        for (auto block = 0; block < blocks; ++block)
        {
            const auto samples = 512;
            juce::MidiBuffer midi;
            if (P (4)) for (auto n = R (1, 3); n > 0; --n) randomise (common[static_cast<size_t> (R (0, static_cast<int> (common.size()) - 1))]);
            if (P (4)) randomise ("mod.slot" + juce::String (R (1, 8)) + ".destination");
            if (P (2)) randomise (steps[static_cast<size_t> (R (0, static_cast<int> (steps.size()) - 1))]);
            if (P (1)) set ("transport.tempo", static_cast<float> (R (30, 290)));
            if (P (1)) set ("transport.clockOut", static_cast<float> (R (0, 1)));
            if (block == 1 || P (1))
            {
                playing = ! playing;
                if (external) midi.addEvent (playing ? juce::MidiMessage::midiStart() : juce::MidiMessage::midiStop(), 0);
                else set ("transport.play", playing ? 1.0f : 0.0f);
            }
            if (P (1)) saveRhythm (R (0, 1), R (1, 40));
            if (P (1)) { printf ("a\n"); processor.requestPanic(); }
            if (P (1))
            {
                auto chords = ndlr::sequencer::emptySteps();
                printf ("h");
                for (auto& code : chords)
                {
                    if (P (70))
                    {
                        ndlr::sequencer::PanelChord c;
                        c.degree = R (0, 6); c.colourMode = R (0, 1); c.type = c.colourMode ? R (0, 33) : R (0, 11); c.eleventh = P (50);
                        code = encodePanelChord (c);
                        if (P (30)) code = ndlr::sequencer::withTonality (code, R (0, 11), R (0, 14));
                    }
                    printf (" %d", code);
                }
                printf ("\n");
                processor.setHarmonySteps (chords);
            }
            if (P (1)) { const auto step = R (-1, 15), degree = R (0, 6); printf ("g %d %d\n", degree, step);
                processor.setEditedHarmonyStep (step);
                auto* p = processor.parameters.getParameter ("harmony.degree");
                p->setValueNotifyingHost (p->convertTo0to1 (static_cast<float> (degree + 1)));
                processor.setEditedHarmonyStep (-1); }
            if (P (2)) { const auto liked = P (50); const auto done = processor.rateHarmonicTransition (liked); printf ("r %d %d\n", liked, done); }

            if (external)
            {
                if (P (1)) bpm = R (60, 200);
                while (nextClock < position + samples)
                {
                    midi.addEvent (juce::MidiMessage::midiClock(), juce::jmax (0, static_cast<int> (nextClock - position)));
                    nextClock += 48000.0 * 60.0 / (bpm * 24.0);
                }
                position += samples;
            }
            if (P (10))
            {
                const auto channel = R (1, 15), at = R (0, samples - 1);
                switch (R (0, 5))
                {
                    case 0: case 1: midi.addEvent (juce::MidiMessage::noteOn (channel, R (0, 127), static_cast<juce::uint8> (R (1, 127))), at); break;
                    case 2: midi.addEvent (juce::MidiMessage::controllerEvent (channel, R (0, 127), R (0, 127)), at); break;
                    case 3: midi.addEvent (juce::MidiMessage::pitchWheel (channel, R (0, 16383)), at); break;
                    case 4: midi.addEvent (juce::MidiMessage::channelPressureChange (channel, R (0, 127)), at); break;
                    default: midi.addEvent (juce::MidiMessage::aftertouchChange (channel, 60, R (0, 127)), at); break;
                }
            }
            for (const auto m : midi) hex ('i', m.getMessage(), m.samplePosition);
            juce::AudioBuffer<float> audio (2, samples);
            processor.processBlock (audio, midi);
            printf ("b %d\n", samples);
            for (const auto m : midi) hex ('e', m.getMessage(), m.samplePosition);
            processor.timerCallback();
            if (P (4))
            {
                printf ("d");
                for (auto d = 1; d < ndlr::modulation::midiCc; ++d)
                    if (processor.isDestinationModulated (d)) printf (" %d:%d", d, processor.getModulatedDestinationValue (d));
                printf ("\n");
                const auto lfo = R (0, 2);
                const auto states = processor.getLfoStates();
                const auto at = states[static_cast<size_t> (lfo)].position + R (0, 40) / 16.0;
                const auto modulated = P (70);
                printf ("l %d %.17g %d %.9g %.9g\n", lfo, at, modulated,
                        static_cast<double> (processor.getLfoPreviewLevel (lfo, at, modulated, states)),
                        static_cast<double> (states[static_cast<size_t> (lfo)].level));
            }
        }
    }
};

// Projet d'une ancienne version : réglages, versions et mémoires au hasard.
void project()
{
    const auto processor = std::make_unique<NdlrAudioProcessor>();
    juce::ValueTree tree ("NDLRState");
    const std::pair<const char*, int> versions[] {
        { "modDestinationOrderVersion", 3 }, { "lfoRateUnitVersion", 1 }, { "lfoDivisionOrderVersion", 1 },
        { "padInversionModeVersion", 3 }, { "padVoicingVersion", 3 }, { "patternGateVersion", 1 },
        { "dronePatternVersion", 4 }, { "harmonyColourVersion", 1 } };
    for (const auto& [name, latest] : versions) if (P (75)) tree.setProperty (name, R (0, latest), nullptr);
    const auto add = [&tree] (const juce::String& id, float value)
    {
        juce::ValueTree node ("PARAM");
        node.setProperty ("id", id, nullptr);
        node.setProperty ("value", value, nullptr);
        tree.appendChild (node, nullptr);
    };
    if (P (50)) add ("pad.invert", static_cast<float> (R (0, 1)));
    if (P (50)) add ("pad.spread", static_cast<float> (R (1, 6)));
    for (auto* p : static_cast<juce::AudioProcessor&> (*processor).getParameters())
    {
        const auto id = dynamic_cast<juce::AudioProcessorParameterWithID*> (p)->paramID;
        const auto important = id.startsWith ("pad") || id.startsWith ("drone") || id.startsWith ("mod.") || id.startsWith ("harmony.")
            || id.startsWith ("perlin") || id.endsWith (".used") || id.endsWith ("pattern") || id.endsWith (".gate");
        if (! P (important ? 60 : 3)) continue;
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p);
        auto value = std::round (ranged->convertFrom0to1 (static_cast<float> (R (0, 1000)) / 1000.0f));
        if (id.endsWith (".used")) value = P (15) ? 1.0f : 0.0f;
        if ((id == "motif1.pattern" || id == "motif2.pattern") && P (40)) value = id == "motif1.pattern" ? 38.0f : 39.0f;
        if (id.contains ("patternState")) value = static_cast<float> (R (0, 2));
        if (id == "pad.inversionMode") value = static_cast<float> (R (0, 6));
        if (id == "pad.voicing") value = static_cast<float> (R (0, 11));
        add (id, value);
    }
    juce::ValueTree memories ("DronePatternMemories"), rhythms ("RhythmMemories");
    for (auto slot = 1; slot <= 20; ++slot)
        if (P (15))
        {
            juce::ValueTree memory ("User" + juce::String (slot));
            memory.setProperty ("used", P (80), nullptr);
            if (P (80)) memory.setProperty ("source", R (0, 3), nullptr);
            for (auto step = 1; step <= 16; ++step)
            {
                memory.setProperty ("state" + juce::String (step), R (0, 2), nullptr);
                if (P (50)) memory.setProperty ("modifier" + juce::String (step), R (0, 40), nullptr);
            }
            memories.appendChild (memory, nullptr);
        }
    for (const auto* prefix : { "User", "M1User", "M2User" })
        for (auto slot = 1; slot <= 40; ++slot)
            if (P (10))
            {
                juce::ValueTree memory (prefix + juce::String (slot));
                memory.setProperty ("used", P (80), nullptr);
                memory.setProperty ("rhythmLength", static_cast<float> (R (4, 32)), nullptr);
                memory.setProperty ("state3", R (0, 2), nullptr);
                rhythms.appendChild (memory, nullptr);
            }
    if (P (80)) tree.appendChild (memories, nullptr);
    if (P (80)) tree.appendChild (rhythms, nullptr);

    printf ("x %s\n", tree.toXmlString (juce::XmlElement::TextFormat().singleLine()).toRawUTF8());
    juce::MemoryBlock data;
    juce::AudioProcessor::copyXmlToBinary (*tree.createXml(), data);
    processor->setStateInformation (data.getData(), static_cast<int> (data.getSize()));
    for (auto* p : static_cast<juce::AudioProcessor&> (*processor).getParameters())
    {
        const auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p);
        const auto id = ranged->paramID;
        if ((id.startsWith ("motif1.user") || id.startsWith ("motif2.user")) && ! id.contains ("userGate")) continue;
        if (id == "drone.trigger" || id.startsWith ("perlin.previous")) continue;
        const auto value = processor->parameters.getRawParameterValue (id)->load();
        if (std::abs (value - ranged->convertFrom0to1 (ranged->getDefaultValue())) > 1.0e-6f)
            printf ("v %s %.9g\n", id.toRawUTF8(), static_cast<double> (value));
    }
    for (auto slot = 1; slot <= 40; ++slot)
    {
        NdlrAudioProcessor::RhythmMemory memory;
        if (processor->getRhythmMemory (slot, memory)) printf ("m %d %d %d\n", slot, memory.length, memory.state[2]);
    }
    for (const auto memory : processor->parameters.state.getChildWithName ("DronePatternMemories"))
    {
        printf ("u %s %d", memory.getType().toString().toRawUTF8(), static_cast<int> (memory.getProperty ("source", 1)));
        for (auto step = 1; step <= 16; ++step)
            for (const auto* name : { "state", "extension", "modifier" })
                printf (" %d", static_cast<int> (memory.getProperty (name + juce::String (step), 0)));
        printf ("\n");
    }
    printf ("z\n");
}

int main (int count, char** arguments)
{
    if (count < 4) return 1;
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto seed = atoi (arguments[2]), total = atoi (arguments[3]);
    for (auto i = seed; i < seed + total; ++i)
    {
        rng.seed (static_cast<unsigned> (i));
        printf ("n %d\n", i);
        if (arguments[1][0] == 'm') project();
        else std::make_unique<Runner>()->scenario (atoi (arguments[4]));
    }
}
