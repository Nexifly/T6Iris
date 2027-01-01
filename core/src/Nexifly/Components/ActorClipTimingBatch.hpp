#pragma once

#include <algorithm>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "Types/Actor.hpp"

namespace IWXMVM::Components::ActorClipTimingBatch
{
    constexpr std::size_t MAX_EDITS = 4097;  // one trimmed clip and at most 4096 neighbors

    struct Edit
    {
        std::uint32_t actor, clip, start, length;
        bool face;
    };

    inline bool IsLinked(const Types::Actor& actor, bool face, const Types::ActorClip& clip)
    {
        return clip.chain != Types::ActorChain::None || clip.anchor != Types::ActorAnchor::Time ||
               (!face && std::ranges::any_of(actor.events, [&](const auto& event) {
                   return event.death != 0 && event.death == clip.id;
               }));
    }

    template <class Actor>
    auto& Clips(Actor& actor, bool face)
    {
        return face ? actor.faceClips : actor.clips;
    }

    // Called with the scene lock held. Until the one undo callback succeeds, only private row copies change.
    template <class Record>
    bool Apply(std::span<Types::Actor> scene, std::uint32_t expectedGeneration, std::uint32_t generation,
               std::uint32_t endTick, std::span<const Edit> edits, Record record)
    {
        if (expectedGeneration != generation || edits.empty() || edits.size() > MAX_EDITS) return false;

        struct Target { std::size_t index; bool used = false; };
        struct Row
        {
            std::size_t actorIndex = 0;
            std::vector<Types::ActorClip> clips;
            std::map<std::uint32_t, Target> targets;
        };
        std::map<std::pair<std::uint32_t, bool>, Row> rows;
        for (const auto& edit : edits)
        {
            if (!edit.actor || !edit.clip || !edit.length || edit.start > endTick || edit.length > endTick - edit.start)
                return false;
            auto [where, added] = rows.try_emplace({edit.actor, edit.face});
            auto& row = where->second;
            if (added)
            {
                const auto actor = std::ranges::find(scene, edit.actor, &Types::Actor::id);
                if (actor == scene.end() || std::ranges::count(scene, edit.actor, &Types::Actor::id) != 1 ||
                    (!edit.face && actor->movement == Types::ActorMovement::Path)) return false;
                row.actorIndex = static_cast<std::size_t>(actor - scene.begin());
                const auto& clips = Clips(*actor, edit.face);
                if (clips.size() > MAX_EDITS) return false;
                for (std::size_t i = 0; i < clips.size(); ++i)
                    if (!clips[i].id || !row.targets.try_emplace(clips[i].id, Target{i}).second) return false;
                row.clips = clips;
            }
            const auto target = row.targets.find(edit.clip);
            if (target == row.targets.end() || target->second.used) return false;
            target->second.used = true;
            auto& clip = row.clips[target->second.index];
            if (IsLinked(scene[row.actorIndex], edit.face, clip)) return false;
            clip.start = edit.start;
            clip.length = edit.length;
        }
        std::erase_if(rows, [&](const auto& item) {
            return item.second.clips == Clips(scene[item.second.actorIndex], item.first.second);
        });
        if (rows.empty()) return false;
        for (auto& [key, row] : rows)
            std::ranges::stable_sort(row.clips, {}, &Types::ActorClip::start);

        record(rows);
        for (auto& [key, row] : rows)
            Clips(scene[row.actorIndex], key.second).swap(row.clips);
        return true;
    }
}
