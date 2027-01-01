#pragma once
#include "Nexifly/Components/ActorClipTimingBatch.hpp"
#include "Nexifly/Components/ClipClock.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <map>
#include <limits>
#include <optional>
#include <string_view>

namespace IWXMVM::Components
{
    // A frame-local view of the popup's clips. T6 keeps stock notetracks outside the
    // catalog. Query the editor's current, exact-name source only for missing notes,
    // once per visible animation. Never borrow timing from another clip or game.
    class PartnerCueSources
    {
    public:
        template<class ReadNotes>
        const Types::ActorCatalog::Animation* Resolve(const Types::ActorCatalog::Animation* info,
                                                     ReadNotes&& readNotes)
        {
            if (!info || !info->notetracks.empty() || info->stored || info->name.empty() ||
                !std::isfinite(info->duration) || info->duration <= 0)
                return info;
            const auto [it, first] = resolved_.try_emplace(info->name);
            if (first)
            {
                it->second.duration = info->duration;
                it->second.notetracks = readNotes(info->name);
            }
            return &it->second;
        }

    private:
        std::map<std::string, Types::ActorCatalog::Animation, std::less<>> resolved_;
    };

    // First occurrence of a named authored cue within the actually playable, half-open clip.
    // Use the same rounded millisecond as the animation notetrack clock, not a rounded display frame.
    inline std::optional<std::uint32_t> FirstPartnerCue(const Types::ActorClip& clip,
        const Types::ActorCatalog::Animation* animation, std::string_view name, std::uint32_t span)
    {
        if (!animation || name.empty() || !span || !std::isfinite(animation->duration) || animation->duration <= 0 ||
            !std::isfinite(clip.speed) || clip.speed <= 0 || !std::isfinite(clip.offset) || clip.offset < 0)
            return std::nullopt;
        const float duration = animation->duration;
        const double firstPlay = clip.loop ? std::floor(double(clip.offset) / duration) : 0.;
        // Past this point the float animation clock cannot distinguish neighboring plays.
        if (firstPlay >= 0x1000000) return std::nullopt;
        std::optional<std::uint32_t> first;
        for (const auto& note : animation->notetracks)
        {
            if (note.name != name || !std::isfinite(note.time) || note.time < 0 || note.time > 1) continue;
            float at = (static_cast<float>(firstPlay) + note.time) * duration;
            if (at < clip.offset && clip.loop)
                at = (static_cast<float>(firstPlay + 1) + note.time) * duration;
            if (!std::isfinite(at) || at < clip.offset) continue;
            const double elapsed = ClipClock::FirstCueOffsetMs(at - clip.offset, clip.speed);
            if (!std::isfinite(elapsed) || elapsed < 0 || elapsed >= std::min(clip.length, span)) continue;
            const auto tick = static_cast<std::uint32_t>(elapsed);
            if (!first || tick < *first) first = tick;
        }
        return first;
    }

    // Later authored body clips take over playback, even if the lead clip's original bar extends past them.
    inline std::uint32_t LeadSyncSpan(const Types::Actor& actor, const Types::ActorClip& lead)
    {
        const auto it = std::ranges::find(actor.clips, lead.id, &Types::ActorClip::id);
        if (it == actor.clips.end()) return 0;
        const auto next = std::next(it);
        if (next == actor.clips.end()) return lead.length;
        return next->start > lead.start ? std::min(lead.length, next->start - lead.start) : 0;
    }

    // Move just the partner's bar. Keep both clips' source offsets, rates, root motion and authored keys intact.
    inline bool AlignPartnerClip(const Types::ActorClip& lead, Types::Actor& partner, std::uint32_t clipId,
                                 std::uint32_t leadBeat = 0, std::uint32_t partnerBeat = 0,
                                 std::uint32_t timelineEnd = std::numeric_limits<std::uint32_t>::max())
    {
        auto clip = std::ranges::find(partner.clips, clipId, &Types::ActorClip::id);
        if (clip == partner.clips.end() || !clipId || std::ranges::count(partner.clips, clipId, &Types::ActorClip::id) != 1 ||
            lead.anchor != Types::ActorAnchor::Time || lead.chain != Types::ActorChain::None ||
            partner.movement == Types::ActorMovement::Path || ActorClipTimingBatch::IsLinked(partner, false, *clip) ||
            leadBeat >= lead.length || partnerBeat >= clip->length)
            return false;
        const auto contact = std::uint64_t(lead.start) + leadBeat;
        if (contact > timelineEnd || contact < partnerBeat) return false;
        const auto start = static_cast<std::uint32_t>(contact - partnerBeat);
        if (clip->length > timelineEnd - start || start == clip->start) return false;
        const auto end = start + clip->length;
        for (const auto& other : partner.clips)
            if (other.id != clipId && other.length && other.start < end && std::uint64_t(other.start) + other.length > start)
                return false;
        clip->start = start;
        std::ranges::stable_sort(partner.clips, {}, &Types::ActorClip::start);
        return true;
    }
}
