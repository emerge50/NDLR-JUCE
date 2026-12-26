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
                   int newCurrentChord = 0)
    {
        if (newSteps == steps && newPulses == pulses && newCurrentStep == currentStep
            && newChords == chords && newActive == active && newCurrentChord == currentChord)
            return;
        steps = juce::jlimit (1, 16, newSteps);
        pulses = newPulses;
        currentStep = newCurrentStep;
        chords = newChords;
        active = newActive;
        currentChord = newCurrentChord;
        repaint();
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
        area.removeFromTop (5.0f);

        // Accords : l'accord courant, puis les suivants.
        if (chords.isEmpty())
            return;
        const auto count = chords.size();
        const auto gap = 4.0f;
        const auto boxWidth = (area.getWidth() - gap * static_cast<float> (count - 1))
                            / static_cast<float> (count);
        for (auto i = 0; i < count; ++i)
        {
            const auto box = juce::Rectangle<float> (area.getX() + static_cast<float> (i) * (boxWidth + gap),
                                                     area.getY(), boxWidth, area.getHeight());
            const auto isNow = i == currentChord;
            g.setColour (isNow ? green.withAlpha (active ? 0.28f : 0.12f) : panel.brighter (0.08f));
            g.fillRoundedRectangle (box, 3.0f);
            g.setColour (isNow ? green : panelEdge);
            g.drawRoundedRectangle (box, 3.0f, 1.0f);
            g.setColour (isNow ? text : muted);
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
    int steps = 4;
    std::array<bool, 16> pulses {};
    int currentStep = -1;
    juce::StringArray chords;
    bool active = false;
    int currentChord = 0; // 0, sauf dans une progression verrouillée
};
}
