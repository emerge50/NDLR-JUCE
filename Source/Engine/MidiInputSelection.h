#pragma once

#include <JuceHeader.h>

namespace ndlr::midi
{
// Port dédié à l'entrée de NDLR, par exemple « Gestionnaire IAC NDLR Midi IN ».
[[nodiscard]] inline bool isNdlrInput (const juce::String& name)
{
    return name.containsIgnoreCase ("NDLR") && name.trimEnd().endsWithIgnoreCase (" IN");
}

// Prépare les entrées MIDI enregistrées (élément DEVICESETUP de JUCE) avant leur
// ouverture, pour que la sortie de NDLR ne revienne pas dans son entrée :
// - si le port NDLR IN existe, il devient la seule entrée active ;
// - sinon, seul le bus IAC déjà utilisé comme sortie est retiré des entrées.
inline void selectStartupInputs (juce::XmlElement& setup,
                                 const juce::Array<juce::MidiDeviceInfo>& inputs,
                                 const juce::Array<juce::MidiDeviceInfo>& outputs)
{
    // Le nom enregistré peut être périmé si le bus a été renommé dans macOS :
    // l'identifiant fait foi.
    auto outputName = setup.getStringAttribute ("defaultMidiOutput");
    const auto outputIdentifier = setup.getStringAttribute ("defaultMidiOutputDevice");
    for (const auto& output : outputs)
        if (output.identifier == outputIdentifier)
            outputName = output.name;

    // Un bus IAC porte le même nom des deux côtés et renvoie ce qu'il reçoit.
    // Un appareil physique peut aussi partager son nom, mais sans créer de boucle.
    const auto loopsBack = [&outputName] (const juce::MidiDeviceInfo& input)
    { return input.name == outputName && input.name.contains ("IAC"); };

    for (const auto& input : inputs)
    {
        if (! isNdlrInput (input.name) || loopsBack (input)) continue;
        setup.deleteAllChildElementsWithTagName ("MIDIINPUT");
        auto* child = setup.createNewChildElement ("MIDIINPUT");
        child->setAttribute ("name", input.name);
        child->setAttribute ("identifier", input.identifier);
        return;
    }

    for (const auto& input : inputs)
    {
        if (! loopsBack (input)) continue;
        while (auto* child = setup.getChildByAttribute ("identifier", input.identifier))
            setup.removeChildElement (child, true);
    }
}
}
