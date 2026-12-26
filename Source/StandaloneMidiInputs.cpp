#include "StandaloneMidiInputs.h"
#include "Engine/MidiInputSelection.h"
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>

void ndlr::standalone::prepareMidiInputs()
{
    auto* holder = juce::StandalonePluginHolder::getInstance();
    if (holder == nullptr || holder->settings == nullptr) return;

    // Aucun réglage enregistré : JUCE n'ouvre aucune entrée MIDI.
    const auto setup = holder->settings->getXmlValue ("audioSetup");
    if (setup == nullptr) return;

    ndlr::midi::selectStartupInputs (*setup, juce::MidiInput::getAvailableDevices(),
                                     juce::MidiOutput::getAvailableDevices());
    holder->settings->setValue ("audioSetup", setup.get());
}
