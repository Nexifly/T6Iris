#pragma once

#include "Types/Actor.hpp"

namespace IWXMVM::UI
{
    struct ActorAnimationSlots
    {
        std::string_view rig = "No rig assigned";
        std::string_view bodyRegion = "Body";
        std::string_view body = "No body clip";
        std::string_view upper = "No upper overlay";
        std::string_view face = "No authored face clip";
    };

    // Report the authored slots, not inferred animation playback or blend weights.
    inline ActorAnimationSlots ReadActorAnimationSlots(const Types::Actor& actor, std::uint32_t tick,
                                                        const Types::ActorCatalog* catalog)
    {
        const auto clipAt = [tick](const std::vector<Types::ActorClip>& clips) -> const Types::ActorClip* {
            if (clips.empty())
                return nullptr;
            const auto next = std::ranges::upper_bound(clips, tick, {}, &Types::ActorClip::start);
            return next == clips.begin() ? &clips.front() : &*std::prev(next);
        };
        ActorAnimationSlots slots;
        if (!actor.models.empty())
            slots.rig = actor.models.front();
        if (const auto* body = clipAt(actor.clips))
        {
            slots.body = body->animation;
            if (const auto* info = catalog ? catalog->FindAnimation(body->animation) : nullptr)
            {
                if (info->kind == Types::AnimationKind::FullBody)
                    slots.bodyRegion = "Full body";
                else if (info->kind == Types::AnimationKind::Torso)
                    slots.bodyRegion = "Torso";
                else if (info->kind == Types::AnimationKind::Face)
                    slots.bodyRegion = "Face";
            }
        }
        if (actor.upperBodyOverlay)
            slots.upper = actor.upperBodyOverlay->animation;
        if (const auto* face = clipAt(actor.faceClips))
            slots.face = face->animation;
        return slots;
    }
}  // namespace IWXMVM::UI
