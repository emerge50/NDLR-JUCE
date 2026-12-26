#pragma once

#include <JuceHeader.h>
#include "NdlrLookAndFeel.h"

namespace ndlr::ui
{
// Pas du Chords Sequencer. Un clic sélectionne un pas : la roue et le panneau
// Harmony y écrivent alors leur accord. Un second clic le désélectionne.
class HarmonyStepGrid final : public juce::Component
{
public:
    struct Cell
    {
        juce::String chord, degree;     // vides : pas sans accord
        bool active = false;            // le rythme joue ce pas
        bool operator== (const Cell& other) const
        { return chord == other.chord && degree == other.degree && active == other.active; }
    };

    std::function<void (int step)> onStepClicked;

    void setState (std::vector<Cell> newCells, int newPlaying, int newSelected)
    {
        if (cells == newCells && playing == newPlaying && selected == newSelected) return;
        cells = std::move (newCells);
        playing = newPlaying;
        selected = newSelected;
        repaint();
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        for (auto step = 0; step < static_cast<int> (cells.size()); ++step)
            if (cellBounds (step).contains (event.position))
            {
                if (onStepClicked) onStepClicked (step);
                return;
            }
    }

    void paint (juce::Graphics& g) override
    {
        for (auto step = 0; step < static_cast<int> (cells.size()); ++step)
        {
            const auto& cell = cells[static_cast<size_t> (step)];
            const auto box = cellBounds (step).reduced (1.5f);
            const auto isPlaying = step == playing;
            const auto isSelected = step == selected;
            const auto strength = cell.active ? 1.0f : 0.45f;

            g.setColour (isPlaying ? green.withAlpha (0.28f) : juce::Colour { 0xff091011 });
            g.fillRoundedRectangle (box, 3.0f);
            g.setColour (isSelected ? orange : isPlaying ? green : panelEdge);
            g.drawRoundedRectangle (box, 3.0f, isSelected ? 2.0f : 1.0f);

            auto content = box.reduced (4.0f, 2.0f);
            auto top = content.removeFromTop (juce::jmin (11.0f, content.getHeight() * 0.4f));
            g.setFont (juce::FontOptions { 9.5f, juce::Font::bold });
            g.setColour (isSelected ? orange : muted.withMultipliedAlpha (strength));
            g.drawText (juce::String (step + 1), top, juce::Justification::centredLeft);
            const auto dot = juce::Rectangle<float> (6.0f, 6.0f)
                                 .withCentre ({ top.getRight() - 3.0f, top.getCentreY() });
            g.setColour (green.withMultipliedAlpha (strength));
            if (cell.active) g.fillEllipse (dot);
            else             g.drawEllipse (dot.reduced (0.5f), 1.0f);

            if (cell.chord.isEmpty())
            {
                g.setColour (muted.withMultipliedAlpha (0.6f * strength));
                g.drawText ("-", content, juce::Justification::centred);
                continue;
            }
            g.setColour (text.withMultipliedAlpha (strength));
            if (content.getHeight() >= 30.0f && cell.degree.isNotEmpty())
            {
                const auto degree = content.removeFromBottom (14.0f);
                g.setFont (juce::FontOptions { 12.0f, juce::Font::bold });
                g.drawText (cell.degree, degree, juce::Justification::centred, false);
            }
            drawChordName (g, cell.chord, content, box.getHeight() > 90.0f ? 19.0f : 15.0f);
        }
    }

private:
    [[nodiscard]] juce::Rectangle<float> cellBounds (int step) const
    {
        const auto count = juce::jmax (1, static_cast<int> (cells.size()));
        const auto rows = count > 8 ? 2 : 1;
        const auto columns = (count + rows - 1) / rows;
        const auto width = static_cast<float> (getWidth()) / static_cast<float> (columns);
        const auto height = static_cast<float> (getHeight()) / static_cast<float> (rows);
        return { static_cast<float> (step % columns) * width,
                 static_cast<float> (step / columns) * height, width, height };
    }

    std::vector<Cell> cells;
    int playing = -1, selected = -1;
};
}
