#pragma once
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace IWXMVM::UI::TimelineEditorial
{
    struct Point { std::uint32_t track, tick; };
    enum class CopyError { None, Empty, BeyondEnd, Collision };
    struct CopyPlan { CopyError error = CopyError::None; std::vector<Point> targets; };

    // Decide before addition so even extreme signed offsets cannot wrap or clamp keys.
    inline std::optional<std::uint32_t> CopyTickAtOffset(std::uint32_t tick, std::int64_t offset, std::uint32_t end)
    {
        const auto from = static_cast<std::int64_t>(tick);
        if (offset < -from || offset > static_cast<std::int64_t>(end) - from) return std::nullopt;
        return static_cast<std::uint32_t>(from + offset);
    }

    template<class Tracks>
    bool KeyTracksFitCopyOffset(const Tracks& tracks, std::int64_t offset, std::uint32_t end)
    {
        return std::ranges::all_of(tracks, [&](const auto& track) {
            return std::ranges::all_of(track.second, [&](const auto& key) {
                return CopyTickAtOffset(key.tick, offset, end).has_value();
            });
        });
    }

    // Copy without interleaving occupied keys into the copied animation. Preserve a shared edit offset
    // (which may be measured from a marker or clip before the first selected property key).
    // Each track protects its own inclusive destination span, not the whole multitrack selection.
    inline CopyPlan PlanCopyOffset(std::span<const Point> originals, std::span<const Point> occupied,
                                   std::int64_t offset, std::uint32_t end)
    {
        if (originals.empty()) return {CopyError::Empty, {}};
        std::set<std::pair<std::uint32_t, std::uint32_t>> placed;
        std::map<std::uint32_t, std::pair<std::uint32_t, std::uint32_t>> spans;
        CopyPlan result;
        for (const auto& original : originals)
        {
            const auto tick = CopyTickAtOffset(original.tick, offset, end);
            if (!tick) return {CopyError::BeyondEnd, {}};
            const auto at = *tick;
            if (!placed.emplace(original.track, at).second) return {CopyError::Collision, {}};
            auto& span = spans.try_emplace(original.track, at, at).first->second;
            span.first = std::min(span.first, at);
            span.second = std::max(span.second, at);
            result.targets.push_back({original.track, at});
        }
        for (const auto& existing : occupied)
        {
            const auto span = spans.find(existing.track);
            if (span != spans.end() && existing.tick >= span->second.first && existing.tick <= span->second.second)
                return {CopyError::Collision, {}};
        }
        return result;
    }

    inline CopyPlan PlanCopy(std::span<const Point> originals, std::span<const Point> occupied,
                             std::uint32_t playhead, std::uint32_t end)
    {
        if (originals.empty()) return {CopyError::Empty, {}};
        const auto first = std::ranges::min_element(originals, {}, &Point::tick)->tick;
        return PlanCopyOffset(originals, occupied, static_cast<std::int64_t>(playhead) - first, end);
    }

    enum class RangeSide { Before, Inside, After };
    inline RangeSide Side(std::uint32_t tick, std::uint32_t in, std::uint32_t out)
    {
        if (in >= out) return RangeSide::Inside;
        return tick < in ? RangeSide::Before : tick > out ? RangeSide::After : RangeSide::Inside;
    }

    inline std::uint64_t FrameAt(std::uint32_t tick, unsigned fps)
    {
        return (std::uint64_t(tick) * std::max(fps, 1u) + 500) / 1000;
    }

    // Seek to the adjacent *representable* frame, not a rounded frame duration.
    // The engine stores milliseconds. Above 1000 fps a tick is its smallest possible step.
    inline std::uint32_t AdjacentFrameTick(std::uint32_t tick, unsigned fps, int direction)
    {
        if (direction == 0) return tick;
        const auto rate = std::clamp(fps, 1u, 1000u);
        auto frame = FrameAt(tick, rate);
        const auto asTick = [rate](std::uint64_t index) { return (index * 1000 + rate / 2) / rate; };
        const auto nearest = asTick(frame);
        if (direction > 0 && nearest <= tick) ++frame;
        if (direction < 0 && nearest >= tick && frame > 0) --frame;
        return static_cast<std::uint32_t>(std::min<std::uint64_t>(asTick(frame),
                                                                  std::numeric_limits<std::uint32_t>::max()));
    }

    inline std::optional<std::uint32_t> ParseFrame(std::string_view text, unsigned fps)
    {
        if (text.starts_with('#')) text.remove_prefix(1);
        if (text.empty()) return std::nullopt;
        std::uint64_t frame = 0;
        const auto parsed = std::from_chars(text.data(), text.data() + text.size(), frame);
        if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() ||
            frame > (std::numeric_limits<std::uint64_t>::max() - std::max(fps, 1u) / 2) / 1000)
            return std::nullopt;
        const auto tick = (frame * 1000 + std::max(fps, 1u) / 2) / std::max(fps, 1u);
        if (tick > std::numeric_limits<std::uint32_t>::max()) return std::nullopt;
        return static_cast<std::uint32_t>(tick);
    }
}
