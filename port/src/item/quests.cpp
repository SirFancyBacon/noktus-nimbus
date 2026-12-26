#include "item/quests.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "combat/trace.hpp"
#include "item/framework.hpp"
#include "item/hooks.hpp"
#include "quest/framework.hpp"

namespace dc::item {

void CountPickups(std::string quest, std::string var, std::vector<int> items, std::vector<std::string> while_at) {
    std::string owner = "quest " + quest;
    ItemPickupHook().AddAfter(
        [quest = std::move(quest), var = std::move(var), items = std::move(items), while_at = std::move(while_at)](const ItemPickup &pickup) {
            // A copy with state of its own counts as its item.
            if (!items.empty() && !std::ranges::contains(items, Definition(pickup.item))) {
                return;
            }
            if (!while_at.empty()) {
                const quest::Progress *progress = quest::FindProgress(quest);
                if (progress == nullptr || !std::ranges::contains(while_at, progress->stage)) {
                    return;
                }
            }
            int counted = 0;
            // DC_COMBAT_TRACE=1 says each pickup a quest counts, as it says each kill.
            if (quest::ChangeVar(quest, var, [&pickup, &counted](int count) { return counted = count + pickup.count; }) && combat::trace::On()) {
                const Def *def = Find(Definition(pickup.item));
                combat::trace::Say(std::format("quest {} counts the pickup of {} x{}: {} = {}", quest, def != nullptr ? def->id : std::to_string(pickup.item), pickup.count, var, counted));
            }
        },
        0, std::move(owner));
}

void CountUses(std::string quest, std::string var, std::vector<int> items, std::vector<std::string> while_at) {
    std::string owner = "quest " + quest;
    ItemUseHook().AddAfter(
        [quest = std::move(quest), var = std::move(var), items = std::move(items), while_at = std::move(while_at)](const ItemUse &use) {
            // A copy with state of its own counts as its item.
            if (!items.empty() && !std::ranges::contains(items, Definition(use.item))) {
                return;
            }
            if (!while_at.empty()) {
                const quest::Progress *progress = quest::FindProgress(quest);
                if (progress == nullptr || !std::ranges::contains(while_at, progress->stage)) {
                    return;
                }
            }
            int counted = 0;
            // DC_COMBAT_TRACE=1 says each use a quest counts, as it says each kill.
            if (quest::ChangeVar(quest, var, [&counted](int count) { return counted = count + 1; }) && combat::trace::On()) {
                const Def *def = Find(Definition(use.item));
                combat::trace::Say(std::format("quest {} counts the use of {}: {} = {}", quest, def != nullptr ? def->id : std::to_string(use.item), var, counted));
            }
        },
        0, std::move(owner));
}

} // namespace dc::item
