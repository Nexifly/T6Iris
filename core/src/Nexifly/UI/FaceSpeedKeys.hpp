#pragma once
#include "Nexifly/Components/ClipRateCurve.hpp"
#include <vector>

namespace IWXMVM::UI::FaceSpeedKeys
{
    using ClipClock::RatePoint;
    using ClipClock::RateCurve;

    // A later trim may leave valid authored keys beyond the visible clip. Keep them, and
    // keep the curve's constant-rate tail if the visible clip extends past the last key.
    inline bool Valid(std::span<const RatePoint> points, double speed, std::uint32_t length)
    {
        if (!length || length > RateCurve::MaxDurationMs) return false;
        if (points.empty()) return std::isfinite(speed) && speed >= 0 && speed <= RateCurve::MaxRate;
        return RateCurve::Build(points, points.back().elapsedMs).has_value();
    }

    inline bool Set(std::vector<RatePoint>& points, double speed, std::uint32_t length,
                    std::uint32_t tick, double rate)
    {
        if (!Valid(points, speed, length) || tick > length ||
            !std::isfinite(rate) || rate < 0 || rate > RateCurve::MaxRate) return false;
        auto next = points;
        if (next.empty()) next = {{0, speed}, {length, speed}};
        auto at = std::lower_bound(next.begin(), next.end(), tick,
            [](const RatePoint& k, auto t) { return k.elapsedMs < t; });
        if (at != next.end() && at->elapsedMs == tick)
        {
            if (at->rate == rate) return false;
            at->rate = rate;
        }
        else
        {
            if (next.size() >= RateCurve::MaxPoints) return false;
            next.insert(at, {tick, rate});
        }
        points.swap(next);
        return true;
    }

    inline bool Remove(std::vector<RatePoint>& points, double speed, std::uint32_t length,
                       std::uint32_t tick)
    {
        if (!Valid(points, speed, length) || points.size() < 3 || tick > length) return false;
        const auto at = std::find_if(points.begin() + 1, points.end() - 1,
                                     [tick](const RatePoint& p) { return p.elapsedMs == tick; });
        if (at == points.end() - 1) return false;
        points.erase(at);
        return true;
    }
}
