#pragma once
#include <algorithm>

// Prop Position and Turn are independent tracks. Decline the entire paste if a
// destination key would split or overwrite the incoming motion on either track.
namespace IWXMVM::Components::PropMotionPaste
{
    template<class Tracks>
    bool OverlapsDestination(const Tracks& incoming, const Tracks& destination)
    {
        for (const auto& [channel, keys] : incoming)
        {
            if (keys.empty()) continue;
            const auto byTick = [](const auto& a, const auto& b) { return a.tick < b.tick; };
            const auto [first, last] = std::minmax_element(keys.begin(), keys.end(), byTick);
            for (const auto& [existingChannel, occupied] : destination)
                if (existingChannel == channel &&
                    std::any_of(occupied.begin(), occupied.end(), [&](const auto& key) {
                        return key.tick >= first->tick && key.tick <= last->tick;
                    }))
                    return true;
        }
        return false;
    }
}
