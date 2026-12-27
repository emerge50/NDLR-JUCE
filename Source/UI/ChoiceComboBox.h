#pragma once

#include <JuceHeader.h>

namespace ndlr::ui
{
// Menu qui signale aussi le choix de l'élément déjà sélectionné. ComboBox
// l'ignore, alors que rechoisir un pattern ou un emplacement doit le recharger.
class ChoiceComboBox final : public juce::ComboBox
{
public:
    void showPopup() override
    {
        if (! isEnabled())
        {
            hidePopup();
            return;
        }

        const auto selectedId = getSelectedId();
        auto menu = *getRootMenu();
        for (juce::PopupMenu::MenuItemIterator iterator (menu, true); iterator.next();)
            iterator.getItem().isTicked = iterator.getItem().itemID == selectedId;

        menu.setLookAndFeel (&getLookAndFeel());
        menu.showMenuAsync (juce::PopupMenu::Options()
                                .withTargetComponent (this)
                                .withItemThatMustBeVisible (selectedId)
                                .withInitiallySelectedItem (selectedId)
                                .withMinimumWidth (getWidth())
                                .withMaximumNumColumns (1)
                                .withStandardItemHeight (getHeight() - 2),
                            [safeThis = juce::Component::SafePointer<ChoiceComboBox> (this)] (int result)
                            {
                                if (safeThis == nullptr)
                                    return;
                                safeThis->hidePopup();
                                if (result != 0)
                                    safeThis->choose (result);
                            });
    }

    // Appel direct : une notification asynchrone laisserait au timer de
    // l'éditeur le temps de remettre l'ancienne valeur dans le menu.
    void choose (int itemId)
    {
        setSelectedId (itemId, juce::dontSendNotification);
        if (onChange)
            onChange();
    }
};
}
