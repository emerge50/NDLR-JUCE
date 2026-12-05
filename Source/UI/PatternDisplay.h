#pragma once
#include <JuceHeader.h>

namespace ndlr::ui
{
class PatternDisplay final : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<void (int step, int value)> onStepChanged;
    std::function<void (int step, int gate)> onGateChanged;
    void setAccentColour (juce::Colour colour) { accentColour = colour; repaint(); }
    void setGates (std::array<int, 16> gates)
    {
        if (patternGates == gates) return;
        patternGates = gates;
        repaint();
    }

    void setPattern (std::array<int, 16> values, std::array<int, 16> gates,
                     int length, int maximum, int playhead)
    {
        pattern = values; patternGates = gates; activeLength = juce::jlimit (1, 16, length);
        maxValue = juce::jmax (1, maximum); currentStep = playhead; repaint();
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        editedStep = stepFromPointer (event.position);
        dragStart = event.position;
        editMode = event.mods.isShiftDown() || isNearGateHandle (event.position, editedStep)
                 ? EditMode::gate : EditMode::none;
        if (editMode == EditMode::gate)
            editFromPointer (event.position);
    }
    void mouseDrag (const juce::MouseEvent& event) override
    {
        if (editMode == EditMode::none)
        {
            const auto delta = event.position - dragStart;
            if (juce::jmax (std::abs (delta.x), std::abs (delta.y)) < 3.0f)
                return;
            editMode = std::abs (delta.x) > std::abs (delta.y)
                     ? EditMode::gate : EditMode::value;
        }
        editFromPointer (event.position);
    }
    void mouseUp (const juce::MouseEvent& event) override
    {
        if (editMode == EditMode::none)
        {
            editMode = EditMode::value;
            editFromPointer (event.position);
        }
        editMode = EditMode::none;
        editedStep = -1;
    }
    void mouseMove (const juce::MouseEvent& event) override
    {
        const auto step = stepFromPointer (event.position);
        const auto overGate = isNearGateHandle (event.position, step);
        setMouseCursor (overGate ? juce::MouseCursor::LeftRightResizeCursor
                                : juce::MouseCursor::UpDownResizeCursor);
        setTooltip (overGate
            ? "Gate step " + juce::String (step + 1) + ": "
                + juce::String (patternGates[static_cast<size_t> (step)]) + "/127"
            : "Pattern step " + juce::String (step + 1)
                + ": vertical = note, horizontal = gate");
    }

    void paint (juce::Graphics& g) override
    {
        const auto area = getPlotArea();
        const auto baseline = area.getBottom();
        const auto width = area.getWidth() / 16.0f;
        const auto usableHeight = area.getHeight() - 4.0f;

        // Grille verticale : une cellule par step, avec un repere legerement
        // plus present tous les quatre pas.
        for (auto step = 0; step <= 16; ++step)
        {
            const auto x = area.getX() + static_cast<float> (step) * width;
            g.setColour (juce::Colour { 0xff527078 }.withAlpha (
                step % 4 == 0 ? 0.28f : 0.13f));
            g.drawVerticalLine (juce::roundToInt (x), area.getY(), baseline);
        }

        // L'echelle suit le range du mode courant : 1-20 pour Chord,
        // 1-40 pour Scale et 1-60 pour Chromatic.
        const std::array<int, 5> ticks {
            1, maxValue / 4, maxValue / 2, maxValue * 3 / 4, maxValue
        };
        g.setFont (juce::FontOptions { 9.0f, juce::Font::bold });
        for (const auto tick : ticks)
        {
            const auto y = baseline - usableHeight * static_cast<float> (tick)
                                           / static_cast<float> (maxValue);
            g.setColour (juce::Colour { 0xff527078 }.withAlpha (
                tick == 1 || tick == maxValue ? 0.42f : 0.24f));
            g.drawHorizontalLine (juce::roundToInt (y), area.getX(), area.getRight());
            g.setColour (juce::Colour { 0xff8aa0a5 }.withAlpha (0.82f));
            g.drawText (juce::String (tick),
                        juce::Rectangle<float> { 0.0f, y - 6.0f, area.getX() - 5.0f, 12.0f },
                        juce::Justification::centredRight);
        }

        for (auto i = 0; i < 16; ++i)
        {
            const auto value = pattern[static_cast<size_t> (i)];
            // Échelle fixe et linéaire : deux fois la valeur produit exactement
            // deux fois la hauteur, sans redimensionner les autres barres.
            const auto normalised = static_cast<float> (value) / static_cast<float> (maxValue);
            const auto height = usableHeight * normalised;
            const auto cellX = area.getX() + static_cast<float> (i) * width + 2.0f;
            const auto maximumBarWidth = juce::jmax (1.0f, width - 4.0f);
            const auto gateWidth = maximumBarWidth
                * static_cast<float> (juce::jlimit (5, 127, patternGates[static_cast<size_t> (i)]))
                / 127.0f;
            const auto fullBar = juce::Rectangle<float> {
                cellX, baseline - height, maximumBarWidth, height };
            const auto bar = fullBar.withWidth (juce::jmax (1.0f, gateWidth));
            g.setColour (juce::Colour { 0xff527078 }.withAlpha (i >= activeLength ? 0.07f : 0.12f));
            g.fillRect (fullBar);
            g.setColour (i >= activeLength ? juce::Colour { 0xff293238 }
                                           : i == currentStep ? juce::Colours::yellow : accentColour);
            g.fillRect (bar);
            if (i < activeLength)
            {
                g.setColour ((i == currentStep ? juce::Colours::yellow : accentColour).brighter (0.35f));
                g.fillRect (juce::Rectangle<float> { bar.getRight() - 1.5f, bar.getY(), 1.5f, bar.getHeight() });
            }
            g.setColour (i < activeLength ? accentColour : juce::Colour { 0xff526069 });
            g.setFont (juce::FontOptions { 10.0f });
            g.drawText (juce::String (value), juce::Rectangle<float> { cellX, baseline, maximumBarWidth, 14.0f },
                        juce::Justification::centred);
        }
        g.setColour (juce::Colour { 0xff17443e });
        g.drawHorizontalLine (juce::roundToInt (baseline), area.getX(), area.getRight());
    }

private:
    enum class EditMode { none, value, gate };

    [[nodiscard]] int stepFromPointer (juce::Point<float> point) const
    {
        const auto area = getPlotArea();
        const auto width = area.getWidth() / 16.0f;
        return juce::jlimit (0, activeLength - 1,
            static_cast<int> ((point.x - area.getX()) / width));
    }

    [[nodiscard]] bool isNearGateHandle (juce::Point<float> point, int step) const
    {
        const auto area = getPlotArea();
        const auto width = area.getWidth() / 16.0f;
        const auto maximumBarWidth = juce::jmax (1.0f, width - 4.0f);
        const auto right = area.getX() + static_cast<float> (step) * width + 2.0f
            + maximumBarWidth
                * static_cast<float> (juce::jlimit (5, 127, patternGates[static_cast<size_t> (step)]))
                / 127.0f;
        return std::abs (point.x - right) <= 6.0f;
    }

    void editFromPointer (juce::Point<float> point)
    {
        const auto area = getPlotArea();
        const auto width = area.getWidth() / 16.0f;
        const auto step = editMode == EditMode::gate && editedStep >= 0
                        ? editedStep : stepFromPointer (point);
        if (editMode == EditMode::gate)
        {
            const auto cellX = area.getX() + static_cast<float> (step) * width + 2.0f;
            const auto maximumBarWidth = juce::jmax (1.0f, width - 4.0f);
            const auto normalised = juce::jlimit (0.0f, 1.0f,
                (point.x - cellX) / maximumBarWidth);
            const auto gate = juce::jlimit (5, 127,
                juce::roundToInt (normalised * 127.0f));
            if (patternGates[static_cast<size_t> (step)] == gate) return;
            patternGates[static_cast<size_t> (step)] = gate;
            if (onGateChanged) onGateChanged (step, gate);
            repaint();
            return;
        }
        const auto baseline = area.getBottom();
        const auto usableHeight = area.getHeight() - 4.0f;
        const auto visualPosition = juce::jlimit (0.0f, 1.0f, (baseline - point.y) / usableHeight);
        const auto value = juce::jlimit (1, maxValue, juce::roundToInt (
            visualPosition * static_cast<float> (maxValue)));
        if (pattern[static_cast<size_t> (step)] == value) return;
        pattern[static_cast<size_t> (step)] = value;
        if (onStepChanged) onStepChanged (step, value);
        repaint();
    }

    [[nodiscard]] juce::Rectangle<float> getPlotArea() const
    {
        auto area = getLocalBounds().toFloat();
        area.removeFromLeft (34.0f);
        area.removeFromRight (8.0f);
        area.removeFromTop (6.0f);
        area.removeFromBottom (16.0f);
        return area;
    }

    std::array<int, 16> pattern {};
    std::array<int, 16> patternGates = []
    {
        std::array<int, 16> values {};
        values.fill (102);
        return values;
    }();
    int activeLength = 8, maxValue = 20, currentStep = -1;
    int editedStep = -1;
    juce::Point<float> dragStart;
    EditMode editMode = EditMode::none;
    juce::Colour accentColour { 0xff00a6ff };
};
}
