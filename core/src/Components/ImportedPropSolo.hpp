#pragma once
#include "Types/Actor.hpp"
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <ranges>
#include <span>

namespace IWXMVM::Components::ImportedPropSolo
{
    // Editor-only draw filter. Neither the authored hidden flag nor an attachment is changed.
    using Track = std::uint64_t;
    inline Track TrackOf(const Types::Actor& actor)
    {
        const auto& prop = actor.placedProp;
        if (!actor.id || actor.hidden || !prop || !prop->id || prop->IsImage() ||
            prop->replacesMapProp || prop->externalObj.empty() || actor.movement == Types::ActorMovement::Attached)
            return 0;
        return (Track{actor.id} << 32) | prop->id;
    }

    enum class OutputBlock { None, SoloActive, FullFramePending };
    struct Session
    {
        Track Active() const { return target.load(); }
        void Set(Track track) { target.store(track); }
        void Clear() { Set(0); }
        void RetainValid(std::span<const Types::Actor> scene)
        {
            auto current = Active();
            if (current && std::ranges::none_of(scene, [current](const auto& actor) { return TrackOf(actor) == current; }))
                target.compare_exchange_strong(current, 0);
        }
        Track ForFrame(bool captureOwnsView) const { return captureOwnsView ? 0 : Active(); }

        // Keep readback blocked after Exit until a later non-solo frame was actually drawn.
        void FinishFrame(Track frameTarget) { soloFrame.store(frameTarget != 0); }
        OutputBlock BlockOutput() const
        {
            if (Active()) return OutputBlock::SoloActive;
            return soloFrame.load() ? OutputBlock::FullFramePending : OutputBlock::None;
        }

      private:
        std::atomic<Track> target = 0;
        std::atomic<bool> soloFrame = false;
    };

    inline Session Preview;

    // Fall back to normal rendering if the selected track isn't on this frame or still has no visible mesh.
    template<typename Range, typename TrackOfInstance, typename Ready>
    Track OnScreen(Track requested, const Range& instances, TrackOfInstance id, Ready ready)
    {
        return requested && std::ranges::any_of(instances, [&](const auto& each) {
            return id(each) == requested && ready(each);
        }) ? requested : 0;
    }

    inline bool Draws(Track current, Track instance)
    {
        return !current || !instance || instance == current;
    }
}
