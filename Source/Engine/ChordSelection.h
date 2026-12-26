#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

namespace ndlr::sequencer
{
// Accords choisis dans l'affichage de Harmonic Engine 2. La progression avance
// pendant la sélection : chaque accord est repéré par son rang depuis le début
// et non par sa place à l'écran. Un accord déjà joué reste sélectionné.
class ChordSelection
{
public:
    // Accords affichés ; first : rang du premier ; locked : boucle verrouillée.
    void update (std::vector<int> codes, int64_t first, bool locked)
    {
        if (locked != isLocked || codes.empty())
            items.clear();
        isLocked = locked;
        displayed = std::move (codes);
        firstRank = first;
        // Un accord remplacé (graine, réglage, LIKE...) n'est plus sélectionné.
        // Deux lectures de suite : l'audio peut avancer entre rang et accords.
        for (auto& item : items)
        {
            const auto index = item.rank - firstRank;
            const auto replaced = index >= 0
                && (index >= static_cast<int64_t> (displayed.size())
                    || displayed[static_cast<size_t> (index)] != item.code);
            item.misses = replaced ? item.misses + 1 : 0;
        }
        items.erase (std::remove_if (items.begin(), items.end(),
                                     [] (const Item& item) { return item.misses > 1; }), items.end());
    }
    void toggle (int index)
    {
        if (index < 0 || index >= static_cast<int> (displayed.size())) return;
        const auto rank = firstRank + index;
        const auto found = std::find_if (items.begin(), items.end(),
                                         [rank] (const Item& item) { return item.rank == rank; });
        if (found != items.end())
            items.erase (found);
        else
            items.push_back ({ rank, displayed[static_cast<size_t> (index)], 0 });
        std::sort (items.begin(), items.end(),
                   [] (const Item& a, const Item& b) { return a.rank < b.rank; });
    }
    void clear() { items.clear(); }
    [[nodiscard]] int size() const noexcept { return static_cast<int> (items.size()); }
    [[nodiscard]] bool contains (int index) const
    {
        return std::any_of (items.begin(), items.end(),
                            [rank = firstRank + index] (const Item& item) { return item.rank == rank; });
    }
    // Dans l'ordre de la progression.
    [[nodiscard]] std::vector<int> codes() const
    {
        std::vector<int> result;
        for (const auto& item : items) result.push_back (item.code);
        return result;
    }

private:
    struct Item { int64_t rank; int code; int misses; };
    std::vector<Item> items;
    std::vector<int> displayed;
    int64_t firstRank = 0;
    bool isLocked = false;
};
}
