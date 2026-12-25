#include "combat/quests.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "combat/hooks.hpp"
#include "combat/trace.hpp"
#include "enemies/species.hpp"
#include "quest/framework.hpp"

namespace dc::combat {

void CountKills(std::string quest, std::string var, std::vector<int> species, std::vector<std::string> while_at) {
    std::string owner = "quest " + quest;
    MonsterKilledHook().AddAfter(
        [quest = std::move(quest), var = std::move(var), species = std::move(species), while_at = std::move(while_at)](const MonsterKilled &kill) {
            if (!species.empty() && !std::ranges::contains(species, kill.species)) {
                return;
            }
            if (!while_at.empty()) {
                const quest::Progress *progress = quest::FindProgress(quest);
                if (progress == nullptr || !std::ranges::contains(while_at, progress->stage)) {
                    return;
                }
            }
            int counted = 0;
            // DC_COMBAT_TRACE=1 says each kill a quest counts.
            if (quest::ChangeVar(quest, var, [&counted](int count) { return counted = count + 1; }) && trace::On()) {
                trace::Say(std::format("quest {} counts the kill of monster {} ({}): {} = {}", quest, kill.slot, enemies::SpeciesId(kill.species), var, counted));
            }
        },
        0, std::move(owner));
}

} // namespace dc::combat
