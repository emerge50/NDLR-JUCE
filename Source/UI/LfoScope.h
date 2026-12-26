#pragma once

#include <JuceHeader.h>
#include "NdlrLookAndFeel.h"

namespace ndlr::ui
{
// Aperçu gradué d'un LFO : forme d'onde, tête de lecture et niveau en direct.
class LfoScope final : public juce::Component
{
public:
    static constexpr int numSamples = 512;
    struct Curve
    {
        std::array<float, numSamples> values {}; // 0 à 1, de gauche à droite
        std::array<float, numSamples> shape {};  // même forme sans PROBABILITY ni MOD SOURCE
        juce::StringArray gridLabels;            // une étiquette par graduation
        bool labelsInCells = false;              // étiquettes de pas ou de cycles
        juce::String title, duration;
        bool operator== (const Curve& other) const
        {
            return values == other.values && shape == other.shape
                && gridLabels == other.gridLabels
                && labelsInCells == other.labelsInCells
                && title == other.title && duration == other.duration;
        }
    };

    LfoScope() { setInterceptsMouseClicks (false, false); }

    void setCurve (const Curve& newCurve, juce::Colour newAccent)
    {
        if (curve == newCurve && accent == newAccent) return;
        curve = newCurve;
        accent = newAccent;
        repaint();
    }

    void setPlayhead (float newPosition, float newLevel)
    {
        newPosition = juce::jlimit (0.0f, 1.0f, newPosition);
        newLevel = juce::jlimit (0.0f, 1.0f, newLevel);
        if (juce::approximatelyEqual (position, newPosition)
            && juce::approximatelyEqual (level, newLevel)) return;
        position = newPosition;
        level = newLevel;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto frame = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (juce::Colour { 0xff091011 });
        g.fillRoundedRectangle (frame, 4.0f);
        g.setColour (panelEdge);
        g.drawRoundedRectangle (frame, 4.0f, 1.0f);

        auto area = getLocalBounds().reduced (6, 4);
        g.setFont (juce::FontOptions { 11.0f, juce::Font::bold });
        const auto header = area.removeFromTop (16);
        g.setColour (accent);
        g.drawText (curve.title, header, juce::Justification::centredLeft);
        g.setColour (muted);
        g.drawText (curve.duration, header, juce::Justification::centredRight);

        const auto footer = area.removeFromBottom (14);
        const auto scale = area.removeFromLeft (24);
        area.removeFromRight (12);
        const auto plot = area.reduced (0, 5).toFloat();
        const auto yFor = [plot] (float value) { return plot.getBottom() - value * plot.getHeight(); };

        g.setFont (juce::FontOptions { 10.0f });
        for (auto line = 0; line <= 4; ++line)
        {
            const auto y = yFor (static_cast<float> (line) * 0.25f);
            g.setColour (panelEdge.withAlpha (line % 2 == 0 ? 1.0f : 0.5f));
            g.drawHorizontalLine (juce::roundToInt (y), plot.getX(), plot.getRight());
            g.setColour (muted);
            g.drawText (juce::String (line * 25),
                        scale.withY (juce::roundToInt (y) - 6).withHeight (12).withTrimmedRight (4),
                        juce::Justification::centredRight);
        }

        const auto labels = curve.gridLabels.size();
        const auto cells = juce::jmax (1, curve.labelsInCells ? labels : labels - 1);
        const auto cellWidth = plot.getWidth() / static_cast<float> (cells);
        for (auto line = 0; line <= cells; ++line)
        {
            g.setColour (panelEdge.withAlpha (0.8f));
            g.drawVerticalLine (juce::roundToInt (plot.getX() + cellWidth * static_cast<float> (line)),
                                plot.getY(), plot.getBottom());
        }
        g.setColour (muted);
        for (auto index = 0; index < labels; ++index)
        {
            const auto x = plot.getX() + cellWidth * (static_cast<float> (index)
                                                      + (curve.labelsInCells ? 0.5f : 0.0f));
            g.drawText (curve.gridLabels[index],
                        juce::Rectangle<int> (juce::jlimit (16, 30, juce::roundToInt (cellWidth)), footer.getHeight())
                            .withCentre ({ juce::roundToInt (x), footer.getCentreY() })
                            .constrainedWithin (getLocalBounds().reduced (3, 0)),
                        juce::Justification::centred);
        }

        const auto makePath = [&] (const std::array<float, numSamples>& values)
        {
            juce::Path result;
            for (auto index = 0; index < numSamples; ++index)
            {
                const auto x = plot.getX() + plot.getWidth() * (static_cast<float> (index) + 0.5f)
                                                 / static_cast<float> (numSamples);
                const auto y = yFor (values[static_cast<size_t> (index)]);
                if (index == 0) result.startNewSubPath (plot.getX(), y);
                result.lineTo (x, y);
            }
            result.lineTo (plot.getRight(), result.getCurrentPosition().y);
            return result;
        };
        // La forme d'origine reste en filigrane sous PROBABILITY et MOD SOURCE.
        if (curve.shape != curve.values)
        {
            g.setColour (accent.withAlpha (0.28f));
            g.strokePath (makePath (curve.shape), juce::PathStrokeType { 1.0f });
        }
        const auto path = makePath (curve.values);
        auto fill = path;
        fill.lineTo (plot.getBottomRight());
        fill.lineTo (plot.getBottomLeft());
        fill.closeSubPath();
        g.setColour (accent.withAlpha (0.10f));
        g.fillPath (fill);
        g.setColour (accent);
        g.strokePath (path, juce::PathStrokeType { 1.8f, juce::PathStrokeType::curved });

        const auto x = plot.getX() + plot.getWidth() * position;
        g.setColour (juce::Colours::white.withAlpha (0.45f));
        g.drawLine (x, plot.getY(), x, plot.getBottom(), 1.0f);
        g.setColour (juce::Colours::white);
        g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ x, yFor (level) }));
    }

private:
    Curve curve;
    juce::Colour accent { green };
    float position = 0.0f, level = 0.0f;
};
}
