#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "UI/NdlrLookAndFeel.h"
#include "UI/HarmonyWheel.h"
#include "UI/RhythmWheel.h"
#include "UI/PatternDisplay.h"
#include "UI/ChoiceComboBox.h"
#include "UI/DronePatternGrid.h"
#include "UI/PadVoicingPreview.h"
#include "UI/LayoutDebugOverlay.h"
#include "UI/LfoScope.h"
#include "UI/PerlinDisplay.h"
#include "UI/HarmonySequencerView.h"
#include "UI/HarmonyStepGrid.h"
#include "Engine/ChordSelection.h"

class NdlrAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                       private juce::MultiTimer,
                                       private juce::ChangeListener
{
public:
    explicit NdlrAudioProcessorEditor (NdlrAudioProcessor& processorToEdit);
    ~NdlrAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback (int timerID) override;
    void changeListenerCallback (juce::ChangeBroadcaster* source) override;
    void layoutHeader();
    void layoutGeneratorTabs();
    void ensureGeneratorContainersAreVisible();
    void layoutMotifControls (int motifIndex);
    void layoutPatternEditorControls();
    void layoutDroneControls();
    void layoutDroneSourceButtons (juce::Point<int> position);
    void layoutPadControls();
    void updateModMidiCcLayout();
    void layoutModMatrix();
    void migrateModMatrixLayoutIfNeeded();
    void migratePerlinSlidersIfNeeded();
    void migrateLfoSlidersIfNeeded();
    void migrateVelocitySlidersIfNeeded();
    std::vector<std::pair<juce::Component*, juce::Component*>> motifLayoutPairs();
    void migrateMotifCompactLayoutIfNeeded();
    void updateVelocityLabels();
    void updateLfoLabels (int lfo);
    void placeLfoRate (size_t lfo);
    void updatePerlinLabel (int index);
    void layoutLfoTabs();
    void migrateToCompiledDefaultLayoutIfNeeded();
    void confirmLayoutReset();
    void resetLayoutToCompiledDefault();
    void migrateTabsOutOfParentPanelsIfNeeded();
    void mirrorLfo2And3LayoutFromLfo1IfNeeded();
    void migrateLfoStartModeControlsIfNeeded();
    void migrateLfoScopeLayoutIfNeeded();
    void layoutLfoPage (size_t lfo);
    void updateLfoScope (int lfo);
    void mirrorMotif1LayoutFromMotif2IfNeeded();
    void migrateMotifLengthsToPatternEditorIfNeeded();
    void migrateHarmonyMidiChannelsToHeaderIfNeeded();
    void migrateMidiClockControlsToHeaderIfNeeded();
    void migrateAllNotesOffColourIfNeeded();
    void migrateHarmonySeqColoursIfNeeded();
    void migrateHarmonicEngineLayoutIfNeeded();
    void layoutHarmonicEngineTopRow();
    void layoutHarmonicEngineGrid();
    void showHarmonicMemoryMenu();
    void migrateHarmonyStepLayoutIfNeeded();
    void migrateIncDecButtonsIfNeeded();
    void layoutHarmonyStepSequencer();
    void layoutHarmonyDisplay();
    void selectHarmonyStep (int step);
    void writeSelectedHarmonyStep (int degree);
    void writeSelectedHarmonyTonality (int root, int scale);
    void updateHarmonyScaleTarget();
    void copyHarmonySteps();
    void pasteHarmonySteps();
    void showClearHarmonyStepsMenu();
    [[nodiscard]] ndlr::sequencer::PanelChord panelChord() const;
    void teachHarmonicProgression();
    void chooseHarmonicProfile (bool save);
    void migrateMotifSourceButtonsIfNeeded();
    void migrateMotifRegisterMenusIfNeeded();
    void migrateRhythmModeButtonsIfNeeded();
    void migrateDronePatternGridIfNeeded();
    void migrateLoadButtonsRemovalIfNeeded();
    void migrateDroneSourceButtonsIfNeeded();
    void migratePadToCompactLayoutIfNeeded();
    void migratePadVoiceLeadingButtonIfNeeded();
    void placePadVoiceLeadingNextToOn();
    void migratePatternEditorIntoGeneratorsIfNeeded();

    NdlrAudioProcessor& owner;
    ndlr::ui::LookAndFeel ndlrLookAndFeel;
    juce::Label title;
    juce::Label status;
    juce::ToggleButton transportPlay { "PLAY" };
    juce::Slider transportTempo;
    juce::ComboBox transportClockSource;
    juce::ToggleButton transportClockOut { "CLOCK OUT" };
    juce::TextButton panicButton { "ALL NOTES OFF" };
    juce::ToggleButton layoutDebugButton { "LAYOUT" };
    ndlr::ui::LayoutDebugOverlay layoutDebugOverlay;
    juce::Label harmonyText;
    ndlr::ui::HarmonyWheel harmonyWheel;
    juce::Label placeholderText;
    juce::ToggleButton droneOn { "ON" };
    juce::ComboBox dronePosition, droneType, droneDivision, droneChannel;
    ndlr::ui::ChoiceComboBox dronePatternSlot;
    juce::Slider droneVelocity, dronePatternLength;
    std::array<juce::TextButton, 4> droneSourceButtons;
    juce::TextButton dronePatternSave { "SAVE" };
    juce::Label dronePositionLabel, droneTypeLabel, droneSourceLabel, droneDivisionLabel;
    juce::Label droneVelocityLabel, droneChannelLabel, dronePatternLengthLabel;
    ndlr::ui::DronePatternGrid dronePatternGrid;
    juce::ToggleButton padOn { "ON" }, padStrum { "STRUM" }, padGroup { "GROUP" };
    juce::ToggleButton padVoiceLeading { "VOICE LEADING" };
    std::array<int, 22> padPreviewNotes {};
    int padPreviewNoteCount = 0;
    juce::Slider padVelocity;
    juce::ComboBox padVoicing, padInversionMode, padRegister;
    juce::ComboBox padStrumDivision, padChannel, padQuantize;
    juce::Label padVoicingLabel, padInversionLabel, padRegisterLabel, padVelocityLabel;
    juce::Label padChannelLabel, padDivisionLabel, padQuantizeLabel;
    ndlr::ui::PadVoicingMiniView padVoicingMiniView;
    std::array<juce::ComboBox,3> modLfoShape, modLfoDivision;
    std::array<juce::ComboBox,3> modLfoMode, modLfoAmplitudeSource;
    std::array<juce::ComboBox,3> modLfoAmplitudeCcNumber, modLfoAmplitudeCcChannel;
    std::array<juce::Slider,3> modLfoRate, modLfoProbability, modLfoPulseWidth,
                               modLfoLength, modLfoPhase, modLfoAmplitude;
    std::array<juce::ToggleButton,3> modLfoSync, modLfoRetrigger;
    std::array<juce::ToggleButton,8> modSlotOn;
    std::array<juce::ComboBox,8> modSlotSource, modSlotDestination;
    std::array<juce::ComboBox,8> modSlotCcNumber, modSlotCcChannel;
    std::array<juce::Slider,8> modSlotAmount, modSlotRange;
    std::array<std::array<juce::Label, 10>, 3> modLfoTabLabels;
    std::array<ndlr::ui::LfoScope, 3> modLfoScopes;
    std::array<juce::Label,6> modSlotLabels;
    juce::Label modCcNumberLabel, modCcChannelLabel;
    ndlr::ui::PerlinDisplay perlinDisplay;
    ndlr::ui::PerlinProfiles perlinProfiles;
    juce::ToggleButton perlinOn { "ON" }, perlinM1 { "M1" }, perlinM2 { "M2" };
    std::array<juce::Slider, 7> perlinControls;
    std::array<juce::Label, 7> perlinLabels;
    std::array<juce::Component, 3> lfoTabPages;
    juce::Component perlinTabPage;
    // Onglet Harmony Seq : séquenceur harmonique algorithmique.
    juce::Component harmonySeqTabPage;
    ndlr::ui::HarmonySequencerView harmonySeqView;
    juce::ToggleButton harmonySeqOn { "ON" }, harmonySeqHold { "HOLD" };
    std::array<juce::Slider, 4> harmonySeqControls; // DIV (mesures), STEPS, PULSES, ROT
    std::array<juce::Label, 4> harmonySeqLabels;
    // Chords Sequencer : pas, sélection et presse-papiers d'accords.
    ndlr::ui::HarmonyStepGrid harmonyStepGrid;
    juce::TextButton harmonyStepCopy { "COPY" }, harmonyStepPaste { "PASTE" }, harmonyStepClear { "CLEAR" };
    std::vector<int> harmonyClipboard;
    ndlr::sequencer::ChordSelection harmonicSelection; // Maj+clic dans Harmonic Engine 2
    void updateHarmonicSelection();
    int selectedHarmonyStep = -1;
    int editedHarmonyColour = 0; // couleur du panneau déjà prise en compte
    // Harmonic Engine 2.
    static constexpr int harmonySeqTopRowY = 20; // laisse la place du libellé LOOP
    static constexpr int harmonicControlCount = 13, harmonicLoopIndex = 12;
    int harmonicMode = 0; // 0 majeur, 1 mineur : mode proposé pour l'apprentissage
    juce::ComboBox harmonySeqAlgorithm;
    juce::TextButton harmonicLike { "LIKE" }, harmonicDislike { "DISLIKE" }, harmonicMemory { "MEMORY" };
    std::array<juce::Slider, harmonicControlCount> harmonicControls;
    std::array<juce::Label, harmonicControlCount> harmonicLabels;
    std::unique_ptr<juce::FileChooser> harmonicProfileChooser;
    juce::TabbedComponent lfoTabs { juce::TabbedButtonBar::TabsAtTop };
    std::array<juce::Component, 4> generatorTabPages;
    juce::TabbedComponent generatorTabs { juce::TabbedButtonBar::TabsAtTop };

    ndlr::ui::SectionPanel harmony { "Harmony", ndlr::ui::green };
    ndlr::ui::SectionPanel motif1 { {}, ndlr::ui::cyan };
    ndlr::ui::SectionPanel motif2 { {}, ndlr::ui::orange };
    ndlr::ui::SectionPanel patternEditorPanel { "Pattern Editor", ndlr::ui::green };
    ndlr::ui::SectionPanel pad { {}, ndlr::ui::green };
    ndlr::ui::SectionPanel drone { {}, ndlr::ui::green };
    ndlr::ui::SectionPanel modMatrix { "Mod Matrix", ndlr::ui::green };
    ndlr::ui::SectionPanel rhythmEditor { "Rhythm Editor", ndlr::ui::green };
    ndlr::ui::RhythmWheel rhythmWheel;
    ndlr::ui::PatternDisplay patternDisplay;
    ndlr::ui::ChoiceComboBox patternSelector;
    juce::TextButton patternSave { "SAVE" };

    juce::ToggleButton motif1On { "ON" };
    juce::Slider motif1Length;
    juce::ComboBox motif1Variation;
    juce::Slider motif1Velocity;
    juce::Label lengthLabel;
    juce::Label variationLabel;
    juce::Label velocityLabel;
    juce::Label channelLabel;
    juce::ComboBox harmonyScale;
    juce::ComboBox harmonyType;
    // Mode d'enrichissement : COLORS affiche harmonyType (diatonique) ou
    // harmonyChromaticType (chromatique), au même emplacement.
    juce::ComboBox harmonyColourMode, harmonyChromaticType;
    juce::ToggleButton harmonyEleventh { "11TH" };
    juce::ComboBox harmonyKeyMidiChannel, harmonyDegreeMidiChannel;
    juce::Label harmonyScaleLabel;
    juce::Label harmonyTypeLabel;
    juce::Label harmonyColourModeLabel;
    juce::Label harmonyKeyMidiChannelLabel, harmonyDegreeMidiChannelLabel;
    juce::ComboBox motif1Channel;
    std::array<juce::TextButton, 3> motif1PatternTypeButtons;
    juce::ComboBox motif1Register;
    juce::Slider motif1RhythmLength;
    std::array<juce::TextButton, 2> rhythmModeButtons;
    juce::Slider motif1EuclideanPulses;
    juce::Slider motif1Rotation;
    juce::Label rhythmModeLabel;
    juce::Label rhythmLengthLabel;
    juce::Label rhythmBeatsLabel;
    juce::Label rhythmRotateLabel;
    ndlr::ui::ChoiceComboBox rhythmUserSlot;
    juce::TextButton rhythmSave { "SAVE" };
    juce::Slider motif1Humanize;
    juce::ComboBox motif1Accent;
    juce::Label humanizeLabel;
    juce::Label accentLabel;
    juce::Label patternTypeLabel;
    juce::Label positionLabel;

    juce::ToggleButton motif2On { "ON" };
    juce::ComboBox motif2Variation;
    juce::Slider motif2Velocity;
    juce::ComboBox motif2Channel;
    std::array<juce::TextButton, 3> motif2PatternTypeButtons;
    juce::ComboBox motif2Register;
    juce::Slider motif2Humanize;
    juce::ComboBox motif2Accent;
    juce::Label motif2VariationLabel;
    juce::Label motif2VelocityLabel, motif2ChannelLabel;
    juce::Label motif2PatternTypeLabel, motif2PositionLabel;
    juce::Label motif2HumanizeLabel, motif2AccentLabel;

    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::unique_ptr<ButtonAttachment> motif1OnAttachment;
    std::unique_ptr<ButtonAttachment> transportPlayAttachment;
    std::unique_ptr<SliderAttachment> transportTempoAttachment;
    std::unique_ptr<ComboAttachment> transportClockSourceAttachment;
    std::unique_ptr<ButtonAttachment> transportClockOutAttachment;
    std::unique_ptr<ComboAttachment> harmonyScaleAttachment;
    std::unique_ptr<ComboAttachment> harmonyTypeAttachment;
    std::unique_ptr<ComboAttachment> harmonyColourModeAttachment, harmonyChromaticTypeAttachment;
    std::unique_ptr<ButtonAttachment> harmonyEleventhAttachment;
    std::unique_ptr<ComboAttachment> harmonyKeyMidiChannelAttachment, harmonyDegreeMidiChannelAttachment;
    std::unique_ptr<SliderAttachment> motif1LengthAttachment;
    std::unique_ptr<ComboAttachment> motif1VariationAttachment;
    std::unique_ptr<SliderAttachment> motif1VelocityAttachment;
    std::unique_ptr<ComboAttachment> motif1ChannelAttachment, motif1RegisterAttachment;
    std::unique_ptr<SliderAttachment> motif1RhythmLengthAttachment;
    std::unique_ptr<SliderAttachment> motif1EuclideanPulsesAttachment;
    std::unique_ptr<SliderAttachment> motif1RotationAttachment;
    std::unique_ptr<ButtonAttachment> motif2OnAttachment;
    std::unique_ptr<ComboAttachment> motif2VariationAttachment;
    std::unique_ptr<SliderAttachment> motif2VelocityAttachment;
    std::unique_ptr<ComboAttachment> motif2ChannelAttachment, motif2RegisterAttachment;
    std::unique_ptr<SliderAttachment> motif2HumanizeAttachment;
    std::unique_ptr<ComboAttachment> motif2AccentAttachment;

    int selectedMotif = 0;
    static constexpr int mainUiTimerId = 1;
    static constexpr int midiHarmonyTimerId = 2;
    static constexpr int patternGateFeedbackTimerId = 3;
    uint64_t displayedMidiHarmonyGeneration = 0;
    bool showingModulatedPatternGates = false;
    void selectMotif (int motifIndex);
    std::unique_ptr<SliderAttachment> motif1HumanizeAttachment;
    std::unique_ptr<ComboAttachment> motif1AccentAttachment;
    std::unique_ptr<ButtonAttachment> droneOnAttachment;
    std::unique_ptr<ComboAttachment> dronePositionAttachment, droneTypeAttachment;
    std::unique_ptr<ComboAttachment> droneDivisionAttachment, droneChannelAttachment;
    std::unique_ptr<SliderAttachment> droneVelocityAttachment, dronePatternLengthAttachment;
    std::unique_ptr<ButtonAttachment> padOnAttachment, padStrumAttachment, padGroupAttachment,
        padVoiceLeadingAttachment;
    std::unique_ptr<SliderAttachment> padVelocityAttachment;
    std::unique_ptr<ComboAttachment> padVoicingAttachment, padRegisterAttachment;
    std::unique_ptr<ComboAttachment> padDivisionAttachment, padChannelAttachment;
    std::unique_ptr<ComboAttachment> padQuantizeAttachment, padInversionModeAttachment;
    std::array<std::unique_ptr<ComboAttachment>,3> modLfoShapeAttachment, modLfoDivisionAttachment;
    std::array<std::unique_ptr<ComboAttachment>,3> modLfoAmplitudeSourceAttachment;
    std::array<std::unique_ptr<ComboAttachment>,3> modLfoAmplitudeCcNumberAttachment, modLfoAmplitudeCcChannelAttachment;
    std::array<std::unique_ptr<SliderAttachment>,3> modLfoRateAttachment,
        modLfoProbabilityAttachment, modLfoPulseWidthAttachment,
        modLfoLengthAttachment, modLfoPhaseAttachment, modLfoAmplitudeAttachment;
    std::array<std::unique_ptr<ButtonAttachment>,3> modLfoSyncAttachment, modLfoRetriggerAttachment;
    std::array<std::unique_ptr<ButtonAttachment>,8> modSlotOnAttachment;
    std::array<std::unique_ptr<ComboAttachment>,8> modSlotSourceAttachment, modSlotDestinationAttachment;
    std::array<std::unique_ptr<ComboAttachment>,8> modSlotCcNumberAttachment, modSlotCcChannelAttachment;
    std::array<std::unique_ptr<SliderAttachment>,8> modSlotAmountAttachment;
    std::unique_ptr<ButtonAttachment> perlinOnAttachment, perlinM1Attachment, perlinM2Attachment;
    std::array<std::unique_ptr<SliderAttachment>, 7> perlinControlAttachments;
    std::unique_ptr<ButtonAttachment> harmonySeqOnAttachment, harmonySeqHoldAttachment;
    std::unique_ptr<ComboAttachment> harmonySeqAlgorithmAttachment;
    std::array<std::unique_ptr<SliderAttachment>, harmonicControlCount> harmonicControlAttachments;
    std::array<std::unique_ptr<SliderAttachment>, 4> harmonySeqControlAttachments;
    std::array<bool, 20> displayedUsedSlots {};
    int displayedUsedMotif = -1;
    int displayedEditedPattern = -1;
    std::array<bool, 40> displayedRhythmUsedSlots {};
    bool displayedRhythmSlotsValid = false;
    int displayedRhythmSlot = -1;
    int displayedEditedRhythmSlot = -1;
    std::array<bool, 20> displayedDronePatternUsedSlots {};
    bool displayedDronePatternSlotsValid = false;
    int displayedDronePatternSlot = -1;
    int displayedEditedDroneSlot = -1;
    std::array<int, 2> previousRhythmMode { 0, 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NdlrAudioProcessorEditor)
};
