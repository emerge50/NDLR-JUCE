#pragma once

#include <JuceHeader.h>

#include "../Engine/DronePattern.h"
#include "NdlrLookAndFeel.h"

#include <array>
#include <cmath>

namespace ndlr::ui
{
class DronePatternGrid final : public juce::Component,
                               public juce::SettableTooltipClient
{
public:
    std::function<void (int step, int state)> onStateChanged;
    std::function<void (int step, int velocity)> onVelocityChanged;
    std::function<void (int step, int gate)> onGateChanged;
    std::function<void (int step, int extension)> onExtensionChanged;
    std::function<void (int step, int modifier)> onModifierChanged;
    std::function<void (int length)> onLengthChanged;

    void setPattern (const std::array<int, 16>& newStates,
                     const std::array<int, 16>& newVelocities,
                     const std::array<int, 16>& newGates,
                     const std::array<int, 16>& newExtensions,
                     const std::array<int, 16>& newModifiers,
                     int newLength)
    {
        newLength = juce::jlimit (1, 16, newLength);
        if (states == newStates && velocities == newVelocities
            && gates == newGates && extensions == newExtensions
            && modifiers == newModifiers && length == newLength)
            return;
        states = newStates;
        velocities = newVelocities;
        gates = newGates;
        extensions = newExtensions;
        modifiers = newModifiers;
        length = newLength;
        repaint();
    }

    void setPlayhead (int newStep)
    {
        newStep = juce::jlimit (-1, 15, newStep);
        if (playhead == newStep)
            return;
        playhead = newStep;
        repaint();
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        if (rangeHandleBounds().expanded (7.0f, 5.0f).contains (event.position))
        {
            editMode = EditMode::range;
            editFromPointer (event.position);
            return;
        }

        const auto step = stepFromPointer (event.position);
        if (modifierArea().contains (event.position))
        {
            if (event.mods.isPopupMenu())
                setModifier (step, ndlr::drone::none);
            else
                showModifierMenu (step);
            return;
        }
        if (toggleArea().contains (event.position))
        {
            setStepState (step, states[static_cast<size_t> (step)] == 1 ? 0 : 1);
            return;
        }
        if (! plotArea().contains (event.position))
            return;

        editedStep = gateStepNear (event.position);
        editMode = editedStep >= 0 ? EditMode::gate : EditMode::velocity;
        if (editedStep < 0)
            editedStep = step;
        editFromPointer (event.position);
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        editFromPointer (event.position);
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        editMode = EditMode::none;
        editedStep = -1;
    }

    void mouseDoubleClick (const juce::MouseEvent& event) override
    {
        const auto step = stepFromPointer (event.position);
        if (modifierArea().contains (event.position))
            setModifier (step, ndlr::drone::none);
        else if (plotArea().contains (event.position))
        {
            setVelocity (step, 90);
            setGate (step, 127, 0);
        }
        editMode = EditMode::none;
        editedStep = -1;
    }

    void mouseMove (const juce::MouseEvent& event) override
    {
        if (rangeHandleBounds().expanded (7.0f, 5.0f).contains (event.position))
        {
            setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
            setTooltip ("Pattern length: " + juce::String (length));
            return;
        }

        const auto step = stepFromPointer (event.position);
        const auto index = static_cast<size_t> (step);
        if (modifierArea().contains (event.position))
        {
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
            setTooltip ("Step " + juce::String (step + 1) + " modifier: "
                        + ndlr::drone::modifierName (
                            juce::jlimit (0, ndlr::drone::count - 1, modifiers[index])));
            return;
        }
        if (toggleArea().contains (event.position))
        {
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
            setTooltip ("Step " + juce::String (step + 1)
                        + (states[index] == 1 ? ": ON" : ": OFF"));
            return;
        }

        const auto gateStep = gateStepNear (event.position);
        setMouseCursor (gateStep >= 0 ? juce::MouseCursor::LeftRightResizeCursor
                                     : juce::MouseCursor::UpDownResizeCursor);
        setTooltip ("Step " + juce::String (step + 1)
                    + ": velocity " + juce::String (velocities[index])
                    + ", gate " + juce::String (gates[index]) + "/127"
                    + (extensions[index] > 0
                           ? ", +" + juce::String (extensions[index]) + " tied step(s)"
                           : juce::String()));
    }

    void paint (juce::Graphics& g) override
    {
        const auto plot = plotArea();
        const auto modifiersY = modifierArea();
        const auto toggles = toggleArea();
        const auto baseline = plot.getBottom();
        const auto stepWidth = plot.getWidth() / 16.0f;
        const auto red = juce::Colour { 0xffd33a32 };
        const auto grid = juce::Colour { 0xff527078 };

        g.setColour (juce::Colour { 0xff091011 });
        g.fillRect (getLocalBounds());

        for (auto step = 0; step <= 16; ++step)
        {
            const auto x = plot.getX() + static_cast<float> (step) * stepWidth;
            g.setColour (grid.withAlpha (step % 4 == 0 ? 0.42f : 0.20f));
            g.drawVerticalLine (juce::roundToInt (x), modifiersY.getY(), toggles.getBottom());
        }
        for (auto line = 1; line < 4; ++line)
        {
            const auto y = plot.getY() + plot.getHeight() * static_cast<float> (line) / 4.0f;
            g.setColour (grid.withAlpha (0.14f));
            g.drawHorizontalLine (juce::roundToInt (y), plot.getX(), plot.getRight());
        }

        for (auto step = 0; step < 16; ++step)
        {
            const auto index = static_cast<size_t> (step);
            const auto inRange = step < length;
            const auto enabled = states[index] == 1;
            const auto current = step == playhead && inRange;
            const auto x = plot.getX() + static_cast<float> (step) * stepWidth;
            const auto innerWidth = juce::jmax (1.0f, stepWidth - 4.0f);

            g.setColour (grid.withAlpha (inRange ? 0.11f : 0.045f));
            g.fillRect (juce::Rectangle<float> { x + 2.0f, plot.getY() + 1.0f,
                                                 innerWidth, plot.getHeight() - 2.0f });

            const auto barHeight = juce::jmax (2.0f, plot.getHeight()
                * static_cast<float> (juce::jlimit (1, 127, velocities[index])) / 127.0f);
            const auto maximumExtension = juce::jmax (0, length - step - 1);
            const auto extension = juce::jlimit (0, maximumExtension, extensions[index]);
            auto gateWidth = static_cast<float> (extension) * stepWidth
                + innerWidth * static_cast<float> (juce::jlimit (5, 127, gates[index])) / 127.0f;
            gateWidth = juce::jmin (gateWidth, plot.getRight() - x - 2.0f);
            const auto bar = juce::Rectangle<float> { x + 2.0f, baseline - barHeight,
                                                       juce::jmax (2.0f, gateWidth), barHeight };
            auto barColour = enabled && inRange ? ndlr::ui::green
                                                : grid.withAlpha (inRange ? 0.28f : 0.12f);
            if (current)
                barColour = juce::Colours::yellow;
            g.setColour (barColour);
            g.fillRect (bar);
            g.setColour (barColour.brighter (0.35f));
            g.fillRect (bar.getRight() - 2.0f, bar.getY(), 2.0f, bar.getHeight());

            const auto modifier = juce::jlimit (0, ndlr::drone::count - 1, modifiers[index]);
            const auto modifierCell = juce::Rectangle<float> { x + 2.0f, modifiersY.getY() + 2.0f,
                                                                innerWidth, modifiersY.getHeight() - 4.0f };
            if (modifier != ndlr::drone::none)
            {
                g.setColour (modifierBorderColour (modifier).withAlpha (
                    inRange ? 0.92f : 0.28f));
                g.drawRoundedRectangle (modifierCell, 2.0f, 1.4f);
                g.setFont (juce::FontOptions { juce::jlimit (7.0f, 10.0f, innerWidth / 3.2f),
                                                juce::Font::bold });
                g.setColour (modifierTextColour (modifier).withAlpha (
                    inRange ? 1.0f : 0.34f));
                g.drawText (ndlr::drone::modifierLabel (modifier),
                            modifierCell, juce::Justification::centred, true);
            }

            const auto toggle = juce::Rectangle<float> { x + 2.0f, toggles.getY() + 2.0f,
                                                          innerWidth, toggles.getHeight() - 4.0f };
            g.setColour (enabled && inRange ? ndlr::ui::green.withAlpha (0.92f)
                                            : grid.withAlpha (inRange ? 0.20f : 0.08f));
            g.fillRoundedRectangle (toggle, 3.0f);
            if (enabled)
            {
                g.setColour (red);
                g.fillRect (toggle.getX() + toggle.getWidth() * 0.32f,
                            toggle.getY() + 4.0f, toggle.getWidth() * 0.36f, 2.0f);
            }
            g.setColour (current ? juce::Colours::yellow
                                 : inRange ? juce::Colour { 0xffb6c4c7 }
                                           : grid.withAlpha (0.35f));
            g.setFont (juce::FontOptions { 9.0f, juce::Font::bold });
            g.drawText (juce::String (step + 1), toggle,
                        juce::Justification::centredBottom, false);
        }

        const auto range = rangeArea();
        g.setColour (grid.withAlpha (0.24f));
        g.fillRoundedRectangle (range, 2.0f);
        g.setColour (ndlr::ui::green.withAlpha (0.72f));
        g.fillRoundedRectangle (range.withWidth (
            range.getWidth() * static_cast<float> (length) / 16.0f), 2.0f);
        g.setColour (ndlr::ui::green.brighter (0.35f));
        g.fillRoundedRectangle (rangeHandleBounds(), 2.0f);
    }

private:
    enum class EditMode { none, velocity, gate, range };

    [[nodiscard]] juce::Rectangle<float> modifierArea() const
    {
        auto area = getLocalBounds().toFloat().reduced (3.0f, 0.0f);
        return area.removeFromTop (24.0f);
    }

    [[nodiscard]] juce::Rectangle<float> toggleArea() const
    {
        auto area = getLocalBounds().toFloat().reduced (3.0f, 0.0f);
        area.removeFromBottom (11.0f);
        return area.removeFromBottom (30.0f);
    }

    [[nodiscard]] juce::Rectangle<float> plotArea() const
    {
        auto area = getLocalBounds().toFloat().reduced (3.0f, 0.0f);
        area.removeFromTop (24.0f);
        area.removeFromBottom (41.0f);
        return area;
    }

    [[nodiscard]] juce::Rectangle<float> rangeArea() const
    {
        auto area = getLocalBounds().toFloat().reduced (5.0f, 2.0f);
        return area.removeFromBottom (6.0f);
    }

    [[nodiscard]] juce::Rectangle<float> rangeHandleBounds() const
    {
        const auto range = rangeArea();
        const auto x = range.getX() + range.getWidth() * static_cast<float> (length) / 16.0f;
        return { x - 2.5f, range.getY() - 2.0f, 5.0f, range.getHeight() + 4.0f };
    }

    [[nodiscard]] int stepFromPointer (juce::Point<float> point) const
    {
        const auto plot = plotArea();
        return juce::jlimit (0, 15, static_cast<int> (
            (point.x - plot.getX()) / (plot.getWidth() / 16.0f)));
    }

    [[nodiscard]] float gateHandleX (int step) const
    {
        const auto plot = plotArea();
        const auto width = plot.getWidth() / 16.0f;
        const auto innerWidth = juce::jmax (1.0f, width - 4.0f);
        const auto index = static_cast<size_t> (step);
        const auto extension = juce::jlimit (0, juce::jmax (0, length - step - 1),
                                             extensions[index]);
        return juce::jmin (plot.getRight(), plot.getX() + static_cast<float> (step) * width
            + 2.0f + static_cast<float> (extension) * width
            + innerWidth * static_cast<float> (juce::jlimit (5, 127, gates[index])) / 127.0f);
    }

    [[nodiscard]] int gateStepNear (juce::Point<float> point) const
    {
        if (! plotArea().contains (point))
            return -1;
        for (auto step = 0; step < length; ++step)
            if (states[static_cast<size_t> (step)] == 1
                && std::abs (point.x - gateHandleX (step)) <= 6.0f)
                return step;
        return -1;
    }

    void showModifierMenu (int step)
    {
        juce::PopupMenu menu;
        const auto selected = juce::jlimit (0, ndlr::drone::count - 1,
                                            modifiers[static_cast<size_t> (step)]);

        const auto addModifier = [selected] (juce::PopupMenu& target, int modifier,
                                             const juce::String& label, juce::Colour colour)
        {
            target.addItem (juce::PopupMenu::Item { label }
                .setID (modifier + 1)
                .setTicked (modifier == selected)
                .setColour (colour));
        };
        const auto addFamily = [&menu, selected] (const juce::String& name,
                                                  juce::PopupMenu subMenu,
                                                  ndlr::drone::ModifierFamily family,
                                                  juce::Colour colour)
        {
            juce::PopupMenu::Item item { name };
            item.subMenu = std::make_unique<juce::PopupMenu> (std::move (subMenu));
            item.isTicked = ndlr::drone::familyFor (selected) == family;
            item.colour = colour;
            menu.addItem (std::move (item));
        };

        menu.addItem (juce::PopupMenu::Item { "None" }
            .setID (ndlr::drone::none + 1)
            .setTicked (selected == ndlr::drone::none));

        juce::PopupMenu transposeMenu;
        for (auto semitones = -24; semitones <= 24; ++semitones)
            if (semitones != 0)
                addModifier (transposeMenu, ndlr::drone::transposeModifierFor (semitones),
                             ndlr::drone::signedValue (semitones), transposeTextColour());
        addFamily ("Transpose", std::move (transposeMenu),
                   ndlr::drone::ModifierFamily::transpose, transposeTextColour());

        juce::PopupMenu slideMenu;
        for (auto semitones = -24; semitones <= 24; ++semitones)
            if (semitones != 0)
                addModifier (slideMenu, ndlr::drone::slideModifierFor (semitones),
                             ndlr::drone::signedValue (semitones), slideTextColour());
        addFamily ("Slide", std::move (slideMenu),
                   ndlr::drone::ModifierFamily::slide, slideTextColour());

        juce::PopupMenu chordMenu;
        for (const auto modifier : { ndlr::drone::chord, ndlr::drone::chordVoicing1,
                                     ndlr::drone::chordVoicing2,
                                     ndlr::drone::chordInversionPlus1,
                                     ndlr::drone::chordInversionPlus2,
                                     ndlr::drone::chordInversionPlus3,
                                     ndlr::drone::chordInversionMinus1,
                                     ndlr::drone::chordInversionMinus2,
                                     ndlr::drone::chordInversionMinus3 })
            addModifier (chordMenu, modifier, ndlr::drone::modifierName (modifier),
                         chordTextColour());
        addFamily ("Chords", std::move (chordMenu),
                   ndlr::drone::ModifierFamily::chords, chordTextColour());

        juce::PopupMenu hiLowMenu;
        addModifier (hiLowMenu, ndlr::drone::lowest, "Lowest", lowTextColour());
        addModifier (hiLowMenu, ndlr::drone::highest, "Highest", highTextColour());
        addFamily ("Hi-Low", std::move (hiLowMenu),
                   ndlr::drone::ModifierFamily::hiLow, lowTextColour());

        juce::PopupMenu dividerMenu;
        for (const auto modifier : { ndlr::drone::divider2, ndlr::drone::divider3,
                                     ndlr::drone::divider4, ndlr::drone::divider2Rise,
                                     ndlr::drone::divider3Rise, ndlr::drone::divider4Rise,
                                     ndlr::drone::divider2Fall, ndlr::drone::divider3Fall,
                                     ndlr::drone::divider4Fall })
            addModifier (dividerMenu, modifier, ndlr::drone::modifierName (modifier),
                         dividerTextColour());
        addFamily ("Step Dividers", std::move (dividerMenu),
                   ndlr::drone::ModifierFamily::stepDividers, dividerTextColour());

        juce::PopupMenu downstrokeMenu;
        for (const auto modifier : { ndlr::drone::downFull, ndlr::drone::downLow,
                                     ndlr::drone::downHigh, ndlr::drone::downInverted,
                                     ndlr::drone::downInvertedLow,
                                     ndlr::drone::downInvertedHigh })
            addModifier (downstrokeMenu, modifier, ndlr::drone::modifierName (modifier),
                         strumTextColour());
        juce::PopupMenu upstrokeMenu;
        for (const auto modifier : { ndlr::drone::upFull, ndlr::drone::upHigh,
                                     ndlr::drone::upInverted,
                                     ndlr::drone::upInvertedHigh })
            addModifier (upstrokeMenu, modifier, ndlr::drone::modifierName (modifier),
                         strumTextColour());
        juce::PopupMenu strumMenu;
        juce::PopupMenu::Item downstrokeItem { "Downstroke" };
        downstrokeItem.subMenu = std::make_unique<juce::PopupMenu> (
            std::move (downstrokeMenu));
        downstrokeItem.colour = strumTextColour();
        strumMenu.addItem (std::move (downstrokeItem));
        juce::PopupMenu::Item upstrokeItem { "Upstroke" };
        upstrokeItem.subMenu = std::make_unique<juce::PopupMenu> (
            std::move (upstrokeMenu));
        upstrokeItem.colour = strumTextColour();
        strumMenu.addItem (std::move (upstrokeItem));
        addFamily ("Strum", std::move (strumMenu),
                   ndlr::drone::ModifierFamily::strum, strumTextColour());

        auto safeThis = juce::Component::SafePointer<DronePatternGrid> (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                            [safeThis, step] (int result)
        {
            if (safeThis != nullptr && result > 0)
                safeThis->setModifier (step, result - 1);
        });
    }

    [[nodiscard]] static juce::Colour transposeBorderColour() noexcept
    {
        return juce::Colour { 0xff4a80a7 };
    }

    [[nodiscard]] static juce::Colour transposeTextColour() noexcept
    {
        return juce::Colour { 0xff7fd1fe };
    }

    [[nodiscard]] static juce::Colour slideBorderColour() noexcept
    {
        return juce::Colour { 0xff9c8f44 };
    }

    [[nodiscard]] static juce::Colour slideTextColour() noexcept
    {
        return juce::Colour { 0xffab9e51 };
    }

    [[nodiscard]] static juce::Colour chordBorderColour() noexcept
    {
        return juce::Colour { 0xff3f9e31 };
    }

    [[nodiscard]] static juce::Colour chordTextColour() noexcept
    {
        return juce::Colour { 0xff76d363 };
    }

    [[nodiscard]] static juce::Colour lowBorderColour() noexcept
    {
        return juce::Colour { 0xffc17f35 };
    }

    [[nodiscard]] static juce::Colour lowTextColour() noexcept
    {
        return juce::Colour { 0xffe79e49 };
    }

    [[nodiscard]] static juce::Colour highBorderColour() noexcept
    {
        return juce::Colour { 0xffc56e98 };
    }

    [[nodiscard]] static juce::Colour highTextColour() noexcept
    {
        return juce::Colour { 0xffe894ba };
    }

    [[nodiscard]] static juce::Colour dividerBorderColour() noexcept
    {
        return juce::Colour { 0xff93aa37 };
    }

    [[nodiscard]] static juce::Colour dividerTextColour() noexcept
    {
        return juce::Colour { 0xff93aa37 };
    }

    [[nodiscard]] static juce::Colour strumBorderColour() noexcept
    {
        return juce::Colour { 0xffd0644b };
    }

    [[nodiscard]] static juce::Colour strumTextColour() noexcept
    {
        return juce::Colour { 0xffd0644b };
    }

    [[nodiscard]] static juce::Colour modifierBorderColour (int modifier) noexcept
    {
        if (modifier == ndlr::drone::lowest) return lowBorderColour();
        if (modifier == ndlr::drone::highest) return highBorderColour();
        switch (ndlr::drone::familyFor (modifier))
        {
            case ndlr::drone::ModifierFamily::transpose: return transposeBorderColour();
            case ndlr::drone::ModifierFamily::slide: return slideBorderColour();
            case ndlr::drone::ModifierFamily::chords: return chordBorderColour();
            case ndlr::drone::ModifierFamily::stepDividers: return dividerBorderColour();
            case ndlr::drone::ModifierFamily::strum: return strumBorderColour();
            case ndlr::drone::ModifierFamily::hiLow:
            case ndlr::drone::ModifierFamily::none: break;
        }
        return ndlr::ui::green;
    }

    [[nodiscard]] static juce::Colour modifierTextColour (int modifier) noexcept
    {
        if (modifier == ndlr::drone::lowest) return lowTextColour();
        if (modifier == ndlr::drone::highest) return highTextColour();
        switch (ndlr::drone::familyFor (modifier))
        {
            case ndlr::drone::ModifierFamily::transpose: return transposeTextColour();
            case ndlr::drone::ModifierFamily::slide: return slideTextColour();
            case ndlr::drone::ModifierFamily::chords: return chordTextColour();
            case ndlr::drone::ModifierFamily::stepDividers: return dividerTextColour();
            case ndlr::drone::ModifierFamily::strum: return strumTextColour();
            case ndlr::drone::ModifierFamily::hiLow:
            case ndlr::drone::ModifierFamily::none: break;
        }
        return ndlr::ui::green;
    }

    void setStepState (int step, int state)
    {
        state = state == 1 ? 1 : 0;
        auto& current = states[static_cast<size_t> (step)];
        if (current == state)
            return;
        current = state;
        if (onStateChanged != nullptr)
            onStateChanged (step, state);
        repaint();
    }

    void setVelocity (int step, int velocity)
    {
        velocity = juce::jlimit (1, 127, velocity);
        auto& current = velocities[static_cast<size_t> (step)];
        if (current == velocity)
            return;
        current = velocity;
        if (onVelocityChanged != nullptr)
            onVelocityChanged (step, velocity);
        repaint();
    }

    void setGate (int step, int gate, int extension)
    {
        const auto index = static_cast<size_t> (step);
        gate = juce::jlimit (5, 127, gate);
        extension = juce::jlimit (0, juce::jmax (0, length - step - 1), extension);
        if (gates[index] != gate)
        {
            gates[index] = gate;
            if (onGateChanged != nullptr)
                onGateChanged (step, gate);
        }
        if (extensions[index] != extension)
        {
            extensions[index] = extension;
            if (onExtensionChanged != nullptr)
                onExtensionChanged (step, extension);
        }
        repaint();
    }

    void setModifier (int step, int modifier)
    {
        modifier = juce::jlimit (0, ndlr::drone::count - 1, modifier);
        auto& current = modifiers[static_cast<size_t> (step)];
        if (current == modifier)
            return;
        current = modifier;
        if (onModifierChanged != nullptr)
            onModifierChanged (step, modifier);
        repaint();
    }

    void editFromPointer (juce::Point<float> point)
    {
        if (editMode == EditMode::none)
            return;
        if (editMode == EditMode::range)
        {
            const auto range = rangeArea();
            const auto newLength = juce::jlimit (1, 16, juce::roundToInt (
                (point.x - range.getX()) / range.getWidth() * 16.0f));
            if (newLength != length)
            {
                length = newLength;
                if (onLengthChanged != nullptr)
                    onLengthChanged (length);
                repaint();
            }
            return;
        }

        const auto step = juce::jlimit (0, 15, editedStep);
        const auto plot = plotArea();
        if (editMode == EditMode::gate)
        {
            const auto width = plot.getWidth() / 16.0f;
            const auto start = plot.getX() + static_cast<float> (step) * width + 2.0f;
            const auto units = juce::jlimit (5, juce::jmax (5, (length - step) * 127),
                juce::roundToInt ((point.x - start) / width * 127.0f));
            auto extension = (units - 1) / 127;
            auto gate = units - extension * 127;
            if (gate < 5)
            {
                if (extension > 0 && gate < 3)
                {
                    --extension;
                    gate = 127;
                }
                else
                    gate = 5;
            }
            setGate (step, gate, extension);
            return;
        }

        setVelocity (step, juce::roundToInt (juce::jlimit (0.0f, 1.0f,
            (plot.getBottom() - point.y) / plot.getHeight()) * 127.0f));
    }

    std::array<int, 16> states = []
    {
        std::array<int, 16> values {};
        values[0] = 1;
        return values;
    }();
    std::array<int, 16> velocities = []
    {
        std::array<int, 16> values {};
        values.fill (90);
        return values;
    }();
    std::array<int, 16> gates = []
    {
        std::array<int, 16> values {};
        values.fill (127);
        return values;
    }();
    std::array<int, 16> extensions = []
    {
        std::array<int, 16> values {};
        values[0] = 15;
        return values;
    }();
    std::array<int, 16> modifiers {};
    int length = 16;
    int playhead = -1;
    int editedStep = -1;
    EditMode editMode = EditMode::none;
};
}
