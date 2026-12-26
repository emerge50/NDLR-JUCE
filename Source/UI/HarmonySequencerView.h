#pragma once

#include <JuceHeader.h>
#include "NdlrLookAndFeel.h"

namespace ndlr::ui
{
// Affichage du séquenceur harmonique : en haut, son rythme euclidien (pas
// courant en surbrillance) ; en bas, l'accord joué puis les accords à venir.
class HarmonySequencerView final : public juce::Component
{
public:
    void setState (int newSteps, const std::array<bool, 16>& newPulses, int newCurrentStep,
                   const juce::StringArray& newChords, bool newActive,
                   int newCurrentChord, const std::array<bool, 16>& newSelected)
    {
        if (newSteps == steps && newPulses == pulses && newCurrentStep == currentStep
            && newChords == chords && newActive == active && newCurrentChord == currentChord
            && newSelected == selected)
            return;
        steps = juce::jlimit (1, 16, newSteps);
        pulses = newPulses;
        currentStep = newCurrentStep;
        chords = newChords;
        active = newActive;
        currentChord = newCurrentChord;
        selected = newSelected;
        repaint();
    }

    // Clic sur un accord ; -1 : à côté.
    std::function<void (int index, bool shift)> onChordClicked;

    void mouseDown (const juce::MouseEvent& event) override
    {
        auto clicked = -1;
        for (auto i = 0; i < chords.size(); ++i)
            if (chordBounds (i).contains (event.position))
                clicked = i;
        if (onChordClicked) onChordClicked (clicked, event.mods.isShiftDown());
    }

    void paint (juce::Graphics& g) override
    {
        auto area = getLocalBounds().toFloat().reduced (2.0f);
        g.setColour (panelEdge);
        g.drawRoundedRectangle (area, 4.0f, 1.0f);
        area.reduce (6.0f, 5.0f);

        // Rythme : un point par pas, plein pour une impulsion.
        auto rhythmRow = area.removeFromTop (juce::jmin (18.0f, area.getHeight() * 0.3f));
        const auto cell = rhythmRow.getWidth() / static_cast<float> (steps);
        const auto diameter = juce::jmin (cell - 3.0f, rhythmRow.getHeight() - 4.0f);
        for (auto step = 0; step < steps; ++step)
        {
            const auto centre = juce::Point<float> (rhythmRow.getX() + cell * (static_cast<float> (step) + 0.5f),
                                                    rhythmRow.getCentreY());
            const auto dot = juce::Rectangle<float> (diameter, diameter).withCentre (centre);
            const auto isCurrent = active && step == currentStep;
            const auto colour = isCurrent ? text : green.withAlpha (active ? 1.0f : 0.45f);
            g.setColour (colour);
            if (pulses[static_cast<size_t> (step)])
                g.fillEllipse (dot);
            else
                g.drawEllipse (dot.reduced (diameter * 0.25f), 1.2f);
        }

        // Accords : l'accord courant, puis les suivants.
        if (chords.isEmpty())
            return;
        const auto count = chords.size();
        for (auto i = 0; i < count; ++i)
        {
            const auto box = chordBounds (i);
            const auto isNow = i == currentChord;
            const auto isSelected = i < 16 && selected[static_cast<size_t> (i)];
            g.setColour (isNow ? green.withAlpha (active ? 0.28f : 0.12f) : panel.brighter (0.08f));
            g.fillRoundedRectangle (box, 3.0f);
            g.setColour (isSelected ? orange : isNow ? green : panelEdge);
            g.drawRoundedRectangle (box, 3.0f, isSelected ? 2.0f : 1.0f);
            g.setColour (isNow || isSelected ? text : muted);
            auto content = box.reduced (3.0f, 2.0f);
            const auto degree = chords[i].fromFirstOccurrenceOf ("\n", false, false);
            if (degree.isNotEmpty())
            {
                g.setFont (juce::FontOptions { 10.5f, juce::Font::bold });
                g.drawText (degree, content.removeFromBottom (content.getHeight() * 0.45f),
                            juce::Justification::centred, false);
            }
            drawChordName (g, chords[i].upToFirstOccurrenceOf ("\n", false, false),
                           content, isNow ? 12.0f : 10.5f);
        }
    }

private:
    [[nodiscard]] juce::Rectangle<float> chordBounds (int index) const
    {
        auto area = getLocalBounds().toFloat().reduced (2.0f).reduced (6.0f, 5.0f);
        area.removeFromTop (juce::jmin (18.0f, area.getHeight() * 0.3f) + 5.0f);
        const auto gap = 4.0f;
        const auto count = static_cast<float> (juce::jmax (1, chords.size()));
        const auto width = (area.getWidth() - gap * (count - 1.0f)) / count;
        return { area.getX() + static_cast<float> (index) * (width + gap), area.getY(), width, area.getHeight() };
    }

    std::array<bool, 16> selected {};
    int steps = 4;
    std::array<bool, 16> pulses {};
    int currentStep = -1;
    juce::StringArray chords;
    bool active = false;
    int currentChord = 0; // 0, sauf dans une progression verrouillée
};
}
