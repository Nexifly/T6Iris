#pragma once
#include "Types/Actor.hpp"
#include <algorithm>
#include <cmath>

namespace IWXMVM::UI::ClipEdits
{
    enum class Mode { Trim, Stretch, Slip, Ripple };

    inline bool Stretch(const Types::ActorClip& original, Types::ActorClip& trimmed)
    {
        if (!original.length || !trimmed.length) return false;
        const double ratio = double(trimmed.length) / original.length;
        const double speed = original.speed / ratio;
        if (!std::isfinite(speed) || speed < 0.0 || speed > 3.0) return false;
        if (!original.faceRatePoints.empty())
        {
            const auto& source = original.faceRatePoints;
            using Curve = ClipClock::RateCurve;
            const auto clock = Curve::Build(source, source.back().elapsedMs);
            if (!clock || trimmed.length > Curve::MaxDurationMs || original.length > Curve::MaxDurationMs)
                return false;
            auto points = source;
            // Keep hidden keys on truncated clips; place their ticks on the same stretch
            // as the visible section. Never merge two keys onto one millisecond.
            for (std::size_t i = 0; i < points.size(); ++i)
            {
                const auto ms = std::round(source[i].elapsedMs * ratio);
                if (ms > Curve::MaxDurationMs || (i && ms <= points[i-1].elapsedMs)) return false;
                points[i].elapsedMs = static_cast<std::uint32_t>(ms);
            }
            const auto retimed = Curve::Build(points, points.back().elapsedMs);
            if (!retimed) return false;
            const auto span = [](const Curve& curve, const auto& knots, std::uint32_t length) {
                const auto end = knots.back().elapsedMs;
                return curve.SourceElapsedMs(length) + (length - std::min(end, length)) * knots.back().rate;
            };
            // A uniform inverse-rate adjustment keeps holds at zero. Normalize against
            // the rounded knot positions so visible source duration stays exact.
            const auto before = span(*clock, source, original.length);
            const auto after = span(*retimed, points, trimmed.length);
            if ((before == 0) != (after == 0)) return false;
            const double correction = after > 0 ? before / after : 1.0 / ratio;
            for (auto& point : points)
            {
                point.rate *= correction;
                if (!std::isfinite(point.rate) || point.rate > Curve::MaxRate) return false;
            }
            trimmed.faceRatePoints = std::move(points);
        }
        trimmed.offset = original.offset;
        trimmed.speed = static_cast<float>(speed);
        trimmed.blendIn = static_cast<std::uint32_t>(std::min<double>(trimmed.length,
            std::round(original.blendIn * ratio)));
        return true;
    }

    inline void Slip(const Types::ActorClip& original, Types::ActorClip& edited, std::int64_t delta)
    {
        edited = original;
        edited.offset = std::max(0.f, original.offset - static_cast<float>(delta / 1000.0 * original.speed));
    }

    // Validate the entire row before moving any clip. A linked path or an end beyond
    // the film cannot silently lose its anchoring or be clipped by this operation.
    inline bool Ripple(std::vector<Types::ActorClip>& row, const Types::ActorClip& original,
                       std::uint32_t newEnd, std::uint32_t limit)
    {
        if (newEnd > limit || newEnd <= original.start) return false;
        const auto change = std::int64_t(newEnd) - original.End();
        for (const auto& next : row)
            if (next.id != original.id && next.start >= original.End() &&
                (next.anchor != Types::ActorAnchor::Time || next.chain != Types::ActorChain::None ||
                 std::int64_t(next.start) + next.length + change > limit))
                return false;
        for (auto& next : row)
            if (next.id != original.id && next.start >= original.End())
                next.start = static_cast<std::uint32_t>(std::int64_t(next.start) + change);
        return true;
    }
}
