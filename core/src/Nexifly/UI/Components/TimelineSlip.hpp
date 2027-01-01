#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include "Nexifly/Components/ClipRateCurve.hpp"

namespace IWXMVM::UI::TimelineSlip
{
    // Both clocks use the same loop wrapping and hold rules. Consumed is the
    // visible clip's source span; displacement is measured at the grab point.
    inline std::optional<float> BoundedOffset(float original, bool loop, float duration,
                                              double consumed, double displacement)
    {
        if (!std::isfinite(original) || original < 0 || !std::isfinite(duration) || duration <= 0 ||
            !std::isfinite(consumed) || consumed < 0 || !std::isfinite(displacement))
            return std::nullopt;
        if (displacement == 0.0) return original;
        const double next = double(original) - displacement;
        if (loop)
        {
            double phase = std::fmod(next, double(duration));
            if (phase < 0)
                phase += duration;
            const auto result = static_cast<float>(phase);
            return result < duration ? result : 0.f;
        }

        // A nonlooping clip may already hold its last frame. Preserve an existing, legitimate
        // hold on a nudge, but don't create or lengthen one by dragging beyond the source.
        const double latest = std::clamp(double(duration) - consumed,
                                         0.0, double(duration));
        const double limit = std::max(latest, std::min(double(original), double(duration)));
        return static_cast<float>(std::clamp(next, 0.0, limit));
    }

    inline std::optional<float> SourceOffset(float original, float speed, std::uint32_t lengthMs,
                                             bool loop, float duration, std::int64_t deltaMs)
    {
        if (!std::isfinite(speed) || speed < 0 || !lengthMs) return std::nullopt;
        return BoundedOffset(original, loop, duration, double(lengthMs) * speed / 1000.0,
                             double(deltaMs) * speed / 1000.0);
    }

    inline std::optional<float> RampedSourceOffset(float original, std::span<const ClipClock::RatePoint> points,
                                                    std::uint32_t lengthMs, bool loop, float duration,
                                                    std::int64_t press, std::int64_t cursor)
    {
        if (points.empty() || !lengthMs) return std::nullopt;
        const auto end = points.back().elapsedMs;
        const auto clock = ClipClock::RateCurve::Build(points, end);
        if (!clock) return std::nullopt;
        const auto source = [&](std::int64_t local) {
            if (local < 0) return double(local) * points.front().rate;
            if (local > end)
                return clock->SourceElapsedMs(end) + (double(local) - end) * points.back().rate;
            return clock->SourceElapsedMs(static_cast<std::uint32_t>(local));
        };
        return BoundedOffset(original, loop, duration, source(lengthMs) / 1000.0,
                             (source(cursor) - source(press)) / 1000.0);
    }
}
