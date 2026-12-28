#include "PluginEditor.h"
#include "Engine/HarmonyData.h"
#include "Engine/RhythmUtilities.h"
#include <NdlrDefaultLayoutData.h>

namespace
{
void exportLayoutForNextBuild (const juce::ValueTree& state)
{
    const auto layout = state.getChildWithName ("UILayout");
    if (! layout.isValid())
        return;

    auto directory = juce::File::getSpecialLocation (
        juce::File::userApplicationDataDirectory);
   #if JUCE_MAC
    directory = directory.getChildFile ("Application Support");
   #endif
    directory = directory.getChildFile ("NDLR");
    if (directory.createDirectory().failed())
        return;

    if (const auto xml = layout.createXml())
        directory.getChildFile ("current-layout.xml").replaceWithText (xml->toString());
}

const juce::StringArray& factoryPatternNames()
{
    static const juce::StringArray names {
        "Up-Down", "Third Jumps", "Root Pivot", "Rising Zigzag", "High Drone",
        "Cascade", "Odds-Evens", "Alberti", "Chord Staircase", "Bass + Chord",
        "Double Echo", "Mirror", "Clave", "Rhythmic", "Pentatonic Feel",
        "Alternating Pairs", "Spiral", "Linked Steps", "Fourth Jumps", "Rotating"
    };
    return names;
}

// Contenu d'un emplacement User : identifiant du paramètre et valeur. Sert à la
// fois à le charger et à savoir si l'éditeur s'en est écarté. Un emplacement
// vide donne les valeurs initiales.
using SlotValues = std::vector<std::pair<juce::String, float>>;

bool isUsedSlot (const juce::ValueTree& memory)
{
    return memory.isValid() && static_cast<bool> (memory.getProperty ("used", false));
}

SlotValues rhythmSlotValues (const juce::ValueTree& state, const juce::String& prefix, int slot)
{
    const auto memories = state.getChildWithName ("RhythmMemories");
    const auto number = juce::String (slot);
    auto memory = memories.getChildWithName ("User" + number);
    // Lecture des anciennes mémoires séparées 21–40. Si M1 et M2
    // utilisaient le même numéro, M1 est prioritaire lors de la migration.
    if (! isUsedSlot (memory) && slot >= 21)
    {
        memory = memories.getChildWithName ("M1User" + number);
        if (! isUsedSlot (memory))
            memory = memories.getChildWithName ("M2User" + number);
    }
    if (! isUsedSlot (memory))
        memory = {};

    SlotValues values;
    const auto add = [&] (const juce::String& parameter, const juce::String& property, int initial)
    { values.emplace_back (prefix + parameter, static_cast<float> (memory.getProperty (property, initial))); };
    add ("rhythmMode", "rhythmMode", 0);                   // Normal
    add ("division", "division", 7);                       // 4n
    add ("rhythmLength", "rhythmLength", 8);
    add ("euclideanPulses", "euclideanPulses", 4);
    add ("rotation", "rotation", 0);
    add ("ratchetVelocityMode", "ratchetVelocityMode", 0); // Equal
    for (auto step = 1; step <= 32; ++step)
    {
        const auto stepNumber = juce::String (step);
        add ("rhythmState" + stepNumber, "state" + stepNumber, 1); // NOTE
        add ("rhythmVelocity" + stepNumber, "velocity" + stepNumber, 100);
        add ("rhythmRatchet" + stepNumber, "ratchet" + stepNumber, 1);
    }
    return values;
}

SlotValues droneSlotValues (const juce::ValueTree& state, int slot)
{
    auto memory = state.getChildWithName ("DronePatternMemories")
                       .getChildWithName ("User" + juce::String (slot));
    const auto used = isUsedSlot (memory);
    if (! used)
        memory = {};

    SlotValues values;
    const auto add = [&] (const juce::String& parameter, const juce::String& property, int initial)
    { values.emplace_back ("drone." + parameter, static_cast<float> (memory.getProperty (property, initial))); };
    add ("source", "source", 1);
    add ("division", "division", 7);
    add ("patternLength", "patternLength", 16);
    for (auto step = 1; step <= 16; ++step)
    {
        const auto stepNumber = juce::String (step);
        add ("patternState" + stepNumber, "state" + stepNumber, step == 1 ? 1 : 0);
        add ("patternVelocity" + stepNumber, "velocity" + stepNumber, 90);
        add ("patternGate" + stepNumber, "gate" + stepNumber, 127);
        // Pattern initial : un seul pas, long de toute la grille.
        add ("patternExtension" + stepNumber, "extension" + stepNumber, ! used && step == 1 ? 15 : 0);
        add ("patternModifier" + stepNumber, "modifier" + stepNumber, 0);
    }
    return values;
}

bool differsFromSlot (juce::AudioProcessorValueTreeState& parameters, const SlotValues& values)
{
    return std::any_of (values.begin(), values.end(), [&parameters] (const auto& entry)
    {
        const auto* parameter = parameters.getParameter (entry.first);
        // Même arrondi et mêmes limites que lors du chargement.
        return parameter != nullptr
            && juce::roundToInt (parameter->convertFrom0to1 (parameter->convertTo0to1 (entry.second)))
                != juce::roundToInt (parameters.getRawParameterValue (entry.first)->load());
    });
}

juce::String userSlotText (int slot, bool used, bool edited)
{
    return (used ? "[USED] User " : "[----] User ") + juce::String (slot) + (edited ? " *" : "");
}

struct PatternContent
{
    std::array<int, 16> steps {}, gates {};
    bool operator!= (const PatternContent& other) const
    { return steps != other.steps || gates != other.gates; }
};

int rawParameter (juce::AudioProcessorValueTreeState& parameters, const juce::String& id)
{
    return juce::roundToInt (parameters.getRawParameterValue (id)->load());
}

// Un motif garde au plus une copie modifiée, celle du pattern customPatternSource.
bool isEditingPattern (juce::AudioProcessorValueTreeState& parameters,
                       const juce::String& prefix, int pattern)
{
    return rawParameter (parameters, prefix + "customPattern") != 0
        && rawParameter (parameters, prefix + "customPatternSource") - 1 == pattern;
}

// Contenu d'un pattern (0-19 : usine, 20-39 : User) : la version enregistrée ou
// la copie modifiée du motif. Les durées des patterns d'usine appartiennent
// toujours au motif.
PatternContent readPattern (juce::AudioProcessorValueTreeState& parameters,
                            const juce::String& prefix, int pattern, bool edited)
{
    const auto slot = "pattern.user" + juce::String (pattern - 19) + ".";
    PatternContent content;
    for (auto step = 0; step < 16; ++step)
    {
        const auto number = juce::String (step + 1);
        const auto index = static_cast<size_t> (step);
        content.steps[index] = edited ? rawParameter (parameters, prefix + "patternStep" + number)
            : pattern < 20 ? NdlrEngine::motifPatternValue (pattern, step)
                           : rawParameter (parameters, slot + "step" + number);
        content.gates[index] = rawParameter (parameters,
            pattern < 20 ? prefix + "patternGate" + number
                : edited ? prefix + "userGate" + number
                         : slot + "gate" + number);
    }
    return content;
}

// Demande dans quel emplacement User enregistrer. L'emplacement affiché est
// coché ; rien n'est écrit si le menu est fermé sans choix.
void showSaveMenu (juce::Component& button, const juce::ComboBox& slots, int firstId, int lastId,
                   std::function<void (int)> save)
{
    juce::PopupMenu menu;
    menu.addSectionHeader ("Save to");
    for (auto id = firstId; id <= lastId; ++id)
        menu.addItem (slots.getItemText (slots.indexOfItemId (id)).upToLastOccurrenceOf (" *", false, false),
                      true, id == slots.getSelectedId(), [save, id] { save (id); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (button));
}

const std::array<juce::String, 7> perlinLabelText { "ZOOM", "SPC", "RUFF", "PER", "SEED", "RES", "LUM" };

// Curseur simple : la valeur s'affiche avec le nom du réglage, pas ici.
void configureSingleSlider (juce::Slider& slider)
{
    slider.setSliderStyle (juce::Slider::LinearHorizontal);
    slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    slider.setColour (juce::Slider::backgroundColourId, ndlr::ui::panelEdge);
}

// Nom et valeur au-dessus, curseur en dessous.
void placeSliderUnderLabel (juce::Component& label, juce::Component& slider, juce::Rectangle<int> cell)
{
    label.setBounds (cell.removeFromTop (14));
    slider.setBounds (cell.removeFromTop (16));
}

void colourSelectableButton (juce::TextButton& button, juce::Colour colour)
{
    button.setColour (juce::TextButton::buttonColourId, colour.withAlpha (0.30f));
    button.setColour (juce::TextButton::buttonOnColourId, colour);
    button.setColour (juce::TextButton::textColourOffId, colour.withAlpha (0.30f));
    button.setColour (juce::TextButton::textColourOnId, ndlr::ui::background);
}

void colourActionButton (juce::TextButton& button, juce::Colour colour)
{
    // LOAD/SAVE sont des actions, pas des choix radio. Leur état ON permanent
    // leur donne la même lisibilité qu'un mode sélectionné ; JUCE atténue
    // ensuite automatiquement le composant lorsqu'il est désactivé.
    button.setClickingTogglesState (false);
    button.setToggleState (true, juce::dontSendNotification);
    button.setColour (juce::TextButton::buttonColourId, colour);
    button.setColour (juce::TextButton::buttonOnColourId, colour);
    button.setColour (juce::TextButton::textColourOffId, ndlr::ui::background);
    button.setColour (juce::TextButton::textColourOnId, ndlr::ui::background);
}

void colourEditable (juce::Component& component, juce::Colour colour)
{
    if (auto* menu = dynamic_cast<juce::ComboBox*> (&component))
    {
        menu->setColour (juce::ComboBox::textColourId, colour);
        menu->setColour (juce::ComboBox::arrowColourId, colour);
        menu->setColour (juce::ComboBox::outlineColourId, colour.withAlpha (0.55f));
    }
    if (auto* slider = dynamic_cast<juce::Slider*> (&component))
    {
        slider->setColour (juce::Slider::thumbColourId, colour);
        slider->setColour (juce::Slider::textBoxTextColourId, colour);
    }
    if (auto* button = dynamic_cast<juce::TextButton*> (&component))
        colourSelectableButton (*button, colour);
    if (auto* toggle = dynamic_cast<juce::ToggleButton*> (&component))
    {
        toggle->setColour (juce::ToggleButton::textColourId, colour);
        toggle->setColour (juce::ToggleButton::tickColourId, colour);
        toggle->setColour (juce::ToggleButton::tickDisabledColourId, colour.withAlpha (0.30f));
    }
}
}

NdlrAudioProcessorEditor::NdlrAudioProcessorEditor (NdlrAudioProcessor& processorToEdit)
    : AudioProcessorEditor (&processorToEdit), owner (processorToEdit)
{
    // Le LookAndFeel est partagé par tous les contrôles natifs de cet éditeur.
    setLookAndFeel (&ndlrLookAndFeel);

    // En-tête global : nom du produit, état du transport et transport interne.
    title.setText ("NDLR", juce::dontSendNotification);
    static const auto spaceAgeTypeface = juce::Typeface::createSystemTypefaceFor (
        ndlr_resources::SpaceAge_ttf, ndlr_resources::SpaceAge_ttfSize);
    title.setFont (spaceAgeTypeface != nullptr
                       ? juce::FontOptions { spaceAgeTypeface }.withHeight (40.0f)
                       : juce::FontOptions { 40.0f, juce::Font::bold });
    title.setJustificationType (juce::Justification::centred);
    title.setColour (juce::Label::textColourId, ndlr::ui::green);
    addAndMakeVisible (title);

    status.setJustificationType (juce::Justification::centred);
    status.setMinimumHorizontalScale (0.65f);
    status.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (status);

    transportPlay.setClickingTogglesState (true);
    addAndMakeVisible (transportPlay);
    transportTempo.setSliderStyle (juce::Slider::IncDecButtons);
    transportTempo.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 76, 22);
    transportTempo.setTextValueSuffix (" BPM");
    addAndMakeVisible (transportTempo);
    transportClockSource.addItemList ({ "INT", "EXT" }, 1);
    addAndMakeVisible (transportClockSource);
    transportClockOut.setClickingTogglesState (true);
    addAndMakeVisible (transportClockOut);
    const auto panicRed = juce::Colour { 0xff8f1818 };
    panicButton.getProperties().set ("layoutSolidActionButton", true);
    panicButton.setColour (juce::TextButton::buttonColourId, panicRed);
    panicButton.setColour (juce::TextButton::buttonOnColourId, panicRed);
    panicButton.setColour (juce::TextButton::textColourOffId, juce::Colours::white);
    panicButton.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    panicButton.onClick = [this] { owner.requestPanic(); };
    addAndMakeVisible (panicButton);
    layoutDebugButton.setClickingTogglesState (true);
    layoutDebugButton.onClick = [this]
    {
        layoutDebugOverlay.setVisible (layoutDebugButton.getToggleState());
        if (layoutDebugOverlay.isVisible()) layoutDebugOverlay.toFront (false);
        layoutDebugButton.toFront (false);
    };
    addAndMakeVisible (layoutDebugButton);

    for (auto* section : { &harmony, &modMatrix, &rhythmEditor })
        addAndMakeVisible (*section);

    generatorTabs.setTabBarDepth (38);
    generatorTabs.setOutline (1);
    generatorTabs.setIndent (2);
    generatorTabs.setColour (juce::TabbedComponent::backgroundColourId, ndlr::ui::background);
    generatorTabs.setColour (juce::TabbedComponent::outlineColourId, ndlr::ui::panelEdge);
    const std::array<juce::String, 4> generatorNames {
        "MOTIF 1", "MOTIF 2", "BASS", "PAD"
    };
    const std::array<juce::Colour, 4> generatorAccents {
        ndlr::ui::cyan, ndlr::ui::orange, ndlr::ui::green, ndlr::ui::green
    };
    for (auto index = 0; index < 4; ++index)
    {
        generatorTabs.addTab (generatorNames[static_cast<size_t> (index)], ndlr::ui::panel,
                              &generatorTabPages[static_cast<size_t> (index)], false);
        if (auto* tab = generatorTabs.getTabbedButtonBar().getTabButton (index))
        {
            const auto accent = generatorAccents[static_cast<size_t> (index)];
            tab->setColour (juce::TabbedButtonBar::tabTextColourId, accent);
            tab->setColour (juce::TabbedButtonBar::frontTextColourId, accent);
        }
    }
    generatorTabs.getTabbedButtonBar().addChangeListener (this);
    generatorTabs.setCurrentTabIndex (0, false);
    addAndMakeVisible (generatorTabs);
    generatorTabPages[0].addAndMakeVisible (motif1);
    generatorTabPages[1].addAndMakeVisible (motif2);
    generatorTabPages[2].addAndMakeVisible (drone);
    generatorTabPages[3].addAndMakeVisible (pad);
    generatorTabPages[0].addAndMakeVisible (patternEditorPanel);

    motif1.onPanelClicked = [this] { selectMotif (0); };
    motif2.onPanelClicked = [this] { selectMotif (1); };
    selectMotif (0);
    layoutDebugOverlay.addTarget (title, "Header / Title");
    layoutDebugOverlay.addTarget (transportPlay, "Header / Play");
    layoutDebugOverlay.addTarget (transportTempo, "Header / Tempo");
    layoutDebugOverlay.addTarget (panicButton, "Header / All Notes Off");
    layoutDebugOverlay.addTarget (transportClockSource, "Header / Clock Source");
    layoutDebugOverlay.addTarget (transportClockOut, "Header / Clock Out");
    layoutDebugOverlay.addTarget (status, "Header / Status");
    layoutDebugOverlay.addTarget (harmony, "Harmony");
    layoutDebugOverlay.addTarget (motif1, "Motif 1");
    layoutDebugOverlay.addTarget (motif2, "Motif 2");
    layoutDebugOverlay.addTarget (patternEditorPanel, "Pattern Editor");
    layoutDebugOverlay.addTarget (modMatrix, "Mod Matrix 3");
    layoutDebugOverlay.addTarget (generatorTabs, "Generator Tabs");
    for (auto index = 0; index < 4; ++index)
        if (auto* tab = generatorTabs.getTabbedButtonBar().getTabButton (index))
            // BASS s'appelait DRONE : les layouts et les paramètres sauvegardés
            // gardent l'ancien identifiant.
            layoutDebugOverlay.addTarget (
                *tab, "Generator Tabs / Tab " + (index == 2 ? juce::String ("DRONE")
                                                            : generatorNames[static_cast<size_t> (index)]));
    layoutDebugOverlay.addTarget (pad, "Pad");
    layoutDebugOverlay.addTarget (padVoicingMiniView, "Pad / Voicing Map");
    layoutDebugOverlay.addTarget (padOn, "Pad / On");
    layoutDebugOverlay.addTarget (padVoicing, "Pad / Voicing");
    layoutDebugOverlay.addTarget (padRegister, "Pad / Register");
    layoutDebugOverlay.addTarget (padVelocity, "Pad / Velocity");
    layoutDebugOverlay.addTarget (padChannel, "Pad / MIDI Channel");
    layoutDebugOverlay.addTarget (padStrum, "Pad / Strum");
    layoutDebugOverlay.addTarget (padStrumDivision, "Pad / Strum Division");
    layoutDebugOverlay.addTarget (padGroup, "Pad / Group");
    layoutDebugOverlay.addTarget (padVoiceLeading, "Pad / Voice Leading");
    layoutDebugOverlay.addTarget (padInversionMode, "Pad / Inversion");
    layoutDebugOverlay.addTarget (padQuantize, "Pad / Quantize");
    layoutDebugOverlay.addTarget (padVoicingLabel, "Pad / Voicing Label");
    layoutDebugOverlay.addTarget (padInversionLabel, "Pad / Inversion Label");
    layoutDebugOverlay.addTarget (padRegisterLabel, "Pad / Register Label");
    layoutDebugOverlay.addTarget (padVelocityLabel, "Pad / Velocity Label");
    layoutDebugOverlay.addTarget (padChannelLabel, "Pad / MIDI Label");
    layoutDebugOverlay.addTarget (padDivisionLabel, "Pad / Division Label");
    layoutDebugOverlay.addTarget (padQuantizeLabel, "Pad / Quantize Label");
    layoutDebugOverlay.addTarget (drone, "Drone");
    layoutDebugOverlay.addTarget (droneOn, "Drone / On");
    layoutDebugOverlay.addTarget (dronePosition, "Drone / Position");
    layoutDebugOverlay.addTarget (droneType, "Drone / Type");
    layoutDebugOverlay.addTarget (droneSourceButtons[0], "Drone / Source / Key");
    layoutDebugOverlay.addTarget (droneSourceButtons[1], "Drone / Source / Chord");
    layoutDebugOverlay.addTarget (droneSourceButtons[2], "Drone / Source / Scale");
    layoutDebugOverlay.addTarget (droneSourceButtons[3], "Drone / Source / Chromatic");
    layoutDebugOverlay.addTarget (droneDivision, "Drone / Division");
    layoutDebugOverlay.addTarget (dronePatternSlot, "Drone / Pattern Slot");
    layoutDebugOverlay.addTarget (dronePatternSave, "Drone / Pattern Save");
    layoutDebugOverlay.addTarget (dronePatternGrid, "Drone / Pattern Grid");
    layoutDebugOverlay.addTarget (droneChannel, "Drone / MIDI Channel");
    layoutDebugOverlay.addTarget (dronePositionLabel, "Drone / Position Label");
    layoutDebugOverlay.addTarget (droneTypeLabel, "Drone / Type Label");
    layoutDebugOverlay.addTarget (droneSourceLabel, "Drone / Source Label");
    layoutDebugOverlay.addTarget (droneDivisionLabel, "Drone / Division Label");
    layoutDebugOverlay.addTarget (droneChannelLabel, "Drone / MIDI Label");
    layoutDebugOverlay.addTarget (rhythmEditor, "Rhythm Editor");
    layoutDebugOverlay.addTarget (harmonyWheel, "Harmony / Wheel");
    layoutDebugOverlay.addTarget (harmonyScale, "Harmony / Scales", "Harmony / Mode");
    layoutDebugOverlay.addTarget (harmonyType, "Harmony / Colors", "Harmony / Type");
    layoutDebugOverlay.addTarget (harmonyColourMode, "Harmony / Color Mode");
    layoutDebugOverlay.addTarget (harmonyEleventh, "Harmony / 11th");
    layoutDebugOverlay.addTarget (harmonyKeyMidiChannel, "Header / Key MIDI Channel",
                                  "Harmony / Key MIDI Channel");
    layoutDebugOverlay.addTarget (harmonyDegreeMidiChannel, "Header / Degree MIDI Channel",
                                  "Harmony / Degree MIDI Channel");
    layoutDebugOverlay.addTarget (motif1On, "Motif 1 / On");
    layoutDebugOverlay.addTarget (motif1PatternTypeButtons[0], "Motif 1 / Source / Chord",
                                  "Motif 1 / Source");
    layoutDebugOverlay.addTarget (motif1PatternTypeButtons[1], "Motif 1 / Source / Scale");
    layoutDebugOverlay.addTarget (motif1PatternTypeButtons[2], "Motif 1 / Source / Chromatic");
    layoutDebugOverlay.addTarget (motif1Register, "Motif 1 / Register",
                                  "Motif 1 / Position");
    layoutDebugOverlay.addTarget (motif1Humanize, "Motif 1 / Humanize");
    layoutDebugOverlay.addTarget (motif1Accent, "Motif 1 / Accent");
    layoutDebugOverlay.addTarget (motif1Length, "Pattern / Length", "Pattern / M1 Length");
    layoutDebugOverlay.addTarget (motif1Variation, "Motif 1 / Variation");
    layoutDebugOverlay.addTarget (motif1Velocity, "Motif 1 / Velocity");
    layoutDebugOverlay.addTarget (motif1Channel, "Motif 1 / MIDI Channel");
    layoutDebugOverlay.addTarget (patternTypeLabel, "Motif 1 / Source Label");
    layoutDebugOverlay.addTarget (positionLabel, "Motif 1 / Register Label",
                                  "Motif 1 / Position Label");
    layoutDebugOverlay.addTarget (humanizeLabel, "Motif 1 / Humanize Label");
    layoutDebugOverlay.addTarget (accentLabel, "Motif 1 / Accent Label");
    layoutDebugOverlay.addTarget (lengthLabel, "Pattern / Length Label",
                                  "Pattern / M1 Length Label");
    layoutDebugOverlay.addTarget (variationLabel, "Motif 1 / Variation Label");
    layoutDebugOverlay.addTarget (velocityLabel, "Motif 1 / Velocity Label");
    layoutDebugOverlay.addTarget (channelLabel, "Motif 1 / MIDI Label");
    layoutDebugOverlay.addTarget (motif2On, "Motif 2 / On");
    layoutDebugOverlay.addTarget (motif2PatternTypeButtons[0], "Motif 2 / Source / Chord",
                                  "Motif 2 / Source");
    layoutDebugOverlay.addTarget (motif2PatternTypeButtons[1], "Motif 2 / Source / Scale");
    layoutDebugOverlay.addTarget (motif2PatternTypeButtons[2], "Motif 2 / Source / Chromatic");
    layoutDebugOverlay.addTarget (motif2Register, "Motif 2 / Register",
                                  "Motif 2 / Position");
    layoutDebugOverlay.addTarget (motif2Humanize, "Motif 2 / Humanize");
    layoutDebugOverlay.addTarget (motif2Accent, "Motif 2 / Accent");
    layoutDebugOverlay.addTarget (motif2Variation, "Motif 2 / Variation");
    layoutDebugOverlay.addTarget (motif2Velocity, "Motif 2 / Velocity");
    layoutDebugOverlay.addTarget (motif2Channel, "Motif 2 / MIDI Channel");
    layoutDebugOverlay.addTarget (motif2PatternTypeLabel, "Motif 2 / Source Label");
    layoutDebugOverlay.addTarget (motif2PositionLabel, "Motif 2 / Register Label",
                                  "Motif 2 / Position Label");
    layoutDebugOverlay.addTarget (motif2HumanizeLabel, "Motif 2 / Humanize Label");
    layoutDebugOverlay.addTarget (motif2AccentLabel, "Motif 2 / Accent Label");
    layoutDebugOverlay.addTarget (motif2VariationLabel, "Motif 2 / Variation Label");
    layoutDebugOverlay.addTarget (motif2VelocityLabel, "Motif 2 / Velocity Label");
    layoutDebugOverlay.addTarget (motif2ChannelLabel, "Motif 2 / MIDI Label");
    layoutDebugOverlay.addTarget (patternDisplay, "Pattern / Bars");
    layoutDebugOverlay.addTarget (patternSelector, "Pattern / Selector", "Pattern / User Slot");
    layoutDebugOverlay.addTarget (patternSave, "Pattern / Save");
    layoutDebugOverlay.addTarget (rhythmWheel, "Rhythm / Wheel");
    layoutDebugOverlay.addTarget (rhythmModeButtons[0], "Rhythm / Mode / Normal",
                                  "Rhythm / Mode");
    layoutDebugOverlay.addTarget (rhythmModeButtons[1], "Rhythm / Mode / Euclidean");
    layoutDebugOverlay.addTarget (motif1RhythmLength, "Rhythm / Length");
    layoutDebugOverlay.addTarget (motif1EuclideanPulses, "Rhythm / Beats");
    layoutDebugOverlay.addTarget (motif1Rotation, "Rhythm / Rotate");
    layoutDebugOverlay.addTarget (rhythmModeLabel, "Rhythm / Mode Label");
    layoutDebugOverlay.addTarget (rhythmLengthLabel, "Rhythm / Length Label");
    layoutDebugOverlay.addTarget (rhythmBeatsLabel, "Rhythm / Beats Label");
    layoutDebugOverlay.addTarget (rhythmRotateLabel, "Rhythm / Rotate Label");
    layoutDebugOverlay.addTarget (rhythmUserSlot, "Rhythm / User Slot");
    layoutDebugOverlay.addTarget (rhythmSave, "Rhythm / Save");
    layoutDebugOverlay.addTarget (harmonyScaleLabel, "Harmony / Scales Label",
                                  "Harmony / Mode Label");
    layoutDebugOverlay.addTarget (harmonyTypeLabel, "Harmony / Colors Label",
                                  "Harmony / Type Label");
    layoutDebugOverlay.addTarget (harmonyColourModeLabel, "Harmony / Color Mode Label");
    layoutDebugOverlay.addTarget (harmonyKeyMidiChannelLabel, "Header / Key MIDI Label",
                                  "Harmony / Key MIDI Label");
    layoutDebugOverlay.addTarget (harmonyDegreeMidiChannelLabel, "Header / Degree MIDI Label",
                                  "Harmony / Degree MIDI Label");
    addChildComponent (layoutDebugOverlay);
    rhythmEditor.addAndMakeVisible (rhythmWheel);
    patternEditorPanel.addAndMakeVisible (patternDisplay);
    patternEditorPanel.addAndMakeVisible (patternSelector);
    patternEditorPanel.addAndMakeVisible (patternSave);

    // Section Harmony. La roue pilote directement la tonalité et le degré ;
    // seuls les gammes et les couleurs d'accord restent sous forme de menus.
    for (const auto* name : ndlr::harmony::scaleNames)
        harmonyScale.addItem (name, harmonyScale.getNumItems() + 1);
    for (const auto* name : ndlr::harmony::colourNames)
        harmonyType.addItem (name, harmonyType.getNumItems() + 1);
    for (const auto* name : ndlr::harmony::colourModeNames)
        harmonyColourMode.addItem (name, harmonyColourMode.getNumItems() + 1);
    {
        // Les titres de groupe ne sont pas des éléments : l'index sélectionné
        // reste celui de ndlr::harmony::chromaticChords.
        auto group = -1;
        auto itemId = 1;
        for (const auto& chord : ndlr::harmony::chromaticChords)
        {
            if (chord.group != group)
            {
                group = chord.group;
                harmonyChromaticType.addSectionHeading (
                    ndlr::harmony::chromaticGroupNames[static_cast<size_t> (group)]);
            }
            harmonyChromaticType.addItem (chord.menuName, itemId++);
        }
    }
    harmonyEleventh.setClickingTogglesState (true);
    for (auto channel = 1; channel <= 16; ++channel)
    {
        harmonyKeyMidiChannel.addItem (juce::String (channel), channel);
        harmonyDegreeMidiChannel.addItem (juce::String (channel), channel);
    }
    for (auto* menu : { &harmonyScale, &harmonyType, &harmonyColourMode, &harmonyChromaticType,
                        &harmonyKeyMidiChannel, &harmonyDegreeMidiChannel })
    {
        menu->setColour (juce::ComboBox::textColourId, ndlr::ui::green);
        menu->setColour (juce::ComboBox::arrowColourId, ndlr::ui::green);
    }

    auto configureHarmonyLabel = [this] (juce::Label& label, const juce::String& text)
    {
        label.setText (text, juce::dontSendNotification);
        label.setColour (juce::Label::textColourId, ndlr::ui::muted);
        label.setFont (juce::FontOptions { 13.0f, juce::Font::bold });
        label.setJustificationType (juce::Justification::centredLeft);
        harmony.addAndMakeVisible (label);
    };
    configureHarmonyLabel (harmonyScaleLabel, "SCALES");
    configureHarmonyLabel (harmonyTypeLabel, "COLORS");
    configureHarmonyLabel (harmonyColourModeLabel, "MODE");
    harmonyScale.setName ("Harmony Scales");
    harmonyType.setName ("Harmony Colors");
    harmonyColourMode.setName ("Harmony Color Mode");
    harmonyChromaticType.setName ("Harmony Chromatic Chord");
    configureHarmonyLabel (harmonyKeyMidiChannelLabel, "KEY MIDI CH");
    configureHarmonyLabel (harmonyDegreeMidiChannelLabel, "DEG MIDI CH");
    for (auto* label : { &harmonyKeyMidiChannelLabel, &harmonyDegreeMidiChannelLabel })
    {
        label->setFont (juce::FontOptions { 10.5f, juce::Font::bold });
        label->setJustificationType (juce::Justification::centred);
        addAndMakeVisible (*label);
    }
    harmony.addAndMakeVisible (harmonyScale);
    harmony.addAndMakeVisible (harmonyType);
    harmony.addChildComponent (harmonyChromaticType);
    harmony.addAndMakeVisible (harmonyColourMode);
    harmony.addAndMakeVisible (harmonyEleventh);
    addAndMakeVisible (harmonyKeyMidiChannel);
    addAndMakeVisible (harmonyDegreeMidiChannel);
    harmony.addAndMakeVisible (harmonyWheel);

    // Les sections encore non portées affichent temporairement un texte neutre.
    placeholderText.setText ("UI skeleton - engines will be connected progressively", juce::dontSendNotification);
    placeholderText.setColour (juce::Label::textColourId, ndlr::ui::muted);
    placeholderText.setJustificationType (juce::Justification::centred);
    modMatrix.addAndMakeVisible (placeholderText);
    placeholderText.setVisible (false);
    droneOn.setClickingTogglesState (true);
    dronePosition.addItemList ({ "C1-B2", "C2-B3", "C3-B4", "C4-B5" }, 1);
    droneType.addItemList ({ "Root", "Root+Oct", "Root+5", "Root+5+Oct" }, 1);
    droneDivision.addItemList ({ "1nd","1n","1nt","2nd","2n","2nt","4nd","4n","4nt","8nd","8n","8nt","16nd","16n","16nt","32nd","32n","32nt","64nd","64n","128n" }, 1);
    for (auto slot = 1; slot <= 20; ++slot)
        dronePatternSlot.addItem ("[----] User " + juce::String (slot), slot);
    for (auto channel = 1; channel <= 16; ++channel) droneChannel.addItem (juce::String (channel), channel);
    for (auto* menu : std::array<juce::ComboBox*, 5> {
             &dronePosition, &droneType, &droneDivision, &droneChannel, &dronePatternSlot })
    {
        menu->setColour (juce::ComboBox::textColourId, ndlr::ui::green);
        menu->setColour (juce::ComboBox::arrowColourId, ndlr::ui::green);
    }
    droneVelocity.setSliderStyle (juce::Slider::IncDecButtons);
    droneVelocity.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 42, 22);
    dronePatternLength.setSliderStyle (juce::Slider::IncDecButtons);
    dronePatternLength.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 32, 22);
    const std::array<juce::String, 4> droneSourceNames { "KEY", "CHORD", "SCALE", "CHROMATIC" };
    for (auto index = 0; index < 4; ++index)
    {
        auto& button = droneSourceButtons[static_cast<size_t> (index)];
        button.setButtonText (droneSourceNames[static_cast<size_t> (index)]);
        button.setClickingTogglesState (true);
        button.setRadioGroupId (1301, juce::dontSendNotification);
        colourSelectableButton (button, ndlr::ui::green);
        drone.addAndMakeVisible (button);
    }
    droneSourceButtons[0].setConnectedEdges (juce::Button::ConnectedOnRight);
    for (const auto index : { 1, 2 })
        droneSourceButtons[static_cast<size_t> (index)].setConnectedEdges (
            juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    droneSourceButtons[3].setConnectedEdges (juce::Button::ConnectedOnLeft);
    colourActionButton (dronePatternSave, ndlr::ui::green);
    for (auto* c : std::array<juce::Component*, 8> {
             &droneOn, &dronePosition, &droneType, &droneDivision,
             &droneChannel, &dronePatternSlot,
             &dronePatternSave, &dronePatternGrid })
        drone.addAndMakeVisible (*c);
    auto configureDroneLabel = [this] (juce::Label& label, const juce::String& textToUse)
    {
        label.setText (textToUse, juce::dontSendNotification);
        label.setColour (juce::Label::textColourId, ndlr::ui::muted);
        label.setFont (juce::FontOptions { 13.0f, juce::Font::bold });
        label.setJustificationType (juce::Justification::centred);
        drone.addAndMakeVisible (label);
    };
    configureDroneLabel (dronePositionLabel, "POSITION");
    configureDroneLabel (droneTypeLabel, "TYPE");
    configureDroneLabel (droneSourceLabel, "SOURCE");
    configureDroneLabel (droneDivisionLabel, "DIV");
    configureDroneLabel (droneChannelLabel, "MIDI CH");
    for (auto* toggle : { &padOn, &padStrum, &padGroup, &padVoiceLeading })
        toggle->setClickingTogglesState (true);
    padStrumDivision.addItemList ({ "1nd","1n","1nt","2nd","2n","2nt","4nd","4n","4nt","8nd","8n","8nt","16nd","16n","16nt","32nd","32n","32nt","64nd","64n","128n" }, 1);
    for (auto channel=1; channel<=16; ++channel) padChannel.addItem (juce::String (channel), channel);
    padQuantize.addItemList ({ "Off", "1/4", "1/8" }, 1);
    for (const auto* name : ndlr::harmony::padVoicingNames)
        padVoicing.addItem (name, padVoicing.getNumItems() + 1);
    for (const auto* name : ndlr::harmony::padInversionNames)
        padInversionMode.addItem (name, padInversionMode.getNumItems() + 1);
    for (auto* menu : { &padRegister, &motif1Register, &motif2Register })
        menu->addItemList ({ "-2", "-1", "0", "+1", "+2" }, 1);
    for (auto* menu : { &padVoicing, &padInversionMode, &padRegister,
                        &padStrumDivision, &padChannel, &padQuantize })
    {
        menu->setColour (juce::ComboBox::textColourId, ndlr::ui::green);
        menu->setColour (juce::ComboBox::arrowColourId, ndlr::ui::green);
    }
    for (auto* c : std::array<juce::Component*, 11> {
             &padOn, &padVoicing, &padInversionMode, &padRegister, &padVelocity,
             &padStrum, &padStrumDivision, &padGroup, &padChannel, &padQuantize,
             &padVoiceLeading })
        pad.addAndMakeVisible (*c);
    padVoicingMiniView.setEmbeddedMode (true);
    padVoicingMiniView.setInterceptsMouseClicks (false, false);
    pad.addAndMakeVisible (padVoicingMiniView);
    padVoicingMiniView.toBack();
    auto padLabel = [this] (juce::Label& l, const juce::String& t) { l.setText(t,juce::dontSendNotification); l.setColour(juce::Label::textColourId,ndlr::ui::muted); l.setFont(juce::FontOptions{13.0f,juce::Font::bold}); l.setJustificationType(juce::Justification::centred); pad.addAndMakeVisible(l); };
    padLabel (padVoicingLabel, "VOICING");
    padLabel (padInversionLabel, "INVERSION");
    padLabel (padRegisterLabel, "REGISTER");
    padLabel (padVelocityLabel, "VELOCITY");
    padLabel (padChannelLabel, "MIDI CH");
    padLabel (padDivisionLabel, "DIV");
    padLabel (padQuantizeLabel, "QUANTIZE");
    juce::StringArray modShapes { "Sine","Triangle","Ramp","Saw","Square","Pulse","Random",
        "Up-Down","Third Jumps","Root Pivot","Rising Zigzag","High Drone","Cascade",
        "Odds-Evens","Alberti","Chord Staircase","Bass + Chord","Double Echo","Mirror",
        "Clave","Rhythmic","Pentatonic Feel","Alternating Pairs","Spiral","Linked Steps",
        "Fourth Jumps","Rotating" };
    for (auto slot = 21; slot <= 40; ++slot) modShapes.add ("User " + juce::String (slot));
    const juce::StringArray modDivs { "64 bars","32 bars","16 bars","8 bars","4 bars","2 bars","1 bar","1/2 bar","1/4 bar","1/8 bar","1/16 bar" };
    const juce::StringArray modSources { "Off","LFO 1","LFO 2","LFO 3","MIDI Vel","Pitch Bend","MIDI CC","Aftertouch" };
    const juce::StringArray modDests {
        "None",
        "Key", "Scales", "Degree", "Colors",
        "Pad On", "Pad Register", "Pad Inversion", "Pad Voicing", "Pad Strum", "Pad Velocity",
        "Bass On", "Bass Position", "Bass Type", "Bass Pattern Length", "Bass Velocity",
        "M1 On", "M1 Register", "M1 Pattern", "M1 Active Pattern Pitch", "M1 Length", "M1 Variation",
        "M1 Division", "M1 Velocity", "M1 Active Pattern Gate", "M1 Accent", "M1 Rhythm",
        "M2 On", "M2 Register", "M2 Pattern", "M2 Active Pattern Pitch", "M2 Length", "M2 Variation",
        "M2 Division", "M2 Velocity", "M2 Active Pattern Gate", "M2 Accent", "M2 Rhythm",
        "Perlin Zoom", "Perlin Roughness", "Perlin Seed", "Perlin Brightness",
        "Perlin Spacing", "Perlin Persistence", "Perlin Resolution", "Perlin X", "Perlin Y",
        "MIDI CC"
    };
    const juce::StringArray slotHeaders { "SLOT","SOURCE","DESTINATION","AMOUNT","RANGE %","" };
    for(auto i=0;i<6;++i)
    {
        auto& slotLabel = modSlotLabels[static_cast<size_t>(i)];
        slotLabel.setColour (juce::Label::textColourId, ndlr::ui::muted);
        slotLabel.setFont (juce::FontOptions { 13.0f, juce::Font::bold });
        slotLabel.setJustificationType (juce::Justification::centred);
        slotLabel.setText(slotHeaders[i],juce::dontSendNotification);
        modMatrix.addAndMakeVisible(slotLabel);
        layoutDebugOverlay.addTarget (slotLabel, "Matrix 2 / Header " + slotHeaders[i]);
    }
    modSlotLabels[5].setVisible (false);
    for (auto* label : { &modCcNumberLabel, &modCcChannelLabel })
    {
        label->setColour (juce::Label::textColourId, ndlr::ui::muted);
        label->setFont (juce::FontOptions { 13.0f, juce::Font::bold });
        label->setJustificationType (juce::Justification::centred);
        modMatrix.addChildComponent (*label);
    }
    modCcNumberLabel.setText ("MIDI CC", juce::dontSendNotification);
    modCcChannelLabel.setText ("MIDI CH", juce::dontSendNotification);
    layoutDebugOverlay.addTarget (modCcNumberLabel, "Matrix 3 / Header MIDI CC");
    layoutDebugOverlay.addTarget (modCcChannelLabel, "Matrix 3 / Header MIDI Channel");

    lfoTabs.setTabBarDepth (38);
    lfoTabs.setOutline (1);
    lfoTabs.setIndent (2);
    lfoTabs.setColour (juce::TabbedComponent::backgroundColourId, ndlr::ui::background);
    lfoTabs.setColour (juce::TabbedComponent::outlineColourId, ndlr::ui::panelEdge);
    const std::array<juce::Colour, 5> lfoTabAccents {
        ndlr::ui::green, ndlr::ui::green, ndlr::ui::green, ndlr::ui::green, ndlr::ui::green
    };
    lfoTabs.addTab ("LFO 1", ndlr::ui::panel, &lfoTabPages[0], false);
    lfoTabs.addTab ("LFO 2", ndlr::ui::panel, &lfoTabPages[1], false);
    lfoTabs.addTab ("LFO 3", ndlr::ui::panel, &lfoTabPages[2], false);
    lfoTabs.addTab ("Perlin Noise", ndlr::ui::panel, &perlinTabPage, false);
    lfoTabs.addTab ("Harmony Seq", ndlr::ui::panel, &harmonySeqTabPage, false);
    for (auto tabIndex = 0; tabIndex < 5; ++tabIndex)
        if (auto* tab = lfoTabs.getTabbedButtonBar().getTabButton (tabIndex))
        {
            const auto accent = lfoTabAccents[static_cast<size_t> (tabIndex)];
            tab->setColour (juce::TabbedButtonBar::tabTextColourId, accent);
            tab->setColour (juce::TabbedButtonBar::frontTextColourId, accent);
        }
    lfoTabs.setCurrentTabIndex (0, false);
    addAndMakeVisible (lfoTabs);
    layoutDebugOverlay.addTarget (lfoTabs, "LFO Tabs");
    const std::array<juce::String, 5> lfoTabNames { "LFO 1", "LFO 2", "LFO 3", "Perlin Noise", "Harmony Seq" };
    for (auto tabIndex = 0; tabIndex < 5; ++tabIndex)
        if (auto* tab = lfoTabs.getTabbedButtonBar().getTabButton (tabIndex))
            layoutDebugOverlay.addTarget (*tab,
                                          "LFO Tabs / Tab " + lfoTabNames[static_cast<size_t> (tabIndex)]);

    const std::array<juce::String, 10> lfoControlLabelText {
        "SHAPE", "RATE Hz / DIV", "MODE", "PROBABILITY %", "PULSE WIDTH %",
        "MOD SOURCE", "AMPLITUDE %", "MIDI CC", "MIDI CH", "MOD PHASE %"
    };
    for (auto lfoIndex = 0; lfoIndex < 3; ++lfoIndex)
        for (auto labelIndex = 0; labelIndex < 10; ++labelIndex)
        {
            auto& label = modLfoTabLabels[static_cast<size_t> (lfoIndex)][static_cast<size_t> (labelIndex)];
            label.setText (lfoControlLabelText[static_cast<size_t> (labelIndex)], juce::dontSendNotification);
            label.setColour (juce::Label::textColourId,
                             lfoTabAccents[static_cast<size_t> (lfoIndex)].withAlpha (0.78f));
            label.setFont (juce::FontOptions { 12.0f, juce::Font::bold });
            label.setJustificationType (juce::Justification::centredLeft);
            lfoTabPages[static_cast<size_t> (lfoIndex)].addAndMakeVisible (label);
            const auto targetPrefix = "LFO Tabs / LFO " + juce::String (lfoIndex + 1) + " / ";
            layoutDebugOverlay.addTarget (
                label, targetPrefix
                           + lfoControlLabelText[static_cast<size_t> (labelIndex)] + " Label",
                labelIndex == 2 ? targetPrefix + "SYNC Label" : juce::String {});
        }

    for(auto i=0;i<3;++i)
    {
        const auto n = static_cast<size_t> (i);
        modLfoShape[static_cast<size_t>(i)].addItemList(modShapes,1); modLfoDivision[static_cast<size_t>(i)].addItemList(modDivs,1);
        modLfoMode[n].addItemList ({ "FREE", "RETRIGGER", "SYNC" }, 1);
        modLfoAmplitudeSource[n].addItemList (modSources, 1);
        modLfoAmplitudeSource[n].setItemEnabled (i + 2, false);
        for (auto cc = 0; cc <= 127; ++cc)
            modLfoAmplitudeCcNumber[n].addItem (juce::String (cc), cc + 1);
        for (auto channel = 1; channel <= 16; ++channel)
            modLfoAmplitudeCcChannel[n].addItem (juce::String (channel), channel);
        modLfoSync[n].setClickingTogglesState (true);
        modLfoRetrigger[n].setClickingTogglesState (true);
        modLfoDivision[static_cast<size_t>(i)].setVisible (false);
        for (auto* slider : { &modLfoRate[n], &modLfoProbability[n], &modLfoPulseWidth[n],
                              &modLfoLength[n], &modLfoPhase[n], &modLfoAmplitude[n] })
        {
            configureSingleSlider (*slider);
            slider->onValueChange = [this, i] { updateLfoLabels (i); };
        }
        modLfoPulseWidth[static_cast<size_t>(i)].setEnabled (false);
        for(auto* c:std::array<juce::Component*,12>{&modLfoShape[n],&modLfoDivision[n],&modLfoMode[n],&modLfoRate[n],&modLfoProbability[n],&modLfoPulseWidth[n],&modLfoLength[n],&modLfoPhase[n],&modLfoAmplitudeSource[n],&modLfoAmplitude[n],&modLfoAmplitudeCcNumber[n],&modLfoAmplitudeCcChannel[n]}) lfoTabPages[n].addAndMakeVisible(*c);
        modLfoDivision[static_cast<size_t>(i)].setVisible (false);
        modLfoLength[n].setVisible (false);
        modLfoAmplitudeCcNumber[n].setVisible (false);
        modLfoAmplitudeCcChannel[n].setVisible (false);
        modLfoTabLabels[n][7].setVisible (false);
        modLfoTabLabels[n][8].setVisible (false);
        // MODE occupe la place de l'ancien libellé RATE Hz / DIV.
        modLfoTabLabels[n][1].setVisible (false);
        lfoTabPages[n].addAndMakeVisible (modLfoScopes[n]);
        const auto layoutPrefix = "LFO Tabs / LFO " + juce::String (i + 1) + " / ";
        layoutDebugOverlay.addTarget (modLfoScopes[n], layoutPrefix + "Scope");
        layoutDebugOverlay.addTarget (modLfoShape[n], layoutPrefix + "Shape");
        layoutDebugOverlay.addTarget (modLfoRate[n], layoutPrefix + "Rate");
        layoutDebugOverlay.addTarget (modLfoDivision[n], layoutPrefix + "Division");
        layoutDebugOverlay.addTarget (modLfoMode[n], layoutPrefix + "Mode", layoutPrefix + "Sync");
        layoutDebugOverlay.addTarget (modLfoProbability[n], layoutPrefix + "Probability");
        layoutDebugOverlay.addTarget (modLfoPulseWidth[n], layoutPrefix + "Pulse Width");
        layoutDebugOverlay.addTarget (modLfoLength[n], layoutPrefix + "Length");
        layoutDebugOverlay.addTarget (modLfoPhase[n], layoutPrefix + "Phase");
        layoutDebugOverlay.addTarget (modLfoAmplitudeSource[n], layoutPrefix + "Amplitude Source");
        layoutDebugOverlay.addTarget (modLfoAmplitude[n], layoutPrefix + "Amplitude");
        layoutDebugOverlay.addTarget (modLfoAmplitudeCcNumber[n], layoutPrefix + "Amplitude CC Number");
        layoutDebugOverlay.addTarget (modLfoAmplitudeCcChannel[n], layoutPrefix + "Amplitude CC Channel");
    }
    for(auto i=0;i<8;++i)
    {
        modSlotOn[static_cast<size_t>(i)].setButtonText(juce::String(i+1)); modSlotOn[static_cast<size_t>(i)].setClickingTogglesState(true);
        modSlotSource[static_cast<size_t>(i)].addItemList(modSources,1); modSlotDestination[static_cast<size_t>(i)].addItemList(modDests,1);
        for (auto cc = 0; cc <= 127; ++cc) modSlotCcNumber[static_cast<size_t> (i)].addItem (juce::String (cc), cc + 1);
        for (auto channel = 1; channel <= 16; ++channel) modSlotCcChannel[static_cast<size_t> (i)].addItem (juce::String (channel), channel);
        modSlotCcNumber[static_cast<size_t> (i)].setName ("Mod MIDI CC Number");
        modSlotCcChannel[static_cast<size_t> (i)].setName ("Mod MIDI CC Channel");
        modSlotAmount[static_cast<size_t>(i)].setSliderStyle(juce::Slider::IncDecButtons);
        modSlotAmount[static_cast<size_t>(i)].setTextBoxStyle(juce::Slider::TextBoxLeft,false,36,20);
        auto& range = modSlotRange[static_cast<size_t> (i)];
        range.setSliderStyle (juce::Slider::TwoValueHorizontal);
        range.setRange (0.0, 100.0, 1.0);
        range.setMinAndMaxValues (0.0, 100.0, juce::dontSendNotification);
        range.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        range.setColour (juce::Slider::backgroundColourId, ndlr::ui::panelEdge);
        range.setColour (juce::Slider::trackColourId, ndlr::ui::green.withAlpha (0.75f));
        range.onDragStart = [this, i]
        {
            const auto prefix = "mod.slot" + juce::String (i + 1) + ".";
            owner.getParameters().getParameter (prefix + "low")->beginChangeGesture();
            owner.getParameters().getParameter (prefix + "high")->beginChangeGesture();
        };
        range.onValueChange = [this, i]
        {
            const auto prefix = "mod.slot" + juce::String (i + 1) + ".";
            auto* lowParameter = owner.getParameters().getParameter (prefix + "low");
            auto* highParameter = owner.getParameters().getParameter (prefix + "high");
            const auto& slider = modSlotRange[static_cast<size_t> (i)];
            lowParameter->setValueNotifyingHost (lowParameter->convertTo0to1 (
                static_cast<float> (slider.getMinValue())));
            highParameter->setValueNotifyingHost (highParameter->convertTo0to1 (
                static_cast<float> (slider.getMaxValue())));
        };
        range.onDragEnd = [this, i]
        {
            const auto prefix = "mod.slot" + juce::String (i + 1) + ".";
            owner.getParameters().getParameter (prefix + "low")->endChangeGesture();
            owner.getParameters().getParameter (prefix + "high")->endChangeGesture();
        };
        for(auto* c:std::array<juce::Component*,5>{&modSlotOn[static_cast<size_t>(i)],&modSlotSource[static_cast<size_t>(i)],&modSlotDestination[static_cast<size_t>(i)],&modSlotAmount[static_cast<size_t>(i)],&range}) modMatrix.addAndMakeVisible(*c);
        modMatrix.addChildComponent (modSlotCcNumber[static_cast<size_t> (i)]);
        modMatrix.addChildComponent (modSlotCcChannel[static_cast<size_t> (i)]);
        layoutDebugOverlay.addTarget(modSlotOn[static_cast<size_t>(i)],"Matrix 2 / Slot "+juce::String(i+1)+" On"); layoutDebugOverlay.addTarget(modSlotSource[static_cast<size_t>(i)],"Matrix 2 / Slot "+juce::String(i+1)+" Source"); layoutDebugOverlay.addTarget(modSlotDestination[static_cast<size_t>(i)],"Matrix 2 / Slot "+juce::String(i+1)+" Destination"); layoutDebugOverlay.addTarget(modSlotAmount[static_cast<size_t>(i)],"Matrix 2 / Slot "+juce::String(i+1)+" Amount"); layoutDebugOverlay.addTarget(range,"Matrix 3 / Slot "+juce::String(i+1)+" Range");
        layoutDebugOverlay.addTarget (modSlotCcNumber[static_cast<size_t> (i)], "Matrix 2 / Slot " + juce::String (i + 1) + " CC Number");
        layoutDebugOverlay.addTarget (modSlotCcChannel[static_cast<size_t> (i)], "Matrix 2 / Slot " + juce::String (i + 1) + " CC Channel");
    }

    const std::array<std::pair<double, double>, 7> perlinRanges {{
        { 1.0, 100.0 }, { 0.0, 100.0 }, { 1.0, 100.0 }, { 1.0, 100.0 },
        { 0.0, 999.0 }, { 10.0, 80.0 }, { 0.0, 100.0 }
    }};
    for (auto* toggle : { &perlinOn, &perlinM1, &perlinM2 })
    {
        toggle->setClickingTogglesState (true);
        perlinTabPage.addAndMakeVisible (*toggle);
    }
    perlinTabPage.addAndMakeVisible (perlinDisplay);
    perlinTabPage.addAndMakeVisible (perlinProfiles);
    for (auto i = 0; i < 7; ++i)
    {
        auto& slider = perlinControls[static_cast<size_t> (i)];
        auto& label = perlinLabels[static_cast<size_t> (i)];
        configureSingleSlider (slider);
        slider.setRange (perlinRanges[static_cast<size_t> (i)].first,
                         perlinRanges[static_cast<size_t> (i)].second, 1.0);
        slider.onValueChange = [this, i] { updatePerlinLabel (i); };
        updatePerlinLabel (i);
        label.setColour (juce::Label::textColourId, ndlr::ui::muted);
        label.setFont (juce::FontOptions { 11.0f, juce::Font::bold });
        label.setJustificationType (juce::Justification::centred);
        perlinTabPage.addAndMakeVisible (slider);
        perlinTabPage.addAndMakeVisible (label);
        layoutDebugOverlay.addTarget (slider, "LFO Tabs / Perlin / " + perlinLabelText[static_cast<size_t> (i)]);
        layoutDebugOverlay.addTarget (label, "LFO Tabs / Perlin / "
                                               + perlinLabelText[static_cast<size_t> (i)] + " Label");
    }
    layoutDebugOverlay.addTarget (perlinDisplay, "LFO Tabs / Perlin / Display");
    layoutDebugOverlay.addTarget (perlinProfiles, "LFO Tabs / Perlin / Profiles");
    layoutDebugOverlay.addTarget (perlinOn, "LFO Tabs / Perlin / On");
    layoutDebugOverlay.addTarget (perlinM1, "LFO Tabs / Perlin / M1");
    layoutDebugOverlay.addTarget (perlinM2, "LFO Tabs / Perlin / M2");
    {
        // Onglet Harmony Seq.
        const std::array<juce::String, 4> labelText { "DIV (BARS)", "STEPS", "PULSES", "ROT" };
        const std::array<std::pair<double, double>, 4> ranges {{
            { 1.0, 32.0 }, { 1.0, 16.0 }, { 1.0, 16.0 }, { 0.0, 15.0 }
        }};
        harmonySeqTabPage.addAndMakeVisible (harmonySeqView);
        layoutDebugOverlay.addTarget (harmonySeqView, "LFO Tabs / Harmony Seq / Display");
        for (auto* toggle : { &harmonySeqOn, &harmonySeqHold })
        {
            toggle->setClickingTogglesState (true);
            harmonySeqTabPage.addAndMakeVisible (*toggle);
        }
        layoutDebugOverlay.addTarget (harmonySeqOn, "LFO Tabs / Harmony Seq / On");
        layoutDebugOverlay.addTarget (harmonySeqHold, "LFO Tabs / Harmony Seq / Hold");
        for (size_t i = 0; i < harmonySeqControls.size(); ++i)
        {
            auto& slider = harmonySeqControls[i];
            slider.setSliderStyle (juce::Slider::IncDecButtons);
            slider.setRange (ranges[i].first, ranges[i].second, 1.0);
            slider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 34, 18);
            harmonySeqTabPage.addAndMakeVisible (slider);
            layoutDebugOverlay.addTarget (slider, "LFO Tabs / Harmony Seq / "
                                                    + (i == 0 ? juce::String ("DIV") : labelText[i]));
            auto& label = harmonySeqLabels[i];
            label.setText (labelText[i], juce::dontSendNotification);
            label.setColour (juce::Label::textColourId, ndlr::ui::muted);
            label.setFont (juce::FontOptions { 9.0f, juce::Font::bold });
            label.setJustificationType (juce::Justification::centredLeft);
            harmonySeqTabPage.addAndMakeVisible (label);
            layoutDebugOverlay.addTarget (label, "LFO Tabs / Harmony Seq / " + labelText[i] + " Label");
        }
        // Chords Sequencer : grille des pas et presse-papiers.
        harmonySeqTabPage.addChildComponent (harmonyStepGrid);
        layoutDebugOverlay.addTarget (harmonyStepGrid, "LFO Tabs / Harmony Seq / Step Grid");
        harmonyStepGrid.onStepClicked = [this] (int step)
        { selectHarmonyStep (step == selectedHarmonyStep ? -1 : step); };
        harmonyStepCopy.onClick = [this] { copyHarmonySteps(); };
        harmonyStepPaste.onClick = [this] { pasteHarmonySteps(); };
        harmonyStepClear.onClick = [this] { showClearHarmonyStepsMenu(); };
        for (auto* button : { &harmonyStepCopy, &harmonyStepPaste, &harmonyStepClear })
        {
            harmonySeqTabPage.addChildComponent (*button);
            colourActionButton (*button, ndlr::ui::green);
            layoutDebugOverlay.addTarget (*button, "LFO Tabs / Harmony Seq / Step " + button->getButtonText());
        }
    }
    {
        // Harmonic Engine 2 : choix de l'algorithme, évaluation et réglages.
        harmonySeqAlgorithm.addItemList ({ "Chords Sequencer", "Harmonic Engine 2" }, 1);
        harmonySeqTabPage.addAndMakeVisible (harmonySeqAlgorithm);
        layoutDebugOverlay.addTarget (harmonySeqAlgorithm, "LFO Tabs / Harmony Seq / Algorithm");

        harmonicLike.onClick = [this] { owner.rateHarmonicTransition (true); };
        harmonicDislike.onClick = [this] { owner.rateHarmonicTransition (false); };
        harmonicMemory.onClick = [this] { showHarmonicMemoryMenu(); };
        harmonySeqView.onChordClicked = [this] (int index, bool shift)
        {
            // Maj+clic copie l'accord, ou le retire de la copie ; un clic simple
            // efface tout. Sans sélection, il garde ce qui a été copié ailleurs.
            const auto hadSelection = harmonicSelection.size() > 0;
            if (shift) harmonicSelection.toggle (index);
            else       harmonicSelection.clear();
            if (hadSelection || harmonicSelection.size() > 0)
                harmonyClipboard = harmonicSelection.codes();
        };
        for (auto* button : { &harmonicLike, &harmonicDislike, &harmonicMemory })
        {
            harmonySeqTabPage.addChildComponent (*button);
            colourActionButton (*button, ndlr::ui::green);
            layoutDebugOverlay.addTarget (*button, "LFO Tabs / Harmony Seq / HE2 " + button->getButtonText());
        }

        const std::array<const char*, harmonicControlCount> names {
            "TENSION", "CHROMA", "COMPLEX", "PREDICT", "VOICE LD", "ADAPT",
            "DIVERSITY", "PHRASE", "INFLUENCE", "LEARN", "FORGET", "SEED", "LOOP" };
        for (auto i = 0; i < harmonicControlCount; ++i)
        {
            const auto n = static_cast<size_t> (i);
            auto& slider = harmonicControls[n];
            slider.setSliderStyle (juce::Slider::IncDecButtons);
            slider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 34, 18);
            harmonySeqTabPage.addChildComponent (slider);
            layoutDebugOverlay.addTarget (slider, "LFO Tabs / Harmony Seq / HE2 " + juce::String (names[n]));
            auto& label = harmonicLabels[n];
            label.setText (names[n], juce::dontSendNotification);
            label.setColour (juce::Label::textColourId, ndlr::ui::muted);
            label.setFont (juce::FontOptions { 9.0f, juce::Font::bold });
            label.setJustificationType (juce::Justification::centredLeft);
            harmonySeqTabPage.addChildComponent (label);
            layoutDebugOverlay.addTarget (label, "LFO Tabs / Harmony Seq / HE2 "
                                                     + juce::String (names[n]) + " Label");
        }
    }
    perlinDisplay.onPositionChanged = [this] (int newX, int newY)
    {
        auto setParameter = [this] (const juce::String& id, float value)
        {
            if (auto* parameter = owner.getParameters().getParameter (id))
                parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
        };
        setParameter ("perlin.x", static_cast<float> (newX));
        setParameter ("perlin.y", static_cast<float> (newY));
    };

    motif1Variation.addItemList ({ "Forward", "Reverse", "Ping-pong", "Ping-pong hold", "Odds / evens", "Random" }, 1);
    motif1Length.setSliderStyle (juce::Slider::IncDecButtons);
    motif1Length.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 42, 22);
    for (auto channel = 1; channel <= 16; ++channel)
        motif1Channel.addItem (juce::String (channel), channel);
    patternSelector.addItemList (factoryPatternNames(), 1);
    for (auto slot = 21; slot <= 40; ++slot)
        patternSelector.addItem ("User " + juce::String (slot), slot);
    for (auto* menu : { &motif1Variation, &motif1Channel, &motif1Register })
    {
        menu->setColour (juce::ComboBox::textColourId, ndlr::ui::cyan);
        menu->setColour (juce::ComboBox::arrowColourId, ndlr::ui::cyan);
    }
    motif1Humanize.setSliderStyle (juce::Slider::IncDecButtons);
    motif1Humanize.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 36, 22);
    const auto configureHumanizeDisplay = [] (juce::Slider& slider)
    {
        slider.textFromValueFunction = [] (double value)
        {
            return juce::String (juce::roundToInt (value) * 10) + " %";
        };
        slider.valueFromTextFunction = [] (const juce::String& textToParse)
        {
            return juce::jlimit (0.0, 10.0, textToParse.getDoubleValue() / 10.0);
        };
    };
    configureHumanizeDisplay (motif1Humanize);
    const juce::StringArray accentNames {
        "Rhythm", "Humanized", "Motif fixed",
        "H-L (2)", "H-L-L-L (4)", "H-L-H-L-L-L (6)",
        "H-L-L (3)", "H-H-L-L (4)", "H-L-L-H-L-L (6)",
        "H-L-H-L-H-L-L-L (8)"
    };
    motif1Accent.addItemList (accentNames, 1);
    motif1Accent.setColour (juce::ComboBox::textColourId, ndlr::ui::cyan);
    motif1Accent.setColour (juce::ComboBox::arrowColourId, ndlr::ui::cyan);
    motif1RhythmLength.setSliderStyle (juce::Slider::IncDecButtons);
    motif1RhythmLength.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 42, 22);
    motif1EuclideanPulses.setSliderStyle (juce::Slider::IncDecButtons);
    motif1EuclideanPulses.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 42, 22);
    motif1Rotation.setSliderStyle (juce::Slider::IncDecButtons);
    motif1Rotation.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 42, 22);
    rhythmEditor.addAndMakeVisible (motif1RhythmLength);
    const std::array<juce::String, 2> rhythmModeNames { "NORMAL", "EUCLIDEAN" };
    for (auto index = 0; index < 2; ++index)
    {
        auto& button = rhythmModeButtons[static_cast<size_t> (index)];
        button.setButtonText (rhythmModeNames[static_cast<size_t> (index)]);
        button.setName ("Rhythm Mode " + rhythmModeNames[static_cast<size_t> (index)]);
        button.setClickingTogglesState (true);
        button.setRadioGroupId (1301, juce::dontSendNotification);
        colourSelectableButton (button, ndlr::ui::cyan);
        rhythmEditor.addAndMakeVisible (button);
    }
    rhythmModeButtons[0].setConnectedEdges (juce::Button::ConnectedOnRight);
    rhythmModeButtons[1].setConnectedEdges (juce::Button::ConnectedOnLeft);
    rhythmEditor.addAndMakeVisible (motif1EuclideanPulses);
    rhythmEditor.addAndMakeVisible (motif1Rotation);
    for (auto slot = 1; slot <= 40; ++slot)
        rhythmUserSlot.addItem ("[----] User " + juce::String (slot), slot);
    rhythmUserSlot.setSelectedId (1, juce::dontSendNotification);
    rhythmEditor.addAndMakeVisible (rhythmUserSlot);
    rhythmEditor.addAndMakeVisible (rhythmSave);
    rhythmSave.setEnabled (true); // Les 40 emplacements de rythme sont des emplacements utilisateur.
    for (auto* button : { &patternSave, &rhythmSave })
        colourActionButton (*button, ndlr::ui::cyan);
    auto configureRhythmLabel = [this] (juce::Label& label, const juce::String& text)
    {
        label.setText (text, juce::dontSendNotification);
        label.setColour (juce::Label::textColourId, ndlr::ui::muted);
        label.setFont (juce::FontOptions { 13.0f, juce::Font::bold });
        label.setJustificationType (juce::Justification::centredLeft);
        rhythmEditor.addAndMakeVisible (label);
    };
    configureRhythmLabel (rhythmModeLabel, "MODE");
    configureRhythmLabel (rhythmLengthLabel, "LENGTH");
    configureRhythmLabel (rhythmBeatsLabel, "BEATS");
    configureRhythmLabel (rhythmRotateLabel, "ROTATE");
    motif1On.setClickingTogglesState (true);

    motif1.addAndMakeVisible (motif1On);
    motif1.addAndMakeVisible (motif1Variation);
    motif1.addAndMakeVisible (motif1Velocity);
    motif1.addAndMakeVisible (motif1Channel);
    motif1.addAndMakeVisible (motif1Register);
    motif1.addAndMakeVisible (motif1Humanize);
    motif1.addAndMakeVisible (motif1Accent);

    auto configureLabel = [this] (juce::Label& label, const juce::String& textToUse)
    {
        label.setText (textToUse, juce::dontSendNotification);
        label.setColour (juce::Label::textColourId, ndlr::ui::muted);
        label.setFont (juce::FontOptions { 13.0f, juce::Font::bold });
        label.setJustificationType (juce::Justification::centred);
        motif1.addAndMakeVisible (label);
    };
    configureLabel (variationLabel, "VARIATION");
    configureLabel (velocityLabel, "VELOCITY");
    configureLabel (channelLabel, "MIDI CH");
    configureLabel (humanizeLabel, "HUMANIZE");
    configureLabel (accentLabel, "ACCENT");
    configureLabel (patternTypeLabel, "SOURCE");
    configureLabel (positionLabel, "REGISTER");

    // Motif 2 reprend les mêmes commandes que Motif 1, avec un état APVTS
    // et un canal MIDI totalement indépendants.
    motif2Variation.addItemList ({ "Forward", "Reverse", "Ping-pong", "Ping-pong hold", "Odds / evens", "Random" }, 1);
    for (auto channel = 1; channel <= 16; ++channel)
        motif2Channel.addItem (juce::String (channel), channel);
    for (auto* menu : { &motif2Variation, &motif2Channel, &motif2Register })
    {
        menu->setColour (juce::ComboBox::textColourId, ndlr::ui::orange);
        menu->setColour (juce::ComboBox::arrowColourId, ndlr::ui::orange);
    }
    motif2On.setClickingTogglesState (true);
    motif2Accent.addItemList (accentNames, 1);
    motif2Accent.setColour (juce::ComboBox::textColourId, ndlr::ui::orange);
    motif2Accent.setColour (juce::ComboBox::arrowColourId, ndlr::ui::orange);
    motif2Humanize.setSliderStyle (juce::Slider::IncDecButtons);
    motif2Humanize.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 42, 22);
    configureHumanizeDisplay (motif2Humanize);
    for (auto* component : std::array<juce::Component*, 7> {
             &motif2On, &motif2Variation, &motif2Register,
             &motif2Velocity, &motif2Channel,
             &motif2Humanize, &motif2Accent })
        motif2.addAndMakeVisible (*component);
    auto configureMotif2Label = [this] (juce::Label& label, const juce::String& textToUse)
    {
        label.setText (textToUse, juce::dontSendNotification);
        label.setColour (juce::Label::textColourId, ndlr::ui::muted);
        label.setFont (juce::FontOptions { 13.0f, juce::Font::bold });
        label.setJustificationType (juce::Justification::centred);
        motif2.addAndMakeVisible (label);
    };
    configureMotif2Label (motif2VariationLabel, "VARIATION");
    configureMotif2Label (motif2VelocityLabel, "VELOCITY");
    configureMotif2Label (motif2ChannelLabel, "MIDI CH");
    configureMotif2Label (motif2HumanizeLabel, "HUMANIZE");
    configureMotif2Label (motif2AccentLabel, "ACCENT");
    configureMotif2Label (motif2PatternTypeLabel, "SOURCE");
    configureMotif2Label (motif2PositionLabel, "REGISTER");
    for (auto* slider : { &motif1Velocity, &motif2Velocity, &padVelocity })
    {
        configureSingleSlider (*slider);
        slider->onValueChange = [this] { updateVelocityLabels(); };
    }
    // Aligné à gauche, le nom reste fixe quand la valeur change de longueur.
    for (auto* label : { &velocityLabel, &motif2VelocityLabel, &padVelocityLabel })
        label->setJustificationType (juce::Justification::centredLeft);

    auto configureSourceButtons = [] (ndlr::ui::SectionPanel& panel,
                                      std::array<juce::TextButton, 3>& buttons,
                                      juce::Colour accent, int radioGroup,
                                      const juce::String& namePrefix)
    {
        static const std::array<juce::String, 3> names { "CHORD", "SCALE", "CHROMATIC" };
        for (auto index = 0; index < 3; ++index)
        {
            auto& button = buttons[static_cast<size_t> (index)];
            button.setButtonText (names[static_cast<size_t> (index)]);
            button.setName ("Motif Source " + namePrefix + " " + names[static_cast<size_t> (index)]);
            button.setClickingTogglesState (true);
            button.setRadioGroupId (radioGroup, juce::dontSendNotification);
            colourSelectableButton (button, accent);
            panel.addAndMakeVisible (button);
        }
        buttons[0].setConnectedEdges (juce::Button::ConnectedOnRight);
        buttons[1].setConnectedEdges (juce::Button::ConnectedOnLeft
                                      | juce::Button::ConnectedOnRight);
        buttons[2].setConnectedEdges (juce::Button::ConnectedOnLeft);
    };
    configureSourceButtons (motif1, motif1PatternTypeButtons, ndlr::ui::cyan, 1101, "M1");
    configureSourceButtons (motif2, motif2PatternTypeButtons, ndlr::ui::orange, 1102, "M2");

    auto configurePatternLength = [this] (juce::Label& label, juce::Slider& slider,
                                          const juce::String& text, juce::Colour accent)
    {
        label.setText (text, juce::dontSendNotification);
        label.setColour (juce::Label::textColourId, accent);
        label.setFont (juce::FontOptions { 12.0f, juce::Font::bold });
        label.setJustificationType (juce::Justification::centredRight);
        slider.setColour (juce::Slider::thumbColourId, accent);
        patternEditorPanel.addAndMakeVisible (label);
        patternEditorPanel.addAndMakeVisible (slider);
    };
    configurePatternLength (lengthLabel, motif1Length, "LENGTH", ndlr::ui::cyan);

    // Écrit une valeur réelle (non normalisée) dans un paramètre APVTS.
    // Les gestes begin/end permettent au DAW d'enregistrer correctement l'automation.
    auto& parameters = owner.getParameters();
    layoutDebugOverlay.onResetRequested = [this] { confirmLayoutReset(); };
    layoutDebugOverlay.onLayoutChanged = [this]
    {
        auto& state = owner.getParameters().state;
        layoutDebugOverlay.saveLayout (state);
        exportLayoutForNextBuild (state);
    };
    auto setParameter = [&parameters] (const juce::String& parameterID, float value)
    {
        if (auto* parameter = parameters.getParameter (parameterID))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
            parameter->endChangeGesture();
        }
    };
    for (auto i = 0; i < 3; ++i)
    {
        const auto n = static_cast<size_t> (i);
        modLfoMode[n].onChange = [this, i, setParameter]
        {
            const auto mode = juce::jlimit (0, 2,
                modLfoMode[static_cast<size_t> (i)].getSelectedItemIndex());
            const auto prefix = "mod.lfo" + juce::String (i + 1) + ".";
            setParameter (prefix + "sync", mode == 2 ? 1.0f : 0.0f);
            setParameter (prefix + "retrigger", mode == 1 ? 1.0f : 0.0f);
        };
    }
    // Pas d'attachement APVTS ici : il déclencherait aussi onChange au chargement
    // d'un projet, alors que seul un choix de l'utilisateur doit recharger les
    // notes d'usine. Le timer recopie le paramètre dans le menu sans notification.
    patternSelector.onChange = [this, setParameter]
    {
        const auto selectedPattern = patternSelector.getSelectedItemIndex();
        if (selectedPattern < 0)
            return;

        const juce::String motifPrefix = selectedMotif == 0 ? "motif1." : "motif2.";
        // Choisir un pattern abandonne les modifications en attente : il revient
        // donc toujours à ses notes d'usine ou à sa version enregistrée.
        setParameter (motifPrefix + "customPattern", 0.0f);
        setParameter (motifPrefix + "pattern", static_cast<float> (selectedPattern));
        setParameter (selectedMotif == 0 ? "perlin.m1" : "perlin.m2", 0.0f);
        timerCallback (mainUiTimerId);
    };
    for (auto index = 0; index < 4; ++index)
        droneSourceButtons[static_cast<size_t> (index)].onClick = [setParameter, index]
        {
            setParameter ("drone.source", static_cast<float> (index));
        };
    dronePatternGrid.onStateChanged = [setParameter] (int step, int state)
    {
        setParameter ("drone.patternState" + juce::String (step + 1),
                      static_cast<float> (state));
    };
    dronePatternGrid.onVelocityChanged = [setParameter] (int step, int velocity)
    {
        setParameter ("drone.patternVelocity" + juce::String (step + 1),
                      static_cast<float> (velocity));
    };
    dronePatternGrid.onGateChanged = [setParameter] (int step, int gate)
    {
        setParameter ("drone.patternGate" + juce::String (step + 1),
                      static_cast<float> (gate));
    };
    dronePatternGrid.onExtensionChanged = [setParameter] (int step, int extension)
    {
        setParameter ("drone.patternExtension" + juce::String (step + 1),
                      static_cast<float> (extension));
    };
    dronePatternGrid.onModifierChanged = [setParameter] (int step, int modifier)
    {
        setParameter ("drone.patternModifier" + juce::String (step + 1),
                      static_cast<float> (modifier));
    };
    dronePatternGrid.onLengthChanged = [setParameter] (int length)
    {
        setParameter ("drone.patternLength", static_cast<float> (length));
    };
    const auto saveDroneToSlot = [this, &parameters, setParameter] (int slot)
    {
        auto memories = parameters.state.getOrCreateChildWithName (
            "DronePatternMemories", nullptr);
        auto memory = memories.getOrCreateChildWithName (
            "User" + juce::String (slot), nullptr);
        memory.setProperty ("used", true, nullptr);
        for (const auto& name : { "source", "division", "patternLength" })
            memory.setProperty (name, parameters.getRawParameterValue (
                "drone." + juce::String (name))->load(), nullptr);
        for (auto step = 0; step < 16; ++step)
        {
            const auto number = juce::String (step + 1);
            memory.setProperty ("state" + number, parameters.getRawParameterValue (
                "drone.patternState" + number)->load(), nullptr);
            memory.setProperty ("velocity" + number, parameters.getRawParameterValue (
                "drone.patternVelocity" + number)->load(), nullptr);
            memory.setProperty ("gate" + number, parameters.getRawParameterValue (
                "drone.patternGate" + number)->load(), nullptr);
            memory.setProperty ("extension" + number, parameters.getRawParameterValue (
                "drone.patternExtension" + number)->load(), nullptr);
            memory.setProperty ("modifier" + number, parameters.getRawParameterValue (
                "drone.patternModifier" + number)->load(), nullptr);
        }
        setParameter ("drone.patternSlot", static_cast<float> (slot));
        displayedDronePatternSlotsValid = false;
    };
    dronePatternSave.onClick = [this, saveDroneToSlot]
    {
        showSaveMenu (dronePatternSave, dronePatternSlot, 1, 20, saveDroneToSlot);
    };
    // Choisir un emplacement le charge aussitôt, même s'il est déjà sélectionné ;
    // un emplacement vide remet la grille à ses valeurs initiales. Pas d'attachement APVTS ici : seul un
    // choix de l'utilisateur doit agir (le timer recopie le paramètre dans le
    // menu sans notification).
    dronePatternSlot.onChange = [this, &parameters, setParameter]
    {
        const auto slot = dronePatternSlot.getSelectedId();
        if (slot < 1 || slot > 20)
            return;
        displayedDronePatternSlot = -1;
        setParameter ("drone.patternSlot", static_cast<float> (slot));
        for (const auto& [id, value] : droneSlotValues (parameters.state, slot))
            setParameter (id, value);
        timerCallback (mainUiTimerId);
    };
    harmonyWheel.onKeyChanged = [this, setParameter] (int key)
    {
        if (selectedHarmonyStep >= 0)
            writeSelectedHarmonyTonality (key, -1);
        else
            setParameter ("harmony.root", static_cast<float> (key));
    };
    harmonyWheel.onDegreeChanged = [this, setParameter] (int degree)
    {
        writeSelectedHarmonyStep (degree);
        owner.setEditedHarmonyStep (selectedHarmonyStep);
        setParameter ("harmony.degree", static_cast<float> (degree + 1));
        owner.setEditedHarmonyStep (-1);
    };
    auto connectSourceButtons = [setParameter] (std::array<juce::TextButton, 3>& buttons,
                                                juce::String parameterID)
    {
        for (auto index = 0; index < 3; ++index)
            buttons[static_cast<size_t> (index)].onClick = [setParameter, parameterID, index]
            {
                setParameter (parameterID, static_cast<float> (index));
            };
    };
    connectSourceButtons (motif1PatternTypeButtons, "motif1.patternType");
    connectSourceButtons (motif2PatternTypeButtons, "motif2.patternType");
    auto setRhythmMode = [this, &parameters, setParameter] (int newMode)
    {
        const auto motif = static_cast<size_t> (selectedMotif);
        if (previousRhythmMode[motif] == 1 && newMode == 0)
        {
            const juce::String prefix = selectedMotif == 0 ? "motif1." : "motif2.";
            const auto length = juce::jlimit (4, 32, juce::roundToInt (
                parameters.getRawParameterValue (prefix + "rhythmLength")->load()));
            const auto pulses = juce::jlimit (1, length, juce::roundToInt (
                parameters.getRawParameterValue (prefix + "euclideanPulses")->load()));
            const auto signedRotation = juce::jlimit (-(length - 1), length - 1, juce::roundToInt (
                parameters.getRawParameterValue (prefix + "rotation")->load()));
            const auto rotation = (((-signedRotation) % length) + length) % length;
            const auto euclidean = ndlr::rhythm::euclidean (length, pulses, rotation);

            // Le mode Normal applique encore la rotation à la lecture. On
            // écrit donc chaque pas dans sa position source afin que le motif
            // visible reste identique au moment du basculement.
            for (auto step = 0; step < length; ++step)
            {
                const auto sourceStep = (step + rotation) % length;
                setParameter (prefix + "rhythmState" + juce::String (sourceStep + 1),
                              static_cast<float> (euclidean[static_cast<size_t> (step)]));
            }
        }
        const juce::String prefix = selectedMotif == 0 ? "motif1." : "motif2.";
        setParameter (prefix + "rhythmMode", static_cast<float> (newMode));
        previousRhythmMode[motif] = newMode;
    };
    rhythmModeButtons[0].onClick = [setRhythmMode] { setRhythmMode (0); };
    rhythmModeButtons[1].onClick = [setRhythmMode] { setRhythmMode (1); };
    // La première modification copie le pattern affiché ; l'original ne change
    // qu'avec SAVE.
    const auto preparePatternEdit = [&parameters, setParameter]
        (const juce::String& prefix, int selectedPattern)
    {
        if (isEditingPattern (parameters, prefix, selectedPattern))
            return;
        const auto content = readPattern (parameters, prefix, selectedPattern, false);
        for (auto step = 0; step < 16; ++step)
        {
            const auto number = juce::String (step + 1);
            const auto index = static_cast<size_t> (step);
            setParameter (prefix + "patternStep" + number, static_cast<float> (content.steps[index]));
            if (selectedPattern >= 20)
                setParameter (prefix + "userGate" + number, static_cast<float> (content.gates[index]));
        }
        setParameter (prefix + "customPatternSource", static_cast<float> (selectedPattern + 1));
        setParameter (prefix + "customPattern", 1.0f);
    };
    patternDisplay.onStepChanged = [this, &parameters, setParameter,
                                    preparePatternEdit] (int step, int value)
    {
        const juce::String prefix = selectedMotif == 0 ? "motif1." : "motif2.";
        preparePatternEdit (prefix, rawParameter (parameters, prefix + "pattern"));
        setParameter (prefix + "patternStep" + juce::String (step + 1), static_cast<float> (value));
    };
    patternDisplay.onGateChanged = [this, &parameters, setParameter,
                                    preparePatternEdit] (int step, int gate)
    {
        const juce::String prefix = selectedMotif == 0 ? "motif1." : "motif2.";
        const auto selectedPattern = rawParameter (parameters, prefix + "pattern");
        if (selectedPattern >= 20)
            preparePatternEdit (prefix, selectedPattern);
        setParameter (prefix + (selectedPattern < 20 ? "patternGate" : "userGate")
                          + juce::String (step + 1), static_cast<float> (gate));
    };
    const auto savePatternToUserSlot = [this, &parameters, setParameter] (const juce::String& prefix,
                                                                          int destination)
    {
        const auto selected = rawParameter (parameters, prefix + "pattern");
        const auto content = readPattern (parameters, prefix, selected,
                                          isEditingPattern (parameters, prefix, selected));
        const auto slot = "pattern.user" + juce::String (destination - 19) + ".";
        for (auto step = 0; step < 16; ++step)
        {
            const auto number = juce::String (step + 1);
            const auto index = static_cast<size_t> (step);
            setParameter (slot + "step" + number, static_cast<float> (content.steps[index]));
            setParameter (slot + "gate" + number, static_cast<float> (content.gates[index]));
        }
        setParameter (slot + "used", 1.0f);
        setParameter (prefix + "customPattern", 0.0f);
        setParameter (prefix + "pattern", static_cast<float> (destination));
        displayedUsedMotif = -1;
    };
    patternSave.onClick = [this, savePatternToUserSlot]
    {
        const juce::String prefix = selectedMotif == 0 ? "motif1." : "motif2.";
        showSaveMenu (patternSave, patternSelector, 21, 40,
                      [savePatternToUserSlot, prefix] (int id)
                      { savePatternToUserSlot (prefix, id - 1); });
    };
    auto displayedToBaseStep = [this, &parameters] (int step)
    {
        const juce::String prefix = selectedMotif == 0 ? "motif1." : "motif2.";
        const auto length = juce::jlimit (4, 32, juce::roundToInt (
            parameters.getRawParameterValue (prefix + "rhythmLength")->load()));
        const auto signedRotation = juce::jlimit (-(length - 1), length - 1, juce::roundToInt (
            parameters.getRawParameterValue (prefix + "rotation")->load()));
        // Convention UI : + = horaire, - = antihoraire.
        const auto rotation = (((-signedRotation) % length) + length) % length;
        return (step + rotation) % length;
    };
    rhythmWheel.onStateChanged = [this, setParameter, displayedToBaseStep] (int step, int state)
    {
        const juce::String prefix = selectedMotif == 0 ? "motif1." : "motif2.";
        setParameter (prefix + "rhythmState" + juce::String (displayedToBaseStep (step) + 1), static_cast<float> (state));
    };
    rhythmWheel.onVelocityChanged = [this, setParameter, displayedToBaseStep] (int step, int velocity)
    {
        const juce::String prefix = selectedMotif == 0 ? "motif1." : "motif2.";
        setParameter (prefix + "rhythmVelocity" + juce::String (displayedToBaseStep (step) + 1), static_cast<float> (velocity));
    };
    rhythmWheel.onRatchetChanged = [this, setParameter, displayedToBaseStep] (int step, int ratchet)
    {
        const juce::String prefix = selectedMotif == 0 ? "motif1." : "motif2.";
        setParameter (prefix + "rhythmRatchet" + juce::String (displayedToBaseStep (step) + 1), static_cast<float> (ratchet));
    };
    rhythmWheel.onDivisionStep = [this, &parameters, setParameter] (int delta)
    {
        const juce::String parameterID = selectedMotif == 0 ? "motif1.division" : "motif2.division";
        const auto current = juce::roundToInt (parameters.getRawParameterValue (parameterID)->load());
        setParameter (parameterID, static_cast<float> (juce::jlimit (0, 20, current + delta)));
    };
    rhythmWheel.onRatchetVelocityModeChanged = [this, setParameter] (int mode)
    {
        setParameter (selectedMotif == 0 ? "motif1.ratchetVelocityMode" : "motif2.ratchetVelocityMode",
                      static_cast<float> (mode));
    };
    const auto saveRhythmToSlot = [this, &parameters, setParameter] (const juce::String& prefix,
                                                                     int slotNumber)
    {
        auto memories = parameters.state.getOrCreateChildWithName ("RhythmMemories", nullptr);
        auto memory = memories.getOrCreateChildWithName ("User" + juce::String (slotNumber), nullptr);
        memory.setProperty ("used", true, nullptr);
        for (const auto& name : { "rhythmLength", "rhythmMode", "euclideanPulses",
                                  "rotation", "division", "ratchetVelocityMode" })
            memory.setProperty (name, parameters.getRawParameterValue (prefix + name)->load(), nullptr);
        for (auto step = 0; step < 32; ++step)
        {
            const auto number = juce::String (step + 1);
            memory.setProperty ("state" + number, parameters.getRawParameterValue (
                prefix + "rhythmState" + number)->load(), nullptr);
            memory.setProperty ("velocity" + number, parameters.getRawParameterValue (
                prefix + "rhythmVelocity" + number)->load(), nullptr);
            memory.setProperty ("ratchet" + number, parameters.getRawParameterValue (
                prefix + "rhythmRatchet" + number)->load(), nullptr);
        }
        setParameter (prefix + "rhythmSlot", static_cast<float> (slotNumber));
        owner.refreshRhythmMemoryCache();
        displayedRhythmSlotsValid = false;
    };
    rhythmSave.onClick = [this, saveRhythmToSlot]
    {
        const juce::String prefix = selectedMotif == 0 ? "motif1." : "motif2.";
        showSaveMenu (rhythmSave, rhythmUserSlot, 1, 40,
                      [saveRhythmToSlot, prefix] (int slot) { saveRhythmToSlot (prefix, slot); });
    };
    // Comme dans le Pattern Editor, choisir un emplacement le charge aussitôt,
    // même s'il est déjà sélectionné.
    rhythmUserSlot.onChange = [this, &parameters, setParameter]
    {
        const juce::String prefix = selectedMotif == 0 ? "motif1." : "motif2.";
        const auto slotNumber = rhythmUserSlot.getSelectedId();
        if (slotNumber < 1 || slotNumber > 40)
            return;
        displayedRhythmSlot = -1;
        // Un emplacement libre donne un point de depart neutre sans etre marque
        // comme utilise : SAVE reste l'action qui l'enregistre.
        setParameter (prefix + "rhythmSlot", static_cast<float> (slotNumber));
        for (const auto& [id, value] : rhythmSlotValues (parameters.state, prefix, slotNumber))
            setParameter (id, value);
        timerCallback (mainUiTimerId);
    };

    for (auto* component : std::array<juce::Component*, 11> {
             &motif1On, &motif1Length, &motif1Variation,
             &motif1Velocity, &motif1Channel,
             &motif1PatternTypeButtons[0], &motif1PatternTypeButtons[1],
             &motif1PatternTypeButtons[2],
             &motif1Register,
             &motif1Humanize, &motif1Accent })
        colourEditable (*component, ndlr::ui::cyan);
    for (auto* component : std::array<juce::Component*, 10> {
             &motif2On, &motif2Variation,
             &motif2Velocity, &motif2Channel,
             &motif2PatternTypeButtons[0], &motif2PatternTypeButtons[1],
             &motif2PatternTypeButtons[2],
             &motif2Register,
             &motif2Humanize, &motif2Accent })
        colourEditable (*component, ndlr::ui::orange);
    for (auto* component : std::array<juce::Component*, 26> {
             &transportPlay, &transportTempo, &transportClockSource, &transportClockOut,
             &layoutDebugButton, &harmonyScale, &harmonyType, &harmonyColourMode, &harmonyEleventh,
             &harmonyKeyMidiChannel, &harmonyDegreeMidiChannel,
             &padOn, &padStrum, &padGroup, &padVoiceLeading, &padVoicing, &padInversionMode, &padRegister,
             &padVelocity, &padStrumDivision, &padChannel, &padQuantize,
             &droneOn, &dronePosition, &droneType, &droneDivision })
        colourEditable (*component, ndlr::ui::green);
    colourEditable (droneChannel, ndlr::ui::green);
    colourEditable (dronePatternSlot, ndlr::ui::green);
    for (auto& button : droneSourceButtons)
        colourEditable (button, ndlr::ui::green);
    for (auto i = 0; i < 3; ++i)
        for (auto* component : std::array<juce::Component*, 11> {
                 &modLfoShape[static_cast<size_t>(i)], &modLfoDivision[static_cast<size_t>(i)],
                 &modLfoMode[static_cast<size_t>(i)], &modLfoRate[static_cast<size_t>(i)],
                 &modLfoProbability[static_cast<size_t>(i)], &modLfoPulseWidth[static_cast<size_t>(i)],
                 &modLfoPhase[static_cast<size_t>(i)],
                 &modLfoAmplitudeSource[static_cast<size_t>(i)], &modLfoAmplitude[static_cast<size_t>(i)],
                 &modLfoAmplitudeCcNumber[static_cast<size_t>(i)], &modLfoAmplitudeCcChannel[static_cast<size_t>(i)] })
            colourEditable (*component, lfoTabAccents[static_cast<size_t> (i)]);
    colourEditable (perlinOn, ndlr::ui::green);
    colourEditable (perlinM1, ndlr::ui::cyan);
    colourEditable (perlinM2, ndlr::ui::orange);
    for (auto* toggle : { &harmonySeqOn, &harmonySeqHold })
        colourEditable (*toggle, ndlr::ui::green);
    for (auto& control : harmonySeqControls) colourEditable (control, ndlr::ui::green);
    colourEditable (harmonySeqAlgorithm, ndlr::ui::green);
    for (auto& control : harmonicControls) colourEditable (control, ndlr::ui::green);
    for (auto& control : perlinControls) colourEditable (control, ndlr::ui::green);
    for (auto i = 0; i < 8; ++i)
        for (auto* component : std::array<juce::Component*, 7> {
                 &modSlotOn[static_cast<size_t>(i)], &modSlotSource[static_cast<size_t>(i)],
                 &modSlotDestination[static_cast<size_t>(i)], &modSlotAmount[static_cast<size_t>(i)],
                 &modSlotRange[static_cast<size_t>(i)],
                 &modSlotCcNumber[static_cast<size_t>(i)], &modSlotCcChannel[static_cast<size_t>(i)] })
            colourEditable (*component, ndlr::ui::green);

    // Tous les contrôles +/- partagent la même géométrie et le même geste :
    // moins à gauche, valeur éditable/glissable au centre, plus à droite.
    ndlr::ui::configureIncDecSliders (*this);
    // Les pages d'onglets cachées n'ont pas encore de parent : le parcours
    // ci-dessus ne les atteint pas et leurs boutons +/- seraient différents.
    for (auto& page : lfoTabPages)
        ndlr::ui::configureIncDecSliders (page);
    for (auto& page : generatorTabPages)
        ndlr::ui::configureIncDecSliders (page);
    ndlr::ui::configureIncDecSliders (perlinTabPage);
    ndlr::ui::configureIncDecSliders (harmonySeqTabPage);

    // Les Attachments assurent la synchronisation bidirectionnelle entre les
    // contrôles graphiques et les paramètres sauvegardés/automatisables.
    transportPlayAttachment = std::make_unique<ButtonAttachment> (parameters, "transport.play", transportPlay);
    transportTempoAttachment = std::make_unique<SliderAttachment> (parameters, "transport.tempo", transportTempo);
    transportClockSourceAttachment = std::make_unique<ComboAttachment> (
        parameters, "transport.clockSource", transportClockSource);
    transportClockOutAttachment = std::make_unique<ButtonAttachment> (
        parameters, "transport.clockOut", transportClockOut);
    harmonyScaleAttachment = std::make_unique<ComboAttachment> (parameters, "harmony.scale", harmonyScale);
    harmonyTypeAttachment = std::make_unique<ComboAttachment> (parameters, "harmony.type", harmonyType);
    harmonyColourModeAttachment = std::make_unique<ComboAttachment> (
        parameters, "harmony.colourMode", harmonyColourMode);
    harmonyChromaticTypeAttachment = std::make_unique<ComboAttachment> (
        parameters, "harmony.chromaticType", harmonyChromaticType);
    harmonyEleventhAttachment = std::make_unique<ButtonAttachment> (
        parameters, "harmony.eleventh", harmonyEleventh);
    harmonyKeyMidiChannelAttachment = std::make_unique<ComboAttachment> (
        parameters, "harmony.keyMidiChannel", harmonyKeyMidiChannel);
    harmonyDegreeMidiChannelAttachment = std::make_unique<ComboAttachment> (
        parameters, "harmony.degreeMidiChannel", harmonyDegreeMidiChannel);
    motif1OnAttachment = std::make_unique<ButtonAttachment> (parameters, "motif1.on", motif1On);
    motif1LengthAttachment = std::make_unique<SliderAttachment> (parameters, "motif1.length", motif1Length);
    motif1VariationAttachment = std::make_unique<ComboAttachment> (parameters, "motif1.variation", motif1Variation);
    motif1VelocityAttachment = std::make_unique<SliderAttachment> (parameters, "motif1.velocity", motif1Velocity);
    motif1ChannelAttachment = std::make_unique<ComboAttachment> (parameters, "motif1.channel", motif1Channel);
    motif1RegisterAttachment = std::make_unique<ComboAttachment> (parameters, "motif1.position", motif1Register);
    motif1HumanizeAttachment = std::make_unique<SliderAttachment> (parameters, "motif1.humanize", motif1Humanize);
    motif1AccentAttachment = std::make_unique<ComboAttachment> (parameters, "motif1.accent", motif1Accent);
    motif1RhythmLengthAttachment = std::make_unique<SliderAttachment> (parameters, "motif1.rhythmLength", motif1RhythmLength);
    motif1EuclideanPulsesAttachment = std::make_unique<SliderAttachment> (parameters, "motif1.euclideanPulses", motif1EuclideanPulses);
    motif1RotationAttachment = std::make_unique<SliderAttachment> (parameters, "motif1.rotation", motif1Rotation);
    motif2OnAttachment = std::make_unique<ButtonAttachment> (parameters, "motif2.on", motif2On);
    motif2VariationAttachment = std::make_unique<ComboAttachment> (parameters, "motif2.variation", motif2Variation);
    motif2VelocityAttachment = std::make_unique<SliderAttachment> (parameters, "motif2.velocity", motif2Velocity);
    motif2ChannelAttachment = std::make_unique<ComboAttachment> (parameters, "motif2.channel", motif2Channel);
    motif2RegisterAttachment = std::make_unique<ComboAttachment> (parameters, "motif2.position", motif2Register);
    motif2HumanizeAttachment = std::make_unique<SliderAttachment> (parameters, "motif2.humanize", motif2Humanize);
    motif2AccentAttachment = std::make_unique<ComboAttachment> (parameters, "motif2.accent", motif2Accent);
    droneOnAttachment = std::make_unique<ButtonAttachment> (parameters, "drone.on", droneOn);
    dronePositionAttachment = std::make_unique<ComboAttachment> (parameters, "drone.position", dronePosition);
    droneTypeAttachment = std::make_unique<ComboAttachment> (parameters, "drone.type", droneType);
    droneDivisionAttachment = std::make_unique<ComboAttachment> (parameters, "drone.division", droneDivision);
    dronePatternLengthAttachment = std::make_unique<SliderAttachment> (parameters, "drone.patternLength", dronePatternLength);
    droneVelocityAttachment = std::make_unique<SliderAttachment> (parameters, "drone.velocity", droneVelocity);
    droneChannelAttachment = std::make_unique<ComboAttachment> (parameters, "drone.channel", droneChannel);
    padOnAttachment=std::make_unique<ButtonAttachment>(parameters,"pad.on",padOn); padStrumAttachment=std::make_unique<ButtonAttachment>(parameters,"pad.strum",padStrum); padGroupAttachment=std::make_unique<ButtonAttachment>(parameters,"pad.group",padGroup); padVoiceLeadingAttachment=std::make_unique<ButtonAttachment>(parameters,"pad.voiceLeading",padVoiceLeading);
    padVoicingAttachment=std::make_unique<ComboAttachment>(parameters,"pad.voicing",padVoicing); padInversionModeAttachment=std::make_unique<ComboAttachment>(parameters,"pad.inversionMode",padInversionMode); padRegisterAttachment=std::make_unique<ComboAttachment>(parameters,"pad.register",padRegister); padVelocityAttachment=std::make_unique<SliderAttachment>(parameters,"pad.velocity",padVelocity);
    padDivisionAttachment=std::make_unique<ComboAttachment>(parameters,"pad.strumDivision",padStrumDivision); padChannelAttachment=std::make_unique<ComboAttachment>(parameters,"pad.channel",padChannel); padQuantizeAttachment=std::make_unique<ComboAttachment>(parameters,"pad.quantize",padQuantize);
    for(auto i=0;i<3;++i){const auto p="mod.lfo"+juce::String(i+1)+"."; const auto n=static_cast<size_t>(i); modLfoShapeAttachment[n]=std::make_unique<ComboAttachment>(parameters,p+"shape",modLfoShape[n]); modLfoDivisionAttachment[n]=std::make_unique<ComboAttachment>(parameters,p+"division",modLfoDivision[n]); modLfoSyncAttachment[n]=std::make_unique<ButtonAttachment>(parameters,p+"sync",modLfoSync[n]); modLfoRetriggerAttachment[n]=std::make_unique<ButtonAttachment>(parameters,p+"retrigger",modLfoRetrigger[n]); modLfoRateAttachment[n]=std::make_unique<SliderAttachment>(parameters,p+"rate",modLfoRate[n]); modLfoProbabilityAttachment[n]=std::make_unique<SliderAttachment>(parameters,p+"probability",modLfoProbability[n]); modLfoPulseWidthAttachment[n]=std::make_unique<SliderAttachment>(parameters,p+"pulseWidth",modLfoPulseWidth[n]); modLfoLengthAttachment[n]=std::make_unique<SliderAttachment>(parameters,p+"length",modLfoLength[n]); modLfoPhaseAttachment[n]=std::make_unique<SliderAttachment>(parameters,p+"phase",modLfoPhase[n]); modLfoAmplitudeSourceAttachment[n]=std::make_unique<ComboAttachment>(parameters,p+"amplitudeSource",modLfoAmplitudeSource[n]); modLfoAmplitudeAttachment[n]=std::make_unique<SliderAttachment>(parameters,p+"amplitude",modLfoAmplitude[n]); modLfoAmplitudeCcNumberAttachment[n]=std::make_unique<ComboAttachment>(parameters,p+"amplitudeCcNumber",modLfoAmplitudeCcNumber[n]); modLfoAmplitudeCcChannelAttachment[n]=std::make_unique<ComboAttachment>(parameters,p+"amplitudeCcChannel",modLfoAmplitudeCcChannel[n]);}
    for(auto i=0;i<8;++i){const auto p="mod.slot"+juce::String(i+1)+"."; const auto n=static_cast<size_t>(i); modSlotOnAttachment[n]=std::make_unique<ButtonAttachment>(parameters,p+"on",modSlotOn[n]); modSlotSourceAttachment[n]=std::make_unique<ComboAttachment>(parameters,p+"source",modSlotSource[n]); modSlotDestinationAttachment[n]=std::make_unique<ComboAttachment>(parameters,p+"destination",modSlotDestination[n]); modSlotCcNumberAttachment[n]=std::make_unique<ComboAttachment>(parameters,p+"ccNumber",modSlotCcNumber[n]); modSlotCcChannelAttachment[n]=std::make_unique<ComboAttachment>(parameters,p+"ccChannel",modSlotCcChannel[n]); modSlotAmountAttachment[n]=std::make_unique<SliderAttachment>(parameters,p+"amount",modSlotAmount[n]);}
    perlinOnAttachment = std::make_unique<ButtonAttachment> (parameters, "perlin.on", perlinOn);
    perlinM1Attachment = std::make_unique<ButtonAttachment> (parameters, "perlin.m1", perlinM1);
    perlinM2Attachment = std::make_unique<ButtonAttachment> (parameters, "perlin.m2", perlinM2);
    const std::array<juce::String, 7> perlinParameterIds {
        "perlin.zoom", "perlin.spacing", "perlin.roughness", "perlin.persistence",
        "perlin.seed", "perlin.resolution", "perlin.brightness"
    };
    for (auto i = 0; i < 7; ++i)
        perlinControlAttachments[static_cast<size_t> (i)] = std::make_unique<SliderAttachment> (
            parameters, perlinParameterIds[static_cast<size_t> (i)], perlinControls[static_cast<size_t> (i)]);

    harmonySeqOnAttachment = std::make_unique<ButtonAttachment> (parameters, "harmonySeq.on", harmonySeqOn);
    harmonySeqHoldAttachment = std::make_unique<ButtonAttachment> (parameters, "harmonySeq.hold", harmonySeqHold);
    {
        const std::array<juce::String, 4> ids { "harmonySeq.bars", "harmonySeq.steps",
                                                "harmonySeq.pulses", "harmonySeq.rotation" };
        for (size_t i = 0; i < ids.size(); ++i)
            harmonySeqControlAttachments[i] = std::make_unique<SliderAttachment> (
                parameters, ids[i], harmonySeqControls[i]);
    }
    harmonySeqAlgorithmAttachment = std::make_unique<ComboAttachment> (parameters, "harmonySeq.algorithm",
                                                                       harmonySeqAlgorithm);
    {
        const std::array<juce::String, harmonicControlCount> ids {
            "harmonicEngine.tension", "harmonicEngine.chroma", "harmonicEngine.complexity",
            "harmonicEngine.predict", "harmonicEngine.voiceLeading", "harmonicEngine.adapt",
            "harmonicEngine.diversity", "harmonicEngine.phrase", "harmonicEngine.influence",
            "harmonicEngine.learnRate", "harmonicEngine.forget", "harmonySeq.seed",
            "harmonicEngine.loop" };
        for (size_t i = 0; i < ids.size(); ++i)
            harmonicControlAttachments[i] = std::make_unique<SliderAttachment> (
                parameters, ids[i], harmonicControls[i]);
    }

    // Réapplique la sélection maintenant que les attachments existent : les
    // contrôles du Rhythm Editor suivent ainsi immédiatement M1 ou M2.
    selectMotif (selectedMotif);

    // Taille fixe : la disposition est enregistrée en pixels pour 1200 x 850.
    setResizable (false, false);
    setSize (1200, 850);
    layoutDebugOverlay.restoreLayout (parameters.state);
    migrateToCompiledDefaultLayoutIfNeeded();
    const auto layoutBeforeMigrations = parameters.state.getChildWithName ("UILayout").createCopy();
    migrateTabsOutOfParentPanelsIfNeeded();
    mirrorLfo2And3LayoutFromLfo1IfNeeded();
    migrateLfoStartModeControlsIfNeeded();
    mirrorMotif1LayoutFromMotif2IfNeeded();
    migrateMotifLengthsToPatternEditorIfNeeded();
    migrateHarmonyMidiChannelsToHeaderIfNeeded();
    migrateMidiClockControlsToHeaderIfNeeded();
    migrateAllNotesOffColourIfNeeded();
    migrateMotifSourceButtonsIfNeeded();
    migrateMotifRegisterMenusIfNeeded();
    migrateRhythmModeButtonsIfNeeded();
    migrateDronePatternGridIfNeeded();
    migrateLoadButtonsRemovalIfNeeded();
    migrateDroneSourceButtonsIfNeeded();
    migratePadToCompactLayoutIfNeeded();
    migratePadVoiceLeadingButtonIfNeeded();
    migrateHarmonySeqColoursIfNeeded();
    migrateHarmonicEngineLayoutIfNeeded();
    migrateHarmonyStepLayoutIfNeeded();
    migratePatternEditorIntoGeneratorsIfNeeded();
    migrateLfoScopeLayoutIfNeeded();
    migrateModMatrixLayoutIfNeeded();
    migrateIncDecButtonsIfNeeded();
    migratePerlinSlidersIfNeeded();
    migrateLfoSlidersIfNeeded();
    migrateVelocitySlidersIfNeeded();
    migrateMotifCompactLayoutIfNeeded();
    // Toutes les migrations n'exportent pas leur resultat : sans cela,
    // NDLRSyncLayout importerait un layout perime dans ndlr-state.
    if (! parameters.state.getChildWithName ("UILayout").isEquivalentTo (layoutBeforeMigrations))
        exportLayoutForNextBuild (parameters.state);
    ensureGeneratorContainersAreVisible();

    // LENGTH occupe la même cellule que PULSE WIDTH et devient visible
    // uniquement lorsque SHAPE sélectionne un pattern.
    for (auto lfo = 0; lfo < 3; ++lfo)
    {
        const auto n = static_cast<size_t> (lfo);
        if (modLfoLength[n].getBounds().isEmpty())
            layoutDebugOverlay.copyTargetLayout (modLfoPulseWidth[n], modLfoLength[n]);
    }

    // Layout restoration may reapply the colour and geometry saved while M2
    // was active. Synchronise once more from the actually visible tab so the
    // shared Pattern/Rhythm editors and all their attachments start on M1.
    if (const auto visibleTab = generatorTabs.getCurrentTabIndex();
        visibleTab == 0 || visibleTab == 1)
        selectMotif (visibleTab);
    layoutDebugOverlay.saveLayout (parameters.state);
    for (auto* component : std::array<juce::Component*, 4> {
             &harmonyKeyMidiChannelLabel, &harmonyDegreeMidiChannelLabel,
             &harmonyKeyMidiChannel, &harmonyDegreeMidiChannel })
        component->toFront (false);
    updateModMidiCcLayout();
    owner.refreshRhythmMemoryCache();
    generatorTabs.toBack();
    drone.toFront (false);
    startTimer (mainUiTimerId, 1000 / 12);
    startTimer (midiHarmonyTimerId, 5);
    startTimer (patternGateFeedbackTimerId, 1000 / 60);
}

NdlrAudioProcessorEditor::~NdlrAudioProcessorEditor()
{
    stopTimer (patternGateFeedbackTimerId);
    stopTimer (midiHarmonyTimerId);
    stopTimer (mainUiTimerId);
    generatorTabs.getTabbedButtonBar().removeChangeListener (this);
    setLookAndFeel (nullptr);
}

void NdlrAudioProcessorEditor::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source != &generatorTabs.getTabbedButtonBar())
        return;

    const auto tab = generatorTabs.getCurrentTabIndex();
    if (tab == 0 || tab == 1)
        selectMotif (tab);
}

void NdlrAudioProcessorEditor::paint (juce::Graphics& g)
{
    // Fond général et séparation visuelle sous l'en-tête.
    g.fillAll (ndlr::ui::background);
    g.setColour (ndlr::ui::panelEdge);
    g.drawHorizontalLine (76, 24.0f, static_cast<float> (getWidth() - 24));
}

void NdlrAudioProcessorEditor::layoutHeader()
{
    auto header = getLocalBounds().reduced (22).removeFromTop (54);
    const auto statusWidth = juce::jlimit (120, 180, header.getWidth() - 1001);

    title.setBounds (header.removeFromLeft (160));
    status.setBounds (header.removeFromRight (statusWidth));
    transportPlay.setBounds (header.removeFromLeft (68).reduced (3, 11));
    transportTempo.setBounds (header.removeFromLeft (180).reduced (6, 10));
    panicButton.setBounds (header.removeFromLeft (125).reduced (4, 10));
    layoutDebugButton.setBounds (header.removeFromLeft (80).reduced (4, 10));
    header.removeFromLeft (8);

    auto midiArea = header.removeFromLeft (juce::jmin (220, header.getWidth()));
    auto layoutMidiChannel = [] (juce::Rectangle<int> area, juce::Label& label,
                                 juce::ComboBox& menu)
    {
        area = area.reduced (2, 1);
        label.setBounds (area.removeFromTop (17));
        menu.setBounds (area.removeFromTop (30).reduced (2, 1));
    };
    layoutMidiChannel (midiArea.removeFromLeft (midiArea.getWidth() / 2),
                       harmonyKeyMidiChannelLabel, harmonyKeyMidiChannel);
    layoutMidiChannel (midiArea, harmonyDegreeMidiChannelLabel, harmonyDegreeMidiChannel);
    transportClockSource.setBounds (header.removeFromLeft (68).reduced (3, 11));
    transportClockOut.setBounds (header.removeFromLeft (92).reduced (3, 11));
}

void NdlrAudioProcessorEditor::layoutGeneratorTabs()
{
    auto motifPageBounds = generatorTabPages[0].getLocalBounds().reduced (1);
    const auto motifPanelHeight = juce::jlimit (170, 215,
        (motifPageBounds.getHeight() - 8) / 2);
    motif1.setBounds (motifPageBounds.removeFromTop (motifPanelHeight));
    motif2.setBounds (motif1.getBounds());
    motifPageBounds.removeFromTop (8);
    patternEditorPanel.setBounds (motifPageBounds);
    drone.setBounds (generatorTabPages[2].getLocalBounds().reduced (1));
    pad.setBounds (generatorTabPages[3].getLocalBounds().reduced (1));

    layoutMotifControls (0);
    layoutMotifControls (1);
    layoutPatternEditorControls();
    layoutDroneControls();
    layoutPadControls();
}

void NdlrAudioProcessorEditor::ensureGeneratorContainersAreVisible()
{
    const auto isOutsideParent = [] (const juce::Component& component,
                                     const juce::Component& parent)
    {
        const auto intersection = component.getBounds().getIntersection (parent.getLocalBounds());
        return component.getWidth() <= 0 || component.getHeight() <= 0
            || intersection.getWidth() < juce::jmax (1, component.getWidth() / 4)
            || intersection.getHeight() < juce::jmax (1, component.getHeight() / 4);
    };

    if (isOutsideParent (generatorTabs, *this))
    {
        const auto scaleX = static_cast<float> (getWidth()) / 1200.0f;
        const auto scaleY = static_cast<float> (getHeight()) / 850.0f;
        generatorTabs.setBounds (juce::roundToInt (640.0f * scaleX),
                                 juce::roundToInt (80.0f * scaleY),
                                 juce::roundToInt (544.0f * scaleX),
                                 juce::roundToInt (488.0f * scaleY));
    }

    auto motifBounds = generatorTabPages[0].getLocalBounds().reduced (1);
    const auto motifPanelHeight = juce::jlimit (
        170, 215, (motifBounds.getHeight() - 8) / 2);
    const auto motifPanelBounds = motifBounds.removeFromTop (motifPanelHeight);
    motifBounds.removeFromTop (8);

    if (isOutsideParent (motif1, generatorTabPages[0]))
        motif1.setBounds (motifPanelBounds);
    if (isOutsideParent (motif2, generatorTabPages[1]))
        motif2.setBounds (motifPanelBounds);

    auto& selectedPage = generatorTabPages[static_cast<size_t> (selectedMotif)];
    if (patternEditorPanel.getParentComponent() != &selectedPage)
        selectedPage.addAndMakeVisible (patternEditorPanel);
    if (isOutsideParent (patternEditorPanel, selectedPage))
        patternEditorPanel.setBounds (motifBounds);

    if (isOutsideParent (drone, generatorTabPages[2]))
        drone.setBounds (generatorTabPages[2].getLocalBounds().reduced (1));
    if (isOutsideParent (pad, generatorTabPages[3]))
        pad.setBounds (generatorTabPages[3].getLocalBounds().reduced (1));
}

void NdlrAudioProcessorEditor::layoutMotifControls (int motifIndex)
{
    auto layout = [] (ndlr::ui::SectionPanel& panel,
                      juce::ToggleButton& on,
                      std::array<juce::TextButton, 3>& sourceButtons,
                      juce::ComboBox& registerMenu,
                      juce::Slider& humanize, juce::ComboBox& accent,
                      juce::ComboBox& variation, juce::Slider& velocity,
                      juce::ComboBox& channel,
                      juce::Label& sourceL, juce::Label& registerL,
                      juce::Label& humanizeL, juce::Label& accentL,
                      juce::Label& variationL, juce::Label& velocityL, juce::Label& channelL)
    {
        auto controls = panel.getLocalBounds().reduced (18);
        if (controls.getHeight() > 190)
            controls = controls.withSizeKeepingCentre (controls.getWidth(), 190);

        on.setBounds (controls.removeFromTop (28).removeFromLeft (76));
        controls.removeFromTop (7);
        auto patternRow = controls.removeFromTop (54);
        auto sourceArea = patternRow.removeFromLeft (patternRow.getWidth() * 3 / 5);
        auto registerArea = patternRow;
        sourceL.setBounds (sourceArea.removeFromTop (18));
        auto sourceButtonsArea = sourceArea.reduced (3, 2).withHeight (27);
        const auto sourceButtonWidth = sourceButtonsArea.getWidth() / 3;
        sourceButtons[0].setBounds (sourceButtonsArea.removeFromLeft (sourceButtonWidth));
        sourceButtons[1].setBounds (sourceButtonsArea.removeFromLeft (sourceButtonWidth));
        sourceButtons[2].setBounds (sourceButtonsArea);
        registerL.setBounds (registerArea.removeFromTop (18));
        registerMenu.setBounds (registerArea.reduced (3, 2).withHeight (27));

        controls.removeFromTop (5);
        auto expressionRow = controls.removeFromTop (34);
        const auto expressionCellWidth = expressionRow.getWidth() / 2;
        auto humanizeArea = expressionRow.removeFromLeft (expressionCellWidth);
        auto accentArea = expressionRow;
        humanizeL.setBounds (humanizeArea.removeFromLeft (juce::jmin (76, humanizeArea.getWidth() / 2)));
        humanize.setBounds (humanizeArea.reduced (4, 3));
        accentL.setBounds (accentArea.removeFromLeft (juce::jmin (60, accentArea.getWidth() / 2)));
        accent.setBounds (accentArea.reduced (4, 3));

        controls.removeFromTop (5);
        const auto cellWidth = controls.getWidth() / 3;
        auto variationCell = controls.removeFromLeft (cellWidth);
        auto velocityCell = controls.removeFromLeft (cellWidth);
        auto channelCell = controls;
        variationL.setBounds (variationCell.removeFromTop (18));
        variation.setBounds (variationCell.reduced (5, 2).withHeight (27));
        velocityL.setBounds (velocityCell.removeFromTop (18));
        velocity.setBounds (velocityCell.reduced (7, 2).withHeight (27));
        channelL.setBounds (channelCell.removeFromTop (18));
        channel.setBounds (channelCell.reduced (8, 2).withHeight (27));
    };

    if (motifIndex == 0)
        layout (motif1, motif1On, motif1PatternTypeButtons,
                motif1Register, motif1Humanize, motif1Accent,
                motif1Variation, motif1Velocity, motif1Channel,
                patternTypeLabel, positionLabel,
                humanizeLabel, accentLabel,
                variationLabel, velocityLabel, channelLabel);
    else
        layout (motif2, motif2On, motif2PatternTypeButtons,
                motif2Register, motif2Humanize, motif2Accent,
                motif2Variation, motif2Velocity, motif2Channel,
                motif2PatternTypeLabel, motif2PositionLabel,
                motif2HumanizeLabel, motif2AccentLabel,
                motif2VariationLabel, motif2VelocityLabel, motif2ChannelLabel);
}

void NdlrAudioProcessorEditor::layoutPatternEditorControls()
{
    auto area = patternEditorPanel.getLocalBounds().reduced (10).withTrimmedTop (24);
    auto toolbar = area.removeFromTop (28);
    patternSelector.setBounds (toolbar.removeFromLeft (230));
    patternSave.setBounds (toolbar.removeFromLeft (64).reduced (3, 1));
    const auto sharedLengthWidth = juce::jmin (230, toolbar.getWidth());
    auto lengthArea = toolbar.removeFromRight (sharedLengthWidth);
    lengthLabel.setBounds (lengthArea.removeFromLeft (70));
    motif1Length.setBounds (lengthArea.reduced (3, 2));
    area.removeFromTop (5);
    patternDisplay.setBounds (area);
}

void NdlrAudioProcessorEditor::layoutDroneControls()
{
    const auto width = drone.getWidth();
    const auto right = width - 8;
    droneOn.setBounds (8, 8, 72, 24);
    dronePatternSlot.setBounds (80, 8, 240, 24);
    dronePatternSave.setBounds (320, 8, 64, 24);
    droneChannelLabel.setBounds (right - 120, 8, 64, 24);
    droneChannel.setBounds (right - 56, 8, 56, 24);

    dronePositionLabel.setBounds (8, 48, 72, 24);
    dronePosition.setBounds (80, 48, 104, 24);
    droneTypeLabel.setBounds (184, 48, 64, 24);
    droneType.setBounds (248, 48, 112, 24);

    droneSourceLabel.setBounds (8, 80, 72, 24);
    layoutDroneSourceButtons ({ 80, 80 });
    droneDivisionLabel.setBounds (368, 80, 40, 24);
    droneDivision.setBounds (408, 80, 80, 24);
    dronePatternGrid.setBounds (8, 112, juce::jmax (64, width - 16),
                                juce::jmax (80, drone.getHeight() - 120));
}

void NdlrAudioProcessorEditor::layoutDroneSourceButtons (juce::Point<int> position)
{
    constexpr std::array<int, 4> widths { 56, 64, 64, 96 };
    for (size_t index = 0; index < widths.size(); ++index)
    {
        droneSourceButtons[index].setBounds (position.x, position.y, widths[index], 24);
        position.x += widths[index];
    }
}

void NdlrAudioProcessorEditor::layoutPadControls()
{
    auto area = pad.getLocalBounds().reduced (12);
    constexpr auto lowerControlsHeight = 79;
    constexpr auto verticalGaps = 5;
    const auto keyboardHeight = juce::jlimit (
        70, 320, area.getHeight() - lowerControlsHeight - verticalGaps);
    const auto keyboardArea = area.removeFromTop (keyboardHeight);
    padVoicingMiniView.setBounds (keyboardArea);

    const auto layoutCell = [] (juce::Rectangle<int> cell, juce::Label& label,
                                juce::Component& control)
    {
        label.setFont (juce::FontOptions { 9.0f, juce::Font::bold });
        label.setMinimumHorizontalScale (0.70f);
        label.setBounds (cell.removeFromTop (17));
        control.setBounds (cell.reduced (2, 1));
    };

    area.removeFromTop (3);
    auto row1 = area.removeFromTop (47);
    padOn.setBounds (row1.removeFromLeft (60).reduced (2, 10));
    const auto voicingWidth = row1.getWidth() * 44 / 100;
    const auto inversionWidth = row1.getWidth() * 38 / 100;
    layoutCell (row1.removeFromLeft (voicingWidth), padVoicingLabel, padVoicing);
    layoutCell (row1.removeFromLeft (inversionWidth), padInversionLabel, padInversionMode);
    layoutCell (row1, padRegisterLabel, padRegister);

    auto layoutInline = [] (juce::Rectangle<int> cell, juce::Label& label,
                            juce::Component& control, int labelWidth, float fontHeight = 9.0f)
    {
        cell = cell.reduced (2, 1);
        label.setFont (juce::FontOptions { fontHeight, juce::Font::bold });
        label.setMinimumHorizontalScale (0.64f);
        label.setBounds (cell.removeFromLeft (juce::jmin (labelWidth, cell.getWidth() / 2)));
        control.setBounds (cell.reduced (1, 1));
    };

    area.removeFromTop (2);
    auto row2 = area.removeFromTop (27);
    auto takeWidth = [&row2] (int preferred)
    {
        return row2.removeFromLeft (juce::jmin (preferred, row2.getWidth()));
    };
    // Même taille que dans Motif 1 et 2, dont la ligne du haut est identique.
    layoutInline (takeWidth (105), padVelocityLabel, padVelocity, 53, 13.0f);
    layoutInline (takeWidth (88), padChannelLabel, padChannel, 38, 13.0f);
    padStrum.setBounds (takeWidth (70).reduced (2, 2));
    layoutInline (takeWidth (96), padDivisionLabel, padStrumDivision, 25);
    padGroup.setBounds (takeWidth (70).reduced (2, 2));
    layoutInline (row2, padQuantizeLabel, padQuantize, 58);

    for (auto* component : { static_cast<juce::Component*> (&padOn),
                             static_cast<juce::Component*> (&padVoicing),
                             static_cast<juce::Component*> (&padRegister),
                             static_cast<juce::Component*> (&padStrum),
                             static_cast<juce::Component*> (&padGroup),
                             static_cast<juce::Component*> (&padVoiceLeading),
                             static_cast<juce::Component*> (&padInversionMode) })
        component->toFront (false);
    placePadVoiceLeadingNextToOn();
}

void NdlrAudioProcessorEditor::placePadVoiceLeadingNextToOn()
{
    // Voice Leading est une option de jeu : elle se place sur la ligne de ON,
    // juste à droite, avec la même hauteur.
    const auto on = padOn.getBounds();
    padVoiceLeading.setBounds (on.getRight() + 8, on.getY(), 120, on.getHeight());
}

void NdlrAudioProcessorEditor::migratePadVoiceLeadingButtonIfNeeded()
{
    // Ajoute une seule fois le bouton Voice Leading à un layout sauvegardé
    // qui ne le connaît pas encore, sans déplacer les autres contrôles.
    constexpr auto migrationProperty = "padVoiceLeadingButtonVersion";
    auto& state = owner.getParameters().state;
    if (static_cast<int> (state.getProperty (migrationProperty, 0)) >= 1)
        return;

    placePadVoiceLeadingNextToOn();
    state.setProperty (migrationProperty, 1, nullptr);
    layoutDebugOverlay.saveLayout (state);
}

void NdlrAudioProcessorEditor::resized()
{
    // Toute la mise en page est recalculée à partir de la taille disponible.
    // removeFrom... découpe progressivement le rectangle sans coordonnées fixes globales.
    auto area = getLocalBounds().reduced (22);
    area.removeFromTop (54);
    layoutHeader();
    layoutDebugOverlay.setBounds (getLocalBounds());
    const auto scaleX = static_cast<float> (getWidth()) / 1200.0f;
    const auto scaleY = static_cast<float> (getHeight()) / 850.0f;
    generatorTabs.setBounds (juce::roundToInt (640.0f * scaleX),
                             juce::roundToInt (80.0f * scaleY),
                             juce::roundToInt (544.0f * scaleX),
                             juce::roundToInt (488.0f * scaleY));
    layoutGeneratorTabs();
    area.removeFromTop (14);

    auto harmonyArea = area.removeFromTop (280);
    harmony.setBounds (harmonyArea);

    // La roue occupe la partie gauche du panneau Harmony ; les menus compacts
    // occupent la partie droite.
    auto harmonyContent = harmony.getLocalBounds().reduced (18).withTrimmedTop (24);
    harmonyWheel.setBounds (harmonyContent.removeFromLeft (245));
    harmonyContent.removeFromLeft (24);
    auto harmonyControls = harmonyContent.removeFromTop (70);
    auto scaleArea = harmonyControls.removeFromLeft (165).reduced (5, 4);
    harmonyScaleLabel.setBounds (scaleArea.removeFromTop (22));
    harmonyScale.setBounds (scaleArea.removeFromTop (28));
    harmonyControls.removeFromLeft (18);
    auto typeArea = harmonyControls.removeFromLeft (155).reduced (5, 4);
    harmonyTypeLabel.setBounds (typeArea.removeFromTop (22));
    harmonyType.setBounds (typeArea.removeFromTop (28));
    // Mode d'enrichissement et 11e des accords de 13e, sous Scales / Colors.
    auto modeControls = harmonyContent.removeFromTop (70);
    auto modeArea = modeControls.removeFromLeft (165).reduced (5, 4);
    harmonyColourModeLabel.setBounds (modeArea.removeFromTop (22));
    harmonyColourMode.setBounds (modeArea.removeFromTop (28));
    modeControls.removeFromLeft (18);
    auto eleventhArea = modeControls.removeFromLeft (155).reduced (5, 4);
    eleventhArea.removeFromTop (22);
    harmonyEleventh.setBounds (eleventhArea.removeFromTop (28).withWidth (80));
    area.removeFromTop (12);

    area.removeFromBottom (180);
    placeholderText.setBounds (modMatrix.getLocalBounds().reduced (24).withTrimmedTop (16));
    area.removeFromBottom (12);
    auto modulationArea = area.removeFromBottom (220);
    auto lfoBounds = modulationArea.removeFromLeft (modulationArea.getWidth() * 44 / 100);
    modulationArea.removeFromLeft (12);
    lfoTabs.setBounds (lfoBounds);
    modMatrix.setBounds (modulationArea);
    layoutLfoTabs();
    layoutModMatrix();
    area.removeFromBottom (12);

    const auto gap = 12;
    const auto columnWidth = (area.getWidth() - gap) / 2;
    auto left = area.removeFromLeft (columnWidth);
    area.removeFromLeft (gap);
    auto right = area;
    juce::ignoreUnused (left);

    // Le Pattern Editor vit maintenant dans les pages Motif. L'editeur de
    // rythme peut utiliser seul cette colonne dans le layout de secours.
    right.removeFromTop (24);
    rhythmEditor.setBounds (right);
    auto rhythmBounds = rhythmEditor.getLocalBounds().reduced (12).withTrimmedTop (24);
    auto rhythmToolbar = rhythmBounds.removeFromTop (30);
    rhythmUserSlot.setBounds (rhythmToolbar.removeFromLeft (145));
    rhythmSave.setBounds (rhythmToolbar.removeFromLeft (64).reduced (3, 1));
    rhythmBounds.removeFromTop (4);
    const auto wheelSize = juce::jmin (rhythmBounds.getWidth(), rhythmBounds.getHeight());
    rhythmWheel.setBounds (rhythmBounds.removeFromLeft (wheelSize));
    auto layoutRhythmControl = [&rhythmBounds] (juce::Label& label, juce::Component& control, int width)
    {
        auto row = rhythmBounds.removeFromTop (34);
        label.setBounds (row.removeFromLeft (68));
        control.setBounds (row.removeFromLeft (width).reduced (3, 4));
    };
    auto rhythmModeRow = rhythmBounds.removeFromTop (34);
    rhythmModeLabel.setBounds (rhythmModeRow.removeFromLeft (68));
    auto rhythmModeArea = rhythmModeRow.removeFromLeft (140).reduced (3, 4);
    const auto rhythmModeButtonWidth = rhythmModeArea.getWidth() / 2;
    rhythmModeButtons[0].setBounds (rhythmModeArea.removeFromLeft (rhythmModeButtonWidth));
    rhythmModeButtons[1].setBounds (rhythmModeArea);
    layoutRhythmControl (rhythmLengthLabel, motif1RhythmLength, 110);
    layoutRhythmControl (rhythmBeatsLabel, motif1EuclideanPulses, 110);
    layoutRhythmControl (rhythmRotateLabel, motif1Rotation, 110);

    // Un layout personnalisé est prioritaire sur la grille responsive par défaut.
    layoutDebugOverlay.restoreLayout (owner.getParameters().state);
    // Les panneaux contenus dans les onglets utilisent des coordonnees locales.
    // Certains layouts historiques stockent encore leurs anciennes coordonnees
    // absolues : les ramener dans leur page evite une zone Generators vide.
    ensureGeneratorContainersAreVisible();
    // Les états créés avant les onglets n'ont aucune géométrie pour eux. Dans
    // ce cas seulement, recalcule leur placement après restauration du panneau.
    auto hasSavedLfoTabs = false;
    if (const auto savedLayout = owner.getParameters().state.getChildWithName ("UILayout");
        savedLayout.isValid())
        for (auto item : savedLayout)
            if (item["id"].toString() == "LFO Tabs")
            {
                hasSavedLfoTabs = true;
                break;
            }
    if (! hasSavedLfoTabs)
        layoutLfoTabs();
    for (auto* component : std::array<juce::Component*, 4> {
             &harmonyKeyMidiChannelLabel, &harmonyDegreeMidiChannelLabel,
             &harmonyKeyMidiChannel, &harmonyDegreeMidiChannel })
        component->toFront (false);
    updateModMidiCcLayout();
    generatorTabs.toBack();
    drone.toFront (false);
    if (layoutDebugOverlay.isVisible()) layoutDebugOverlay.toFront (false);
}

void NdlrAudioProcessorEditor::layoutLfoPage (size_t lfo)
{
    // Réglages à gauche sur une grille de 32 points, aperçu dans toute la droite.
    const auto row = [] (int index, int x, int width)
    { return juce::Rectangle<int> (x, 8 + index * 32, width, 24); };
    auto& labels = modLfoTabLabels[lfo];
    labels[0].setBounds (row (0, 8, 56));
    modLfoShape[lfo].setBounds (row (0, 72, 192));
    labels[4].setBounds (row (1, 8, 152));
    modLfoPulseWidth[lfo].setBounds (row (1, 168, 96));
    modLfoLength[lfo].setBounds (row (1, 168, 96));
    labels[2].setBounds (row (2, 8, 40));
    modLfoMode[lfo].setBounds (row (2, 48, 112));
    modLfoDivision[lfo].setBounds (row (2, 168, 96));
    placeLfoRate (lfo);
    labels[3].setBounds (row (3, 8, 152));
    modLfoProbability[lfo].setBounds (row (3, 168, 96));
    labels[5].setBounds (row (4, 8, 152));
    modLfoAmplitudeSource[lfo].setBounds (row (4, 168, 96));
    labels[6].setBounds (row (5, 8, 152));
    modLfoAmplitude[lfo].setBounds (row (5, 168, 96));
    // MOD PHASE ne sert qu'avec un autre LFO : les sources MIDI utilisent sa ligne.
    labels[9].setBounds (row (6, 8, 152));
    modLfoPhase[lfo].setBounds (row (6, 168, 96));
    labels[7].setBounds (row (6, 8, 56));
    modLfoAmplitudeCcNumber[lfo].setBounds (row (6, 64, 72));
    labels[8].setBounds (row (6, 144, 56));
    for (const auto index : { size_t { 7 }, size_t { 8 } })
        labels[index].setColour (juce::Label::textColourId,
                                 labels[6].findColour (juce::Label::textColourId));
    modLfoAmplitudeCcChannel[lfo].setBounds (row (6, 200, 64));

    const auto page = lfoTabPages[lfo].getLocalBounds();
    modLfoScopes[lfo].setBounds (272, 8, juce::jmax (120, page.getWidth() - 280),
                                 juce::jmax (120, page.getHeight() - 16));
}

void NdlrAudioProcessorEditor::placeLfoRate (size_t lfo)
{
    // MODE occupe la gauche de la ligne : la vitesse et sa valeur partagent
    // l'emplacement du menu DIV, affiché à leur place en SYNC.
    const auto division = modLfoDivision[lfo].getBounds();
    placeSliderUnderLabel (modLfoTabLabels[lfo][1], modLfoRate[lfo],
                           division.withY (division.getY() - 6).withHeight (30));
}

void NdlrAudioProcessorEditor::updateLfoLabels (int lfo)
{
    const auto n = static_cast<size_t> (lfo);
    auto& labels = modLfoTabLabels[n];
    const auto percent = [] (const juce::String& name, const juce::Slider& slider)
    { return name + "  " + juce::String (juce::roundToInt (slider.getValue())) + " %"; };
    const auto pattern = modLfoLength[n].isVisible();
    labels[1].setText ("RATE  " + juce::String (modLfoRate[n].getValue(), 2) + " Hz",
                       juce::dontSendNotification);
    labels[3].setText (percent ("PROBABILITY", modLfoProbability[n]), juce::dontSendNotification);
    labels[4].setText (pattern ? "LENGTH  " + juce::String (juce::roundToInt (modLfoLength[n].getValue()))
                               : percent ("PULSE WIDTH", modLfoPulseWidth[n]),
                       juce::dontSendNotification);
    labels[6].setText (percent ("AMPLITUDE", modLfoAmplitude[n]), juce::dontSendNotification);
    labels[9].setText (percent ("MOD PHASE", modLfoPhase[n]), juce::dontSendNotification);
}

void NdlrAudioProcessorEditor::updateLfoScope (int lfo)
{
    const auto n = static_cast<size_t> (lfo);
    auto& parameters = owner.getParameters();
    const auto value = [&parameters, prefix = "mod.lfo" + juce::String (lfo + 1) + "."] (const char* id)
    { return parameters.getRawParameterValue (prefix + id)->load(); };
    const auto shape = juce::roundToInt (value ("shape"));
    const auto probability = juce::roundToInt (value ("probability"));
    const auto synced = value ("sync") >= 0.5f;
    const auto states = owner.getLfoStates();
    const auto position = states[n].position;

    // Un cycle suffit, sauf si les cycles diffèrent entre eux. Avec un autre LFO
    // plus lent en MOD SOURCE, on montre si possible un cycle entier de celui-ci.
    auto cycles = shape == 6 ? 8 : probability > 0 && probability < 100 ? 4 : 1;
    const auto source = juce::roundToInt (value ("amplitudeSource"));
    if (source >= 1 && source <= 3 && source != lfo + 1 && value ("amplitude") > 0.0f)
        cycles = juce::jmax (cycles, static_cast<int> (std::ceil (juce::jmin (8.0,
            owner.getLfoPeriodSeconds (source - 1) / owner.getLfoPeriodSeconds (lfo) - 0.001))));
    const auto firstCycle = std::floor (position / cycles) * cycles;

    ndlr::ui::LfoScope::Curve curve;
    for (auto index = 0; index < ndlr::ui::LfoScope::numSamples; ++index)
    {
        const auto at = (static_cast<double> (index) + 0.5) * cycles / ndlr::ui::LfoScope::numSamples;
        const auto sample = static_cast<size_t> (index);
        curve.values[sample] = owner.getLfoPreviewLevel (lfo, firstCycle + at, true, states);
        curve.shape[sample] = owner.getLfoPreviewLevel (lfo, firstCycle + at, false, states);
    }

    const auto compact = [] (double number, int decimals)
    {
        auto text = juce::String (number, decimals);
        if (text.containsChar ('.')) text = text.trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
        return text;
    };
    const auto bars = std::pow (2.0, 6 - juce::roundToInt (value ("division")));
    const auto seconds = owner.getLfoPeriodSeconds (lfo);
    const auto cycleName = synced ? modLfoDivision[n].getText()
                                  : juce::String (value ("rate"), 2) + " Hz";
    curve.title = cycles > 1 ? juce::String (cycles) + " x " + cycleName : cycleName;
    curve.duration = seconds >= 1.0 ? compact (seconds, 2) + " s"
                                    : compact (seconds * 1000.0, 0) + " ms";
    if (cycles > 1 || shape >= 7)
    {
        // Une case par cycle, ou par pas de pattern.
        curve.labelsInCells = true;
        const auto cells = cycles > 1 ? cycles
            : juce::jlimit (1, 16, juce::roundToInt (value ("length")));
        for (auto cell = 1; cell <= cells; ++cell) curve.gridLabels.add (juce::String (cell));
    }
    else
    {
        const auto beats = synced && bars < 4.0;
        const auto total = ! synced ? (seconds >= 1.0 ? seconds : seconds * 1000.0)
                         : beats ? bars * 4.0 : bars;
        for (auto quarter = 0; quarter <= 4; ++quarter)
            curve.gridLabels.add (compact (total * quarter / 4.0, synced || seconds >= 1.0 ? 2 : 1));
        curve.duration = (! synced ? juce::String() : beats ? juce::String ("beats  |  ")
                                                            : juce::String ("bars  |  ")) + curve.duration;
    }
    modLfoScopes[n].setCurve (curve, modLfoShape[n].findColour (juce::ComboBox::textColourId));
    // À l'arrêt, un LFO SYNC attend sur la courbe qui sera jouée.
    const auto level = synced && ! owner.isModulationTransportRunning()
        ? owner.getLfoPreviewLevel (lfo, position, true, states) : states[n].level;
    modLfoScopes[n].setPlayhead (static_cast<float> ((position - firstCycle) / cycles), level);
}

void NdlrAudioProcessorEditor::layoutLfoTabs()
{
    for (size_t lfo = 0; lfo < 3; ++lfo)
        layoutLfoPage (lfo);

    auto perlinArea = perlinTabPage.getLocalBounds().reduced (10, 8);
    const auto displayWidth = juce::jmin (145, perlinArea.getWidth() / 3);
    perlinDisplay.setBounds (perlinArea.removeFromLeft (displayWidth).reduced (2));
    perlinArea.removeFromLeft (6);
    const auto profilesWidth = juce::jmin (140, perlinArea.getWidth() * 2 / 5);
    perlinProfiles.setBounds (perlinArea.removeFromLeft (profilesWidth).reduced (2));
    perlinArea.removeFromLeft (6);

    auto perlinToggleRow = perlinArea.removeFromTop (30);
    const auto toggleWidth = juce::jmax (42, perlinToggleRow.getWidth() / 3);
    perlinOn.setBounds (perlinToggleRow.removeFromLeft (toggleWidth).reduced (2, 3));
    perlinM1.setBounds (perlinToggleRow.removeFromLeft (toggleWidth).reduced (2, 3));
    perlinM2.setBounds (perlinToggleRow.removeFromLeft (toggleWidth).reduced (2, 3));

    const auto perlinRowHeight = juce::jmax (32, perlinArea.getHeight() / 4);
    for (auto index = 0; index < 7; ++index)
    {
        const auto row = index / 2;
        const auto column = index % 2;
        auto cell = juce::Rectangle<int> (perlinArea.getX() + column * perlinArea.getWidth() / 2,
                                          perlinArea.getY() + row * perlinRowHeight,
                                          perlinArea.getWidth() / 2, perlinRowHeight).reduced (2, 1);
        placeSliderUnderLabel (perlinLabels[static_cast<size_t> (index)],
                               perlinControls[static_cast<size_t> (index)], cell);
    }

    // Harmony Seq : réglages en haut, accords en bas.
    auto seqArea = harmonySeqTabPage.getLocalBounds().reduced (10, 8);
    layoutHarmonyDisplay();
    seqArea.setTop (harmonySeqTopRowY - 2);
    auto seqToggleRow = seqArea.removeFromTop (28);
    harmonySeqOn.setBounds (seqToggleRow.removeFromLeft (56).reduced (2, 2));
    harmonySeqHold.setBounds (seqToggleRow.removeFromLeft (64).reduced (2, 2));
    for (auto column = 0; column < 4; ++column)
    {
        // Une ligne : DIV STEPS PULSES ROT.
        const auto n = static_cast<size_t> (column);
        auto cell = juce::Rectangle<int> (seqArea.getX() + column * seqArea.getWidth() / 4, seqArea.getY(),
                                          seqArea.getWidth() / 4, 38).reduced (2, 0);
        harmonySeqLabels[n].setBounds (cell.removeFromTop (14));
        harmonySeqControls[n].setBounds (cell);
    }
    layoutHarmonicEngineTopRow();
    layoutHarmonicEngineGrid();
    layoutHarmonyStepSequencer();
}

void NdlrAudioProcessorEditor::layoutHarmonyDisplay()
{
    // Accords de Harmonic Engine 2, en bas de la page.
    constexpr auto height = 62;
    harmonySeqView.setBounds (8, harmonySeqTabPage.getHeight() - 5 - height,
                              harmonySeqTabPage.getWidth() - 16, height);
}

void NdlrAudioProcessorEditor::layoutHarmonicEngineTopRow()
{
    // ON, HOLD, LOOP, LIKE, DISLIKE, MEMORY et le menu d'algorithme.
    const auto y = harmonySeqOn.getY();
    const auto height = harmonySeqOn.getHeight();
    harmonySeqOn.setSize (56, height);
    harmonySeqHold.setBounds (harmonySeqOn.getRight(), y, 64, height);
    auto row = juce::Rectangle<int> (harmonySeqHold.getRight() + 2, y, 0, height)
                   .withRight (harmonySeqView.getRight());
    harmonicControls[harmonicLoopIndex].setBounds (row.removeFromLeft (76));
    harmonicLabels[harmonicLoopIndex].setBounds (
        harmonicControls[harmonicLoopIndex].getBounds().translated (0, -18).withHeight (18));
    row.removeFromLeft (4);
    harmonySeqAlgorithm.setBounds (row.removeFromRight (128));
    row.removeFromRight (2);
    // Largeurs selon la longueur des textes : LIKE est le plus court.
    const auto available = row.getWidth();
    harmonicLike.setBounds (row.removeFromLeft (available * 26 / 100).reduced (1, 0));
    harmonicDislike.setBounds (row.removeFromLeft (available * 34 / 100).reduced (1, 0));
    harmonicMemory.setBounds (row.reduced (1, 0));
}

void NdlrAudioProcessorEditor::layoutHarmonicEngineGrid()
{
    // Deux rangées pleines de six réglages, alignées sur la ligne DIV .. ROT. En haut, le
    // choix des accords ; en bas, la structure puis l'apprentissage.
    constexpr auto columns = 6, gap = 8, labelHeight = 14;
    static constexpr std::array<int, 12> order {
        0, 1, 2, 3, 4, 5,       // TENSION CHROMA COMPLEX PREDICT VOICE LD ADAPT
        6, 7, 11, 8, 9, 10 };   // DIVERSITY PHRASE SEED INFLUENCE LEARN FORGET
    const auto left = harmonySeqControls[0].getX();
    const auto width = juce::jmax (harmonySeqControls[3].getRight(),
                                   harmonySeqView.getRight() - 2) - left;
    const auto firstRow = harmonySeqControls[0].getBottom();
    const auto rowHeight = juce::jlimit (30, 40, (harmonySeqView.getY() - 4 - firstRow) / 2);
    for (auto cell = 0; cell < static_cast<int> (order.size()); ++cell)
    {
        const auto n = static_cast<size_t> (order[static_cast<size_t> (cell)]);
        const auto x = left + (cell % columns) * (width + gap) / columns;
        const auto right = left + (cell % columns + 1) * (width + gap) / columns - gap;
        const auto y = firstRow + (cell / columns) * rowHeight;
        harmonicLabels[n].setBounds (x, y, right - x, labelHeight);
        harmonicControls[n].setBounds (x, y + labelHeight, right - x, ndlr::ui::incDecButtonSize);
        ndlr::ui::standardiseIncDecSliders (harmonicControls[n]);
    }
}

void NdlrAudioProcessorEditor::layoutHarmonyStepSequencer()
{
    // COPY, PASTE et CLEAR entre ON et le menu (HOLD n'existe que pour
    // Harmonic Engine 2) ; les pas sous DIV .. ROT.
    auto row = harmonySeqHold.getBounds()
                   .withRight (harmonySeqAlgorithm.getX() - 2);
    const auto width = row.getWidth() / 3;
    for (auto* button : { &harmonyStepCopy, &harmonyStepPaste, &harmonyStepClear })
        button->setBounds (row.removeFromLeft (width).reduced (2, 0));
    const auto top = harmonySeqControls[0].getBottom() + 8;
    harmonyStepGrid.setBounds (harmonySeqView.getX(), top, harmonySeqView.getWidth(),
                               juce::jmax (40, harmonySeqTabPage.getHeight() - 5 - top));
}

ndlr::sequencer::PanelChord NdlrAudioProcessorEditor::panelChord() const
{
    const auto value = [this] (const char* id)
    { return juce::roundToInt (owner.getParameters().getRawParameterValue (id)->load()); };
    const auto mode = value ("harmony.colourMode");
    return { juce::jlimit (0, 6, value ("harmony.degree") - 1), mode,
             value (mode == ndlr::harmony::colourModeChromatic ? "harmony.chromaticType" : "harmony.type"),
             value ("harmony.eleventh") != 0 };
}

void NdlrAudioProcessorEditor::selectHarmonyStep (int step)
{
    selectedHarmonyStep = step;
    updateHarmonyScaleTarget();
    if (step < 0)
        return;
    // Le panneau Harmony prend la couleur du pas : la modifier modifie le pas.
    // La roue ne le suit qu'à l'arrêt, pour ne pas changer l'accord entendu.
    const auto set = [this] (const char* id, int value)
    {
        if (auto* parameter = owner.getParameters().getParameter (id))
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (static_cast<float> (value)));
    };
    const auto code = owner.getHarmonySequencerSettings().chords[static_cast<size_t> (step)];
    if (ndlr::sequencer::isPanelChord (code))
    {
        const auto chord = ndlr::sequencer::panelChordOf (code);
        set ("harmony.colourMode", chord.colourMode);
        set (chord.colourMode == ndlr::harmony::colourModeChromatic ? "harmony.chromaticType"
                                                                    : "harmony.type", chord.type);
        set ("harmony.eleventh", chord.eleventh ? 1 : 0);
    }
    if (ndlr::sequencer::isStepChord (code) && ! owner.getEngine().isTransportRunning())
        set ("harmony.degree", ndlr::sequencer::stepDegree (code) + 1);
    auto colour = panelChord();
    colour.degree = 0;
    editedHarmonyColour = ndlr::sequencer::encodePanelChord (colour);
}

void NdlrAudioProcessorEditor::writeSelectedHarmonyStep (int degree)
{
    const auto settings = owner.getHarmonySequencerSettings();
    if (settings.useHarmonicEngine || selectedHarmonyStep < 0 || selectedHarmonyStep >= settings.steps)
        return;
    auto chord = panelChord();
    chord.degree = 0;
    editedHarmonyColour = ndlr::sequencer::encodePanelChord (chord);
    chord.degree = juce::jlimit (0, 6, degree);
    auto chords = settings.chords;
    auto& code = chords[static_cast<size_t> (selectedHarmonyStep)];
    // Le pas garde sa tonalité et sa gamme.
    code = ndlr::sequencer::hasOwnTonality (code)
        ? ndlr::sequencer::withTonality (ndlr::sequencer::encodePanelChord (chord),
                                         ndlr::sequencer::stepRoot (code), ndlr::sequencer::stepScale (code))
        : ndlr::sequencer::encodePanelChord (chord);
    owner.setHarmonySteps (chords);
}

void NdlrAudioProcessorEditor::writeSelectedHarmonyTonality (int root, int scale)
{
    // Tonalité et gamme du pas sélectionné ; -1 : inchangée. Un pas vide prend
    // l'accord du panneau.
    if (selectedHarmonyStep < 0)
        return;
    const auto index = static_cast<size_t> (selectedHarmonyStep);
    if (! ndlr::sequencer::isStepChord (owner.getHarmonySequencerSettings().chords[index]))
        writeSelectedHarmonyStep (panelChord().degree);
    auto chords = owner.getHarmonySequencerSettings().chords;
    auto& code = chords[index];
    if (! ndlr::sequencer::isStepChord (code))
        return;
    const auto value = [this] (const char* id)
    { return juce::roundToInt (owner.getParameters().getRawParameterValue (id)->load()); };
    const auto panelRoot = value ("harmony.root");
    const auto panelScale = value ("harmony.scale");
    const auto own = ndlr::sequencer::hasOwnTonality (code);
    if (root < 0) root = own ? ndlr::sequencer::stepRoot (code) : panelRoot;
    if (scale < 0) scale = own ? ndlr::sequencer::stepScale (code) : panelScale;
    // Revenu à la tonalité et à la gamme générales, le pas les suit de nouveau.
    code = root == panelRoot && scale == panelScale
        ? ndlr::sequencer::baseChord (code) : ndlr::sequencer::withTonality (code, root, scale);
    owner.setHarmonySteps (chords);
}

void NdlrAudioProcessorEditor::updateHarmonyScaleTarget()
{
    // SCALES règle le pas sélectionné, sinon la gamme générale.
    const auto editsStep = selectedHarmonyStep >= 0;
    if (editsStep == (harmonyScaleAttachment == nullptr))
        return;
    harmonyScale.onChange = nullptr;
    if (editsStep)
    {
        harmonyScaleAttachment.reset();
        harmonyScale.onChange = [this]
        { writeSelectedHarmonyTonality (-1, harmonyScale.getSelectedItemIndex()); };
    }
    else
        harmonyScaleAttachment = std::make_unique<ComboAttachment> (
            owner.getParameters(), "harmony.scale", harmonyScale);
}

void NdlrAudioProcessorEditor::copyHarmonySteps()
{
    // Le pas sélectionné, sinon tous les accords de la séquence.
    const auto settings = owner.getHarmonySequencerSettings();
    std::vector<int> copied;
    for (auto step = 0; step < settings.steps; ++step)
        if (selectedHarmonyStep < 0 || step == selectedHarmonyStep)
            if (const auto code = settings.chords[static_cast<size_t> (step)]; ndlr::sequencer::isStepChord (code))
                copied.push_back (code);
    if (! copied.empty())
        harmonyClipboard = std::move (copied);
}

void NdlrAudioProcessorEditor::updateHarmonicSelection()
{
    const auto& engine = owner.getEngine();
    const auto settings = owner.getHarmonySequencerSettings();
    const auto locked = engine.getHarmonicLoopPosition() >= 0;
    std::vector<int> codes;
    if (settings.enabled && settings.useHarmonicEngine)
    {
        if (locked)
        {
            const auto loop = engine.getHarmonicLoop();
            codes.assign (loop.begin(), loop.begin() + juce::jlimit (
                0, static_cast<int> (loop.size()), settings.harmonicLoop));
        }
        else if (const auto current = engine.getSequencerEngineChord(); ndlr::harmonic::isValidChord (current))
        {
            codes.push_back (current);
            for (auto i = 0; i < ndlr::sequencer::previewLength - 1; ++i)
                codes.push_back (engine.getSequencerPreview (i));
        }
    }
    harmonicSelection.update (std::move (codes), locked ? 0 : engine.getSequencerOutput().counter, locked);
}

void NdlrAudioProcessorEditor::pasteHarmonySteps()
{
    if (harmonyClipboard.empty())
        return;
    auto settings = owner.getHarmonySequencerSettings();
    const auto count = static_cast<int> (harmonyClipboard.size());
    const auto start = selectedHarmonyStep >= 0 && selectedHarmonyStep < settings.steps ? selectedHarmonyStep : 0;
    const auto set = [this] (const char* id, int value)
    {
        if (auto* parameter = owner.getParameters().getParameter (id))
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (static_cast<float> (value)));
    };
    // La séquence s'allonge pour contenir les accords. Si Harmonic Engine 2
    // changeait d'accord à chaque pas, il continue.
    if (start + count > settings.steps)
    {
        const auto everyStep = settings.pulses >= settings.steps;
        settings.steps = juce::jmin (ndlr::sequencer::maxSteps, start + count);
        set ("harmonySeq.steps", settings.steps);
        if (everyStep)
            set ("harmonySeq.pulses", settings.steps);
    }
    auto next = size_t { 0 };
    for (auto step = start; step < settings.steps && next < harmonyClipboard.size(); ++step)
        settings.chords[static_cast<size_t> (step)] = harmonyClipboard[next++];
    owner.setHarmonySteps (settings.chords);
    if (selectedHarmonyStep >= 0)
        selectHarmonyStep (selectedHarmonyStep);
}

void NdlrAudioProcessorEditor::showClearHarmonyStepsMenu()
{
    juce::PopupMenu menu;
    const auto step = selectedHarmonyStep;
    menu.addItem (step >= 0 ? "Clear step " + juce::String (step + 1) : juce::String ("Clear selected step"),
                  step >= 0, false, [this, step]
                  {
                      auto chords = owner.getHarmonySequencerSettings().chords;
                      chords[static_cast<size_t> (step)] = ndlr::sequencer::emptyStep;
                      owner.setHarmonySteps (chords);
                  });
    menu.addItem ("Clear all steps", [this] { owner.setHarmonySteps (ndlr::sequencer::emptySteps()); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (harmonyStepClear));
}

void NdlrAudioProcessorEditor::showHarmonicMemoryMenu()
{
    const auto count = owner.getEngine().getHarmonicMemory().count();
    juce::PopupMenu menu;
    menu.addSectionHeader (juce::String (count) + (count == 1 ? " learned transition" : " learned transitions"));
    menu.addItem ("Teach a progression...", [this] { teachHarmonicProgression(); });
    menu.addSeparator();
    menu.addItem ("Load profile (JSON)...", [this] { chooseHarmonicProfile (false); });
    menu.addItem ("Save profile (JSON)...", count > 0, false, [this] { chooseHarmonicProfile (true); });
    menu.addSeparator();
    menu.addItem ("Clear memory", count > 0, false, [this] { owner.clearHarmonicMemory(); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (harmonicMemory));
}

void NdlrAudioProcessorEditor::teachHarmonicProgression()
{
    juce::StringArray lines;
    for (auto mode = 0; mode < 2; ++mode)
    {
        juce::StringArray ids;
        for (auto index = 0; index < ndlr::harmonic::degreeCount (mode); ++index)
            ids.add (ndlr::harmonic::pools[static_cast<size_t> (mode)][static_cast<size_t> (index)].id);
        lines.add ((mode == 0 ? "Major: " : "Minor: ") + ids.joinIntoString ("  "));
    }
    auto* window = new juce::AlertWindow ("Teach a progression",
        "Degrees separated by spaces, for example: I vi ii V I\n\n" + lines.joinIntoString ("\n"),
        juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("degrees", {}, "Degrees");
    window->addComboBox ("mode", { "Major", "Minor" }, "Mode");
    window->getComboBoxComponent ("mode")->setSelectedItemIndex (harmonicMode, juce::dontSendNotification);
    window->addButton ("Teach", 1, juce::KeyPress { juce::KeyPress::returnKey });
    window->addButton ("Cancel", 0, juce::KeyPress { juce::KeyPress::escapeKey });
    const juce::Component::SafePointer<NdlrAudioProcessorEditor> safeThis { this };
    window->enterModalState (true, juce::ModalCallbackFunction::create ([safeThis, window] (int result)
    {
        if (result == 0 || safeThis == nullptr)
            return;
        if (! safeThis->owner.teachHarmonicProgression (window->getTextEditorContents ("degrees"),
                window->getComboBoxComponent ("mode")->getSelectedItemIndex()))
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Teach a progression",
                "Nothing was learned: use at least two degrees of the chosen mode, with the exact spelling.");
    }), true);
}

void NdlrAudioProcessorEditor::chooseHarmonicProfile (bool save)
{
    harmonicProfileChooser = std::make_unique<juce::FileChooser> (
        save ? "Save the learned profile" : "Load a learned profile",
        juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
            .getChildFile (save ? "NDLR harmonic profile.json" : ""), "*.json");
    const auto flags = save ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::warnAboutOverwriting
                            : juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
    harmonicProfileChooser->launchAsync (flags, [this, save] (const juce::FileChooser& chooser)
    {
        const auto file = chooser.getResult();
        if (file == juce::File {})
            return;
        if (! (save ? owner.saveHarmonicProfile (file) : owner.loadHarmonicProfile (file)))
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Harmonic Engine 2",
                save ? "The profile could not be saved."
                     : "This file is not a valid Harmonic Engine profile. The memory was not changed.");
    });
}

void NdlrAudioProcessorEditor::migrateToCompiledDefaultLayoutIfNeeded()
{
    // Le layout compile sert uniquement de point de depart. Un UILayout deja
    // sauvegarde appartient a l'utilisateur et ne doit jamais etre remplace
    // parce qu'une nouvelle compilation change l'empreinte de la ressource.
    constexpr auto migrationProperty = "compiledDefaultLayoutVersion";
    constexpr auto fingerprintProperty = "compiledDefaultLayoutFingerprint";
    constexpr auto currentVersion = 4;
    auto& state = owner.getParameters().state;
    const auto compiledFingerprint = layoutDebugOverlay.getCompiledDefaultLayoutFingerprint();
    if (state.getChildWithName ("UILayout").isValid())
    {
        state.setProperty (migrationProperty, currentVersion, nullptr);
        state.setProperty (fingerprintProperty, compiledFingerprint, nullptr);
        return;
    }

    if (! layoutDebugOverlay.installCompiledDefaultLayout (state))
        return;

    // Le layout embarque contient deja le resultat de toutes ces migrations.
    // Les marquer evite de recalculer et donc de deplacer ses elements.
    // Toute nouvelle migration de layout doit etre ajoutee ici lorsque
    // ndlr-state est mis a jour, sinon elle se rejoue au premier lancement.
    state.setProperty ("topLevelTabsLayoutVersion", 4, nullptr);
    state.setProperty ("generatorsTabsLayoutVersion", 2, nullptr);
    state.setProperty ("lfoTabsMirroredFromLfo1Version", 6, nullptr);
    state.setProperty ("lfoTabsInPanelHeaderVersion", 1, nullptr);
    state.setProperty ("lfoStartModeLayoutVersion", 1, nullptr);
    state.setProperty ("motif1MirroredFromMotif2Version", 1, nullptr);
    state.setProperty ("motifLengthsInPatternEditorVersion", 2, nullptr);
    state.setProperty ("harmonyMidiChannelsInHeaderVersion", 1, nullptr);
    state.setProperty ("midiClockControlsInHeaderVersion", 1, nullptr);
    state.setProperty ("motifSourceButtonsVersion", 1, nullptr);
    state.setProperty ("motifRegisterMenuVersion", 1, nullptr);
    state.setProperty ("rhythmModeButtonsVersion", 1, nullptr);
    state.setProperty ("padCompactVoicingLayoutVersion", 5, nullptr);
    state.setProperty ("patternEditorInGeneratorsVersion", 1, nullptr);
    state.setProperty ("allNotesOffRedVersion", 1, nullptr);
    state.setProperty ("dronePatternGridLayoutVersion", 2, nullptr);
    state.setProperty ("loadButtonsRemovedVersion", 1, nullptr);
    state.setProperty ("droneSourceButtonsVersion", 1, nullptr);
    state.setProperty ("padVoiceLeadingButtonVersion", 1, nullptr);
    state.setProperty ("harmonySeqGreenVersion", 1, nullptr);
    state.setProperty ("harmonicEngineLayoutVersion", 3, nullptr);
    state.setProperty ("harmonyStepLayoutVersion", 4, nullptr);
    state.setProperty ("lfoScopeLayoutVersion", 1, nullptr);
    state.setProperty ("modMatrixWideLayoutVersion", 1, nullptr);
    state.setProperty ("incDecButtonsVersion", 1, nullptr);
    state.setProperty ("perlinSliderLayoutVersion", 1, nullptr);
    state.setProperty ("lfoSliderLayoutVersion", 1, nullptr);
    state.setProperty ("velocitySliderLayoutVersion", 2, nullptr);
    state.setProperty ("motifCompactLayoutVersion", 1, nullptr);
    state.setProperty (migrationProperty, currentVersion, nullptr);
    state.setProperty (fingerprintProperty, compiledFingerprint, nullptr);
}

void NdlrAudioProcessorEditor::confirmLayoutReset()
{
    const juce::Component::SafePointer<NdlrAudioProcessorEditor> safeThis { this };
    juce::AlertWindow::showAsync (
        juce::MessageBoxOptions()
            .withIconType (juce::MessageBoxIconType::WarningIcon)
            .withTitle (juce::String::fromUTF8 ("R\xc3\xa9initialiser le layout"))
            .withMessage (juce::String::fromUTF8 (
                "La disposition d'origine de cette version remplacera la v\xc3\xb4tre. "
                "Les r\xc3\xa9glages, les motifs et le MIDI ne changent pas."))
            .withButton (juce::String::fromUTF8 ("R\xc3\xa9initialiser"))
            .withButton ("Annuler")
            .withAssociatedComponent (this),
        [safeThis] (int result)
        {
            if (result == 1 && safeThis != nullptr)
                safeThis->resetLayoutToCompiledDefault();
        });
}

void NdlrAudioProcessorEditor::resetLayoutToCompiledDefault()
{
    auto& state = owner.getParameters().state;
    if (! layoutDebugOverlay.installCompiledDefaultLayout (state))
        return;

    // Comme au demarrage : les editeurs partages reprennent la couleur du
    // motif affiche, et DESTINATION suit la presence des controles MIDI CC.
    ensureGeneratorContainersAreVisible();
    if (const auto visibleTab = generatorTabs.getCurrentTabIndex();
        visibleTab == 0 || visibleTab == 1)
        selectMotif (visibleTab);
    updateModMidiCcLayout();
    layoutDebugOverlay.saveLayout (state);
    exportLayoutForNextBuild (state);
    layoutDebugOverlay.clearSelection();
}

void NdlrAudioProcessorEditor::migrateTabsOutOfParentPanelsIfNeeded()
{
    // Generator Tabs et LFO Tabs sont maintenant des composants racine. Les
    // anciens layouts stockaient leurs positions relativement a deux panneaux
    // parents : reprendre le rectangle global de ces panneaux conserve
    // exactement les deux zones tout en supprimant leur cadre superflu.
    constexpr auto migrationProperty = "topLevelTabsLayoutVersion";
    constexpr auto currentVersion = 4;
    auto& state = owner.getParameters().state;
    const auto previousVersion = static_cast<int> (
        state.getProperty (migrationProperty, 0));
    if (previousVersion >= currentVersion)
        return;

    const auto savedBounds = [&state] (const juce::String& targetName)
    {
        if (const auto savedLayout = state.getChildWithName ("UILayout"); savedLayout.isValid())
            for (auto item : savedLayout)
                if (item["id"].toString() == targetName)
                    return juce::Rectangle<int> {
                        static_cast<int> (item["x"]), static_cast<int> (item["y"]),
                        static_cast<int> (item["w"]), static_cast<int> (item["h"])
                    };
        return juce::Rectangle<int> {};
    };

    auto generatorBounds = savedBounds ("Generators");
    if (generatorBounds.isEmpty() && previousVersion == 0)
    {
        for (const auto& panelName : { juce::String { "Motif 1" },
                                       juce::String { "Motif 2" },
                                       juce::String { "Drone" },
                                       juce::String { "Pad" } })
        {
            const auto panelBounds = savedBounds (panelName);
            if (! panelBounds.isEmpty())
                generatorBounds = generatorBounds.isEmpty()
                    ? panelBounds : generatorBounds.getUnion (panelBounds);
        }
    }
    if (! generatorBounds.isEmpty())
        generatorTabs.setBounds (generatorBounds);

    if (const auto lfoBounds = savedBounds ("LFO Panel"); ! lfoBounds.isEmpty())
        lfoTabs.setBounds (lfoBounds);

    // La V1 appelait layoutLfoTabs() après le redimensionnement du conteneur,
    // écrasant ainsi les positions sauvegardées. Répare uniquement les états
    // passés par cette version fautive ; une première migration conserve, elle,
    // chaque position personnalisée déjà présente dans le projet.
    if (previousVersion == 1)
    {
        for (auto lfo = 0; lfo < 3; ++lfo)
        {
            const auto n = static_cast<size_t> (lfo);
            for (auto& label : modLfoTabLabels[n])
                layoutDebugOverlay.restoreTargetFromCompiledDefault (label);
            for (auto* component : std::array<juce::Component*, 12> {
                     &modLfoShape[n], &modLfoRate[n], &modLfoDivision[n],
                     &modLfoMode[n], &modLfoProbability[n], &modLfoPulseWidth[n],
                     &modLfoLength[n], &modLfoPhase[n],
                     &modLfoAmplitudeSource[n], &modLfoAmplitude[n],
                     &modLfoAmplitudeCcNumber[n], &modLfoAmplitudeCcChannel[n] })
                layoutDebugOverlay.restoreTargetFromCompiledDefault (*component);
        }
        for (auto index = 0; index < 7; ++index)
        {
            const auto n = static_cast<size_t> (index);
            layoutDebugOverlay.restoreTargetFromCompiledDefault (perlinControls[n]);
            layoutDebugOverlay.restoreTargetFromCompiledDefault (perlinLabels[n]);
        }
        for (auto* component : std::array<juce::Component*, 5> {
                 &perlinDisplay, &perlinProfiles, &perlinOn, &perlinM1, &perlinM2 })
            layoutDebugOverlay.restoreTargetFromCompiledDefault (*component);
        for (auto* component : std::array<juce::Component*, 3> {
                 &harmonySeqView, &harmonySeqOn, &harmonySeqHold })
            layoutDebugOverlay.restoreTargetFromCompiledDefault (*component);
        for (auto& component : harmonySeqControls)
            layoutDebugOverlay.restoreTargetFromCompiledDefault (component);
        for (auto& component : harmonySeqLabels)
            layoutDebugOverlay.restoreTargetFromCompiledDefault (component);
    }

    state.setProperty ("generatorsTabsLayoutVersion", 2, nullptr);
    state.setProperty ("lfoTabsInPanelHeaderVersion", 1, nullptr);
    state.setProperty (migrationProperty, currentVersion, nullptr);
    layoutDebugOverlay.saveLayout (state);
}

void NdlrAudioProcessorEditor::mirrorLfo2And3LayoutFromLfo1IfNeeded()
{
    // Migration ponctuelle : recopie vers LFO 2 et 3 la geometrie, la couleur
    // et les attributs +/- sauvegardes pour LFO 1. Une fois la copie effectuee,
    // chaque onglet redevient une cible de layout independante.
    constexpr auto migrationProperty = "lfoTabsMirroredFromLfo1Version";
    constexpr auto currentVersion = 6;
    auto& state = owner.getParameters().state;
    if (static_cast<int> (state.getProperty (migrationProperty, 0)) >= currentVersion)
        return;

    for (auto destination = 1; destination < 3; ++destination)
    {
        const auto n = static_cast<size_t> (destination);
        for (auto label = 0; label < 10; ++label)
            layoutDebugOverlay.copyTargetLayout (
                modLfoTabLabels[0][static_cast<size_t> (label)],
                modLfoTabLabels[n][static_cast<size_t> (label)]);

        layoutDebugOverlay.copyTargetLayout (modLfoShape[0], modLfoShape[n]);
        layoutDebugOverlay.copyTargetLayout (modLfoRate[0], modLfoRate[n]);
        layoutDebugOverlay.copyTargetLayout (modLfoDivision[0], modLfoDivision[n]);
        layoutDebugOverlay.copyTargetLayout (modLfoMode[0], modLfoMode[n]);
        layoutDebugOverlay.copyTargetLayout (modLfoProbability[0], modLfoProbability[n]);
        layoutDebugOverlay.copyTargetLayout (modLfoPulseWidth[0], modLfoPulseWidth[n]);
        layoutDebugOverlay.copyTargetLayout (modLfoLength[0], modLfoLength[n]);
        layoutDebugOverlay.copyTargetLayout (modLfoPhase[0], modLfoPhase[n]);
        layoutDebugOverlay.copyTargetLayout (modLfoAmplitudeSource[0], modLfoAmplitudeSource[n]);
        layoutDebugOverlay.copyTargetLayout (modLfoAmplitude[0], modLfoAmplitude[n]);
        layoutDebugOverlay.copyTargetLayout (modLfoAmplitudeCcNumber[0], modLfoAmplitudeCcNumber[n]);
        layoutDebugOverlay.copyTargetLayout (modLfoAmplitudeCcChannel[0], modLfoAmplitudeCcChannel[n]);
    }

    state.setProperty (migrationProperty, currentVersion, nullptr);
    layoutDebugOverlay.saveLayout (state);
}

void NdlrAudioProcessorEditor::migrateLfoStartModeControlsIfNeeded()
{
    constexpr auto migrationProperty = "lfoStartModeLayoutVersion";
    constexpr auto currentVersion = 1;
    auto& state = owner.getParameters().state;
    if (static_cast<int> (state.getProperty (migrationProperty, 0)) >= currentVersion)
        return;

    for (auto i = 0; i < 3; ++i)
    {
        const auto n = static_cast<size_t> (i);
        auto bounds = modLfoMode[n].getBounds();
        if (bounds.isEmpty())
            bounds = { 48, 72, 112, 24 };

        auto availableWidth = lfoTabPages[n].getWidth() - bounds.getX() - 8;
        const auto rateX = juce::jmin (modLfoRate[n].getX(), modLfoDivision[n].getX());
        if (rateX > bounds.getX())
            availableWidth = juce::jmin (availableWidth, rateX - bounds.getX() - 4);
        bounds.setWidth (juce::jmax (bounds.getWidth(),
            juce::jmin (112, juce::jmax (72, availableWidth))));
        bounds.setHeight (juce::jmax (22, bounds.getHeight()));
        modLfoMode[n].setBounds (bounds);
    }

    state.setProperty (migrationProperty, currentVersion, nullptr);
    layoutDebugOverlay.saveLayout (state);
}

void NdlrAudioProcessorEditor::migrateLfoScopeLayoutIfNeeded()
{
    // Place une fois l'aperçu et les boutons +/- uniformes. Chaque élément reste
    // ensuite modifiable en mode Layout.
    constexpr auto migrationProperty = "lfoScopeLayoutVersion";
    constexpr auto currentVersion = 1;
    auto& state = owner.getParameters().state;
    if (static_cast<int> (state.getProperty (migrationProperty, 0)) >= currentVersion)
        return;

    for (size_t lfo = 0; lfo < 3; ++lfo)
        layoutLfoPage (lfo);

    state.setProperty (migrationProperty, currentVersion, nullptr);
    layoutDebugOverlay.saveLayout (state);
}

std::vector<std::pair<juce::Component*, juce::Component*>> NdlrAudioProcessorEditor::motifLayoutPairs()
{
    // Chaque élément de Motif 1 avec son équivalent dans Motif 2.
    std::vector<std::pair<juce::Component*, juce::Component*>> pairs {
        { &motif1, &motif2 }, { &motif1On, &motif2On },
        { &motif1Register, &motif2Register }, { &motif1Humanize, &motif2Humanize },
        { &motif1Accent, &motif2Accent }, { &motif1Variation, &motif2Variation },
        { &motif1Velocity, &motif2Velocity }, { &motif1Channel, &motif2Channel },
        { &patternTypeLabel, &motif2PatternTypeLabel }, { &positionLabel, &motif2PositionLabel },
        { &humanizeLabel, &motif2HumanizeLabel }, { &accentLabel, &motif2AccentLabel },
        { &variationLabel, &motif2VariationLabel }, { &velocityLabel, &motif2VelocityLabel },
        { &channelLabel, &motif2ChannelLabel }
    };
    for (size_t index = 0; index < motif1PatternTypeButtons.size(); ++index)
        pairs.emplace_back (&motif1PatternTypeButtons[index], &motif2PatternTypeButtons[index]);
    return pairs;
}

void NdlrAudioProcessorEditor::migrateMotifCompactLayoutIfNeeded()
{
    // Motif 2 reprend une fois la disposition de Motif 1, puis leur panneau
    // s'ajuste à son contenu et laisse la place au Pattern Editor.
    constexpr auto migrationProperty = "motifCompactLayoutVersion";
    auto& state = owner.getParameters().state;
    if (static_cast<int> (state.getProperty (migrationProperty, 0)) >= 1)
        return;

    const auto pairs = motifLayoutPairs();
    // Des motifs différents : Motif 1 a été réorganisé en mode Layout, on le garde.
    if (std::all_of (pairs.begin(), pairs.end(), [] (const auto& pair)
                     { return pair.first->getBounds() == pair.second->getBounds(); }))
    {
        variationLabel.setBounds (16, 40, 80, 24);
        motif1Variation.setBounds (96, 40, 152, 24);
        humanizeLabel.setBounds (360, 40, 72, 24);
        motif1Humanize.setBounds (432, 40, 96, 24);
        accentLabel.setBounds (16, 72, 56, 24);
        motif1Accent.setBounds (80, 72, 168, 24);
        positionLabel.setBounds (360, 72, 72, 24);
        motif1Register.setBounds (432, 72, 96, 24);
        patternTypeLabel.setBounds (16, 104, 64, 24);
        motif1PatternTypeButtons[0].setBounds (80, 104, 144, 24);
        motif1PatternTypeButtons[1].setBounds (224, 104, 152, 24);
        motif1PatternTypeButtons[2].setBounds (376, 104, 152, 24);
    }

    auto contentBottom = 0;
    for (const auto& pair : pairs)
        if (pair.first != &motif1)
            contentBottom = juce::jmax (contentBottom, pair.first->getBottom());
    motif1.setSize (motif1.getWidth(), contentBottom + 8);
    for (const auto& [first, second] : pairs)
        layoutDebugOverlay.copyTargetLayout (*first, *second, false);

    const auto previousHeight = patternEditorPanel.getHeight();
    patternEditorPanel.setBounds (patternEditorPanel.getBounds().withTop (motif1.getBottom() + 8));
    patternDisplay.setSize (patternDisplay.getWidth(),
                            patternDisplay.getHeight() + patternEditorPanel.getHeight() - previousHeight);
    state.setProperty (migrationProperty, 1, nullptr);
    layoutDebugOverlay.saveLayout (state);
}

void NdlrAudioProcessorEditor::mirrorMotif1LayoutFromMotif2IfNeeded()
{
    // M2 is the reference layout requested by the user. Copy its geometry and
    // +/- attributes once, while preserving each motif's own accent colour.
    // Afterwards both layouts remain independently editable in Layout mode.
    constexpr auto migrationProperty = "motif1MirroredFromMotif2Version";
    constexpr auto currentVersion = 1;
    auto& state = owner.getParameters().state;
    if (static_cast<int> (state.getProperty (migrationProperty, 0)) >= currentVersion)
        return;

    for (const auto& [first, second] : motifLayoutPairs())
        layoutDebugOverlay.copyTargetLayout (*second, *first, false);

    state.setProperty (migrationProperty, currentVersion, nullptr);
    layoutDebugOverlay.saveLayout (state);
}

void NdlrAudioProcessorEditor::migrateMotifLengthsToPatternEditorIfNeeded()
{
    constexpr auto migrationProperty = "motifLengthsInPatternEditorVersion";
    auto& state = owner.getParameters().state;
    if (static_cast<int> (state.getProperty (migrationProperty, 0)) >= 2)
        return;

    auto patternArea = patternEditorPanel.getLocalBounds().reduced (10).withTrimmedTop (24);
    patternArea.removeFromTop (28 + 6);
    auto toolbar = patternArea.removeFromTop (28);
    auto placeLength = [] (juce::Rectangle<int> area,
                           juce::Label& label, juce::Slider& control)
    {
        label.setBounds (area.removeFromLeft (76));
        control.setBounds (area.reduced (3, 2));
    };
    const auto sharedLengthWidth = juce::jmin (240, toolbar.getWidth());
    placeLength (toolbar.withSizeKeepingCentre (sharedLengthWidth, toolbar.getHeight()),
                 lengthLabel, motif1Length);

    state.setProperty (migrationProperty, 2, nullptr);
    layoutDebugOverlay.saveLayout (state);
}

void NdlrAudioProcessorEditor::migrateHarmonyMidiChannelsToHeaderIfNeeded()
{
    constexpr auto migrationProperty = "harmonyMidiChannelsInHeaderVersion";
    auto& state = owner.getParameters().state;
    if (static_cast<int> (state.getProperty (migrationProperty, 0)) >= 1)
        return;

    layoutHeader();
    state.setProperty (migrationProperty, 1, nullptr);
    layoutDebugOverlay.saveLayout (state);
}

void NdlrAudioProcessorEditor::migrateMidiClockControlsToHeaderIfNeeded()
{
    constexpr auto migrationProperty = "midiClockControlsInHeaderVersion";
    auto& state = owner.getParameters().state;
    if (static_cast<int> (state.getProperty (migrationProperty, 0)) >= 1)
        return;

    const auto controlsRight = juce::jmax (harmonyKeyMidiChannel.getRight(),
                                            harmonyDegreeMidiChannel.getRight());
    const auto sourceBounds = juce::Rectangle<int> { controlsRight + 6, 33, 62, 32 };
    transportClockSource.setBounds (sourceBounds);
    transportClockOut.setBounds (sourceBounds.getRight() + 6, 33, 86, 32);
    state.setProperty (migrationProperty, 1, nullptr);
    layoutDebugOverlay.saveLayout (state);
}

void NdlrAudioProcessorEditor::migrateAllNotesOffColourIfNeeded()
{
    constexpr auto migrationProperty = "allNotesOffRedVersion";
    auto& state = owner.getParameters().state;
    if (static_cast<int> (state.getProperty (migrationProperty, 0)) >= 1)
        return;

    const auto panicRed = juce::Colour { 0xff8f1818 };
    panicButton.setColour (juce::TextButton::buttonColourId, panicRed);
    panicButton.setColour (juce::TextButton::buttonOnColourId, panicRed);
    panicButton.setColour (juce::TextButton::textColourOffId, juce::Colours::white);
    panicButton.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    state.setProperty (migrationProperty, 1, nullptr);
    layoutDebugOverlay.saveLayout (state);
    exportLayoutForNextBuild (state);
}

void NdlrAudioProcessorEditor::migrateHarmonySeqColoursIfNeeded()
{
    // Les premiers layouts de l'onglet Harmony Seq ont enregistré des
    // contrôles bleus ou blancs. Comme pour Drone, tous les contrôles passent
    // une seule fois en vert ; les libellés restent gris.
    constexpr auto migrationProperty = "harmonySeqGreenVersion";
    auto& state = owner.getParameters().state;
    if (static_cast<int> (state.getProperty (migrationProperty, 0)) >= 1)
        return;

    for (auto* toggle : { &harmonySeqOn, &harmonySeqHold })
        colourEditable (*toggle, ndlr::ui::green);
    for (auto& control : harmonySeqControls)
        colourEditable (control, ndlr::ui::green);
    for (auto& label : harmonySeqLabels)
        label.setColour (juce::Label::textColourId, ndlr::ui::muted);
    state.setProperty (migrationProperty, 1, nullptr);
    layoutDebugOverlay.saveLayout (state);
    exportLayoutForNextBuild (state);
}

void NdlrAudioProcessorEditor::migrateHarmonicEngineLayoutIfNeeded()
{
    // Version 1 : place les contrôles que les layouts antérieurs ne
    // connaissent pas. Version 3 : range seulement les deux rangées de
    // réglages ; la rangée du haut a pu être arrangée en mode Layout.
    constexpr auto migrationProperty = "harmonicEngineLayoutVersion";
    auto& state = owner.getParameters().state;
    const auto previousVersion = static_cast<int> (state.getProperty (migrationProperty, 0));
    if (previousVersion >= 3)
        return;

    if (previousVersion == 0)
        layoutHarmonicEngineTopRow();
    layoutHarmonicEngineGrid();
    state.setProperty (migrationProperty, 3, nullptr);
    layoutDebugOverlay.saveLayout (state);
}

void NdlrAudioProcessorEditor::migrateHarmonyStepLayoutIfNeeded()
{
    // Place une fois la grille des pas, ses boutons et les réglages communs.
    constexpr auto migrationProperty = "harmonyStepLayoutVersion";
    auto& state = owner.getParameters().state;
    const auto version = static_cast<int> (state.getProperty (migrationProperty, 0));
    if (version >= 4)
        return;

    if (version < 3)
    {
        // Version 3 : les réglages communs montent, les accords passent en bas.
        const auto offset = harmonySeqTopRowY - harmonySeqOn.getY();
        const auto move = [offset] (juce::Component& component)
        { component.setTopLeftPosition (component.getX(), component.getY() + offset); };
        move (harmonySeqOn);
        for (auto& control : harmonySeqControls) move (control);
        for (auto& label : harmonySeqLabels) move (label);
        layoutHarmonyDisplay();
    }
    // Version 4 : LIKE, DISLIKE et MEMORY occupent toute la rangée.
    layoutHarmonicEngineTopRow();
    if (version < 3)
    {
        layoutHarmonicEngineGrid();
        layoutHarmonyStepSequencer();
    }
    state.setProperty (migrationProperty, 4, nullptr);
    layoutDebugOverlay.saveLayout (state);
}

void NdlrAudioProcessorEditor::migrateIncDecButtonsIfNeeded()
{
    // Donne une fois la même taille à tous les boutons +/- de l'app.
    constexpr auto migrationProperty = "incDecButtonsVersion";
    auto& state = owner.getParameters().state;
    if (static_cast<int> (state.getProperty (migrationProperty, 0)) >= 1)
        return;

    // Le tempo s'élargit pour garder « 120.0 BPM » lisible.
    if (const auto extra = 108 - transportTempo.getWidth(); extra > 0)
    {
        for (auto* component : std::array<juce::Component*, 2> { &transportClockSource, &transportClockOut })
            if (component->getX() >= transportTempo.getRight())
                component->setTopLeftPosition (component->getX() + extra, component->getY());
        transportTempo.setSize (108, transportTempo.getHeight());
    }
    ndlr::ui::standardiseIncDecSliders (*this);
    // Les pages d'onglets cachées n'ont pas de parent.
    for (auto& page : lfoTabPages) ndlr::ui::standardiseIncDecSliders (page);
    for (auto& page : generatorTabPages) ndlr::ui::standardiseIncDecSliders (page);
    ndlr::ui::standardiseIncDecSliders (perlinTabPage);
    ndlr::ui::standardiseIncDecSliders (harmonySeqTabPage);
    // DIV .. ROT ont changé de hauteur : ce qui est dessous suit.
    layoutHarmonicEngineGrid();
    layoutHarmonyStepSequencer();
    state.setProperty (migrationProperty, 1, nullptr);
    layoutDebugOverlay.saveLayout (state);
}

void NdlrAudioProcessorEditor::migrateMotifSourceButtonsIfNeeded()
{
    // Les anciens layouts ne contiennent qu'un menu SOURCE. Positionne une
    // seule fois les trois nouveaux segments dans la meme zone, puis enregistre
    // leur geometrie afin qu'ils deviennent independamment editables.
    constexpr auto migrationProperty = "motifSourceButtonsVersion";
    auto& state = owner.getParameters().state;
    if (static_cast<int> (state.getProperty (migrationProperty, 0)) >= 1)
        return;

    auto placeButtons = [] (ndlr::ui::SectionPanel& panel,
                            std::array<juce::TextButton, 3>& buttons)
    {
        auto controls = panel.getLocalBounds().reduced (18).withTrimmedTop (30);
        controls.removeFromTop (28 + 5);
        auto patternRow = controls.removeFromTop (52);
        const auto patternRowWidth = patternRow.getWidth();
        patternRow.removeFromLeft (patternRowWidth * 29 / 100);
        auto sourceArea = patternRow.removeFromLeft (patternRowWidth * 42 / 100);
        sourceArea.removeFromTop (18);
        auto buttonArea = sourceArea.reduced (3, 2).withHeight (25);
        const auto buttonWidth = buttonArea.getWidth() / 3;
        buttons[0].setBounds (buttonArea.removeFromLeft (buttonWidth));
        buttons[1].setBounds (buttonArea.removeFromLeft (buttonWidth));
        buttons[2].setBounds (buttonArea);
    };

    placeButtons (motif1, motif1PatternTypeButtons);
    placeButtons (motif2, motif2PatternTypeButtons);
    state.setProperty (migrationProperty, 1, nullptr);
    layoutDebugOverlay.saveLayout (state);
}

void NdlrAudioProcessorEditor::migrateMotifRegisterMenusIfNeeded()
{
    // Un menu remplace une fois les cinq boutons, comme dans Pad : aligné à
    // droite sur MIDI CH, sur la ligne des boutons, sous son nom.
    constexpr auto migrationProperty = "motifRegisterMenuVersion";
    auto& state = owner.getParameters().state;
    if (static_cast<int> (state.getProperty (migrationProperty, 0)) >= 1)
        return;

    const auto place = [] (juce::Label& label, juce::ComboBox& menu, const juce::ComboBox& channel)
    {
        const auto x = channel.getRight() - 80;
        label.setBounds (x, label.getY(), 80, 24);
        menu.setBounds (x, label.getBottom(), 80, 24);
    };
    place (positionLabel, motif1Register, motif1Channel);
    place (motif2PositionLabel, motif2Register, motif2Channel);
    state.setProperty (migrationProperty, 1, nullptr);
    layoutDebugOverlay.saveLayout (state);
}

void NdlrAudioProcessorEditor::migrateRhythmModeButtonsIfNeeded()
{
    // Reutilise le rectangle de l'ancien menu MODE, restaure via l'alias du
    // bouton NORMAL, puis le partage sans deplacer les autres commandes.
    constexpr auto migrationProperty = "rhythmModeButtonsVersion";
    auto& state = owner.getParameters().state;
    if (static_cast<int> (state.getProperty (migrationProperty, 0)) >= 1)
        return;

    auto area = rhythmModeButtons[0].getBounds();
    if (! area.isEmpty())
    {
        const auto normalWidth = area.getWidth() / 2;
        rhythmModeButtons[0].setBounds (area.removeFromLeft (normalWidth));
        rhythmModeButtons[1].setBounds (area);
    }

    state.setProperty (migrationProperty, 1, nullptr);
    layoutDebugOverlay.saveLayout (state);
}

void NdlrAudioProcessorEditor::migrateDronePatternGridIfNeeded()
{
    constexpr auto migrationProperty = "dronePatternGridLayoutVersion";
    constexpr auto currentVersion = 2;
    auto& state = owner.getParameters().state;
    const auto isInsideDrone = [this] (const juce::Component& component)
    {
        if (component.getParentComponent() != &drone || component.getBounds().isEmpty())
            return false;
        const auto intersection = component.getBounds().getIntersection (drone.getLocalBounds());
        return intersection.getWidth() >= component.getWidth() / 2
            && intersection.getHeight() >= component.getHeight() / 2;
    };
    const auto geometryIsValid = isInsideDrone (dronePatternGrid)
        && isInsideDrone (dronePatternSlot)
        && isInsideDrone (droneSourceButtons[0]);
    if (static_cast<int> (state.getProperty (migrationProperty, 0)) >= currentVersion
        && geometryIsValid)
        return;

    if (drone.getHeight() < 232)
        drone.setSize (drone.getWidth(), 232);
    layoutDroneControls();

    state.setProperty (migrationProperty, currentVersion, nullptr);
    layoutDebugOverlay.saveLayout (state);
    exportLayoutForNextBuild (state);
}

void NdlrAudioProcessorEditor::migrateLoadButtonsRemovalIfNeeded()
{
    // Occupe la place des anciens boutons LOAD. Une disposition modifiée en
    // mode Layout est laissée telle quelle.
    constexpr auto migrationProperty = "loadButtonsRemovedVersion";
    auto& state = owner.getParameters().state;
    if (static_cast<int> (state.getProperty (migrationProperty, 0)) >= 1)
        return;

    if (dronePatternSlot.getBounds() == juce::Rectangle<int> { 80, 8, 176, 24 }
        && dronePatternSave.getBounds() == juce::Rectangle<int> { 256, 8, 64, 24 })
    {
        dronePatternSlot.setBounds (80, 8, 240, 24);
        dronePatternSave.setBounds (320, 8, 64, 24);
    }
    if (rhythmSave.getBounds() == juce::Rectangle<int> { 192, 8, 56, 24 })
        rhythmSave.setBounds (192, 8, 112, 24);
    state.setProperty (migrationProperty, 1, nullptr);
    layoutDebugOverlay.saveLayout (state);
}

void NdlrAudioProcessorEditor::migrateDroneSourceButtonsIfNeeded()
{
    // SCALE et CHROMATIC rejoignent KEY et CHORD : la rangée s'allonge à partir
    // de KEY, et DIV se décale si elle le recouvre.
    constexpr auto migrationProperty = "droneSourceButtonsVersion";
    auto& state = owner.getParameters().state;
    if (static_cast<int> (state.getProperty (migrationProperty, 0)) >= 1)
        return;

    const auto key = droneSourceButtons[0].getPosition();
    layoutDroneSourceButtons ({ juce::jlimit (0, juce::jmax (0, drone.getWidth() - 288), key.x), key.y });
    const auto row = droneSourceButtons[0].getBounds().getUnion (droneSourceButtons[3].getBounds());
    const auto division = droneDivisionLabel.getBounds().getUnion (droneDivision.getBounds());
    const auto shift = row.getRight() + 8 - division.getX();
    if (division.intersects (row) && division.getRight() + shift <= drone.getWidth())
        for (auto* component : { static_cast<juce::Component*> (&droneDivisionLabel),
                                 static_cast<juce::Component*> (&droneDivision) })
            component->setTopLeftPosition (component->getX() + shift, component->getY());
    state.setProperty (migrationProperty, 1, nullptr);
    layoutDebugOverlay.saveLayout (state);
}

void NdlrAudioProcessorEditor::migratePadToCompactLayoutIfNeeded()
{
    // Remplace une seule fois l'ancien layout Position/Range/Spread/Poly par
    // les menus Voicing, Inversion et Register.
    constexpr auto migrationProperty = "padCompactVoicingLayoutVersion";
    constexpr auto currentVersion = 5;
    auto& state = owner.getParameters().state;
    if (static_cast<int> (state.getProperty (migrationProperty, 0)) >= currentVersion)
        return;

    layoutPadControls();
    state.setProperty (migrationProperty, currentVersion, nullptr);
    layoutDebugOverlay.saveLayout (state);
}

void NdlrAudioProcessorEditor::migratePatternEditorIntoGeneratorsIfNeeded()
{
    constexpr auto migrationProperty = "patternEditorInGeneratorsVersion";
    constexpr auto currentVersion = 1;
    auto& state = owner.getParameters().state;
    if (static_cast<int> (state.getProperty (migrationProperty, 0)) >= currentVersion)
        return;

    auto savedBounds = [&state] (const juce::String& targetName)
    {
        if (const auto savedLayout = state.getChildWithName ("UILayout"); savedLayout.isValid())
            for (auto item : savedLayout)
                if (item["id"].toString() == targetName)
                    return juce::Rectangle<int> {
                        static_cast<int> (item["x"]), static_cast<int> (item["y"]),
                        static_cast<int> (item["w"]), static_cast<int> (item["h"])
                    };
        return juce::Rectangle<int> {};
    };

    const auto oldPatternBounds = savedBounds ("Pattern Editor");
    const auto oldMatrixBounds = savedBounds ("Mod Matrix 3");
    if (! oldPatternBounds.isEmpty() && ! oldMatrixBounds.isEmpty())
        modMatrix.setBounds (oldPatternBounds.getUnion (oldMatrixBounds));

    auto& selectedPage = generatorTabPages[static_cast<size_t> (selectedMotif)];
    if (patternEditorPanel.getParentComponent() != &selectedPage)
        selectedPage.addAndMakeVisible (patternEditorPanel);
    layoutGeneratorTabs();

    state.setProperty (migrationProperty, currentVersion, nullptr);
    layoutDebugOverlay.saveLayout (state);
}

void NdlrAudioProcessorEditor::layoutModMatrix()
{
    // Colonnes espacées, huit lignes réparties sur toute la hauteur du panneau.
    constexpr auto margin = 16, headerY = 36, firstRowY = 64, controlHeight = 24;
    const auto right = modMatrix.getWidth() - margin;
    const auto rowPitch = juce::jmax (24, (modMatrix.getHeight() - firstRowY - 8) / 8);
    const auto place = [&] (int y, juce::Component& on, juce::Component& source,
                            juce::Component& destination, juce::Component& ccNumber,
                            juce::Component& ccChannel, juce::Component& amount,
                            juce::Component& range, int rangeHeight)
    {
        on.setBounds (margin, y, 40, controlHeight);
        source.setBounds (60, y, 92, controlHeight);
        destination.setBounds (160, y, 184, controlHeight);
        ccNumber.setBounds (240, y, 52, controlHeight);
        ccChannel.setBounds (296, y, 48, controlHeight);
        amount.setBounds (352, y, 80, controlHeight);
        ndlr::ui::standardiseIncDecSliders (amount);
        range.setBounds (440, y, juce::jmax (96, right - 440), rangeHeight);
    };
    place (headerY, modSlotLabels[0], modSlotLabels[1], modSlotLabels[2],
           modCcNumberLabel, modCcChannelLabel, modSlotLabels[3], modSlotLabels[4], controlHeight);
    for (auto i = 0; i < 8; ++i)
    {
        const auto n = static_cast<size_t> (i);
        place (firstRowY + i * rowPitch, modSlotOn[n], modSlotSource[n], modSlotDestination[n],
               modSlotCcNumber[n], modSlotCcChannel[n], modSlotAmount[n], modSlotRange[n],
               juce::jmin (36, rowPitch));
    }
}

void NdlrAudioProcessorEditor::updatePerlinLabel (int index)
{
    const auto n = static_cast<size_t> (index);
    perlinLabels[n].setText (perlinLabelText[n] + "  "
                                 + juce::String (juce::roundToInt (perlinControls[n].getValue())),
                             juce::dontSendNotification);
}

void NdlrAudioProcessorEditor::migratePerlinSlidersIfNeeded()
{
    // Les boutons - / + deviennent des curseurs : chacun reprend la place de
    // son ancien couple nom et boutons, nom et valeur passant au-dessus.
    constexpr auto migrationProperty = "perlinSliderLayoutVersion";
    constexpr auto currentVersion = 1;
    auto& state = owner.getParameters().state;
    if (static_cast<int> (state.getProperty (migrationProperty, 0)) >= currentVersion)
        return;

    for (size_t n = 0; n < perlinControls.size(); ++n)
    {
        const auto previous = perlinLabels[n].getBounds().getUnion (perlinControls[n].getBounds());
        placeSliderUnderLabel (perlinLabels[n], perlinControls[n],
                               previous.withY (juce::jmax (0, previous.getY() - 4)).reduced (4, 0)
                                       .withHeight (30));
    }
    state.setProperty (migrationProperty, currentVersion, nullptr);
    layoutDebugOverlay.saveLayout (state);
}

void NdlrAudioProcessorEditor::migrateLfoSlidersIfNeeded()
{
    // Seule la vitesse change de place : les autres curseurs reprennent celle
    // des boutons - / +, leur valeur s'ajoutant au nom déjà présent à gauche.
    constexpr auto migrationProperty = "lfoSliderLayoutVersion";
    constexpr auto currentVersion = 1;
    auto& state = owner.getParameters().state;
    if (static_cast<int> (state.getProperty (migrationProperty, 0)) >= currentVersion)
        return;

    for (size_t lfo = 0; lfo < 3; ++lfo)
        placeLfoRate (lfo);
    state.setProperty (migrationProperty, currentVersion, nullptr);
    layoutDebugOverlay.saveLayout (state);
}

void NdlrAudioProcessorEditor::updateVelocityLabels()
{
    const auto update = [] (juce::Label& label, const juce::Slider& slider)
    {
        label.setText ("VELOCITY  " + juce::String (juce::roundToInt (slider.getValue())),
                       juce::dontSendNotification);
    };
    update (velocityLabel, motif1Velocity);
    update (motif2VelocityLabel, motif2Velocity);
    update (padVelocityLabel, padVelocity);
}

void NdlrAudioProcessorEditor::migrateVelocitySlidersIfNeeded()
{
    // Version 1 : VELOCITY passe en haut à droite, juste avant MIDI CH.
    // Version 2 : Pad reprend la taille de texte et les positions des motifs.
    constexpr auto migrationProperty = "velocitySliderLayoutVersion";
    constexpr auto currentVersion = 2;
    auto& state = owner.getParameters().state;
    const auto savedVersion = static_cast<int> (state.getProperty (migrationProperty, 0));
    if (savedVersion >= currentVersion)
        return;

    const auto place = [] (const juce::Label& midiLabel, juce::Label& label, juce::Slider& slider)
    {
        const auto midi = midiLabel.getBounds();
        slider.setBounds (midi.getX() - 104, midi.getY() + 2, 96, 20);
        label.setBounds (slider.getX() - 104, midi.getY(), 104, 24);
    };
    if (savedVersion < 1)
    {
        place (channelLabel, velocityLabel, motif1Velocity);
        place (motif2ChannelLabel, motif2VelocityLabel, motif2Velocity);
    }
    padChannelLabel.setBounds (padChannel.getX() - 64, padChannel.getY(), 64, 24);
    place (padChannelLabel, padVelocityLabel, padVelocity);
    // Le texte agrandi de VELOCITY toucherait sinon celui de VOICE LEADING.
    padVoiceLeading.setTopLeftPosition (padOn.getRight(), padVoiceLeading.getY());
    state.setProperty (migrationProperty, currentVersion, nullptr);
    layoutDebugOverlay.saveLayout (state);
}

void NdlrAudioProcessorEditor::migrateModMatrixLayoutIfNeeded()
{
    // Applique une fois la disposition sans scopes. Chaque élément reste
    // ensuite modifiable en mode Layout.
    constexpr auto migrationProperty = "modMatrixWideLayoutVersion";
    constexpr auto currentVersion = 1;
    auto& state = owner.getParameters().state;
    if (static_cast<int> (state.getProperty (migrationProperty, 0)) >= currentVersion)
        return;

    layoutModMatrix();
    state.setProperty (migrationProperty, currentVersion, nullptr);
    layoutDebugOverlay.saveLayout (state);
}

void NdlrAudioProcessorEditor::updateModMidiCcLayout()
{
    // DESTINATION cède la place à MIDI CC et MIDI CH quand ils sont affichés.
    // Une géométrie personnalisée en mode Layout reste intacte.
    const auto update = [] (juce::Component& destination, juce::Component& ccNumber,
                            juce::Component& ccChannel, bool showCc)
    {
        const auto shortRight = ccNumber.getX() - 4;
        const auto fullRight = ccChannel.getRight();
        if (destination.getRight() == shortRight || destination.getRight() == fullRight)
            destination.setBounds (destination.getBounds().withRight (showCc ? shortRight : fullRight));
        ccNumber.setVisible (showCc);
        ccChannel.setVisible (showCc);
    };
    auto anyMidiCc = false;
    for (auto i = 0; i < 8; ++i)
    {
        const auto n = static_cast<size_t> (i);
        const auto prefix = "mod.slot" + juce::String (i + 1) + ".";
        const auto rawInt = [&] (const char* id)
        { return juce::roundToInt (owner.getParameters().getRawParameterValue (prefix + id)->load()); };
        const auto showCc = rawInt ("destination") == ndlr::modulation::midiCc || rawInt ("source") == 6;
        anyMidiCc = anyMidiCc || showCc;
        update (modSlotDestination[n], modSlotCcNumber[n], modSlotCcChannel[n], showCc);
    }
    update (modSlotLabels[2], modCcNumberLabel, modCcChannelLabel, anyMidiCc);
}

void NdlrAudioProcessorEditor::selectMotif (int motifIndex)
{
    selectedMotif = juce::jlimit (0, 1, motifIndex);
    if (generatorTabs.getNumTabs() >= 2
        && generatorTabs.getCurrentTabIndex() != selectedMotif)
        generatorTabs.setCurrentTabIndex (selectedMotif, false);
    auto& motifPage = generatorTabPages[static_cast<size_t> (selectedMotif)];
    if (patternEditorPanel.getParentComponent() != &motifPage)
        motifPage.addAndMakeVisible (patternEditorPanel);
    const auto selectedPrefix = selectedMotif == 0 ? juce::String { "motif1." } : juce::String { "motif2." };
    previousRhythmMode[static_cast<size_t> (selectedMotif)] = juce::roundToInt (
        owner.getParameters().getRawParameterValue (selectedPrefix + "rhythmMode")->load());
    const auto accent = selectedMotif == 0 ? ndlr::ui::cyan : ndlr::ui::orange;
    patternEditorPanel.setAccentColour (accent);
    rhythmEditor.setAccentColour (accent);
    patternDisplay.setAccentColour (accent);
    rhythmWheel.setAccentColour (accent);
    for (auto* component : std::array<juce::Component*, 7> {
             &patternSelector, &patternSave,
             &rhythmUserSlot, &rhythmSave,
             &motif1RhythmLength, &motif1EuclideanPulses, &motif1Rotation })
        colourEditable (*component, accent);
    for (auto& button : rhythmModeButtons)
        colourSelectableButton (button, accent);
    for (auto* button : { &patternSave, &rhythmSave })
        colourActionButton (*button, accent);
    colourEditable (motif1Length, accent);
    lengthLabel.setColour (juce::Label::textColourId, accent);

    displayedUsedMotif = -1;
    displayedRhythmSlot = -1;

    // Les contrôles du Pattern Editor et ceux placés à droite de la roue sont
    // partagés visuellement, mais leurs attachments suivent le motif sélectionné.
    if (motif1RhythmLengthAttachment != nullptr)
    {
        auto& parameters = owner.getParameters();
        const juce::String prefix = selectedMotif == 0 ? "motif1." : "motif2.";
        motif1LengthAttachment.reset();
        motif1RhythmLengthAttachment.reset();
        motif1EuclideanPulsesAttachment.reset();
        motif1RotationAttachment.reset();
        motif1LengthAttachment = std::make_unique<SliderAttachment> (
            parameters, prefix + "length", motif1Length);
        motif1RhythmLengthAttachment = std::make_unique<SliderAttachment> (parameters, prefix + "rhythmLength", motif1RhythmLength);
        motif1EuclideanPulsesAttachment = std::make_unique<SliderAttachment> (parameters, prefix + "euclideanPulses", motif1EuclideanPulses);
        motif1RotationAttachment = std::make_unique<SliderAttachment> (parameters, prefix + "rotation", motif1Rotation);
    }
}

void NdlrAudioProcessorEditor::timerCallback (int timerID)
{
    if (timerID == patternGateFeedbackTimerId)
    {
        if (const auto tab = lfoTabs.getCurrentTabIndex(); tab >= 0 && tab < 3)
            updateLfoScope (tab);

        if (! patternDisplay.isShowing())
            return;

        if (owner.isPatternGateModulated (selectedMotif))
        {
            std::array<int, 16> gates {};
            for (auto step = 0; step < 16; ++step)
                gates[static_cast<size_t> (step)] = owner.getModulatedPatternGate (
                    selectedMotif, step);
            patternDisplay.setGates (gates);
            showingModulatedPatternGates = true;
        }
        else if (showingModulatedPatternGates)
        {
            showingModulatedPatternGates = false;
            timerCallback (mainUiTimerId);
        }
        return;
    }

    if (timerID == midiHarmonyTimerId)
    {
        const auto generation = owner.getMidiHarmonyGeneration();
        if (generation == displayedMidiHarmonyGeneration)
            return;

        displayedMidiHarmonyGeneration = generation;
        const auto key = owner.isDestinationModulated (ndlr::modulation::harmonyKey)
            ? owner.getModulatedDestinationValue (ndlr::modulation::harmonyKey)
            : owner.getLatestMidiHarmonyKey();
        const auto degree = owner.isDestinationModulated (ndlr::modulation::harmonyDegree)
            ? owner.getModulatedDestinationValue (ndlr::modulation::harmonyDegree)
            : owner.getLatestMidiHarmonyDegree();
        harmonyWheel.setSelection (juce::jlimit (0, 11, key),
                                   juce::jlimit (0, 6, degree));
        return;
    }

    // The tab bar sends asynchronous change notifications. Deriving the motif
    // from the visible tab here prevents a delayed/missed notification from
    // ever leaving the shared editors attached to the other motif.
    if (const auto visibleTab = generatorTabs.getCurrentTabIndex();
        (visibleTab == 0 || visibleTab == 1) && visibleTab != selectedMotif)
        selectMotif (visibleTab);

    // Le timer tourne sur le thread UI. Il lit uniquement les valeurs atomiques
    // publiées par le moteur audio et rafraîchit l'affichage sans bloquer l'audio.
    const auto& engine = owner.getEngine();
    auto& parameters = owner.getParameters();
    const juce::String editorPrefix = selectedMotif == 0 ? "motif1." : "motif2.";
    const auto modValue = [this] (int destination, int baseValue)
    {
        return owner.isDestinationModulated (destination)
            ? owner.getModulatedDestinationValue (destination) : baseValue;
    };
    const auto rawInt = [&parameters] (const juce::String& id)
    { return juce::roundToInt (parameters.getRawParameterValue (id)->load()); };
    // Couleur effective (mode, type modulé du mode actif, 11e) pour les aperçus.
    const auto setColourSettings = [&] (NdlrEngine::HarmonySettings& settings)
    {
        settings.colourMode = rawInt ("harmony.colourMode");
        settings.playEleventh = rawInt ("harmony.eleventh") != 0;
        settings.chordType = rawInt ("harmony.type");
        settings.chromaticType = rawInt ("harmony.chromaticType");
        if (settings.colourMode == ndlr::harmony::colourModeChromatic)
            settings.chromaticType = modValue (ndlr::modulation::harmonyChordType,
                                               settings.chromaticType);
        else
            settings.chordType = modValue (ndlr::modulation::harmonyChordType,
                                           settings.chordType);
    };
    static const std::array<juce::String, 12> keyNames {
        "C", "G", "D", "A", "E", "B", "F#", "Db", "Ab", "Eb", "Bb", "F"
    };
    const auto sequencerSettings = owner.getHarmonySequencerSettings();
    if (selectedHarmonyStep >= sequencerSettings.steps || sequencerSettings.useHarmonicEngine)
        selectedHarmonyStep = -1;
    updateHarmonyScaleTarget();
    if (selectedHarmonyStep >= 0)
    {
        // MODE, COLORS ou 11TH a changé : le pas sélectionné suit.
        auto colour = panelChord();
        const auto degree = colour.degree;
        colour.degree = 0;
        if (ndlr::sequencer::encodePanelChord (colour) != editedHarmonyColour)
        {
            const auto code = sequencerSettings.chords[static_cast<size_t> (selectedHarmonyStep)];
            writeSelectedHarmonyStep (ndlr::sequencer::isStepChord (code)
                                          ? ndlr::sequencer::stepDegree (code) : degree);
        }
    }
    // Accord joué par un pas ou par Harmonic Engine 2 ; emptyStep : celui du panneau.
    const auto soundingStep = owner.getEngine().getSoundingStep();
    const auto playingChord = soundingStep >= 0
        ? sequencerSettings.chords[static_cast<size_t> (soundingStep)]
        : owner.getEngine().getSequencerEngineChord();
    const auto engineChord = owner.getEngine().getSequencerEngineChord();
    const auto engineIsPlaying = ndlr::harmonic::isValidChord (engineChord);
    // La roue et SCALES montrent le pas sélectionné, sinon l'accord joué.
    const auto selectedChord = selectedHarmonyStep >= 0
        ? owner.getHarmonySequencerSettings().chords[static_cast<size_t> (selectedHarmonyStep)]
        : ndlr::sequencer::emptyStep;
    const auto wheelChord = ndlr::sequencer::isStepChord (selectedChord) ? selectedChord : playingChord;
    const auto activeColourName = [&] (int code)
    {
        if (ndlr::sequencer::isEngineChord (code))
            return juce::String (ndlr::harmonic::degreeOf (ndlr::sequencer::baseChord (code)).id);
        if (ndlr::sequencer::isPanelChord (code))
        {
            const auto chord = ndlr::sequencer::panelChordOf (code);
            const auto n = static_cast<size_t> (chord.type);
            return juce::String (chord.colourMode == ndlr::harmony::colourModeChromatic
                ? ndlr::harmony::chromaticChords[n].menuName : ndlr::harmony::colourNames[n]);
        }
        return rawInt ("harmony.colourMode") == ndlr::harmony::colourModeChromatic
            ? harmonyChromaticType.getText() : harmonyType.getText();
    };
    const auto externalClockSelected = rawInt ("transport.clockSource") == 1;
    transportPlay.setEnabled (! externalClockSelected);
    transportTempo.setEnabled (! externalClockSelected);
    transportClockOut.setEnabled (! externalClockSelected);
    const auto showSlider = [&] (juce::Slider& slider, int destination, const juce::String& id)
    { if (! slider.isMouseButtonDown()) slider.setValue (modValue (destination, rawInt (id)), juce::dontSendNotification); };
    const auto showCombo = [&] (juce::ComboBox& combo, int destination, const juce::String& id, int modOffset = 0, int baseOffset = 0)
    { if (! combo.isPopupActive()) combo.setSelectedItemIndex (modValue (destination, rawInt (id) + baseOffset) + modOffset, juce::dontSendNotification); };
    const auto showToggle = [&] (juce::ToggleButton& toggle, int destination, const juce::String& id)
    { toggle.setToggleState (modValue (destination, rawInt (id)) != 0, juce::dontSendNotification); };
    const auto showSourceButtons = [&rawInt] (std::array<juce::TextButton, 3>& buttons,
                                               const juce::String& id)
    {
        const auto selected = juce::jlimit (0, 2, rawInt (id));
        for (auto index = 0; index < 3; ++index)
            buttons[static_cast<size_t> (index)].setToggleState (
                index == selected, juce::dontSendNotification);
    };

    if (! ndlr::sequencer::hasOwnTonality (selectedChord))
        showCombo (harmonyScale, 2, "harmony.scale");
    else if (! harmonyScale.isPopupActive())
        harmonyScale.setSelectedItemIndex (ndlr::sequencer::stepScale (selectedChord),
                                           juce::dontSendNotification);
    {
        // COLORS : un seul menu visible selon le mode, au même emplacement
        // (celui de harmonyType, que le mode Layout peut déplacer).
        const auto chromatic = rawInt ("harmony.colourMode") == ndlr::harmony::colourModeChromatic;
        harmonyType.setVisible (! chromatic);
        harmonyChromaticType.setVisible (chromatic);
        // En mode chromatique, la gamme n'intervient pas (degrés de la gamme majeure).
        harmonyScale.setEnabled (! chromatic);
        harmonyScaleLabel.setEnabled (! chromatic);
        if (harmonyChromaticType.getBounds() != harmonyType.getBounds())
            harmonyChromaticType.setBounds (harmonyType.getBounds());
        if (chromatic)
            showCombo (harmonyChromaticType, 4, "harmony.chromaticType");
        else
            showCombo (harmonyType, 4, "harmony.type");

        // Harmonic Engine 2 et les pas ont leurs propres couleurs ; un pas
        // sélectionné se modifie avec ces menus.
        const auto canEditColour = selectedHarmonyStep >= 0
            || ! ndlr::sequencer::isStepChord (playingChord);
        harmonyType.setEnabled (canEditColour);
        harmonyChromaticType.setEnabled (canEditColour);

        // 11TH ne concerne que les accords de 13e.
        harmonyEleventh.setEnabled (canEditColour && (chromatic
            ? ndlr::harmony::isChromaticThirteenth (juce::jlimit (
                  0, static_cast<int> (ndlr::harmony::chromaticChords.size()) - 1,
                  harmonyChromaticType.getSelectedItemIndex()))
            : harmonyType.getSelectedItemIndex() == ndlr::harmony::diatonic13ths));
    }
    showSourceButtons (motif1PatternTypeButtons, "motif1.patternType");
    showSourceButtons (motif2PatternTypeButtons, "motif2.patternType");
    showToggle (padOn, ndlr::modulation::padOn, "pad.on");
    showCombo (padRegister, ndlr::modulation::padRegister, "pad.register");
    showCombo (padInversionMode, ndlr::modulation::padInversion, "pad.inversionMode");
    showCombo (padVoicing, ndlr::modulation::padVoicing, "pad.voicing");
    showCombo (padStrumDivision, ndlr::modulation::padStrum, "pad.strumDivision");
    showSlider (padVelocity, ndlr::modulation::padVelocity, "pad.velocity");
    showToggle (droneOn, ndlr::modulation::droneOn, "drone.on");
    showCombo (dronePosition, ndlr::modulation::dronePosition, "drone.position");
    showCombo (droneType, ndlr::modulation::droneType, "drone.type");
    const auto droneSource = juce::jlimit (0, 3, rawInt ("drone.source"));
    for (auto index = 0; index < 4; ++index)
        droneSourceButtons[static_cast<size_t> (index)].setToggleState (
            index == droneSource, juce::dontSendNotification);
    showSlider (droneVelocity, ndlr::modulation::droneVelocity, "drone.velocity");
    showSlider (dronePatternLength, ndlr::modulation::droneTrigger, "drone.patternLength");
    std::array<int, 16> droneStates {}, droneVelocities {}, droneGates {};
    std::array<int, 16> droneExtensions {}, droneModifiers {};
    for (auto step = 0; step < 16; ++step)
    {
        const auto number = juce::String (step + 1);
        droneStates[static_cast<size_t> (step)] = rawInt ("drone.patternState" + number);
        droneVelocities[static_cast<size_t> (step)] = rawInt ("drone.patternVelocity" + number);
        droneGates[static_cast<size_t> (step)] = rawInt ("drone.patternGate" + number);
        droneExtensions[static_cast<size_t> (step)] = rawInt ("drone.patternExtension" + number);
        droneModifiers[static_cast<size_t> (step)] = rawInt ("drone.patternModifier" + number);
    }
    dronePatternGrid.setPattern (droneStates, droneVelocities, droneGates,
                                 droneExtensions, droneModifiers,
                                 juce::roundToInt (dronePatternLength.getValue()));
    dronePatternGrid.setPlayhead (engine.getDronePatternStep());

    const auto droneMemories = parameters.state.getChildWithName ("DronePatternMemories");
    std::array<bool, 20> droneUsedSlots {};
    for (auto slot = 0; slot < 20; ++slot)
        droneUsedSlots[static_cast<size_t> (slot)] = static_cast<bool> (
            droneMemories.getChildWithName ("User" + juce::String (slot + 1))
                .getProperty ("used", false));
    const auto savedDroneSlot = juce::jlimit (1, 20, rawInt ("drone.patternSlot"));
    const auto editedDroneSlot = differsFromSlot (
        parameters, droneSlotValues (parameters.state, savedDroneSlot)) ? savedDroneSlot : -1;
    if (! displayedDronePatternSlotsValid || droneUsedSlots != displayedDronePatternUsedSlots
        || editedDroneSlot != displayedEditedDroneSlot)
    {
        const auto selectedSlot = juce::jmax (1, dronePatternSlot.getSelectedId());
        dronePatternSlot.clear (juce::dontSendNotification);
        for (auto slot = 1; slot <= 20; ++slot)
            dronePatternSlot.addItem (userSlotText (
                slot, droneUsedSlots[static_cast<size_t> (slot - 1)], slot == editedDroneSlot), slot);
        dronePatternSlot.setSelectedId (selectedSlot, juce::dontSendNotification);
        displayedDronePatternUsedSlots = droneUsedSlots;
        displayedEditedDroneSlot = editedDroneSlot;
        displayedDronePatternSlotsValid = true;
    }
    // Le menu suit le paramètre (session chargée) sans déclencher onChange. Il
    // n'est réécrit que si le paramètre change : un choix au clavier est notifié
    // de façon asynchrone et ne doit pas être écrasé.
    if (! dronePatternSlot.isPopupActive() && displayedDronePatternSlot != savedDroneSlot)
    {
        dronePatternSlot.setSelectedId (savedDroneSlot, juce::dontSendNotification);
        displayedDronePatternSlot = savedDroneSlot;
    }
    showToggle (motif1On, ndlr::modulation::motif1On, "motif1.on");
    showCombo (motif1Register, ndlr::modulation::motif1Position, "motif1.position");
    showCombo (patternSelector,
               selectedMotif == 0 ? ndlr::modulation::motif1Pattern
                                  : ndlr::modulation::motif2Pattern,
               editorPrefix + "pattern");
    showSlider (motif1Length,
                selectedMotif == 0 ? ndlr::modulation::motif1Length
                                   : ndlr::modulation::motif2Length,
                editorPrefix + "length");
    showCombo (motif1Variation, ndlr::modulation::motif1Variation, "motif1.variation");
    showSlider (motif1Velocity, ndlr::modulation::motif1Velocity, "motif1.velocity");
    showCombo (motif1Accent, ndlr::modulation::motif1Accent, "motif1.accent", -1);
    showToggle (motif2On, ndlr::modulation::motif2On, "motif2.on");
    showCombo (motif2Register, ndlr::modulation::motif2Position, "motif2.position");
    showCombo (motif2Variation, ndlr::modulation::motif2Variation, "motif2.variation");
    showSlider (motif2Velocity, ndlr::modulation::motif2Velocity, "motif2.velocity");
    showCombo (motif2Accent, ndlr::modulation::motif2Accent, "motif2.accent", -1);
    showSlider (perlinControls[0], ndlr::modulation::perlinZoom, "perlin.zoom");
    showSlider (perlinControls[1], ndlr::modulation::perlinSpacing, "perlin.spacing");
    showSlider (perlinControls[2], ndlr::modulation::perlinRoughness, "perlin.roughness");
    showSlider (perlinControls[3], ndlr::modulation::perlinPersistence, "perlin.persistence");
    showSlider (perlinControls[4], ndlr::modulation::perlinSeed, "perlin.seed");
    showSlider (perlinControls[5], ndlr::modulation::perlinResolution, "perlin.resolution");
    showSlider (perlinControls[6], ndlr::modulation::perlinBrightness, "perlin.brightness");
    for (auto i = 0; i < 3; ++i)
    {
        const auto prefix = "mod.lfo" + juce::String (i + 1) + ".";
        const auto synced = parameters.getRawParameterValue (prefix + "sync")->load() >= 0.5f;
        const auto retrigger = parameters.getRawParameterValue (prefix + "retrigger")->load() >= 0.5f;
        const auto shape = juce::roundToInt (
            parameters.getRawParameterValue (prefix + "shape")->load());
        const auto pulse = shape == 5;
        const auto pattern = shape >= 7;
        modLfoMode[static_cast<size_t> (i)].setSelectedItemIndex (
            synced ? 2 : retrigger ? 1 : 0, juce::dontSendNotification);
        modLfoRate[static_cast<size_t> (i)].setVisible (! synced);
        modLfoTabLabels[static_cast<size_t> (i)][1].setVisible (! synced);
        modLfoDivision[static_cast<size_t> (i)].setVisible (synced);
        modLfoPulseWidth[static_cast<size_t> (i)].setVisible (! pattern);
        modLfoPulseWidth[static_cast<size_t> (i)].setEnabled (pulse);
        modLfoLength[static_cast<size_t> (i)].setVisible (pattern);
        const auto amplitudeSource = rawInt (prefix + "amplitudeSource");
        const auto midiCcAmplitudeSource = amplitudeSource == 6;
        const auto channelledAmplitudeSource = amplitudeSource >= 5 && amplitudeSource <= 7;
        modLfoPhase[static_cast<size_t> (i)].setEnabled (
            amplitudeSource >= 1 && amplitudeSource <= 3
                && amplitudeSource != i + 1);
        modLfoAmplitude[static_cast<size_t> (i)].setEnabled (
            amplitudeSource != 0 && amplitudeSource != i + 1);
        modLfoAmplitudeCcNumber[static_cast<size_t> (i)].setVisible (midiCcAmplitudeSource);
        modLfoAmplitudeCcChannel[static_cast<size_t> (i)].setVisible (channelledAmplitudeSource);
        modLfoTabLabels[static_cast<size_t> (i)][7].setVisible (midiCcAmplitudeSource);
        modLfoTabLabels[static_cast<size_t> (i)][8].setVisible (channelledAmplitudeSource);
        modLfoPhase[static_cast<size_t> (i)].setVisible (! channelledAmplitudeSource);
        modLfoTabLabels[static_cast<size_t> (i)][9].setVisible (! channelledAmplitudeSource);
        updateLfoLabels (i);
    }
    for (auto index = 0; index < 7; ++index)
        updatePerlinLabel (index);
    updateVelocityLabels();
    const auto perlinIsOn = rawInt ("perlin.on") != 0;
    const auto perlinUsesM1 = perlinIsOn && rawInt ("perlin.m1") != 0;
    const auto perlinUsesM2 = perlinIsOn && rawInt ("perlin.m2") != 0;
    perlinDisplay.setParameters (juce::roundToInt (perlinControls[4].getValue()),
                                 modValue (ndlr::modulation::perlinX, rawInt ("perlin.x")),
                                 modValue (ndlr::modulation::perlinY, rawInt ("perlin.y")),
                                 juce::roundToInt (perlinControls[0].getValue()),
                                 juce::roundToInt (perlinControls[1].getValue()),
                                 juce::roundToInt (perlinControls[2].getValue()),
                                 juce::roundToInt (perlinControls[3].getValue()),
                                 juce::roundToInt (perlinControls[5].getValue()),
                                 juce::roundToInt (perlinControls[6].getValue()));
    perlinDisplay.setProfiles (rawInt ("motif1.length"), rawInt ("motif1.patternType"), perlinUsesM1,
                               rawInt ("motif2.length"), rawInt ("motif2.patternType"), perlinUsesM2);
    std::array<int, 16> perlinProfile1 {}, perlinProfile2 {};
    for (auto step = 0; step < 16; ++step)
    {
        perlinProfile1[static_cast<size_t> (step)] = perlinDisplay.getPatternValue (0, step);
        perlinProfile2[static_cast<size_t> (step)] = perlinDisplay.getPatternValue (1, step);
    }
    const auto perlinType1 = rawInt ("motif1.patternType");
    const auto perlinType2 = rawInt ("motif2.patternType");
    perlinProfiles.setProfiles (perlinProfile1, rawInt ("motif1.length"),
                                perlinType1 == 0 ? 20 : perlinType1 == 1 ? 40 : 60, perlinUsesM1,
                                perlinProfile2, rawInt ("motif2.length"),
                                perlinType2 == 0 ? 20 : perlinType2 == 1 ? 40 : 60, perlinUsesM2);
    auto modulationLayoutNeedsRefresh = false;
    for (auto i = 0; i < 8; ++i)
    {
        const auto n = static_cast<size_t> (i);
        const auto prefix = "mod.slot" + juce::String (i + 1) + ".";
        const auto source = rawInt (prefix + "source");
        const auto midiCcDestination = rawInt (prefix + "destination")
                                     == ndlr::modulation::midiCc;
        const auto midiCcSource = source == 6;
        const auto showMidiCcControls = midiCcDestination || midiCcSource;
        modulationLayoutNeedsRefresh = modulationLayoutNeedsRefresh
            || modSlotCcNumber[n].isVisible() != showMidiCcControls
            || modSlotCcChannel[n].isVisible() != showMidiCcControls;
        if (! modSlotRange[n].isMouseButtonDown())
        {
            const auto savedLow = rawInt (prefix + "low");
            const auto savedHigh = rawInt (prefix + "high");
            modSlotRange[n].setMinAndMaxValues (juce::jmin (savedLow, savedHigh),
                                                juce::jmax (savedLow, savedHigh),
                                                juce::dontSendNotification);
        }
    }
    if (modulationLayoutNeedsRefresh)
        resized();
    const auto key = modValue (1, rawInt ("harmony.root"));
    const auto degree = modValue (3, rawInt ("harmony.degree") - 1);
    const auto scaleNameOf = [] (const NdlrEngine::HarmonySettings& settings)
    {
        return juce::String (settings.colourMode == ndlr::harmony::colourModeChromatic
            ? "Chromatic" : ndlr::harmony::scaleNames[static_cast<size_t> (juce::jlimit (
                  0, static_cast<int> (ndlr::harmony::scaleNames.size()) - 1, settings.scale))]);
    };
    {
        NdlrEngine::HarmonySettings wheelHarmony;
        wheelHarmony.root = key;
        wheelHarmony.scale = modValue (ndlr::modulation::harmonyMode, rawInt ("harmony.scale"));
        wheelHarmony.degree = degree;
        setColourSettings (wheelHarmony);
        NdlrEngine::applyStepChord (wheelChord, wheelHarmony);
        harmonyWheel.setSelection (wheelHarmony.root, wheelHarmony.degree);
        harmonyWheel.setHarmonyNames (scaleNameOf (wheelHarmony),
                                      NdlrEngine::chordName (wheelHarmony)
                                          + "  (" + activeColourName (wheelChord) + ")");
    }
    {
        // Harmony Seq : rythme, pas courant, accord joué et accords à venir.
        const auto steps = juce::jlimit (1, 16, sequencerSettings.steps);
        std::array<bool, 16> pulses {};
        for (auto step = 0; step < steps; ++step)
            pulses[static_cast<size_t> (step)] = ndlr::sequencer::isPulse (sequencerSettings, step);
        NdlrEngine::HarmonySettings panelHarmony;
        panelHarmony.root = key;
        panelHarmony.scale = modValue (ndlr::modulation::harmonyMode, rawInt ("harmony.scale"));
        panelHarmony.degree = degree;
        setColourSettings (panelHarmony);
        // Nom de l'accord et degré : celui d'un pas, ou celui du panneau.
        const auto describe = [&panelHarmony] (int code)
        {
            static const std::array<const char*, 7> romans { "I", "II", "III", "IV", "V", "VI", "VII" };
            auto chord = panelHarmony;
            NdlrEngine::applyStepChord (code, chord);
            // « G: II » : le pas a sa propre tonalité ou sa propre gamme.
            const auto tonality = ndlr::sequencer::hasOwnTonality (code)
                ? juce::String (keyNames[static_cast<size_t> (juce::jlimit (0, 11, chord.root))]) + ": "
                : juce::String();
            return std::pair<juce::String, juce::String> {
                NdlrEngine::chordName (chord),
                tonality + (ndlr::sequencer::isEngineChord (code)
                    ? ndlr::harmonic::degreeOf (ndlr::sequencer::baseChord (code)).id
                    : romans[static_cast<size_t> (juce::jlimit (0, 6, chord.degree))]) };
        };
        const auto addTo = [&describe] (juce::StringArray& list, int code)
        {
            const auto [name, roman] = describe (code);
            list.add (name + "\n" + roman);
        };
        juce::StringArray chords;
        if (sequencerSettings.enabled)
        {
            addTo (chords, playingChord);
            for (auto i = 0; i < ndlr::sequencer::previewLength - 1; ++i)
                if (const auto code = owner.getEngine().getSequencerPreview (i); ndlr::sequencer::isStepChord (code))
                    addTo (chords, code);
        }
        std::vector<ndlr::ui::HarmonyStepGrid::Cell> cells (static_cast<size_t> (steps));
        for (size_t step = 0; step < cells.size(); ++step)
        {
            if (const auto code = sequencerSettings.chords[step]; ndlr::sequencer::isStepChord (code))
                std::tie (cells[step].chord, cells[step].degree) = describe (code);
        }
        harmonyStepGrid.setState (std::move (cells), owner.getEngine().getSequencerStep(), selectedHarmonyStep);
        auto currentChord = 0;
        if (const auto position = owner.getEngine().getHarmonicLoopPosition();
            sequencerSettings.enabled && position >= 0 && position < sequencerSettings.harmonicLoop)
        {
            // Progression verrouillée : les accords restent en place, seul le
            // repère de l'accord en cours se déplace.
            const auto loop = owner.getEngine().getHarmonicLoop();
            chords.clear();
            for (auto i = 0; i < sequencerSettings.harmonicLoop; ++i)
                addTo (chords, loop[static_cast<size_t> (i)]);
            currentChord = position;
        }
        updateHarmonicSelection();
        std::array<bool, 16> selectedChords {};
        for (auto i = 0; i < juce::jmin (16, chords.size()); ++i)
            selectedChords[static_cast<size_t> (i)] = harmonicSelection.contains (i);
        harmonySeqView.setState (steps, pulses, owner.getEngine().getSequencerStep(), chords,
                                 sequencerSettings.enabled, currentChord, selectedChords);

        // Chaque mode montre ses propres réglages.
        const auto useHarmonicEngine = sequencerSettings.useHarmonicEngine;
        harmonySeqView.setVisible (useHarmonicEngine);
        harmonyStepGrid.setVisible (! useHarmonicEngine);
        for (auto* button : { &harmonyStepCopy, &harmonyStepPaste, &harmonyStepClear })
            button->setVisible (! useHarmonicEngine);
        harmonyStepPaste.setEnabled (! harmonyClipboard.empty());
        harmonyStepPaste.setButtonText (harmonyClipboard.empty()
            ? juce::String ("PASTE") : "PASTE " + juce::String (static_cast<int> (harmonyClipboard.size())));
        for (auto* button : { &harmonicLike, &harmonicDislike, &harmonicMemory })
            button->setVisible (useHarmonicEngine);
        harmonySeqHold.setVisible (useHarmonicEngine);
        for (const auto rhythmControl : { size_t { 2 }, size_t { 3 } }) // PULSES et ROT
        {
            harmonySeqControls[rhythmControl].setVisible (useHarmonicEngine);
            harmonySeqLabels[rhythmControl].setVisible (useHarmonicEngine);
        }
        for (auto& control : harmonicControls) control.setVisible (useHarmonicEngine);
        for (auto& label : harmonicLabels) label.setVisible (useHarmonicEngine);
        const auto canRate = owner.getEngine().canRateHarmonicTransition()
                          && rawInt ("harmonicEngine.learnRate") > 0;
        harmonicLike.setEnabled (canRate);
        harmonicDislike.setEnabled (canRate);
        if (engineIsPlaying)
            harmonicMode = engineChord / 64;
    }
    auto rhythmLength = juce::roundToInt (parameters.getRawParameterValue (editorPrefix + "rhythmLength")->load());
    const auto rawRhythmMode = rawInt (editorPrefix + "rhythmMode");
    auto rhythmMode = rawRhythmMode;
    auto pulsesValue = rawInt (editorPrefix + "euclideanPulses");
    auto signedRotationValue = rawInt (editorPrefix + "rotation");
    auto displayedDivision = modValue (selectedMotif == 0 ? ndlr::modulation::motif1Division
                                                          : ndlr::modulation::motif2Division,
                                       rawInt (editorPrefix + "division"));
    auto displayedRatchetVelocityMode = rawInt (editorPrefix + "ratchetVelocityMode");
    std::array<int, 32> rhythmStates {};
    std::array<int, 32> rhythmVelocities {};
    std::array<int, 32> rhythmRatchets {};
    for (auto step = 0; step < 32; ++step)
    {
        rhythmStates[static_cast<size_t> (step)] = juce::roundToInt (
            parameters.getRawParameterValue (editorPrefix + "rhythmState" + juce::String (step + 1))->load());
        rhythmVelocities[static_cast<size_t> (step)] = juce::roundToInt (
            parameters.getRawParameterValue (editorPrefix + "rhythmVelocity" + juce::String (step + 1))->load());
        rhythmRatchets[static_cast<size_t> (step)] = juce::roundToInt (
            parameters.getRawParameterValue (editorPrefix + "rhythmRatchet" + juce::String (step + 1))->load());
    }
    const auto rhythmDestination = selectedMotif == 0 ? ndlr::modulation::motif1Rhythm
                                                      : ndlr::modulation::motif2Rhythm;
    if (owner.isDestinationModulated (rhythmDestination))
    {
        NdlrAudioProcessor::RhythmMemory memory;
        if (owner.getRhythmMemory (owner.getModulatedDestinationValue (rhythmDestination), memory))
        {
            rhythmLength = memory.length; rhythmMode = memory.mode; pulsesValue = memory.pulses;
            signedRotationValue = memory.rotation; displayedDivision = memory.division;
            displayedRatchetVelocityMode = memory.ratchetVelocityMode;
            rhythmStates = memory.state; rhythmVelocities = memory.velocity; rhythmRatchets = memory.ratchet;
        }
    }
    rhythmMode = juce::jlimit (0, 1, rhythmMode);
    for (auto index = 0; index < 2; ++index)
        rhythmModeButtons[static_cast<size_t> (index)].setToggleState (
            index == rhythmMode, juce::dontSendNotification);
    previousRhythmMode[static_cast<size_t> (selectedMotif)] = juce::jlimit (0, 1, rawRhythmMode);
    if (! motif1RhythmLength.isMouseButtonDown()) motif1RhythmLength.setValue (rhythmLength, juce::dontSendNotification);
    if (! motif1EuclideanPulses.isMouseButtonDown()) motif1EuclideanPulses.setValue (pulsesValue, juce::dontSendNotification);
    if (! motif1Rotation.isMouseButtonDown()) motif1Rotation.setValue (signedRotationValue, juce::dontSendNotification);
    const auto pulses = juce::jlimit (1, rhythmLength, pulsesValue);
    const auto signedRotation = juce::jlimit (-(rhythmLength - 1), rhythmLength - 1, signedRotationValue);
    const auto rotation = (((-signedRotation) % rhythmLength) + rhythmLength) % rhythmLength;

    auto displayedStates = rhythmStates;
    auto displayedVelocities = rhythmVelocities;
    auto displayedRatchets = rhythmRatchets;
    if (rhythmMode == 1)
    {
        displayedStates = ndlr::rhythm::euclidean (rhythmLength, pulses, rotation);
    }
    else
    {
        for (auto step = 0; step < rhythmLength; ++step)
        {
            const auto source = (step + rotation) % rhythmLength;
            displayedStates[static_cast<size_t> (step)] = rhythmStates[static_cast<size_t> (source)];
            displayedVelocities[static_cast<size_t> (step)] = rhythmVelocities[static_cast<size_t> (source)];
            displayedRatchets[static_cast<size_t> (step)] = rhythmRatchets[static_cast<size_t> (source)];
        }
    }
    rhythmWheel.setLength (rhythmLength);
    rhythmWheel.setStates (displayedStates);
    rhythmWheel.setVelocities (displayedVelocities);
    rhythmWheel.setRatchets (displayedRatchets);
    rhythmWheel.setPlayhead (selectedMotif == 0 ? engine.getMotif1RhythmStep()
                                                : engine.getMotif2RhythmStep());
    static const juce::StringArray divisionLabels { "1nd","1n","1nt","2nd","2n","2nt","4nd","4n","4nt","8nd","8n","8nt","16nd","16n","16nt","32nd","32n","32nt","64nd","64n","128n" };
    rhythmWheel.setDivisionLabel (divisionLabels[juce::jlimit (0, 20, displayedDivision)]);
    rhythmWheel.setRatchetVelocityMode (displayedRatchetVelocityMode);

    std::array<bool, 20> usedSlots {};
    for (auto slot = 0; slot < 20; ++slot)
    {
        auto used = parameters.getRawParameterValue (
            "pattern.user" + juce::String (slot + 1) + ".used")->load() >= 0.5f;
        // Compatibilité avec les projets sauvegardés avant l'ajout du flag
        // « used » : un contenu différent du pattern initial compte aussi.
        for (auto step = 0; step < 16 && ! used; ++step)
            used = juce::roundToInt (parameters.getRawParameterValue (
                "pattern.user" + juce::String (slot + 1)
                + ".step" + juce::String (step + 1))->load())
                != NdlrEngine::motifPatternValue (0, step);
        usedSlots[static_cast<size_t> (slot)] = used;
    }
    // L'astérisque signale un pattern modifié mais non enregistré.
    const auto editSource = rawInt (editorPrefix + "customPatternSource") - 1;
    const auto editedPattern = isEditingPattern (parameters, editorPrefix, editSource)
        && readPattern (parameters, editorPrefix, editSource, true)
            != readPattern (parameters, editorPrefix, editSource, false) ? editSource : -1;
    if (displayedUsedMotif != selectedMotif || usedSlots != displayedUsedSlots
        || editedPattern != displayedEditedPattern)
    {
        for (auto index = 0; index < 20; ++index)
            patternSelector.changeItemText (
                index + 1, factoryPatternNames()[index] + (index == editedPattern ? " *" : ""));
        for (auto slot = 0; slot < 20; ++slot)
            patternSelector.changeItemText (
                slot + 21, userSlotText (slot + 21, usedSlots[static_cast<size_t> (slot)],
                                         slot + 20 == editedPattern));
        displayedUsedSlots = usedSlots;
        displayedEditedPattern = editedPattern;
        displayedUsedMotif = selectedMotif;
    }

    std::array<bool, 40> rhythmUsedSlots {};
    const auto rhythmMemories = parameters.state.getChildWithName ("RhythmMemories");
    for (auto slot = 0; slot < 40; ++slot)
    {
        const auto slotNumber = slot + 1;
        auto memory = rhythmMemories.getChildWithName ("User" + juce::String (slotNumber));
        auto used = memory.isValid() && static_cast<bool> (memory.getProperty ("used", false));
        if (! used && slotNumber >= 21)
        {
            memory = rhythmMemories.getChildWithName ("M1User" + juce::String (slotNumber));
            used = memory.isValid() && static_cast<bool> (memory.getProperty ("used", false));
            if (! used)
            {
                memory = rhythmMemories.getChildWithName ("M2User" + juce::String (slotNumber));
                used = memory.isValid() && static_cast<bool> (memory.getProperty ("used", false));
            }
        }
        rhythmUsedSlots[static_cast<size_t> (slot)] = used;
    }
    // Un slot modulé montre directement la mémoire jouée : rien n'y est modifié,
    // et SAVE y écrirait le rythme de base, qui n'est pas celui affiché.
    const auto rhythmIsModulated = owner.isDestinationModulated (rhythmDestination);
    rhythmSave.setEnabled (! rhythmIsModulated);
    const auto savedRhythmSlot = juce::jlimit (1, 40, rawInt (editorPrefix + "rhythmSlot"));
    const auto editedRhythmSlot = ! rhythmIsModulated && differsFromSlot (
        parameters, rhythmSlotValues (parameters.state, editorPrefix, savedRhythmSlot))
            ? savedRhythmSlot : -1;
    if (! displayedRhythmSlotsValid || rhythmUsedSlots != displayedRhythmUsedSlots
        || editedRhythmSlot != displayedEditedRhythmSlot)
    {
        const auto selectedSlot = juce::jmax (1, rhythmUserSlot.getSelectedId());
        rhythmUserSlot.clear (juce::dontSendNotification);
        for (auto slot = 1; slot <= 40; ++slot)
            rhythmUserSlot.addItem (userSlotText (
                slot, rhythmUsedSlots[static_cast<size_t> (slot - 1)], slot == editedRhythmSlot), slot);
        rhythmUserSlot.setSelectedId (selectedSlot, juce::dontSendNotification);
        displayedRhythmUsedSlots = rhythmUsedSlots;
        displayedEditedRhythmSlot = editedRhythmSlot;
        displayedRhythmSlotsValid = true;
    }
    // Même règle que pour Bass : le menu montre l'emplacement du motif affiché.
    const auto rhythmSlot = rhythmIsModulated
        ? juce::jlimit (1, 40, juce::roundToInt (owner.getModulatedDestinationValue (rhythmDestination)))
        : savedRhythmSlot;
    if (! rhythmUserSlot.isPopupActive() && displayedRhythmSlot != rhythmSlot)
    {
        rhythmUserSlot.setSelectedId (rhythmSlot, juce::dontSendNotification);
        displayedRhythmSlot = rhythmSlot;
    }

    const auto patternIndex = modValue (selectedMotif == 0 ? ndlr::modulation::motif1Pattern
                                                           : ndlr::modulation::motif2Pattern,
                                        rawInt (editorPrefix + "pattern"));
    const auto patternLength = modValue (selectedMotif == 0 ? ndlr::modulation::motif1Length
                                                            : ndlr::modulation::motif2Length,
                                         rawInt (editorPrefix + "length"));
    const auto patternType = juce::roundToInt (parameters.getRawParameterValue (editorPrefix + "patternType")->load());
    const auto selectedPerlinIsActive = selectedMotif == 0 ? perlinUsesM1 : perlinUsesM2;
    // Avec Perlin, les barres affichées ne sont pas les notes que SAVE écrirait.
    patternSave.setEnabled (! selectedPerlinIsActive);
    auto [patternValues, patternGates] = readPattern (
        parameters, editorPrefix, patternIndex,
        isEditingPattern (parameters, editorPrefix, patternIndex));
    if (selectedPerlinIsActive)
        for (auto step = 0; step < 16; ++step)
            patternValues[static_cast<size_t> (step)] = perlinDisplay.getPatternValue (selectedMotif, step);
    if (owner.isPatternGateModulated (selectedMotif))
        for (auto step = 0; step < 16; ++step)
            patternGates[static_cast<size_t> (step)] = owner.getModulatedPatternGate (
                selectedMotif, step);

    const auto patternAmplitude = modValue (
        selectedMotif == 0 ? ndlr::modulation::motif1ActivePattern
                           : ndlr::modulation::motif2ActivePattern,
        50);
    const auto patternMaximum = patternType == 0 ? 20 : patternType == 1 ? 40 : 60;
    for (auto& value : patternValues)
        value = NdlrEngine::applyPatternAmplitude (value, patternAmplitude, patternMaximum);
    patternDisplay.setPattern (patternValues, patternGates, patternLength,
                               patternMaximum,
                               selectedMotif == 0 ? engine.getMotif1Step()
                                                  : engine.getMotif2Step());

    NdlrEngine::HarmonySettings previewHarmony {
        modValue (ndlr::modulation::harmonyKey, rawInt ("harmony.root")),
        modValue (ndlr::modulation::harmonyMode, rawInt ("harmony.scale")),
        modValue (ndlr::modulation::harmonyDegree,
                  rawInt ("harmony.degree") - 1),
        0, 0
    };
    setColourSettings (previewHarmony);
    NdlrEngine::applyStepChord (playingChord, previewHarmony);
    NdlrEngine::PadSettings previewPad;
    previewPad.voicing = modValue (ndlr::modulation::padVoicing,
                                   rawInt ("pad.voicing"));
    previewPad.inversion = modValue (ndlr::modulation::padInversion,
                                     rawInt ("pad.inversionMode"));
    previewPad.registerOctaves = modValue (ndlr::modulation::padRegister,
                                           rawInt ("pad.register")) - 2;
    previewPad.voiceLeading = padVoiceLeading.getToggleState();
    // Avec Voice Leading, l'aperçu suit la même règle que le moteur : il part
    // des notes affichées précédemment pour choisir l'inversion la plus proche.
    auto preview = previewPad.voiceLeading && padPreviewNoteCount > 0
        ? NdlrEngine::calculateVoiceLedPadVoicing (previewHarmony, previewPad,
                                                   padPreviewNotes, padPreviewNoteCount)
        : NdlrEngine::calculatePadVoicing (previewHarmony, previewPad);
    padPreviewNotes = preview.notes;
    padPreviewNoteCount = preview.noteCount;
    const auto harmonyName = NdlrEngine::chordName (previewHarmony)
        + "  |  " + keyNames[static_cast<size_t> (
        juce::jlimit (0, 11, previewHarmony.root))]
        + " / " + scaleNameOf (previewHarmony)
        + " / " + activeColourName (playingChord)
        + " / degree " + juce::String (previewHarmony.degree + 1);
    ndlr::ui::PadVoicingControlState compactControls;
    compactControls.enabled = padOn.getToggleState();
    compactControls.strum = padStrum.getToggleState();
    compactControls.group = padGroup.getToggleState();
    compactControls.voicing = padVoicing.getText();
    compactControls.inversion = padInversionMode.getText();
    compactControls.registerOctaves = previewPad.registerOctaves;
    compactControls.velocity = modValue (ndlr::modulation::padVelocity,
                                         rawInt ("pad.velocity"));
    compactControls.midiChannel = rawInt ("pad.channel");
    compactControls.strumDivision = padStrumDivision.getText();
    compactControls.quantize = padQuantize.getText();
    padVoicingMiniView.setData (preview, harmonyName, std::move (compactControls));

    // Compteur musical au format NDLR-Max / Ableton : mesure . temps . double-croche.
    auto statusText = juce::String (engine.getTransportBar()) + " . "
                    + juce::String (engine.getTransportBeat()) + " . "
                    + juce::String (engine.getTransportSixteenth()) + "  |  ";
    if (externalClockSelected && ! owner.isExternalMidiClockDetected())
        statusText += "EXT WAIT";
    else
        statusText += juce::String (externalClockSelected ? "EXT " : "INT ")
                    + (engine.isTransportRunning() ? "PLAY" : "STOP");

    if (const auto step = engine.getMotif1Step(); step >= 0)
        statusText += "  |  M1 " + juce::String (step + 1).paddedLeft ('0', 2)
                    + "/" + juce::String (engine.getMotif1Length()).paddedLeft ('0', 2);

    if (const auto step = engine.getMotif2Step(); step >= 0)
        statusText += "  |  M2 " + juce::String (step + 1).paddedLeft ('0', 2)
                    + "/" + juce::String (engine.getMotif2Length()).paddedLeft ('0', 2);

    status.setText (statusText, juce::dontSendNotification);
}
